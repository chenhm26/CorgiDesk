#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace fit::apple {

// File packets and input use the same ordered connection. Leave room for
// keystrokes after the socket backs up, without slowing a free-flowing LAN.
class FilePriority {
public:
    void beginFile(bool measure) {
        // Bound the initial queue on large automatic uploads. One small
        // refresh follows the first 64 KiB and doubles as a timing sample.
        opening = measure ? 65536 : 0;
        probeUntil = 0;
    }

    void backlog(uint64_t now) { loadedUntil = now + 1500; }

    void input(uint64_t now, bool downloading) {
        if (now < loadedUntil) {
            if (now >= typingUntil) upload = std::max(upload, now + 96);
            // Pacing itself can keep the socket clear. Stay paced through
            // continuous input without postponing the next scheduled chunk.
            loadedUntil = std::max(loadedUntil, now + 450);
        }
        typingUntil = now + 450;
        // A Mac pushes each entire top-level item. Leave a short gap before
        // requesting the next one, never stop reading the current stream.
        if (downloading) download = now + 180;
    }

    bool sent(std::size_t bytes, uint64_t now, bool more = true) {
        if (opening && more) {
            opening -= std::min(opening, bytes);
            if (!opening) {
                probeUntil = now + timeout;
                return true;
            }
        }
        if (now >= probeUntil) probeUntil = 0;
        if (now >= typingUntil || now >= loadedUntil) {
            pending = 0;
            return false;
        }
        pending += bytes;
        constexpr auto quantum = 32u * 1024;
        if (pending >= quantum) {
            upload = std::min(typingUntil, now + 96 * (pending / quantum));
            pending %= quantum;
        }
        return false;
    }

    bool awaitingReply() const { return probeUntil != 0; }
    bool feedback(uint64_t now) {
        if (!probeUntil || now >= probeUntil) return false;
        auto elapsed = now - (probeUntil - timeout);
        probeUntil = 0;
        if (elapsed >= 64) {
            backlog(now);
            upload = std::max(upload, now + std::min<uint64_t>(elapsed / 2, 96));
        }
        return true;
    }

    uint64_t uploadAt() const { return std::max(upload, probeUntil); }
    uint64_t downloadAt() const { return download; }

private:
    static constexpr uint64_t timeout = 400; // A merged or missing reply must never stall a file.
    std::size_t pending{}, opening{};
    uint64_t probeUntil{};
    uint64_t typingUntil{}, loadedUntil{}, upload{}, download{};
};

// Files and input share one ordered stream. A tiny screen refresh behind the
// file blocks gives a latency hint even through a relay. It is never a receipt.
class UploadPacer {
public:
    void beginFile() {
        // Retain the byte budget across small files, but never wait for an old reply.
        window = normal;
        blocks = 0;
        probeUntil = 0;
    }

    bool sent(std::size_t bytes, uint64_t now, bool more = true) {
        constexpr std::size_t quantum = 32 * 1024;
        pending += bytes;
        if (pending < quantum) return false;
        auto count = pending / quantum;
        pending %= quantum;
        if (probeUntil && now >= probeUntil) {
            // Some peers merge the requested pixel into a larger update.
            // Stop probing this file and continue at a conservative rate.
            probeUntil = 0;
            window = 0;
        }
        next = now + (window ? 60 : 125) * count;
        blocks += count;
        if (!more || !window || probeUntil || blocks < window) return false;
        blocks = 0;
        probeUntil = now + timeout;
        return true;
    }

    bool feedback(uint64_t now) {
        if (!probeUntil || now >= probeUntil) return false;
        auto elapsed = now - (probeUntil - timeout);
        probeUntil = 0;
        window = elapsed >= 400 ? 2 : normal;
        return true;
    }

    bool awaitingReply() const { return probeUntil != 0; }

    uint64_t deadline() const {
        // A fast link may slow down immediately after a reply. Keep at most
        // one extra block in flight, and none after a slow reply.
        if (probeUntil && (window < normal || blocks)) return std::max(next, probeUntil);
        return next;
    }

private:
    static constexpr std::size_t normal = 3; // 96 KiB between probes, 128 KiB including overlap.
    static constexpr uint64_t timeout = 2000;
    std::size_t pending{}, blocks{}, window{normal};
    uint64_t next{}, probeUntil{};
};

// About 6 Mb/s. Use the same boundary when detecting a busy slow link
// and checking sustained headroom before a large increase in resolution.
inline constexpr uint64_t sustainedBytesPerMs = 768;
inline constexpr uint64_t slowDctBytesPerMs = 320; // About 2.5 Mb/s.

// Only bytes received after the first socket read have a measured
// transfer time. Ignore short bursts and records mostly in the buffer.
struct PartialUpdate {
    uint64_t firstBytes{}, elapsedUs{};

    double estimateMs(uint64_t bytes) const {
        if (!firstBytes || firstBytes > bytes / 2 || elapsedUs < 1000) return 0;
        return double(elapsedUs) / 1000 * bytes / (bytes - firstBytes);
    }

    bool hasMeasurableTail(uint64_t bytes) const {
        return firstBytes && bytes >= 1024 && firstBytes <= bytes - 1024;
    }

    // A small tile can spend most of its time in the first read.
    // Use a remaining KiB only to veto acceleration, never to prove
    // spare capacity. A whole tile at this rate takes at least 40 ms.
    bool slowSmallTile(uint64_t bytes) const {
        return bytes >= 2048 && bytes < 4096 && hasMeasurableTail(bytes) &&
               elapsedUs >= 12000 && elapsedUs * bytes >= 40000 * (bytes - firstBytes);
    }

    bool fastReply(uint64_t bytes) const {
        // A relay can refill its burst allowance during each round trip.
        // Require headroom beyond 32 KiB and a short full transfer.
        constexpr uint64_t burst = 32 * 1024;
        if (bytes <= burst || elapsedUs < 3000) return false;
        const auto cost = estimateMs(bytes);
        return cost > 0 && cost <= 16 &&
               (bytes - burst) * 1000 >= elapsedUs * 2 * sustainedBytesPerMs;
    }
};

// Record lengths and byte counts are hints for pacing only. The
// parser still waits for the complete, verified record.
struct RecordProgress {
    uint64_t length{}, received{}, firstBytes{}, elapsedUs{};

    bool slow(bool allowBurst) const {
        return measurable(allowBurst) && received - firstBytes >= 8192 && elapsedUs >= 64000;
    }

    // Four recent split reads corroborate a busy link. Otherwise
    // wait longer and require a much slower transfer.
    bool limited(bool measured) const {
        if (!measurable(true)) return false;
        const auto bytes = received - firstBytes;
        return bytes >= (measured ? 4096u : 8192u) && elapsedUs >= (measured ? 16000u : 40000u) &&
               bytes * 1000 <= elapsedUs * (measured ? sustainedBytesPerMs : slowDctBytesPerMs);
    }

private:
    bool measurable(bool allowBurst) const {
        if (!firstBytes || received <= firstBytes || length < 32 * 1024 || received * 4 > length * 3)
            return false;
        // The first read may already contain a burst from the relay.
        return (received - (allowBurst ? firstBytes : 0)) * 2 <= length;
    }
};

// Check two windows of at least half a second. A record may contain many
// updates. Track byte volume, transfer time and clock ticks separately.
class StreamLoad {
public:
    enum class State { Normal, Saturated, Spare };

    State sample(uint64_t bytes, uint64_t elapsed, uint64_t now, PartialUpdate part = {},
                 uint64_t arrival = 0) {
        if (bytes < 1024) return State::Normal;
        if (!arrival) arrival = now;
        // A 250 ms subscription can be a little late.
        if (!last || now - last > 300) {
            *this = {};
            start = last = now;
            lastArrival = arrival;
            return State::Normal;
        }

        const auto gap = now - last;
        last = now;
        // Count time only once for updates released on the same tick.
        if (gap) ++ticks;
        // A small complete tile can fit in one read, with no measurable
        // fragment. Use the finer clock only for the arrival spacing.
        // Occupied time must use the same ticks that measured elapsed.
        const auto spacing = arrival - lastArrival;
        lastArrival = arrival;
        if (bytes <= 2048 && spacing >= 2 && spacing <= 12) {
            regular += spacing;
            ++arrivals;
        }
        occupied += std::min(elapsed, gap);
        // Allow for up to one coarse clock tick between tiny updates.
        covered += std::min(gap, std::max<uint64_t>(elapsed, 16));
        volume += bytes;
        if (bytes < 16 * 1024) {
            ++tiles;
            tileBytes += bytes;
        }
        if (part.firstBytes && part.firstBytes <= bytes - 1024 && part.elapsedUs >= 1000) {
            measuredBytes += bytes - part.firstBytes;
            measuredUs += std::min<uint64_t>(part.elapsedUs, 50000);
            ++splits;
        }
        const auto span = now - start;
        // Several groups can occupy the whole window with only two or
        // three distinct arrival times. Count the completed tiles as well.
        const bool grouped = tiles >= 16 && tileBytes >= 96 * 1024;
        if (span < 500 || (ticks < 4 && !grouped)) return State::Normal;

        const auto current = assess(span, grouped);
        const auto result = current == previous ? current : State::Normal;
        *this = {};
        start = last = now;
        lastArrival = arrival;
        previous = current;
        return result;
    }

private:
    State assess(uint64_t span, bool grouped) const {
        // Fast bursts can reset the pacer's streak on every tick. Count
        // the tiles themselves, not an occasional large image beside them.
        if (tiles >= 16 && tileBytes >= 64 * 1024 && covered * 10 <= span * 4)
            return State::Spare;
        if (volume < 96 * 1024) return State::Normal;
        if ((ticks >= 5 || grouped) && occupied >= ticks * 15 && occupied * 100 >= span * 85)
            return State::Saturated;

        if (volume > span * sustainedBytesPerMs || covered * 100 < span * 85)
            return State::Normal;
        if (arrivals >= 48 && regular * 100 >= span * 85)
            return State::Saturated;
        // Compare the actual data rate with the speed measured on split
        // records. Require at least 90% utilization across frequent updates.
        if (splits >= 16 && measuredBytes * 4 >= volume && measuredUs * volume >= 900 * span * measuredBytes)
            return State::Saturated;
        return State::Normal;
    }

    uint64_t start{}, last{}, occupied{}, covered{}, volume{}, ticks{};
    uint64_t tiles{}, tileBytes{}, regular{}, arrivals{}, lastArrival{};
    uint64_t measuredBytes{}, measuredUs{}, splits{};
    State previous{State::Normal};
};

// A Mac can ignore push pacing or apply it to individual DCT regions.
// Pause continuous updates and request changes as replies arrive.
// Input is sent immediately and may briefly allow pushes again.
class DemandUpdates {
public:
    enum class Event { None, Request, Resume, Recovered, PauseAndRequest };

    bool sample(uint64_t bytes, uint64_t elapsed, uint64_t now, uint32_t intervalUs,
                bool virtualDisplay = false, bool reducedShared = false, PartialUpdate part = {},
                uint64_t arrival = 0) {
        // Remember slow small updates and fast large pushes separately.
        // A sudden slowdown in a large stream can fill a relay before
        // even the first slow update is complete.
        const auto transferMs = part.estimateMs(bytes);
        if (!last || now - last > splitGapMs) splitHistory = rapidHistory = 0;
        if (bytes >= 4096 && bytes < 16 * 1024) {
            const bool slow = part.elapsedUs >= 3000 && part.elapsedUs <= 64000 &&
                              transferMs * sustainedBytesPerMs >= bytes;
            splitHistory = uint8_t((splitHistory << 1) | slow);
        } else splitHistory = 0;
        if (bytes >= 32 * 1024) {
            const bool rapid = part.elapsedUs >= 3000 && transferMs > 0 && transferMs <= 16;
            rapidHistory = uint8_t((rapidHistory << 1) | rapid);
        } else rapidHistory = 0;

        const bool pacedVirtual = virtualDisplay && intervalUs >= 40000;
        if (bytes < 4096 && !pacedVirtual) {
            // A scaled Mac may send hundreds of small changes a second
            // before the first large burst. Watch its onset briefly, but
            // never pause on these changes alone or two isolated samples.
            if (reducedShared && !virtualDisplay) {
                if (!smallSince || now - lastSmall > 250) smallSince = now;
                lastSmall = now;
                if (now - smallSince >= 1000) watchUntil = std::max(watchUntil, now + 1000);
            }
            return false;
        }
        smallSince = 0;
        const auto spacing = arrival && lastArrival ? arrival - lastArrival : 0;
        lastArrival = arrival;
        const bool heavy = slowRegion(bytes, elapsed);
        if (!last || now - last > (pacedVirtual || heavy ? 300u : 150u)) {
            // An idle interval clears the samples, but not a recent
            // return from demand mode on an unproven link.
            start = last = now;
            volume = occupied = ticks = 0;
            previousSlow = heavy;
            previousSpare = false;
            return false;
        }
        // A large region can take most of a sampling window to arrive.
        // Require two slow transfers in a row with almost no gap.
        const auto gap = now - last;
        // A late frame shortens the next interval. If either large
        // transfer left room on the wire, wait for another sample.
        const bool large = bytes >= 16 * 1024;
        const bool spare = large && transferMs > 0 && transferMs * 100 < spacing * 85;
        const bool spaced = large && (spare || previousSpare);
        previousSpare = spare;
        if (heavy && previousSlow && !spaced && gap >= 30 && elapsed * 4 >= gap * 3) return true;
        previousSlow = heavy;
        if (now != last) ++ticks;
        occupied += std::min(now - last, elapsed);
        volume += bytes;
        last = now;
        const auto span = now - start;
        // Remember sustained work on smaller regions too. This alone
        // cannot stop push. A subsequent large record must also be slow.
        if (ticks >= 4 && span >= 100 && volume >= 16 * 1024 && occupied * 4 >= span)
            busyAt = now;
        // A relay may deliver the first part of a burst very quickly
        // after a quiet desktop. On a recently limited shared session
        // avoid filling its queue again while waiting for a slowdown.
        if (now < watchUntil && !virtualDisplay && ticks >= 4 && span >= 80 &&
            volume >= 192 * 1024 && occupied >= 15) return true;
        if (span < 200 || (pacedVirtual && ticks < 3 && span < 300)) return false;
        // A paced virtual Mac can send just one changed region per
        // interval. Even a small stream may then take a second to
        // revisit an input target. Ignore tiny or very fast changes.
        const bool delayed = pacedVirtual && !spaced && ticks >= 3 && span >= ticks * 35 &&
                             volume >= 8192 && volume <= span * sustainedBytesPerMs;
        // Several rectangles can describe one image. Require sustained
        // transfer work as well as a rate well above the requested one.
        const bool excess = ticks >= 5 && volume >= 96 * 1024 && occupied * 4 >= span &&
                            ticks * intervalUs >= span * 1500;
        start = now;
        volume = ticks = occupied = 0;
        return delayed || excess;
    }

    void begin(uint64_t now, bool tcpVirtual) {
        *this = {};
        virtualScreen = tcpVirtual;
        start = next = now;
        quiet = now + 1500;
    }

    bool recentSlowRegion(uint64_t now) const {
        return (previousSlow && now - last <= 200) || (busyAt && now - busyAt <= 200);
    }

    bool pauseForRecord(const RecordProgress& record, uint64_t now) const {
        // Require four measurements in the same group, including
        // one of the last two, and a slow transfer in progress.
        auto recent = [](uint8_t history) {
            return (history & 3) && std::popcount(history) >= 4;
        };
        const bool measured = now - last <= splitGapMs && (recent(splitHistory) || recent(rapidHistory));
        return (measured || recentSlowRegion(now)) && (record.slow(true) || record.limited(measured));
    }

    bool active() const { return next != 0; }
    bool boosting() const { return boostUntil != 0; }
    uint32_t boostInterval() const { return boostUs; }
    uint64_t deadline() const { return std::min(boosting() ? boostUntil : next, quiet); }

    // Either desktop can update many regions in rotation. Briefly
    // allow them through together after input, never on a stalled link.
    bool interact(uint64_t now, bool movement = false) {
        if (!active()) return false;
        // A single incremental request can follow input even when a
        // temporary burst of pushes would be too expensive.
        inputUntil = now + 500;
        if (steadyReplies == 3 && !waiting) next = std::min(next, now);
        if (!latest || now - latest > 180 || now >= quiet || now < allowBoost)
            return false;
        // Hover effects can take another display cycle. Give the Mac
        // time to draw them, but reserve capacity for the next click.
        if (movement && (loadedShared || now < allowMove)) return false;
        if (busyUntil > now + (movement ? 80 : 450)) return false;
        latest = 0;
        // On a shared desktop, pausing right after a hover can stall
        // the following click. Keep a paced subscription until the
        // click takes over, or the short time or traffic budget expires.
        steadyReplies = 0;
        boosted = true;
        boostUs = !virtualScreen && (movement || loadedShared) ? 5000 : 0;
        boostBytes = 0;
        if (virtualScreen) boostUntil = now + (movement ? 90 : 60);
        else if (loadedShared) boostUntil = now + 45;
        else boostUntil = now + (movement ? 270 : 75);
        allowBoost = now + (movement ? 100 : 150);
        allowMove = now + 300;
        return true;
    }

    void received(uint64_t bytes, uint64_t now, uint64_t elapsed = 0, PartialUpdate part = {}) {
        // Several rectangles can finish before the next poll. Keep a
        // resume decision even if another update follows on the same tick.
        if (now >= quiet) return;
        latest = now;
        if (boosting() && boostUs) {
            boostBytes += bytes;
            if (boostBytes >= 96 * 1024) boostUntil = now;
        }
        // Charge recent traffic at 512 bytes/ms. Allow a short burst,
        // then skip further boosts until the excess has drained.
        busyUntil = std::min(now + 1000, std::max(now, busyUntil) + (bytes + 511) / 512);
        if (bytes >= 1024) quiet = now + 1500;
        // A reply arriving after a gap can cost a full round trip
        // plus the transfer itself. After three such replies, skip
        // the extra delay during input. An unsolicited update resets it.
        const bool slow = slowRegion(bytes, elapsed);
        const auto gap = now - last;
        const bool spaced = waiting && !boosting() && gap >= elapsed + 40 && gap <= 500;
        steadyReplies = spaced && slow ? std::min(steadyReplies + 1, 3u) : 0;
        if (slow) fastReplies = 0;
        else if (spaced && part.fastReply(bytes)) ++fastReplies;
        if (waiting) {
            waiting = false;
            // Small changes can be spread across many replies. Advance
            // one tick sooner if there is little traffic left to drain.
            const bool small = !virtualScreen && bytes <= 4096 && busyUntil <= now + 40;
            next = last + (small ? 15 : 30);
        }
        // Pushed frames already queued at the relay look like replies.
        // Leave room to drain them before asking for more. An additional
        // slow region extends the gap even without another request.
        if (slow) {
            if (steadyReplies < 3 || now >= inputUntil)
                next = std::max(next, now + std::min<uint64_t>(elapsed / 2, 150));
            allowBoost = std::max(allowBoost, now + 500);
        }
        // On a busy shared desktop reserve short pushes for clicks and
        // keys. A pointer burst can leave hundreds of old regions in flight.
        volume += bytes;
        ++regions;
        if (!virtualScreen && volume >= 192 * 1024) loadedShared = true;
        const auto span = now - start;
        if (span >= 1000) {
            // Waiting for a reply can hide a fast transfer. Require
            // independent measurements in consecutive full windows.
            const bool fast = volume > span * sustainedBytesPerMs ||
                              (fastReplies >= 4 && fastReplies * 2 >= regions);
            fastReplies = 0;
            // The relay can release several seconds of stored data after
            // a brief input burst. Require one extra window in that case.
            fastWindows = fast ? fastWindows + 1 : 0;
            if (!fast) boosted = boosting();
            recovered = fastWindows >= (boosted ? 3u : 2u);
            // A static shared screen can keep sending tiny changes and
            // occasional larger markers. Resume ordinary push only if
            // both the mean region size and the total rate stay small.
            const bool light = !virtualScreen && regions >= 12 &&
                               volume < regions * 1024 && volume < span * 192;
            if (recovered || light) quiet = now;
            else if (volume >= span * 192) quiet = now + 1500;
            start = now;
            volume = regions = 0;
        }
    }

    Event poll(uint64_t now, bool receiving = false) {
        if (!active() || now < deadline()) return Event::None;
        const bool initial = !last && !latest;
        if (receiving && !boosting() && (waiting || initial || now < quiet)) {
            // A push may still be on its way even before our first
            // request. Let partial records finish. The independent
            // link watchdog still bounds a stalled connection.
            next = now + (waiting ? 200 : 16);
            if (waiting || initial) quiet = now + 1500;
            return Event::None;
        }
        // A static desktop need not answer an incremental request.
        if ((waiting && !boosting()) || now >= quiet) {
            const auto event = recovered ? Event::Recovered : Event::Resume;
            const bool watch = !virtualScreen && event == Event::Resume;
            *this = {};
            if (watch) watchUntil = now + 30000;
            return event;
        }
        const auto event = boosting() ? Event::PauseAndRequest : Event::Request;
        boostUntil = 0;
        waiting = true;
        last = now;
        next = now + 1200;
        return event;
    }

private:
    static bool slowRegion(uint64_t bytes, uint64_t elapsed) {
        return bytes >= 16 * 1024 && elapsed >= 40 && bytes <= elapsed * 1024;
    }

    static constexpr uint64_t splitGapMs = 64;
    uint64_t start{}, last{}, lastArrival{}, volume{}, ticks{}, occupied{};
    uint64_t next{}, quiet{}, watchUntil{}, busyAt{};
    uint64_t smallSince{}, lastSmall{};
    uint64_t latest{}, boostUntil{}, allowBoost{}, allowMove{}, busyUntil{};
    uint64_t boostBytes{}, regions{}, inputUntil{};
    uint32_t boostUs{};
    unsigned fastWindows{}, steadyReplies{}, fastReplies{};
    uint8_t splitHistory{}, rapidHistory{};
    bool waiting{}, previousSlow{}, previousSpare{}, virtualScreen{};
    bool loadedShared{}, boosted{}, recovered{};
};

inline constexpr uint64_t inputWindowMs = 500;
inline constexpr uint64_t inputWindowBytes = 32 * 1024;

// A relay may deliver most or all of a tile in one read. When a
// transfer cannot be timed, check for steady arrivals below the byte
// budget. The source can itself run at that rate, so check its response.
class UntimedTilePacing {
public:
    enum class Action { None, Limit, Followed, Hold };

    Action sample(uint64_t bytes, uint64_t arrival, bool unpaced) {
        if (!arrival) {
            previous = 0;
            run = 0;
            checked = false;
            return Action::None;
        }
        const auto gap = previous ? arrival - previous : 0;
        previous = arrival;
        if (gap > 200) checked = false;
        if (gap < 40 || gap > 64) {
            const bool followed = checked && run && gap >= 72 && gap <= 96;
            run = 0;
            return followed ? Action::Followed : Action::None;
        }
        if (checked) {
            // Three more quick arrivals despite the 80 ms interval.
            if (!run) return Action::None;
            if (++run < 9) return Action::None;
            checked = false;
            run = 0;
            return Action::Hold;
        }
        if (!unpaced) run = 0;
        else {
            if (!run) span = volume = 0;
            span += gap;
            volume += bytes;
            if (++run == 6) {
                if (volume * inputWindowMs <= span * inputWindowBytes) {
                    checked = true;
                    return Action::Limit;
                }
                run = 0;
            }
        }
        return Action::None;
    }

private:
    uint64_t previous{}, span{}, volume{};
    unsigned run{};
    bool checked{};
};

// Pace TCP pushes independently of screen geometry. A recommended slow start
// can speed up beyond its initial rate. A manual cap applies to sustained updates.
class UpdatePacer {
public:
    explicit UpdatePacer(bool slowStart = false, bool automatic = false)
        : minimum(slowStart && !automatic ? 80 : 0), delay(slowStart ? 80 : 0) {}
    bool reduced() const { return congested; }

    uint32_t interval() const {
        if (earlyUntil) return maxDelay * 1000;
        if (inputRate == InputRate::Immediate) return 0;
        if (inputRate == InputRate::Accelerated) return std::max(40u, minimum) * 1000;
        return delay * 1000;
    }

    // Temporarily slow pushes while the next large record arrives.
    // A slow startup can provide the first signal before we have
    // two updates. Only completed updates can lower the resolution.
    bool slowRecord(uint64_t now, bool opening = false) {
        if (earlyUntil || congested || delay > 80 || now < holdUntil) return false;
        if (!opening && (!lastBusy || now - lastBusy > 200)) return false;
        inputRate = InputRate::Normal;
        inputDeadline = 0;
        earlyUntil = now + 600;
        return true;
    }

    // The virtual layout can take several seconds even when a nearby
    // relay answered immediately. Keep the preset and ease into live traffic.
    void startVirtual(uint64_t now) {
        delay = 80;
        holdUntil = now + 1800;
    }

    // The first image alone does not establish that the virtual desktop
    // is idle. Do not lift the initial cap for an immediate key or click.
    void displayReady(uint64_t now) {
        holdUntil = std::max(holdUntil, now + 750);
    }

    // A shared screen may speed up on measured bandwidth immediately.
    // Only input-driven changes need a quiet period after first paint.
    void sharedDisplayReady(uint64_t now) {
        sharedInputAfter = std::max(sharedInputAfter, now + 750);
    }

    // Tiny edits alone may never clear the initial shared-screen cap.
    // A manual limit or actual congestion must retain its own pacing.
    bool quietStart(uint64_t now) const {
        return !minimum && delay && delay <= 80 && !congested && !earlyUntil &&
               now >= lastBusy + 750 && now >= holdUntil && now >= sharedInputAfter;
    }

    bool interactShared(uint64_t now, bool allowImmediate) {
        // Small replies may never leave a gap. With continued input,
        // try one step only after a run of fast, light updates.
        if (allowImmediate && waitForIdle && delay == 80 && !minimum && !congested &&
            now >= lastBusy + 500 && now < last + 200 &&
            fast >= 8 && fastBytes >= 16 * 1024 && fastBytes < fast * 4096)
            return spareCapacity(now);
        if (!allowImmediate || !quietStart(now)) return interact(now);
        waitForIdle = false;
        // Light traffic may already have used part of this window.
        return liftLimit(now, false);
    }

    // Some Macs defer a small change for a whole second on a paced
    // display. Lift pacing only while input changes little data.
    // When a transfer has just ended, check for quiet once after input.
    bool interact(uint64_t now, bool allowImmediate = false) {
        if (earlyUntil) return false;
        if (inputRate != InputRate::Normal) {
            if (allowImmediate) inputDeadline = now + inputTimeout;
            return false;
        }
        if (!delay) return false;
        if (allowImmediate) {
            if (quiet(now)) return liftLimit(now);
            if (!inputDeadline) inputDeadline = congested ? now + 300 : std::max(now + 300, holdUntil);
            return false;
        }
        if (delay <= 80 || now < lastBusy + 750) return false;
        inputRate = InputRate::Accelerated;
        return true;
    }

    uint64_t deadline() const { return earlyUntil ? earlyUntil : inputDeadline; }

    // Temporary push intervals expire even without traffic. Only the
    // subscription changes here. Inputs have already been sent.
    bool pollRate(uint64_t now, bool allowInputBoost) {
        if (earlyUntil) {
            if (now < earlyUntil) return false;
            earlyUntil = 0;
            return true;
        }
        if (!inputDeadline || now < inputDeadline) return false;
        inputDeadline = 0;
        if (inputRate != InputRate::Normal) {
            inputRate = InputRate::Normal;
            return true;
        }
        if (!allowInputBoost || !delay || !quiet(now)) return false;
        return liftLimit(now);
    }

    bool spareCapacity(uint64_t now) {
        if (now < holdUntil || inputRate != InputRate::Normal || earlyUntil) return false;
        if (!congested && delay == minimum) return false;
        const auto before = interval();
        speedUp();
        return before != interval();
    }

    bool backlog(uint64_t now) {
        const auto before = interval();
        markBusy(now);
        earlyUntil = 0;
        // Buffered tiles alone cannot prove the queue has drained.
        holdUntil = now + 2500;
        busy = occupied = leading = fast = fastBytes = 0;
        congested = true;
        // A fixed-size display cannot shed work by scaling. If another
        // busy window follows immediately, slow down one more step.
        if (lastBacklog && now - lastBacklog <= 800)
            delay = std::min(maxDelay, delay + 40);
        else
            delay = std::max(80u, delay);
        lastBacklog = now;
        return before != interval();
    }

    bool sample(uint64_t bytes, uint64_t elapsed, uint64_t now,
                PartialUpdate part = {}, uint64_t arrival = 0) {
        const auto before = interval();
        const bool untimed = arrival && bytes >= 2048 && bytes < 4096 &&
                             !part.hasMeasurableTail(bytes) && (inputRate == InputRate::Immediate || waitForIdle);
        const auto action = untimedTiles.sample(bytes, untimed ? arrival : 0, before == 0);
        const bool limit = action == UntimedTilePacing::Action::Limit;
        if (action == UntimedTilePacing::Action::Hold)
            holdUntil = std::max(holdUntil, now + 2500);
        if (action == UntimedTilePacing::Action::Followed && delay == 80 && !minimum && !congested)
            spareCapacity(now);
        const bool slowTile = part.slowSmallTile(bytes);
        if (!slowTile || now - last > 200) slowTiles = 0;
        if (bytes < 8 * 1024 && !delay && !slowTile && !limit) return false;
        if (bytes >= 8 * 1024 && elapsed < 60) earlyUntil = 0;
        if (now - windowStart >= inputWindowMs) {
            windowStart = now;
            windowBytes = 0;
        }
        windowBytes += bytes;
        if (slowTile) slowTiles = std::min(3u, slowTiles + 1);
        // On an automatic shared screen, a run of independent fast
        // updates can fill the budget without saturating the link.
        if (inputRate == InputRate::Immediate && arrival && bytes >= 1024 && bytes < 4096 &&
            elapsed < 20 && !slowTile && last && now > last && now - last < 80)
            lightRun = std::min(8u, lightRun + 1);
        else lightRun = 0;
        if (windowBytes >= inputWindowBytes && lightRun == 8 && delay == 80 &&
            !minimum && !limit && !congested && now >= holdUntil)
            delay = 40;
        if ((slowTiles == 3 || limit) && delay < 80) {
            // The same link can slow down again after a fast start.
            waitForIdle = true;
            delay = 80;
        }
        if (bytes >= 16 * 1024 || (bytes >= 8 * 1024 && elapsed >= 30) ||
            windowBytes >= inputWindowBytes || slowTiles == 3 || limit)
            markBusy(now);
        // Keystrokes can change small tiles faster than the quiet check.
        // Count every byte above, but only motion or a slow receipt should
        // defer an immediate shared-screen update.
        if (waitForIdle || slowTile || bytes >= 4096 || elapsed >= 30)
            sharedInputAfter = std::max(sharedInputAfter, now + 200);
        // A stream of tiny changes can fill the input budget but
        // cannot demonstrate higher throughput by itself.
        if (bytes < 1024) return before != interval();
        // Rectangles drained in the same tick add no time sample. Keep
        // the preceding slow transfers, without inferring faster delivery.
        if (last && now == last) {
            fast = fastBytes = 0;
            return before != interval();
        }
        auto gap = last ? now - last : 0;
        last = now;
        if (!gap || gap > 500) {
            busy = fast = fastBytes = occupied = 0;
            // Keep the first long transfer as a hint. Count it only if
            // another long transfer immediately follows the idle period.
            leading = bytes >= 8 * 1024 && elapsed >= 60 ? elapsed : 0;
            return before != interval();
        }
        auto work = std::min(gap, elapsed);
        // Require consecutive transfers occupying at least 75% of the time.
        // A single full refresh or slow update after idle is not congestion.
        if (bytes >= 8 * 1024 && work >= 30 && work * 4 >= gap * 3) {
            if (leading && work >= 60) {
                occupied = std::min(leading, work);
                busy = 1;
            }
            occupied += work;
            ++busy;
        } else busy = occupied = 0;
        leading = 0;
        // At a manual cap the congestion flag can clear while the
        // requested interval stays the same.
        // Do not infer network recovery from small input feedback alone.
        if (!slowTile && interval() && now >= holdUntil && (delay > minimum || congested) &&
            elapsed * 2 < delay) {
            ++fast;
            fastBytes += bytes;
        } else fast = fastBytes = 0;
        // On an abrupt drop, two long transfers already fill a 120 ms
        // window. Allow a third sample for shorter bursts.
        if (busy == 3 || (busy == 2 && occupied >= 120)) {
            // Leave roughly 25% headroom to drain queued updates. Round up to
            // 10 ms and tolerate small fluctuations in the measured duration.
            auto average = uint32_t(occupied / busy);
            auto budget = average + average / 3;
            auto target = std::min(maxDelay, (budget + 9) / 10 * 10);
            if (target >= delay + 20) {
                delay = target;
                congested = true;
                fast = fastBytes = 0;
            }
            busy = occupied = 0;
        } else if (fast >= 8 && fastBytes >= 64 * 1024) {
            speedUp();
        }
        if (congested) earlyUntil = 0;
        return before != interval();
    }

private:
    void speedUp() {
        delay = std::max(minimum, delay <= 60 ? 0u : delay / 2);
        if (delay <= 80) inputRate = InputRate::Normal;
        if (delay == minimum) congested = false;
        fast = fastBytes = 0;
    }

    bool quiet(uint64_t now) const {
        // Small tiles can keep a stream busy between larger rectangles.
        return now >= last + 200 && now >= (congested ? lastBusy + 750 : holdUntil);
    }

    bool liftLimit(uint64_t now, bool newWindow = true) {
        inputDeadline = now + inputTimeout;
        if (inputRate == InputRate::Immediate) return false; // Renew time, never the byte budget.
        inputRate = InputRate::Immediate;
        if (newWindow) {
            windowBytes = 0;
            windowStart = now;
        }
        return true;
    }

    void markBusy(uint64_t now) {
        // After hitting the budget, require a real gap even between
        // small tiles. Otherwise the same stream keeps lifting the cap.
        if (inputRate == InputRate::Immediate) waitForIdle = true;
        if (inputRate != InputRate::Normal) inputDeadline = 0;
        inputRate = InputRate::Normal;
        lastBusy = now;
    }

    static constexpr uint32_t maxDelay = 250;
    static constexpr uint64_t inputTimeout = 1500;
    uint32_t minimum, delay;
    UntimedTilePacing untimedTiles;
    unsigned slowTiles{}, lightRun{};
    bool congested{}, waitForIdle{};
    enum class InputRate { Normal, Accelerated, Immediate };
    InputRate inputRate{InputRate::Normal};
    uint64_t windowStart{}, windowBytes{}, lastBusy{}, sharedInputAfter{};
    uint64_t inputDeadline{}, earlyUntil{}, lastBacklog{};
    uint64_t last{}, busy{}, fast{}, fastBytes{}, occupied{}, leading{}, holdUntil{};
};

// Shared-screen image scaling. Automatic Balanced can start at native
// resolution and return to it. Low bandwidth keeps its 1280 px ceiling.
class Policy {
public:
    explicit Policy(bool startAtNative = false) : minimum(startAtNative ? 0 : 1), level(minimum) {}

    // Keep the native ceiling for an automatic Balanced session even
    // when its initial subscription needs a smaller picture.
    void startReduced(uint64_t now) {
        level = 1;
        intermediate = false;
        slowReads = 0;
        changed = now;
    }

    double target(int width, int height) const {
        if (!level) return 1.0;
        double edge = intermediate ? 1920 : edges[level];
        return std::min({1.0, edge / std::max(width, height), edge * 0.625 / std::min(width, height)});
    }

    uint32_t interval() const {
        constexpr uint32_t micros[]{0, 0, 20000, 33000};
        return micros[level];
    }

    bool sample(uint64_t bytes, uint64_t elapsed, uint64_t now, bool paced = false,
                double currentScale = 1.0, PartialUpdate partial = {}, bool allowRecovery = true) {
        // When the pacer first detects consecutive slow transfers, a
        // 1280 px image can already be filling the link. Respond once,
        // without treating an old cap or a lone frame after idle as new load.
        const bool onset = paced && !wasPaced && last && now - last <= 500;
        wasPaced = paced;
        if (bytes < 1024 || (bytes < 16 * 1024 && level == minimum)) return false;
        if (now - last > 3000) slow = 0;
        if (now - last > 500) resetRecovery();
        // Short but back-to-back transfers can saturate the link too. Measure
        // occupied time once per interval, without counting an idle gap as work.
        if (!last || now - last > 500) {
            window = now;
            occupied = samples = 0;
            slowReads = 0;
        } else {
            occupied += std::min(elapsed, now - last);
            ++samples;
        }
        last = now;
        bool busy = false;
        if (now - window >= 1000) {
            // Intentional spacing leaves idle gaps. Count paced transfers
            // that still spend most of the window receiving large updates.
            const auto duration = now - window;
            busy = samples >= 4 && ((occupied * 5 >= duration * 4 && occupied >= 50 * samples) ||
                                    (paced && occupied * 5 >= duration * 3 && occupied >= 65 * samples));
            window = now;
            occupied = samples = 0;
        }
        slow = elapsed >= 180 ? slow + 1 : 0;
        // After pacing kicks in the new gaps between updates can hide the
        // original saturation. Reuse that signal for the first reduction.
        const bool saturated = (!level && paced && elapsed >= 50) ||
                               (level == 1 && onset && elapsed >= 60);
        if (saturated || busy || slow >= 2) return reduce(now);
        const double measured = partial.estimateMs(bytes);
        const bool largeStep = level == 1 && !intermediate && currentScale < 0.5;
        // A throttled relay can refill its burst allowance between small
        // updates. Require a slow baseline at this scale before treating
        // faster fragments as recovery. Count it even while still paced.
        if (allowRecovery && largeStep && bytes >= 8 * 1024 && slowReads < 3)
            slowReads = measured * largeStepBytesPerMs >= bytes ? slowReads + 1 : 0;
        if (!allowRecovery || level == minimum || paced || elapsed > 65) {
            resetRecovery();
            return false;
        }
        // Don't build a bandwidth estimate out of many seconds of
        // small background changes (e.g. a clock or blinking cursor).
        if (!fast || (level == 1 && now - fastSince > 4000)) {
            resetRecovery();
            fastSince = now;
        }
        ++fast;
        fastBytes += bytes;
        fastWork += elapsed;
        // An old fast burst must not hide a slowdown just before upgrading.
        recentWork += (double(elapsed) - recentWork) / 4;
        if (!elapsed) ++buffered;
        if (measured > 0) {
            ++timed;
            timedWork += measured;
        }
        if (fast < 16 || fastBytes < 256 * 1024) return false;

        // The jump from 1280 to native can multiply traffic by nine.
        // Let a relay's initial burst settle unless it already delivered
        // at least 2 MiB in under a second.
        const auto span = now - fastSince;
        if (level == 1 && span < 1000 && fastBytes < 2 * 1024 * 1024) return false;

        // Estimate the same region at the next pixel density, using
        // the Mac's confirmed scale, not the requested dimensions.
        double ratio = 1.0 / currentScale;
        if (level > 1) ratio = std::min(ratio, double(edges[level - 1]) / edges[level]);
        const double budget = level == 1 ? 45.0 : 65.0;
        // For buffered updates the receive duration is unreliable. Require
        // extra sustained headroom when moving from 720p back to 4K.
        const uint64_t bytesPerMs = largeStep ? largeStepBytesPerMs : 1024;
        // A 5 Mb/s relay with burst credit can look fast again after a
        // deeper slowdown. At the intermediate size require two seconds
        // above 6 Mb/s of actual updates before restoring native detail.
        if (intermediate && span < 2000) return false;
        if (intermediate && fastBytes < span * sustainedBytesPerMs) {
            resetRecovery();
            return false;
        }
        const bool split = (largeStep || intermediate) && timed * 4 >= fast * 3;
        const bool uncertain = level == 1 && (buffered * 2 > fast || split) && fastBytes < span * bytesPerMs;
        double cost = std::max(double(fastWork) / fast, recentWork);
        if (uncertain) {
            // For a large jump require at least two seconds of sustained
            // split reads. Neither a single burst nor a stale average suffices.
            if (split && measured > 0 && (intermediate || slowReads == 3)) {
                if (span < 2000) return false;
                cost = std::max({cost, timedWork / timed, measured});
            } else {
                // Otherwise budget at least one whole Windows timer tick.
                cost = std::max(16.0, cost);
            }
        }
        const double projected = cost * ratio * ratio;
        if ((!intermediate && now - changed < retryDelay) || projected > budget ||
            (uncertain && projected * (fast - 1) > span * 0.75)) {
            resetRecovery();
            return false;
        }
        // Only a large jump inferred from split reads needs confirmation.
        // Sustained high throughput can still restore native in one step.
        intermediate = largeStep && uncertain;
        if (!intermediate) --level;
        raised = true;
        return changedAt(now);
    }

    // One complete slow update and a second large transfer that is still
    // slow can fill a relay before the next frame is complete. Only the
    // first step down from full resolution is eligible.
    bool slowProgress(uint64_t bytes, uint64_t elapsed, uint64_t now) {
        if (level || !slow || !last || now - last > 500) return false;
        if (bytes < 60 * 1024 || elapsed < 90 || bytes > elapsed * sustainedBytesPerMs) return false;
        return reduce(now);
    }

    bool reduce(uint64_t now) {
        resetRecovery();
        if (level >= 3 || (changed && !raised && now - changed < 5000)) return false;
        // An optimistic step that immediately filled the link should
        // roll back promptly, then wait longer before probing again.
        if (raised && now - changed < 10000)
            retryDelay = std::min(120000u, retryDelay * 2);
        else retryDelay = 15000;
        if (intermediate) intermediate = false;
        else ++level;
        raised = false;
        return changedAt(now);
    }

private:
    bool changedAt(uint64_t now) {
        changed = window = now;
        occupied = samples = slow = 0;
        // Keep a complete 720p baseline across a temporary deeper dip.
        // A pause, a trial at 1080p or a return to native invalidates it.
        if (!level || intermediate || slowReads < 3) slowReads = 0;
        resetRecovery();
        return true;
    }

    void resetRecovery() {
        fast = fastBytes = fastWork = buffered = timed = 0;
        recentWork = timedWork = 0;
    }

    static constexpr int edges[]{0, 1280, 960, 800};
    static constexpr uint64_t largeStepBytesPerMs = 2048;
    int minimum, level;
    unsigned slowReads{};
    bool raised{}, wasPaced{}, intermediate{};
    uint32_t retryDelay{15000};
    uint64_t fast{}, fastBytes{}, fastWork{}, fastSince{}, buffered{};
    uint64_t timed{};
    double recentWork{}, timedWork{};
    uint64_t slow{}, last{}, changed{}, window{}, occupied{}, samples{};
};

} // namespace fit::apple
