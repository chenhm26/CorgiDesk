#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace fit::apple {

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

// Low-bandwidth mode. Measure only image transfers, never time spent
// waiting for something to change on an idle desktop.
class Policy {
public:
    double target(int width, int height) const {
        constexpr int edges[]{1280, 960, 800};
        double edge = edges[level];
        return std::min({1.0, edge / std::max(width, height), edge * 0.625 / std::min(width, height)});
    }

    uint32_t interval() const {
        constexpr uint32_t micros[]{0, 20000, 33000};
        return micros[level];
    }

    bool sample(uint64_t bytes, uint64_t elapsed, uint64_t now) {
        if (bytes < 16 * 1024) return false;
        if (now - last > 3000) slow = fast = 0;
        last = now;
        slow = elapsed >= 180 ? slow + 1 : 0;
        fast = elapsed <= 65 ? fast + 1 : 0;
        if (slow >= 2 && level < 2 && (!changed || now - changed >= 5000)) {
            ++level;
        } else if (fast >= 16 && level && now - changed >= 15000) {
            --level;
        } else return false;
        changed = now;
        slow = fast = 0;
        return true;
    }

private:
    int level{};
    uint64_t slow{}, fast{}, last{}, changed{};
};

} // namespace fit::apple
