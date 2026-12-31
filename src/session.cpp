#ifdef _WIN32
#include "transport.hpp"
#else
#include "linux/transport.hpp"
#endif
#include "platform.hpp"
#include "apple_session.hpp"
#include "apple_desktop.hpp"
#include "apple_channel.hpp"
#include "apple_policy.hpp"
#ifdef CORGIDESK_FILES
#include "apple_files.hpp"
#endif
#ifdef CORGIDESK_MEDIA
#include "apple_media.hpp"
#include "media_offer.hpp"
#endif
#include "link_watch.hpp"
#include "mac_keys.hpp"
#include "picture_coverage.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <map>

namespace fit {

static void wipe(std::string& text) {
    eraseBytes(text.data(), text.size());
    text.clear();
}

struct FirstPicture {
    explicit FirstPicture(Point size) : coverage(size) {}

    PictureCoverage coverage;
    uint64_t deadline{}, armedAt{};
    bool requested{};
};

class Session::Connection {
    enum class State { Greeting, Methods, Login, Result, Init, Encryption, Desktop };
    State state = State::Greeting;

public:
    Connection(Session& owner, Transport& transport)
        : session(owner), network(transport), readOnly(owner.config.viewOnly) {
        if (owner.config.tcpVirtual && owner.config.highPerformance) throw Failure::VirtualDisplay;
#ifdef CORGIDESK_MEDIA
        if (owner.config.highPerformance)
            media = std::make_unique<apple::Media>(owner, network.descriptor(), owner.config.profile,
                                                   owner.config.preferHardwareDecode);
#else
        if (owner.config.tcpVirtual) throw Failure::VirtualDisplay;
        if (owner.config.highPerformance) throw Failure::Media;
#endif
    }

    bool video() const {
#ifdef CORGIDESK_MEDIA
        return bool(media);
#else
        return false;
#endif
    }

    bool receivingFile() const {
#ifdef CORGIDESK_FILES
        return files.receiving();
#else
        return false;
#endif
    }

    bool mediaReady() const {
#ifdef CORGIDESK_MEDIA
        return !media || media->active();
#else
        return true;
#endif
    }

    bool ready() const { return state == State::Desktop; }

    bool advance() {
        if (step()) return true;
        if (channel.decryptRecord()) {
            if (!video() && session.updates) {
                lastRecordAt = ticks();
                link.activity(lastRecordAt);
            }
            return true;
        }
        if (network.receive(channel.wireIn)) {
            if (!demand.active() && !insideFrame && !channel.input().size()) checkSlowRecord();
            // Don't queue a second full image while receiving the first.
            // Keep the start-up decision and the overall timeout bounded.
            if (armed && insideFrame && firstPicture && firstPicture->deadline && !firstPicture->requested) {
                auto next = ticks() + 250;
                firstPicture->deadline = tcpVirtual ? next : std::min(next, firstPicture->armedAt + 1000);
            }
            return true;
        }
        // A late receipt can be followed by complete old frames in the same
        // record or socket buffer. Drain them before asking for a fresh image.
        if (refreshPending && !insideFrame && !channel.input().size() && !channel.wireIn.size()) {
            refreshPending = false;
            refreshing = true;
            dirty.clear();
            firstPicture.emplace(desktop.size);
            requestPicture(false);
        }
        // When a frame stalls, present only its completed rectangles.
        if (insideFrame) publish();
        return false;
    }

    void flush() {
        checkFirstPicture();
        if (screenDeadline && ticks() >= screenDeadline) {
            // An ignored selection must not leave control disabled forever.
            // Resume on a fresh picture, never on the timeout alone.
            screenDeadline = 0;
            if (paused || session.interrupted) fullPictureNeeded = true;
            else requestPicture(false);
        }
        if (updatePacer.deadline() &&
            updatePacer.pollRate(ticks(), tcpVirtual && !demand.active() && canAdaptPush() && inputPathClear()) &&
            !paused && !session.interrupted && !resizeDeadline && !demand.active())
            armUpdates();
        if (demand.active() || resumePush) serviceDemand();
        channel.encryptPending();
        network.sendPending(channel.wireOut);
#ifdef CORGIDESK_FILES
        if (files.sending() && channel.wireOut.size()) filePriority.backlog(ticks());
#endif
        if (!channel.wireOut.size()) {
            pendingInput = false;
            if (lockPending) {
                ++session.locksSent;
                lockPending = false;
            }
        }
    }

    void checkLink() {
        switch (link.poll(ticks())) {
        case LinkWatch::Event::None: return;
        case LinkWatch::Event::Probe:
            // A non-incremental update must include pixels even on a static Mac.
            requestPicture(false, {1, 1});
            return;
        case LinkWatch::Event::Pause:
            resetLoad();
            expandMenuAt = 0;
            // Already encrypted records cannot be taken out of the stream.
            // If a user command is still stuck locally, close instead of replaying it.
            if (pendingInput) throw Failure::Closed;
            mac.cancel();
            if (waitingDownload) {
                waitingDownload.reset();
                report({ClipCode::Timeout});
            }
            {
                std::lock_guard lock(session.queueMutex);
                session.interrupted = true;
                ++session.interruptions;
                ++session.targetRevision;
                // A reply can already be waiting for a busy UI. Only a
                // confirmed file transaction may survive the interruption.
                if (session.clipboardRevision) {
                    ++session.clipId;
                    session.clipboardRevision.reset();
                    session.clipboard = ClipResult{ClipCode::Timeout};
                }
                // Keep local restrictions and cancellation, never replay input.
                std::erase_if(session.commands, [&](const Command& command) {
                    if (command.action == Action::Upload || command.action == Action::Download)
                        session.clipboard = ClipResult{ClipCode::Timeout};
                    return !command.allowedDuringPause();
                });
            }
            session.notify();
            return;
        case LinkWatch::Event::Timeout:
            throw Failure::Timeout;
        }
    }

    uint64_t bytes() const {
        auto n = channel.wireIn.pos() + channel.wireIn.size();
#ifdef CORGIDESK_MEDIA
        if (media) n += media->bytes();
#endif
        return n;
    }

    void wait(uint32_t timeout) {
        auto shorten = [&](uint64_t until) {
            if (!until) return;
            auto now = ticks();
            timeout = std::min(timeout, until > now ? uint32_t(until - now) : uint32_t(0));
        };
        if (firstPicture) shorten(firstPicture->deadline);
        shorten(resizeDeadline);
        shorten(screenDeadline);
        shorten(link.deadline());
        shorten(updatePacer.deadline());
        shorten(demand.deadline());
        shorten(expandMenuAt);
#ifdef CORGIDESK_FILES
        if (filePending()) shorten(uploadDeadline());
        if (waitingDownload) shorten(filePriority.downloadAt());
#endif
#ifdef CORGIDESK_MEDIA
        if (media && ready()) {
            timeout = media->reorderTimeout(std::min<uint32_t>(timeout, 40));
            return network.wait(session.wake.handle, timeout, media->event(false), media->event(true));
        }
#endif
        network.wait(session.wake.handle, timeout);
    }

#ifdef CORGIDESK_FILES
    bool filePending() const { return !session.interrupted && files.sending() && !channel.wireOut.size(); }

    uint64_t uploadDeadline() const { return std::max(uploadPacer.deadline(), filePriority.uploadAt()); }

    bool fileReady() const {
        return filePending() && (readOnly || activeId != session.clipId || ticks() >= uploadDeadline());
    }

    void sendNext() {
        if (pendingInput && (files.sending() || files.receiving() || waitingDownload)) flush();
        if (waitingDownload) {
            if (readOnly || session.interrupted || waitingDownload->clipId != session.clipId) waitingDownload.reset();
            else if (ticks() >= filePriority.downloadAt()) {
                auto next = std::move(*waitingDownload);
                waitingDownload.reset();
                transfer(next);
            }
        }
        if (!fileReady()) return;
        if (readOnly || activeId != session.clipId) files.cancel(channel.output());
        else {
            try {
                auto& out = channel.output();
                auto before = out.size();
                files.sendChunk(out);
                auto now = ticks();
                if (filePriority.sent(out.size() - before, now, files.sending()))
                    requestPicture(false, {1, 1});
                if (!video() && desktop.picture.profile == Profile::Bandwidth) {
                    if (uploadPacer.sent(out.size() - before, now, files.sending()))
                        requestPicture(false, {1, 1});
                }
                publishProgress();
            } catch (ClipCode error) {
                files.cancel(channel.output());
                report({error});
            }
        }
    }
#endif

#ifdef CORGIDESK_MEDIA
    void pollMedia() {
        if (resizeDeadline && ticks() >= resizeDeadline) {
            if (tcpVirtual) throw Failure::VirtualDisplay;
            resizeDeadline = 0;
            desktop.picture.resizeStatus = ResizeStatus::TimedOut;
            ++desktop.picture.resizeReplies;
            publishPicture();
            session.notify();
        }
        if (media && media->poll()) session.notify();
    }
#endif

    bool displayPending() const {
        return switchingTo || resizeDeadline || !mediaReady() || (firstPicture && session.updates);
    }

    bool canSelectScreen(uint32_t id) const {
        const auto& p = desktop.picture;
        return p.canSelect && (!id || std::ranges::find(p.screens, id, &Picture::Screen::id) != p.screens.end());
    }

    void input(Command& cmd) {
        // A later action, including releasing focus, supersedes a pending menu.
        // Ignore key-up from the shortcut itself and passive pointer motion.
        if (cmd.action != Action::KeyUp && (cmd.action != Action::Move || cmd.code))
            expandMenuAt = 0;
        if (cmd.action == Action::KeyRepeat && !pressed.contains(cmd.code)) return;
        if (cmd.action == Action::Move || cmd.action == Action::Pointer) {
            // Remember even blocked presses. A later movement, wheel pulse
            // or second button must not start a drag on another display.
            int changed = localButtons ^ cmd.code;
            localButtons = cmd.code;
            if (cmd.action == Action::Move) cmd.code &= buttons;
            else if (changed) cmd.code &= buttons | changed;
        }
        const bool control = cmd.action == Action::Move || cmd.action == Action::Pointer ||
            cmd.action == Action::KeyDown || cmd.action == Action::KeyRepeat ||
            cmd.action == Action::Character || cmd.action == Action::Shortcut ||
            cmd.action == Action::LockScreen || cmd.action == Action::Scroll;
        if (control && (readOnly || displayPending() || cmd.screenGeneration != session.publishedGeneration)) return;
#ifdef CORGIDESK_FILES
        if (control && (files.sending() || files.receiving())) {
            auto now = ticks();
            if (desktop.picture.profile == Profile::Bandwidth || session.slowUpdates) filePriority.backlog(now);
            filePriority.input(now, files.receiving() && !stopOnInput.stop_possible());
        }
#endif
        if (control && !demand.active() && canAdaptPush()) {
            const auto now = ticks();
            if (tcpVirtual) {
                if (inputPathClear() && updatePacer.interact(now, true)) armUpdates();
            } else {
                if (updatePacer.interactShared(now, !requestedScale && inputPathClear())) armUpdates();
            }
        }
        if (!cmd.allowedDuringPause() && cmd.action != Action::Release) pendingInput = true;
        switch (cmd.action) {
        case Action::ResizeDisplay: {
            if (displayPending() || !desktop.picture.canResize) break;
            DisplayMode next{cmd.position, {cmd.position.x / cmd.code, cmd.position.y / cmd.code}};
            if (!next.validRequest() || next == desktop.picture.display) break;
            releaseInput();
            requestDisplay(next);
            publishPicture();
            session.notify();
            break;
        }
        case Action::SelectScreen:
            if (canSelectScreen(cmd.symbol)) {
                if (switchingTo || cmd.symbol != desktop.picture.selected) {
                    releaseInput();
                    ++session.targetRevision;
                    switchingTo = cmd.symbol;
                    screenDeadline = ticks() + 4000;
                }
                resetLoad();
                mac.setDisplay(channel.output(), cmd.symbol);
                requestedScale = 0;
            }
            break;
        case Action::Limit:
            if (desktop.picture.canScale) {
                resetLoad();
                desktop.picture.limit = cmd.code;
                requestedScale = 0;
                adjustScale();
                publishPicture();
            }
            break;
        case Action::Quality:
            if (desktop.picture.available && desktop.picture.lossless != bool(cmd.code)) {
                resetLoad();
                desktop.picture.lossless = cmd.code;
                setEncodings();
                requestPicture(false);
                publishPicture();
            }
            break;
        case Action::Bandwidth:
            if (desktop.picture.canScale || tcpVirtual) {
                auto& p = desktop.picture;
                updatePacer = apple::UpdatePacer(tcpVirtual && cmd.code != 0);
                resetLoad();
                session.slowUpdates = false;
                if (!cmd.code) uploadPacer = {};
                filePriority.beginFile(false);
                p.profile = cmd.code ? Profile::Bandwidth :
                    session.config.profile == Profile::Local ? Profile::Local : Profile::Balanced;
                p.limit = cmd.code ? -1 : 0;
                policy = apple::Policy(p.profile == Profile::Balanced);
                if (p.lossless != (p.profile == Profile::Local)) {
                    p.lossless = p.profile == Profile::Local;
                    setEncodings();
                    requestPicture(false);
                }
                requestedScale = 0;
                adjustScale();
                if (armed && !paused) armUpdates();
                publishPicture();
            }
            break;
        case Action::Move:
        case Action::Pointer:
            if (cmd.action == Action::Pointer && cmd.code) stopDownloadForInput();
            pointer = coordinates(cmd.position, cmd.frame);
            buttons = cmd.code;
            sendPointer(cmd.action == Action::Pointer, cmd.symbol);
            break;
        case Action::Scroll:
            if (mac.supports(23)) {
                stopDownloadForInput();
                pointer = coordinates(cmd.position, cmd.frame);
                mac.scroll(channel.output(), pointer.x, pointer.y, cmd.code, int32_t(cmd.symbol));
            }
            break;
        case Action::Mode:
            readOnly = cmd.code != 0;
            if (readOnly) {
                releaseInput();
#ifdef CORGIDESK_FILES
                waitingDownload.reset();
                files.cancel(channel.output());
#endif
                mac.cancel();
            }
            mac.setMode(channel.output(), cmd.code != 0);
            break;
        case Action::Suspend:
            if (video()) break;
            if (mac.supports(9) && paused != bool(cmd.code)) {
                resetLoad();
                paused = cmd.code;
                if (!paused) requestPicture(!fullPictureNeeded);
                armUpdates();
            }
            break;
        case Action::Character:
            stopDownloadForInput();
            sendCharacter(cmd.symbol);
            for (auto c : cmd.followingCharacters) sendCharacter(c);
            break;
        case Action::LockScreen:
        case Action::Shortcut: {
            stopDownloadForInput();
            // Keep every key-up in the same command even if the link pauses.
            releaseInput();
            constexpr std::array<uint32_t, 3> lockKeys{0xffe4, commandKey, 'q'};
            lockPending |= cmd.action == Action::LockScreen;
            const auto& keys = cmd.action == Action::LockScreen ? lockKeys : macShortcuts.at(cmd.symbol);
            if (cmd.symbol == shortcut::ForceQuit) {
                // Deliver the modifiers, Escape, and release as separate records.
                sendKey(keys[0], true);
                sendKey(keys[1], true);
                flush();
                sendKey(keys[2], true);
                flush();
            } else {
                for (auto key : keys) if (key) sendKey(key, true);
            }
            for (auto it = keys.rbegin(); it != keys.rend(); ++it) if (*it) sendKey(*it, false);
            if (cmd.symbol == shortcut::FocusMenuBar && cmd.code) {
                // macOS can ignore Down while Control+F2 is still moving focus.
                // Start the delay only after the chord has left the local queue.
                flush();
                if (!channel.wireOut.size()) expandMenuAt = ticks() + 180;
            }
            break;
        }
        case Action::KeyRepeat:
        case Action::KeyDown: {
            stopDownloadForInput();
            // On Apple's agent Meta is Option, while Alt maps to Command.
            auto symbol = cmd.symbol;
            if (symbol == 0xffe9 || symbol == 0xffea) symbol -= 2;
            // Keep the original symbol through auto-repeat and modifier changes.
            auto key = pressed.try_emplace(cmd.code, symbol).first;
            sendKey(key->second, true);
            break;
        }
        case Action::KeyUp:
            if (auto key = pressed.find(cmd.code); key != pressed.end()) {
                sendKey(key->second, false);
                pressed.erase(key);
            }
            break;
        case Action::Refresh:
#ifdef CORGIDESK_MEDIA
            if (media) { media->refresh(); break; }
#endif
            resetLoad();
            requestPicture(false);
            break;
        case Action::ClipOff:
#ifdef CORGIDESK_FILES
            waitingDownload.reset();
            files.cancel(channel.output());
#endif
            mac.cancel();
            break;
        case Action::Image:
        case Action::Drop:
        case Action::Path:
        case Action::Upload:
        case Action::Download:
        case Action::Copy:
        case Action::Pull:
        case Action::Push:
            if (cmd.clipId == session.clipId) {
                waitingDownload.reset();
                if (cmd.action == Action::Upload || cmd.action == Action::Download) resetLoad();
                transfer(cmd);
            }
            break;
        case Action::Release:
            localButtons = 0;
            releaseInput();
            // Only an explicit recovery request sends key-ups for modifiers
            // whose key-down may have happened before an interruption.
            if (cmd.code && !readOnly && !displayPending()) {
                for (auto symbol : {0xffe1, 0xffe2, 0xffe3, 0xffe4, 0xffe7, 0xffe8, 0xffe9, 0xffea, 0xffeb, 0xffec})
                    sendKey(symbol, false);
            }
            break;
        }
        if (control && demand.active() && canAdaptPush() &&
            !receivingFile() && !channel.wireOut.size() &&
            demand.interact(ticks(), cmd.action == Action::Move))
            mac.pushUpdates(channel.output(), desktop.size.x, desktop.size.y, demand.boostInterval());
    }

    void expandMenuIfDue() {
        if (!expandMenuAt) return;
        auto now = ticks();
        if (now < expandMenuAt) return;
        auto late = now - expandMenuAt;
        expandMenuAt = 0;
        // Never replay a late arrow after a pause or a switch to another desktop.
        std::lock_guard lock(session.queueMutex);
        if (late > 250 || readOnly || paused || session.background || session.interrupted ||
            session.stopping || !session.commands.empty() || channel.wireOut.size()) return;
        pendingInput = true;
        tapKey(0xff54); // Expand only. Never select an item or send Return.
    }

private:
    bool step() {
        auto& in = channel.input();
        auto& out = channel.output();
        switch (state) {
        case State::Greeting: {
            constexpr auto hello = apple::greeting;
            if (!in.hasData(hello.size())) return false;
            auto banner = in.peek(hello.size());
            if (std::memcmp(banner, hello.data(), hello.size())) throw Failure::AppleRequired;
            out.writeBytes(banner, hello.size());
            in.skip(hello.size());
            state = State::Methods;
            session.enter(Phase::Account);
            if (session.config.automaticProfile && !video() && session.config.profile == Profile::Balanced) {
                const auto elapsed = session.connectionProgress().elapsed(Phase::Connecting);
                session.config.profile = recommendedProfile(elapsed, tcpVirtual);
            }
            updatePacer = apple::UpdatePacer(tcpVirtual && session.config.profile == Profile::Bandwidth,
                                             session.config.automaticProfile);
            return true;
        }
        case State::Methods: {
            constexpr uint8_t macAccount = 30;
            if (!in.hasData(1)) return false;
            auto count = *in.peek(1);
            if (!in.hasData(1 + count)) return false;
            auto types = in.peek(count, 1);
            if (std::find(types, types + count, macAccount) == types + count) throw Failure::Method;
            in.skip(1 + count);
            out.writeU8(macAccount);
            state = State::Login;
            return true;
        }
        case State::Login:
            if (session.config.readPassword) {
                auto read = std::move(session.config.readPassword);
                session.config.readPassword = {};
                if (!session.connected || session.stopping || !read(*session.connected, session.config.password))
                    throw Failure::SavedPassword;
            }
            if (session.stopping) return false;
            if (!channel.login(session.config.username, session.config.password)) return false;
            wipe(session.config.password);
            state = State::Result;
            return true;
        case State::Result:
            if (!in.hasData(4)) return false;
            if (in.readU32() != 0) throw Failure::Auth;
            out.writeU8(0x81); // Shared console with Apple capabilities.
            state = State::Init;
            session.enter(Phase::Securing);
            return true;
        case State::Init:
            if (!mac.readInit(in, out, session.config.advertiseClipboard, readOnly)) return false;
            apple::Desktop::checkSize({mac.width, mac.height});
            channel.request();
            state = State::Encryption;
            return true;
        case State::Encryption: {
            std::optional<ClipResult> unused;
            auto status = mac.readMessage(in, unused);
            if (status != apple::Session::Read::Standard)
                return status == apple::Session::Read::Consumed;
            if (!channel.open()) return false;
            session.enter(Phase::Waiting);
            session.encrypted = true;
            break;
        }
        case State::Desktop:
            if (!readDesktop(in)) return false;
            if (session.interrupted && !refreshPending && !refreshing && !insideFrame) {
                releaseInput();
                refreshPending = true;
            }
            return true;
        }
        session.appleClipboard = mac.clipboard;
#ifdef CORGIDESK_FILES
        session.appleFiles = mac.clipboard && mac.supports(34) && session.encrypted;
        session.appleDrop = session.appleFiles && mac.supports(16) && mac.supports(32);
#endif
        session.preciseScroll = mac.supports(23);
        if (tcpVirtual && (!mac.supports(29) || !session.encrypted)) throw Failure::VirtualDisplay;
#ifdef CORGIDESK_MEDIA
        if (media && (!mac.supports(28) || !mac.supports(29) ||
                      !mac.supports(9) || !session.encrypted)) throw Failure::Media;
#endif
        state = State::Desktop;
        startDesktop();
        return true;
    }

    void sendKey(uint32_t symbol, bool down) {
        auto& out = channel.output();
        out.writeU8(4);
        out.writeU8(down);
        out.writeU16(0);
        out.writeU32(symbol);
    }

    void tapKey(uint32_t symbol) {
        sendKey(symbol, true);
        sendKey(symbol, false);
    }

    void sendCharacter(uint32_t codepoint) {
        if (codepoint <= 0xffff || !desktop.unicodeHexInput || !pressed.empty()) {
            tapKey(codepoint <= 255 ? codepoint : 0x01000000u | codepoint);
            return;
        }
        // Only this exact Mac input source accepts Option and hex digits.
        // Keep both UTF-16 units in the same chord and never type a lone half.
        auto value = codepoint - 0x10000;
        uint32_t pair = ((0xd800 + (value >> 10)) << 16) | (0xdc00 + (value & 0x3ff));
        sendKey(0xffe7, true); // Apple maps Meta_L to Option.
        for (int shift = 28; shift >= 0; shift -= 4)
            tapKey("0123456789abcdef"[(pair >> shift) & 15]);
        sendKey(0xffe7, false);
    }

    void releaseInput() {
        expandMenuAt = 0;
        for (const auto& key : pressed) sendKey(key.second, false);
        pressed.clear();
        if (buttons) {
            buttons = 0;
            sendPointer(true, 0);
        }
    }

    Point coordinates(Point position, Point frame = {}) const {
        // Virtual displays use backing pixels, already mapped by the viewport.
        if (video() || tcpVirtual)
            return {std::clamp(position.x, 0, desktop.size.x - 1), std::clamp(position.y, 0, desktop.size.y - 1)};
        // A scale acknowledgement can precede the new pixels. Map the
        // displayed frame directly to the original Mac desktop, even if
        // the network worker has already switched to another image size.
        if (!frame.x || !frame.y) frame = desktop.size;
        auto original = [&](int coordinate, int displayed, int extent) {
            const int native = int(std::lround(extent / desktop.scale));
            const int last = std::min(65535, native - 1);
            const int pixel = std::clamp(coordinate, 0, displayed - 1);
            if (pixel == displayed - 1 && displayed > 1) return last;
            const double factor = displayed == extent ? desktop.scale : double(displayed) / native;
            return std::min(last, int(std::lround(pixel / factor)));
        };
        return {original(position.x, frame.x, desktop.size.x), original(position.y, frame.y, desktop.size.y)};
    }

    void sendPointer(bool click, unsigned count) {
        // Keep both local masks in UI order. Apple swaps middle and secondary.
        int mask = (buttons & ~6) | ((buttons & 2) << 1) | ((buttons & 4) >> 1);
        if (click && session.encrypted && mac.supports(16)) {
            channel.click(mask, pointer.x, pointer.y, count);
            return;
        }
        // Mouse coordinates refer to the original pixels even on a scaled display.
        auto& out = channel.output();
        out.writeU8(5);
        out.writeU8(mask);
        out.writeU16(pointer.x);
        out.writeU16(pointer.y);
    }

    void beginDemand(uint64_t now) {
        demand.begin(now, tcpVirtual);
        load = {};
        session.slowUpdates = true;
    }

    void serviceDemand() {
        if (demand.active() && (!canAdaptPush() || receivingFile())) resetLoad();
        if (resumePush && !session.interrupted && !resizeDeadline && !refreshing) armUpdates();
        const bool receiving = insideFrame || channel.input().size() || channel.wireIn.size();
        switch (demand.poll(ticks(), receiving)) {
        case apple::DemandUpdates::Event::None: break;
        case apple::DemandUpdates::Event::PauseAndRequest:
            armUpdates();
            [[fallthrough]];
        case apple::DemandUpdates::Event::Request:
            requestPicture(true);
            break;
        case apple::DemandUpdates::Event::Recovered:
            // Without this step a slow start can keep the next DCT
            // updates at the same interval even on a fast connection.
            updatePacer.spareCapacity(ticks());
            session.slowUpdates = updatePacer.reduced();
            [[fallthrough]];
        case apple::DemandUpdates::Event::Resume:
            load = {};
            armUpdates();
            break;
        }
    }

    void resetLoad() {
        load = {};
        if (demand.active()) resumePush = true;
        demand = {};
    }

    void armUpdates() {
        resumePush = false;
        // A nearby relay can answer quickly and then queue many seconds of
        // pictures. Let the initial full request measure the link before
        // enabling continuous updates. A metadata-only reply cannot stall us.
        const auto pixels = int64_t(desktop.size.x) * desktop.size.y;
        if (!armed && !session.updates && tcpVirtual && session.config.automaticProfile &&
            desktop.picture.profile != Profile::Local) {
            const auto progress = session.connectionProgress();
            if (progress.elapsed(Phase::Waiting) >= 400) updatePacer.startVirtual(progress.until);
        }
        if (!armed && !session.updates && !tcpVirtual && session.config.automaticProfile &&
            desktop.picture.profile != Profile::Local && pixels >= 1920 * 1080) {
            // A Retina layout can replace the logical size advertised at
            // login before any actual image has arrived.
            if (resized && !updated && !firstPicture) firstPicture.emplace(desktop.size);
            const auto progress = session.connectionProgress();
            const bool large = pixels >= 3840 * 2160;
            const auto deadline = progress.started[size_t(Phase::Waiting)] + (large ? 100 : 180);
            if ((large && progress.elapsed(Phase::Connecting) >= 60) || progress.until >= deadline) {
                if (firstPicture) firstPicture->deadline = 0;
                updatePacer = apple::UpdatePacer(true, true);
                policy.startReduced(progress.until);
                if (automaticScale()) adjustScale();
            } else if (firstPicture) {
                firstPicture->deadline = deadline;
                return;
            }
        }
        auto interval = updatePacer.interval();
        if (automaticScale()) interval = std::max(interval, policy.interval());
        if (paused || demand.active()) interval = UINT32_MAX;
        mac.pushUpdates(channel.output(), desktop.size.x, desktop.size.y, interval);
        session.pushIntervalUs = paused ? 0 : interval;
        armed = true;
        if (firstPicture && !refreshing && !firstPicture->deadline) {
            auto now = ticks();
            firstPicture->deadline = now + 250;
            firstPicture->armedAt = now;
        }
    }

    void checkFirstPicture() {
        if (!firstPicture || !firstPicture->deadline) return;
        auto now = ticks();
        if (now < firstPicture->deadline) return;
        if (!armed) {
            firstPicture->deadline = 0;
            armUpdates();
            return;
        }
        if (!firstPicture->requested) {
            // Let a normal burst of tiles finish before requesting one full update.
            requestPicture(false);
            firstPicture->requested = true;
            // A late retry must not extend the 250 + 1500 ms shared-screen fallback.
            firstPicture->deadline = tcpVirtual ? now + 5500 : firstPicture->armedAt + 1750;
        } else {
            if (tcpVirtual) throw Failure::VirtualDisplay;
            // A slow or sparse desktop must still become usable.
            firstPicture.reset();
            publish();
        }
    }

    void publishPicture() {
        auto& picture = desktop.picture;
        picture.canSelect = !video() && !tcpVirtual && mac.supports(13) && picture.screens.size() > 1;
        picture.canScale = !video() && !tcpVirtual && mac.supports(8) && desktop.singleDisplay;
        picture.scaled = picture.canScale && desktop.scale < 1.0;
        std::lock_guard lock(session.queueMutex);
        session.currentPicture = picture;
    }

    void restoreCombinedDisplay(uint32_t previous) {
        const auto& picture = desktop.picture;
        if (video() || tcpVirtual || !mac.supports(13) || picture.screens.size() < 2 || !desktop.selectedScreenRemoved(previous))
            return;

        // After unplugging the selected monitor, the Mac can advertise all
        // displays but send only the primary, even on a full refresh. Select
        // a surviving secondary and return to all in the same outgoing batch.
        auto other = std::ranges::find(picture.screens, false, &Picture::Screen::main);
        if (other == picture.screens.end()) return;
        mac.setDisplay(channel.output(), other->id);
        mac.setDisplay(channel.output(), 0);
        requestedScale = 0;
    }

    bool automaticScale() const {
        const auto& p = desktop.picture;
        return p.canScale && p.limit < 0 && (p.profile == Profile::Bandwidth ||
            (session.config.automaticProfile && p.profile == Profile::Balanced && !p.lossless));
    }

    void adjustScale() {
        if (!desktop.picture.canScale) {
            requestedScale = 0;
            scaleRetryAt = 0;
            return;
        }
        int w = int(std::lround(desktop.size.x / desktop.scale));
        int h = int(std::lround(desktop.size.y / desktop.scale));
        int edge = desktop.picture.limit;
        double target = edge > 0 ? std::clamp(double(edge) / std::max(w, h), 0.0625, 1.0) : 1.0;
        if (automaticScale())
            target = policy.target(w, h);
        if (std::abs(target - desktop.scale) * std::max(w, h) <= 1.0) {
            requestedScale = 0;
            scaleRetryAt = 0;
        } else if (std::abs(target - requestedScale) * std::max(w, h) > 1.0) {
            mac.setScale(channel.output(), target);
            requestedScale = target;
            scaleRetryAt = automaticScale() ? ticks() + 1200 : 0;
        } else if (scaleRetryAt && ticks() >= scaleRetryAt && !paused &&
                   !session.interrupted && automaticScale()) {
            // Some Macs continue sending the old size after the first request.
            // Retry once on live traffic. Only a layout reply changes coordinates.
            mac.setScale(channel.output(), target);
            scaleRetryAt = 0;
        }
    }

    bool canAdaptPush() const {
#ifdef CORGIDESK_FILES
        if (files.sending()) return false;
#endif
        return armed && session.encrypted && session.updates && !firstPicture && !paused &&
               !resizeDeadline && !refreshing && !session.interrupted && !resized && !layoutChanged &&
               desktop.picture.profile != Profile::Local && !desktop.picture.lossless &&
               !uploadPacer.awaitingReply();
    }

    void checkSlowRecord() {
        const auto record = channel.recordProgress();
        if (!record.length || !canAdaptPush() || receivingFile()) return;
        const auto now = ticks();
        if (canDemandDct() && demand.pauseForRecord(record, now)) {
            beginDemand(now);
            armUpdates();
            return;
        }
        const int encoding = session.encoding.load();
        const bool sharedPixels = !tcpVirtual && (encoding == 0 || encoding == 6);
        if (!record.slow(sharedPixels)) return;
        const bool opening = sharedPixels && slowSharedStart();
        if ((tcpVirtual || encoding == 0 || opening) && updatePacer.slowRecord(now, opening))
            armUpdates();
    }

    bool slowSharedStart() const {
        // A fast first picture can be a nearly empty compressed screen.
        // Use a slow greeting only alongside a large, slow transfer.
        if (session.updates != 1 || !session.config.automaticProfile || !automaticScale() || requestedScale)
            return false;
        const auto progress = session.connectionProgress();
        return progress.elapsed(Phase::Connecting) >= 60 && progress.elapsed(Phase::Desktop) < 750;
    }

    bool canDemandDct() const {
        // A scale confirmation may be behind seconds of old pushes.
        // Keep using the confirmed layout for incremental requests until
        // the reply resets demand and requests the new full picture.
        return session.encoding == apple::AdaptiveTiles::encoding &&
               (!requestedScale || (automaticScale() && requestedScale < desktop.scale));
    }

    bool inputPathClear() {
        return !readOnly && !receivingFile() && !insideFrame &&
               !channel.wireIn.size() && !channel.input().size();
    }

    // Only count verified bytes while the parser still needs more data.
    // A complete rectangle could share its record with the next update.
    void checkLargeUpdate() {
        const auto& record = channel.receipt;
        if (!record.firstBytes || record.position <= updatePosition || lastRecordAt < updateStarted ||
            lastRecordAt < record.started + 30 ||
            requestedScale || desktop.scale != 1.0 || !canAdaptPush() || !automaticScale() ||
            receivingFile()) return;
        const auto& in = channel.input();
        const auto bytes = in.pos() + in.size() - updatePosition;
        if (policy.slowProgress(bytes, lastRecordAt - updateStarted, lastRecordAt))
            adjustScale();
    }

    void adaptUpdates(apple::Buffer& in, uint64_t size, uint64_t now, bool& paceChanged, bool& scaleChanged) {
        // GetTickCount64 can round a whole burst of small tiles to the
        // same time. Use the monotonic receive clock for stream gaps only.
        const auto received = std::chrono::steady_clock::now();
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(received.time_since_epoch());
        auto measure = [&](const apple::Channel::Receipt& receipt) -> apple::PartialUpdate {
            if (!receipt.firstBytes || receipt.position != updatePosition - 4) return {};
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(received - receipt.firstRead);
            return {receipt.firstBytes, uint64_t(us.count())};
        };
        const auto& record = channel.receipt;
        auto partial = measure(record);
        // Other updates or file data may share the last record.
        const bool complete = !in.size() && !receivingFile();
        const auto timing = complete ? partial : apple::PartialUpdate{};
        using Load = apple::StreamLoad::State;
        const bool canAdapt = canAdaptPush();
        if (!demand.active() && desktop.picture.profile != Profile::Local && session.updates &&
            !resizeDeadline && !paused && !session.interrupted) {
            const bool shared = canAdapt && !tcpVirtual && session.config.automaticProfile && !requestedScale;
            const bool single = shared && !in.size() && !receivingFile() && record.position == updatePosition - 4;
            paceChanged = updatePacer.sample(size, now - updateStarted, now,
                                            shared ? timing : apple::PartialUpdate{},
                                            single ? uint64_t(stamp.count()) : 0);
            session.slowUpdates = updatePacer.reduced();
        }
        if (demand.active()) {
            // A Mac can split one DCT reply into 32 KiB records. Count the
            // whole transfer only if it starts and ends on record boundaries.
            const bool canMeasure = complete && canAdapt && !requestedScale && canDemandDct() &&
                                    desktop.picture.profile == Profile::Balanced;
            demand.received(size, now, now - updateStarted,
                            canMeasure ? measure(firstRecord) : apple::PartialUpdate{});
            if (!automaticScale() || requestedScale || !canAdapt || receivingFile()) return;
        }
        const auto activity = canAdapt
            ? load.sample(size, now - updateStarted, now, timing, uint64_t(stamp.count()))
            : Load::Normal;
        if (demand.active()) {
            // Even one region at a time can exceed the available bandwidth.
            // Keep the shared picture eligible for a reduction, but do not
            // estimate headroom from the gaps between incremental requests.
            scaleChanged = activity == Load::Saturated ? policy.reduce(now) :
                policy.sample(size, now - updateStarted, now, false, desktop.scale, {}, false);
            return;
        }
        if (canAdapt && canDemandDct() && !receivingFile() &&
            (activity == Load::Saturated ||
             demand.sample(size, now - updateStarted, now, session.pushIntervalUs, tcpVirtual,
                           desktop.scale < 1.0 && automaticScale(), timing, uint64_t(stamp.count())))) {
            beginDemand(now);
            paceChanged = true;
            return;
        }
        if (activity == Load::Spare && !paceChanged) {
            paceChanged = updatePacer.spareCapacity(now);
            session.slowUpdates = updatePacer.reduced();
        }
        if (activity == Load::Saturated) {
            if (updatePacer.backlog(now)) paceChanged = true;
            session.slowUpdates = true;
            if (automaticScale()) scaleChanged = policy.reduce(now);
        } else if (automaticScale() && !paused && !session.interrupted && !resized && !layoutChanged) {
            if (desktop.scale > 0.5) partial = {};
            scaleChanged = policy.sample(size, now - updateStarted, now, updatePacer.reduced(),
                                         desktop.scale, partial, requestedScale == 0);
        }
    }

    void finishUpdate(apple::Buffer& in) {
        if (video() || (tcpVirtual && resizeDeadline && !awaitingPixels)) {
            if (tcpVirtual && !mac.supports(9)) requestPicture(false);
            layoutChanged = resized = updated = false;
            fullPictureNeeded = false;
            return;
        }
        const auto now = ticks();
        bool paceChanged = false, scaleChanged = false;
        if (updated) {
            const auto size = in.pos() - updatePosition;
            session.decodeUs = std::chrono::duration_cast<std::chrono::microseconds>(decoding).count();
            session.updateMs = now - updateStarted;
            adaptUpdates(in, size, now, paceChanged, scaleChanged);
        }
        if (layoutChanged || scaleChanged || (updated && scaleRetryAt && ticks() >= scaleRetryAt))
            adjustScale();
        if (session.interrupted && !refreshing) {
            layoutChanged = resized = updated = false;
            return;
        }
        if (mac.supports(9)) {
            if (fullPictureNeeded && (!paused || refreshing)) requestPicture(false);
            if (!armed || layoutChanged || resized || paceChanged || scaleChanged) armUpdates();
        } else {
            // Pull-mode peers already answer each update request; preserve the
            // incremental request once an image at the new size has arrived.
            requestPicture(pictured);
            fullPictureNeeded = false;
        }
        layoutChanged = resized = updated = false;
        publish();
    }

    void requestPicture(bool incremental, Point size = {}) {
        auto& out = channel.output();
        if (!size.x) {
            size = desktop.size;
            if (!incremental) fullPictureNeeded = false;
        }
        out.writeU8(3);
        out.writeU8(incremental);
        out.pad(4);
        out.writeU16(size.x);
        out.writeU16(size.y);
    }

    void setPixelFormat() {
        auto& out = channel.output();
        out.writeU32(0);
        out.writeU8(32);
        out.writeU8(video() ? 32 : 24);
        out.writeU16(1); // Little-endian true color
        for (int i = 0; i < 3; ++i) out.writeU16(255);
        out.writeU8(16);
        out.writeU8(8);
        out.pad(4);
    }

    void requestDisplay(DisplayMode mode, bool opening = false) {
#ifdef CORGIDESK_MEDIA
        resetLoad();
        requestedDisplay = mode;
        resizeDeadline = ticks() + 4000;
        desktop.picture.resizeStatus = ResizeStatus::Pending;
        auto request = apple::media::display(mode, session.virtualRefreshHz(), !opening);
        channel.output().writeBytes(reinterpret_cast<const uint8_t*>(request.data()), request.size());
#else
        (void)mode;
        (void)opening;
        throw Failure::VirtualDisplay;
#endif
    }

    void tcpLayout() {
        auto& p = desktop.picture;
        DisplayMode mode{desktop.size, desktop.logicalSize};
        if (desktop.displayCount > 1) throw Failure::VirtualDisplay;
        if (openingDisplay) {
            // The first layout can still describe the old desktop. Ask the
            // server to enable dynamic resolution, even at the same size.
            openingDisplay = false;
            requestDisplay(requestedDisplay);
            return;
        }
        if (!mode.validRequest()) throw Failure::VirtualDisplay;
        if (mode == p.display && (!resizeDeadline || awaitingPixels)) return;
        if (!session.updates && mode != requestedDisplay) throw Failure::VirtualDisplay;
        releaseInput();
        p.display = mode;
        p.canResize = true;
        p.resizeStatus = ResizeStatus::Pending;
        awaitingPixels = true;
        resizeDeadline = ticks() + 6000;
        dirty.clear();
        pictured = false;
        firstPicture.emplace(desktop.size);
        fullPictureNeeded = true;
        publishPicture();
        if (session.updates) session.notify();
    }

    void startDesktop() {
        desktop.resize({mac.width, mac.height}, video(), tcpVirtual);
        if (tcpVirtual) {
            auto preset = virtualPreset(session.config.profile);
            openingDisplay = true;
            requestDisplay({preset, preset}, true);
        }
#ifdef CORGIDESK_MEDIA
        if (media) {
            auto display = media->display();
            channel.output().writeBytes(reinterpret_cast<const uint8_t*>(display.data()), display.size());
            setEncodings();
            mac.pushUpdates(channel.output(), 1, 1, 1000000);
            return;
        }
#endif
        setPixelFormat();
        if (!tcpVirtual && mac.supports(9)) firstPicture.emplace(desktop.size);
        desktop.picture.available = true;
        desktop.picture.profile = session.config.profile;
        policy = apple::Policy(desktop.picture.profile == Profile::Balanced);
        desktop.picture.lossless = session.config.profile == Profile::Local;
        publishPicture();
        setEncodings();
        requestPicture(false);
    }

    void setEncodings() {
        // Keep the Mac's codec order. In high performance mode only UDP supplies pictures.
        constexpr int common[]{0, 1100, 1101, 1104, 1105, 1107, 1109, -223, -224};
        auto& out = channel.output();
        out.writeU16(0x0200);
        out.writeU16(std::size(common) + (video() || !desktop.picture.lossless ? 2 : 1));
        if (video()) out.writeU32(1010);
        for (auto code : common) out.writeU32(code);
        if (!video() && !desktop.picture.lossless) out.writeU32(apple::AdaptiveTiles::encoding);
        out.writeU32(video() ? 16 : 6);
    }

#ifdef CORGIDESK_MEDIA
    bool mediaReply() {
        auto& in = channel.input();
        if (!in.hasData(2)) return false;
        size_t size = in.peekU16();
        if (!in.hasData(2 + size)) return false;
        in.skip(2);
        auto response = media->reply({reinterpret_cast<const char*>(in.peek(size)), size});
        in.skip(size);
        if (response.empty()) setEncodings();
        else sendOffer(response);
        return true;
    }

    void sendOffer(std::string& offer) {
        channel.output().writeBytes(reinterpret_cast<const uint8_t*>(offer.data()), offer.size());
        wipe(offer);
    }

    bool skipPixels(const Box& rectangle, int type) {
        auto& in = channel.input();
        if (!skipBytes) {
            if (type == 0) skipBytes = uint64_t(rectangle.width) * rectangle.height * 4;
            else {
                if (!in.hasData(4)) return false;
                skipBytes = in.readU32();
            }
            if (skipBytes > 160000000) throw Failure::Protocol;
        }
        while (skipBytes) {
            auto n = std::min<uint64_t>(skipBytes, 32768);
            if (!in.hasData(n)) return false;
            in.skip(n);
            skipBytes -= n;
        }
        return true;
    }
#endif

    bool readAppleFrame(apple::Buffer& in) {
        if (!insideFrame) {
            if (!in.hasData(4)) return false;
            in.skip(2);
            rectangles = in.readU16();
            insideFrame = true;
            updatePosition = in.pos();
            decoding = {};
            firstRecord = channel.receipt;
            updateStarted = firstRecord.started && firstRecord.position == updatePosition - 4
                                ? firstRecord.started : ticks();
        }
        if (rectangles) {
            if (!readingRect) {
                if (!in.hasData(12)) return false;
                region = {in.readU16(), in.readU16(), in.readU16(), in.readU16()};
                kind = int32_t(in.readU32());
                readingRect = true;
            }
            if (kind == -224) rectangles = 1;
            else if (kind == -223) resize({region.width, region.height});
            else if (!dataRect(region, kind)) {
                if (!video() && !tcpVirtual && int64_t(desktop.size.x) * desktop.size.y >= 3840 * 2160)
                    checkLargeUpdate();
                return false;
            }
            readingRect = false;
            --rectangles;
        }
        if (!rectangles) {
            insideFrame = false;
            finishUpdate(in);
        }
        return true;
    }

    bool readDesktop(apple::Buffer& in) {
        if (insideFrame) return readAppleFrame(in);
        std::optional<ClipResult> reply;
        auto result = mac.readMessage(in, reply);
        if (result == apple::Session::Read::Incomplete) return false;
        if (result == apple::Session::Read::Standard) {
            switch (*in.peek(1)) {
            case 0: return readAppleFrame(in);
            case 2: in.skip(1); return true; // Bell
#ifdef CORGIDESK_FILES
            case 0x22:
                if (!session.appleFiles) throw Failure::Protocol;
                if (activeId != session.clipId) files.cancel(channel.output());
                if (!files.read(in, channel.output(), reply)) return false;
                if (!reply) publishProgress();
                break;
#endif
            default: throw Failure::Protocol;
            }
        }
        if (reply && session.clipboardScope != ClipboardScope::Off && !readOnly) report(std::move(*reply));
        return true;
    }

    void stopDownloadForInput() {
#ifdef CORGIDESK_FILES
        // The same stop state spans all items confirmed together. Remember
        // input even between a completed item and the next queued request.
        if (!stopOnInput.request_stop() || !files.receiving() || activeId != session.clipId) return;
        files.cancel(channel.output());
        report({ClipCode::StoppedForInput});
#endif
    }

    void transfer(Command& cmd) {
        // A newer request supersedes both the unread result and the wire
        // transaction, even if it fails local validation before mac.request().
        mac.cancel();
#ifdef CORGIDESK_FILES
        files.cancel(channel.output());
#endif
        activeId = cmd.clipId;
        const auto scope = session.clipboardScope.load();
        if (!session.encrypted || scope == ClipboardScope::Off || !mac.clipboard || readOnly)
            return report({ClipCode::Unsupported});
        // A pasteboard write changes the Mac even if its Cmd+V is later
        // suppressed. File transfers use confirmed paths and drops check
        // their own position and display below.
        if (cmd.action != Action::Upload && cmd.action != Action::Download && cmd.action != Action::Drop &&
            (displayPending() || cmd.screenGeneration != session.publishedGeneration))
            return report({ClipCode::ScreenChanged});
        auto& out = channel.output();
        const auto textType = scope == ClipboardScope::Text ? PasteType::TextOnly : PasteType::Text;
        if (cmd.action == Action::Copy)
            return mac.request(out, activeId, {}, scope == ClipboardScope::All ? PasteType::Copy : textType);
        if (cmd.action == Action::Pull) return mac.request(out, activeId, {}, textType);
        if (cmd.action == Action::Push) {
            auto text = checkedText(std::move(cmd.text));
            if (text.code != ClipCode::Text) return report(std::move(text));
            return mac.request(out, activeId, std::move(text.text), textType);
        }
        if (scope != ClipboardScope::All) return report({ClipCode::Unsupported});
        if (cmd.action == Action::Image) {
            if (cmd.text.size() > imageLimit) return report({ClipCode::TooLarge});
            return mac.request(out, activeId, std::move(cmd.text), PasteType::Image);
        }
#ifdef CORGIDESK_FILES
        if (!session.appleFiles) return report({ClipCode::Unsupported});
        if (cmd.action == Action::Drop) {
            auto at = cmd.position;
            if (!session.appleDrop || paused || displayPending() || cmd.screenGeneration != session.publishedGeneration ||
                cmd.frame != desktop.size || cmd.symbol != desktop.picture.selected ||
                at.x < 0 || at.y < 0 || at.x >= desktop.size.x || at.y >= desktop.size.y)
                return report({ClipCode::Changed});
            // WM_DROPFILES supplies the release position only. Start and finish
            // the drag there, in ordered records, without a real file descriptor.
            releaseInput();
            pointer = coordinates(at);
            channel.click(0, pointer.x, pointer.y, 0);
            channel.encryptPending();
            mac.drop(out, activeId);
            channel.encryptPending();
            channel.click(1, pointer.x, pointer.y, 1);
            channel.encryptPending();
            channel.click(0, pointer.x, pointer.y, 1);
            channel.encryptPending();
            return;
        }
        if (cmd.action == Action::Path) return mac.request(out, activeId, {}, PasteType::Path);
        try {
            if (cmd.action == Action::Download) {
                if (!cmd.stopOnInput.stop_possible() && ticks() < filePriority.downloadAt()) {
                    waitingDownload = std::move(cmd);
                    return;
                }
                stopOnInput = std::move(cmd.stopOnInput);
                if (stopOnInput.stop_requested()) return report({ClipCode::StoppedForInput});
                files.download(out, activeId, cmd.text, std::move(cmd.localPath), std::move(cmd.cache),
                               std::move(cmd.receipt));
            } else {
                files.upload(out, activeId, cmd.localPath, cmd.text, std::move(cmd.plan), std::move(cmd.receipt));
                uploadPacer.beginFile();
                filePriority.beginFile(!video() && session.config.automaticProfile &&
                    desktop.picture.profile == Profile::Balanced && files.totalBytes() >= 1024 * 1024);
            }
        } catch (ClipCode error) {
            report({error});
        }
#else
        report({ClipCode::Unsupported});
#endif
    }

#ifdef CORGIDESK_FILES
    void publishProgress() {
        std::lock_guard lock(session.queueMutex);
        if (activeId == session.clipId) files.updateProgress(session.progress);
    }
#endif

    void report(ClipResult result) {
        {
            std::lock_guard lock(session.queueMutex);
            if (activeId != session.clipId) return;
            session.progress = {};
            session.clipboard = std::move(result);
        }
        session.notify();
    }

    void resize(Point size) {
        if (size == desktop.size) return;
        resetLoad();
        // finishUpdate requests a full picture at the new dimensions.
        firstPicture.reset();
        desktop.resize(size, video(), tcpVirtual);
        if (tcpVirtual && awaitingPixels) {
            awaitingPixels = false;
            resizeDeadline = ticks() + 4000;
        }
        if (tcpVirtual && !resizeDeadline) {
            // A size-only update is not enough to establish pointer coordinates.
            releaseInput();
            resizeDeadline = ticks() + 4000;
            desktop.picture.resizeStatus = ResizeStatus::Pending;
            publishPicture();
            session.notify();
        }
        if (refreshing) firstPicture.emplace(size);
        dirty.clear();
        pictured = false;
        resized = true;
        fullPictureNeeded = true;
    }

    void screenChanged(uint32_t previous) {
        // Invalidate outstanding comparisons as soon as the layout changes,
        // including while the first pixels of the next display are pending.
        ++session.targetRevision;
        // Keep the full refresh across suspension. A 1x1 probe is not enough.
        fullPictureNeeded = true;
        pictured = false;
        restoreCombinedDisplay(previous);
        releaseInput();
        if (!desktop.picture.canSelect) return;
        if (!switchingTo) switchingTo = desktop.picture.selected;
        if (desktop.layoutSize != desktop.size) return; // resize() clears the old monitor.

        // Even a partial update on the new screen must not inherit old pixels.
        dirty.clear();
        desktop.resetPicture();
        firstPicture.reset();
        if (refreshing || (!paused && mac.supports(9))) {
            firstPicture.emplace(desktop.size);
            // finishUpdate already requests a full frame. Allow the usual
            // first burst without sending a duplicate request.
            firstPicture->requested = true;
        }
    }

    bool dataRect(const Box& rectangle, int type) {
#ifdef CORGIDESK_MEDIA
        if (media && type == 1010) return mediaReply();
        if (media && (type == 0 || type == 6 || type == 16)) return skipPixels(rectangle, type);
#endif
        // The last block can leave the socket before its preceding probe returns.
        bool corner = (uploadPacer.awaitingReply() || filePriority.awaitingReply()) && !rectangle.x && !rectangle.y &&
                      rectangle.width == 1 && rectangle.height == 1 && !firstPicture && !desktop.pixels.empty();
        auto previous = corner ? desktop.pixels.front() : 0;
        auto previousScreen = desktop.picture.selected;
        using Result = apple::Desktop::Result;
        auto start = std::chrono::steady_clock::now();
        switch (desktop.read(channel.input(), type, rectangle)) {
        case Result::Wait: return false;
        case Result::Metadata: break;
        case Result::Layout:
            resetLoad();
            if (session.updates && previousScreen != desktop.picture.selected) screenChanged(previousScreen);
            resize(desktop.layoutSize);
            if (tcpVirtual) tcpLayout();
#ifdef CORGIDESK_MEDIA
            else if (media) {
                auto& p = desktop.picture;
                p.display = {desktop.size, desktop.logicalSize};
                // We requested one virtual display. A geometry-only reply
                // has no monitor count. An explicit multi-screen layout wins.
                p.canResize = desktop.displayCount <= 1 && desktop.logicalSize.x && desktop.logicalSize.y &&
                              desktop.logicalSize.x != UINT16_MAX && desktop.logicalSize.y != UINT16_MAX;
                if (resizeDeadline) {
                    resizeDeadline = 0;
                    p.resizeStatus = p.display == requestedDisplay ? ResizeStatus::Stable : ResizeStatus::Adjusted;
                    ++p.resizeReplies;
                }
                auto offer = media->layout(p.display);
                setPixelFormat();
                mac.pushUpdates(channel.output(), 1, 1, 1000000);
                if (!offer.empty()) sendOffer(offer);
            }
#endif
            publishPicture();
            // An older layout can still be in flight. Wait for the intended
            // display or a layout in which the target no longer exists.
            if (switchingTo && (desktop.picture.selected == *switchingTo || !canSelectScreen(*switchingTo)))
                screenDeadline = 0;
            if (video() && session.updates) session.notify();
            layoutChanged = true;
            break;
        case Result::Cursor: {
            bool wake;
            {
                std::lock_guard lock(session.queueMutex);
                wake = !session.cursor;
                session.cursor = std::make_unique<CursorImage>(std::move(desktop.cursor));
            }
            if (wake) session.notify();
            break;
        }
        case Result::Image:
            decoding += std::chrono::steady_clock::now() - start;
            if (corner && (uploadPacer.feedback(ticks()) || filePriority.feedback(ticks()))) {
                // A timing reply must not change the displayed codec or inflate idle FPS.
                // A real change to the same pixel still needs to be painted.
                if (previous == desktop.pixels.front()) break;
            } else session.encoding = type;
            if (firstPicture && firstPicture->coverage.include(rectangle))
                firstPicture.reset();
            pictured = updated = true;
            addPatch(dirty, rectangle);
            break;
        }
        return true;
    }

    void publish() {
        if (firstPicture || dirty.empty() || (session.interrupted && !refreshing)) return;
        if (tcpVirtual && resizeDeadline) {
            if (!awaitingPixels) return;
            awaitingPixels = false;
            resizeDeadline = 0;
            updatePacer.displayReady(ticks());
            auto& p = desktop.picture;
            p.resizeStatus = p.display == requestedDisplay ? ResizeStatus::Stable : ResizeStatus::Adjusted;
            ++p.resizeReplies;
            publishPicture();
        }
        if (refreshing) checkLink();
        auto [w, h] = desktop.size;
        if (switchingTo && !screenDeadline) {
            // Returning to the same monitor also invalidates the old picture.
            ++session.publishedGeneration;
            switchingTo.reset();
        }
        bool wake = session.frames.publish(w, h, desktop.pixels.data(), w, dirty, desktop.displayKey(),
                                           session.publishedGeneration);
        dirty.clear();
        if (refreshing) {
            link.restored(ticks());
            refreshing = false;
            session.interrupted = false;
            wake = true;
        } else if (!session.updates) {
            const auto now = ticks();
            link.activity(now);
            if (!tcpVirtual) updatePacer.sharedDisplayReady(now);
        }
        session.framePublished();
        if (wake) session.notify();
    }

    Session& session;
    Transport& network;
    apple::Session mac;
#ifdef CORGIDESK_FILES
    apple::Files files;
#endif
#ifdef CORGIDESK_MEDIA
    std::unique_ptr<apple::Media> media;
    uint64_t skipBytes{};
#endif
    const bool tcpVirtual = session.config.tcpVirtual;
    bool openingDisplay{}, awaitingPixels{};
    DisplayMode requestedDisplay{};
    uint64_t resizeDeadline{};
    // A zero deadline with a pending screen means the next picture can restore control.
    std::optional<uint32_t> switchingTo;
    uint64_t screenDeadline{};
    bool readOnly{};
    apple::Channel channel;
    apple::Desktop desktop;
    std::optional<FirstPicture> firstPicture;
    LinkWatch link;
    uint64_t expandMenuAt{};
    bool refreshPending{}, refreshing{}, pendingInput{}, lockPending{};
    apple::Policy policy;
    apple::UpdatePacer updatePacer;
    apple::StreamLoad load;
    apple::DemandUpdates demand;
    bool resumePush{};
    apple::UploadPacer uploadPacer;
    apple::FilePriority filePriority;
    std::optional<Command> waitingDownload;
    bool armed{}, paused{}, layoutChanged{}, resized{}, updated{};
    bool fullPictureNeeded{};
    double requestedScale{};
    apple::Channel::Receipt firstRecord{};
    uint64_t updateStarted{}, updatePosition{}, lastRecordAt{}, scaleRetryAt{};
    std::chrono::steady_clock::duration decoding{};
    int rectangles{}, kind{};
    Box region;
    bool readingRect{}, pictured{};
    bool insideFrame{};
    uint32_t activeId{};
    std::stop_source stopOnInput{std::nostopstate};
    Patches dirty;
    std::map<int, uint32_t> pressed;
    Point pointer;
    int localButtons{}, buttons{};
};

Session::Session(Options options, std::function<void()> callback)
    : config(std::move(options)), notify(std::move(callback)) {
    muted = config.highPerformance; // No playback until this viewer explicitly enables it.
    timing.started[0] = ticks();
    worker = std::thread(&Session::run, this);
}

Session::~Session() { stop(); }

void Session::stop() {
    stopping = true;
    wake.signal();
    if (worker.joinable()) worker.join();
}

// Called with queueMutex held. Only the latest transfer can run. Leave
// intervening input and explicit cancellation in their original order.
std::optional<Session::Command> Session::takeQueuedTransfer() {
    auto it = std::find_if(commands.begin(), commands.end(), [](const Command& cmd) { return cmd.clipId != 0; });
    if (it == commands.end()) return {};
    Command old = std::move(*it);
    commands.erase(it);
    return old;
}

void Session::enqueue(Command command) {
    // A discarded download can own a temporary directory. Release it after
    // unlocking, even if this function returns early.
    std::optional<Command> discarded;
    std::unique_lock lock(queueMutex);
    if (!updates || stopping || finished) return;
    if (interrupted && !command.allowedDuringPause()) return;
    const bool wakeWorker = commands.empty();
    // Revoking a queued write removes it, often leaving the previous
    // cancellation at the tail. Keep one barrier in that position.
    if (command.action == Action::ClipOff && !commands.empty() && commands.back().action == Action::ClipOff)
        return;
    command.screenGeneration = displayedGeneration;
    switch (command.action) {
    case Action::Image: case Action::Drop: case Action::Path: case Action::Upload: case Action::Download:
    case Action::Copy: case Action::Pull: case Action::Push:
        discarded = takeQueuedTransfer();
        command.clipId = ++clipId;
        if (command.action == Action::Upload || command.action == Action::Download)
            clipboardRevision.reset();
        else
            clipboardRevision = clipboardTarget();
        clipboard.reset();
        progress = {};
        break;
    default: break;
    }
    if (command.action == Action::Move && !commands.empty() &&
        commands.back().action == Action::Move && commands.back().code == command.code) {
        commands.back() = std::move(command);
        return;
    }
    // Group only the consecutive characters already waiting for the worker.
    // The first character wakes it immediately. A key, click or permission
    // change ends the group, and the existing queue limit still bounds it.
    constexpr size_t charactersPerCommand = 64;
    if (command.action == Action::Character && !commands.empty() &&
        commands.back().action == Action::Character &&
        commands.back().screenGeneration == command.screenGeneration &&
        commands.back().followingCharacters.size() + 1 < charactersPerCommand) {
        commands.back().followingCharacters.push_back(command.symbol);
        return;
    }
    bool droppedTransfer = false;
    if (commands.size() >= 2048) {
        // Drop stale input, never the latest permissions or suspension.
        // A temporary switch to view only also cancels an active transfer.
        std::optional<bool> mode, suspended;
        bool cancel = false, resetModifiers = false;
        for (const auto& queued : commands) {
            if (queued.action == Action::Mode) mode = queued.code != 0;
            if (queued.action == Action::Suspend) suspended = queued.code != 0;
            if (queued.action == Action::Release && queued.code) resetModifiers = true;
            if (queued.action == Action::ClipOff || (queued.action == Action::Mode && queued.code)) cancel = true;
            if (queued.clipId && queued.clipId == clipId) droppedTransfer = true;
        }
        commands.clear();
        commands.push_back({Action::Release, resetModifiers});
        if (cancel || droppedTransfer) commands.push_back({Action::ClipOff});
        if (mode) commands.push_back({Action::Mode, *mode});
        if (suspended) commands.push_back({Action::Suspend, *suspended});
        if (droppedTransfer) clipboard = ClipResult{ClipCode::Busy};
    }
    commands.push_back(std::move(command));
    lock.unlock();
    // A single wake drains the entire batch, including subsequent keystrokes.
    if (wakeWorker) wake.signal();
    if (droppedTransfer) notify();
}

void Session::pointer(Point p, int mask, bool movement, unsigned clicks, Point frame) {
    Command cmd{movement ? Action::Move : Action::Pointer, mask, clicks, p};
    cmd.frame = frame;
    enqueue(std::move(cmd));
}

void Session::scroll(Point p, int dx, int dy, Point frame) {
    Command cmd{Action::Scroll, dx, uint32_t(dy), p};
    cmd.frame = frame;
    enqueue(std::move(cmd));
}

void Session::viewOnly(bool enabled) { enqueue({Action::Mode, enabled}); }
void Session::suspend(bool paused) { enqueue({Action::Suspend, paused}); }

std::unique_ptr<CursorImage> Session::takeCursor() {
    std::lock_guard lock(queueMutex);
    return std::move(cursor);
}

void Session::key(int id, uint32_t symbol, bool down, bool repeat) {
    enqueue({!down ? Action::KeyUp : repeat ? Action::KeyRepeat : Action::KeyDown, id, symbol});
}

void Session::shortcut(size_t index) {
    if (index < macShortcuts.size()) enqueue({Action::Shortcut, 0, uint32_t(index)});
}

void Session::openAppleMenu() {
    enqueue({Action::Shortcut, 1, shortcut::FocusMenuBar});
}

void Session::lockScreen() {
    enqueue({Action::LockScreen});
}

void Session::character(uint32_t codepoint) {
    if (codepoint < 32 || (codepoint >= 0x7f && codepoint < 0xa0) ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) || codepoint > 0x10ffff) return;
    // Keep the down/up pair in one command. IME commits never synthesize Enter.
    enqueue({Action::Character, 0, codepoint});
}

void Session::release(bool resetModifiers) { enqueue({Action::Release, resetModifiers}); }
void Session::refresh() { enqueue({Action::Refresh}); }
Picture Session::picture() {
    std::lock_guard lock(queueMutex);
    return currentPicture;
}
void Session::selectScreen(uint32_t id) { enqueue({Action::SelectScreen, 0, id}); }
void Session::resizeDisplay(DisplayMode mode) {
    if (mode.validRequest()) enqueue({Action::ResizeDisplay, mode.retina() ? 2 : 1, 0, mode.pixels});
}
void Session::limitPicture(int edge) { enqueue({Action::Limit, edge}); }
void Session::fullQuality(bool enabled) { enqueue({Action::Quality, enabled}); }
void Session::lowBandwidth(bool enabled) { enqueue({Action::Bandwidth, enabled}); }

// With queueMutex held. Let the caller release any file cache after unlocking.
std::optional<Session::Command> Session::invalidateTransfer() {
    ++clipId;
    progress = {};
    clipboard.reset();
    clipboardRevision.reset();
    return takeQueuedTransfer();
}

void Session::cancelClipboardRequest() {
    std::optional<Command> discarded;
    {
        std::lock_guard lock(queueMutex);
        if (!clipboardRevision) return; // No pasteboard request, or a confirmed file.
        discarded = invalidateTransfer();
    }
    enqueue({Action::ClipOff});
}

void Session::setClipboardScope(ClipboardScope scope) {
    auto previous = clipboardScope.exchange(scope);
    if (previous == scope) return;
    std::optional<Command> discarded;
    {
        std::lock_guard lock(queueMutex);
        discarded = invalidateTransfer();
    }
    if (previous != ClipboardScope::Off) enqueue({Action::ClipOff});
}

void Session::pullClipboard() {
    if (clipboardScope != ClipboardScope::Off) enqueue({Action::Pull});
}
void Session::copyFromMac() {
    if (clipboardScope != ClipboardScope::Off) enqueue({Action::Copy});
}
void Session::pushClipboard(std::string text) {
    if (clipboardScope != ClipboardScope::Off) enqueue({Action::Push, 0, 0, {}, std::move(text)});
}

void Session::image(std::string png) { enqueue({Action::Image, 0, 0, {}, std::move(png)}); }
void Session::dropAt(Point position, Point frame) {
    if (clipboardScope != ClipboardScope::All || !appleDrop) return;
    Command cmd{Action::Drop, 0, picture().selected, position};
    cmd.frame = frame;
    enqueue(std::move(cmd));
}
void Session::macFilePath() { enqueue({Action::Path}); }
void Session::downloadFile(std::string path, std::wstring destination, std::shared_ptr<ClipboardFiles> cache,
                           std::shared_ptr<FileReceipt> receipt, std::stop_source stopOnInput) {
    if (cache) stopOnInput = std::stop_source{std::nostopstate};
    enqueue({Action::Download, 0, 0, {}, std::move(path), 0, std::move(destination), std::move(cache), {},
             std::move(receipt), std::move(stopOnInput)});
}
void Session::uploadFile(std::wstring source, std::string directory, std::shared_ptr<const UploadPlan> plan,
                         std::shared_ptr<FileReceipt> receipt) {
    enqueue({Action::Upload, 0, 0, {}, std::move(directory), 0, std::move(source), {}, std::move(plan),
             std::move(receipt)});
}

FileProgress Session::fileProgress() {
    std::lock_guard lock(queueMutex);
    return progress;
}

std::optional<ClipResult> Session::takeClipboard() {
    std::lock_guard lock(queueMutex);
    auto result = std::move(clipboard);
    clipboard.reset();
    if (!result) return {};
    auto target = clipboardRevision;
    clipboardRevision.reset();
    if (target && *target != clipboardTarget()) {
        if (result->code == ClipCode::DropTarget || result->code == ClipCode::Changed)
            return ClipResult{ClipCode::Changed};
        return ClipResult{ClipCode::ScreenChanged};
    }
    return result;
}

void Session::enter(Phase phase) {
    {
        std::lock_guard lock(queueMutex);
        timing.phase = phase;
        timing.started[size_t(phase)] = ticks();
    }
    notify();
}

void Session::framePublished() {
    if (!updates) enter(Phase::Desktop);
    ++updates;
}

ConnectionProgress Session::connectionProgress() {
    std::lock_guard lock(queueMutex);
    auto snapshot = timing;
    if (!snapshot.until) snapshot.until = ticks();
    return snapshot;
}

void Session::run() {
    try {
        communicate();
    } catch (Failure failure) {
        reason = failure;
    } catch (const std::exception& ex) {
        message = ex.what();
        reason = Failure::Protocol;
    }
    if (stopping) reason = Failure::None;
    wipe(config.password);
    {
        std::lock_guard lock(queueMutex);
        timing.until = ticks();
    }
    finished = true;
    notify();
}

void Session::communicate() {
    Transport network;
#ifdef _WIN32
    network.open(config.endpoint, wake.handle, [&] { enter(Phase::Connecting); });
#else
    enter(Phase::Connecting);
    network.open(config.endpoint, wake.handle);
#endif
    connected = network.addresses();
    Connection connection(*this, network);

    auto deadline = ticks() + 20000;
    uint64_t nextSample{};
    std::vector<Command> batch;
    while (!stopping) {
        connection.checkLink();
        if (connection.ready()) {
#ifdef CORGIDESK_MEDIA
            connection.pollMedia();
#endif
            {
                std::lock_guard lock(queueMutex);
                batch.swap(commands);
            }
            for (auto& command : batch) connection.input(command);
            batch.clear();
            connection.expandMenuIfDue();
        }
#ifdef CORGIDESK_FILES
        connection.sendNext();
#endif
        // A burst of already-buffered pictures must not hold a click until
        // all of them have been decoded. Check at rectangle boundaries.
        bool drained = false;
        for (int count = 0; count < 32 && !stopping; ++count) {
            if (!connection.advance()) {
                drained = true;
                break;
            }
            if (wake.take()) break;
        }
        connection.flush();
        bytes = connection.bytes();
        auto now = ticks();
        if (now >= nextSample) {
            rttUs = network.roundTripUs();
            nextSample = now + 1000;
        }
        if (!updates && now >= deadline) throw Failure::Timeout;
        if (!drained || stopping) continue;
#ifdef CORGIDESK_FILES
        if (connection.fileReady()) continue;
#endif
        connection.wait(updates ? UINT32_MAX : static_cast<uint32_t>(deadline - now));
    }
    if (connection.ready()) {
        Command release{Action::Release};
        connection.input(release);
        connection.flush();
    }
}

} // namespace fit
