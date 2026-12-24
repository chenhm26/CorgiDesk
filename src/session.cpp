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
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace fit {

static void wipe(std::string& text) {
    eraseBytes(text.data(), text.size());
    text.clear();
}

// A push subscription may start with just a changing menu or notification.
// Count covered pixels once, even if the same area changes many times.
struct FirstPicture {
    explicit FirstPicture(Point size) : covered(size_t(size.x) * size.y) {}

    bool include(const Box& r, int stride) {
        for (int y = r.y; y < r.y + r.height; ++y)
            std::fill_n(covered.begin() + y * stride + r.x, r.width, true);
        while (next < covered.size() && covered[next]) ++next;
        return next == covered.size();
    }

    std::vector<bool> covered;
    size_t next{};
    uint64_t deadline{};
    bool requested{};
};

class Session::Connection {
    enum class State { Greeting, Methods, Login, Result, Init, Encryption, Desktop };
    State state = State::Greeting;

public:
    Connection(Session& owner, Transport& transport)
        : session(owner), network(transport), readOnly(owner.config.viewOnly) {
#ifdef CORGIDESK_MEDIA
        if (owner.config.highPerformance)
            media = std::make_unique<apple::Media>(owner, network.descriptor(), owner.config.profile);
#else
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
            if (!video() && session.updates) link.activity(ticks());
            return true;
        }
        if (network.receive(channel.wireIn)) return true;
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
        channel.encryptPending();
        network.sendPending(channel.wireOut);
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
            expandMenuAt = 0;
            // Already encrypted records cannot be taken out of the stream.
            // If a user command is still stuck locally, close instead of replaying it.
            if (pendingInput) throw Failure::Closed;
            mac.cancel();
            {
                std::lock_guard lock(session.queueMutex);
                session.interrupted = true;
                ++session.interruptions;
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
        shorten(link.deadline());
        shorten(expandMenuAt);
#ifdef CORGIDESK_FILES
        if (filePending()) shorten(uploadPacer.deadline());
#endif
#ifdef CORGIDESK_MEDIA
        if (media && ready())
            return network.wait(session.wake.handle, 40, media->event(false), media->event(true));
#endif
        network.wait(session.wake.handle, timeout);
    }

#ifdef CORGIDESK_FILES
    bool filePending() const { return !session.interrupted && files.sending() && !channel.wireOut.size(); }

    bool fileReady() const {
        return filePending() && (readOnly || activeId != session.clipId || ticks() >= uploadPacer.deadline());
    }

    void sendNext() {
        if (!fileReady()) return;
        if (readOnly || activeId != session.clipId) files.cancel(channel.output());
        else {
            try {
                auto& out = channel.output();
                auto before = out.size();
                files.sendChunk(out);
                if (!video() && desktop.picture.profile == Profile::Bandwidth) {
                    if (uploadPacer.sent(out.size() - before, ticks(), files.sending()))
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
            resizeDeadline = 0;
            desktop.picture.resizeStatus = ResizeStatus::TimedOut;
            ++desktop.picture.resizeReplies;
            publishPicture();
            session.notify();
        }
        if (media && media->poll()) session.notify();
    }
#endif

    void input(Command& cmd) {
        // A later action, including releasing focus, supersedes a pending menu.
        // Ignore key-up from the shortcut itself and passive pointer motion.
        if (cmd.action != Action::KeyUp && (cmd.action != Action::Move || cmd.code))
            expandMenuAt = 0;
        if (cmd.action == Action::KeyRepeat && !pressed.contains(cmd.code)) return;
        if ((readOnly || !mediaReady() || resizeDeadline) &&
            (cmd.action == Action::Move || cmd.action == Action::Pointer ||
             cmd.action == Action::KeyDown || cmd.action == Action::KeyRepeat ||
             cmd.action == Action::Character || cmd.action == Action::Shortcut ||
             cmd.action == Action::LockScreen || cmd.action == Action::Scroll)) return;
        if (!cmd.allowedDuringPause() && cmd.action != Action::Release) pendingInput = true;
        switch (cmd.action) {
        case Action::ResizeDisplay: {
#ifdef CORGIDESK_MEDIA
            if (!media || !media->active() || resizeDeadline || !desktop.picture.canResize) break;
            DisplayMode next{cmd.position, {cmd.position.x / cmd.code, cmd.position.y / cmd.code}};
            if (!next.validRequest() || next == desktop.picture.display) break;
            releaseInput();
            requestedDisplay = next;
            resizeDeadline = ticks() + 4000;
            desktop.picture.resizeStatus = ResizeStatus::Pending;
            publishPicture();
            session.notify();
            auto request = apple::media::display(next);
            channel.output().writeBytes(reinterpret_cast<const uint8_t*>(request.data()), request.size());
#endif
            break;
        }
        case Action::SelectScreen:
            if (desktop.picture.canSelect && (cmd.symbol == 0 ||
                std::ranges::any_of(desktop.picture.screens, [&](auto& s) { return s.id == cmd.symbol; }))) {
                mac.setDisplay(channel.output(), cmd.symbol);
                requestedScale = 0;
            }
            break;
        case Action::Limit:
            if (desktop.picture.canScale) {
                desktop.picture.limit = cmd.code;
                requestedScale = 0;
                adjustScale();
                publishPicture();
            }
            break;
        case Action::Quality:
            if (desktop.picture.available && desktop.picture.lossless != bool(cmd.code)) {
                desktop.picture.lossless = cmd.code;
                setEncodings();
                requestPicture(false);
                publishPicture();
            }
            break;
        case Action::Bandwidth:
            if (desktop.picture.canScale) {
                auto& p = desktop.picture;
                policy = {};
                if (!cmd.code) uploadPacer = {};
                p.profile = cmd.code ? Profile::Bandwidth :
                    session.config.profile == Profile::Local ? Profile::Local : Profile::Balanced;
                p.limit = cmd.code ? -1 : 0;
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
            pointer = coordinates(cmd.position);
            buttons = cmd.code;
            // Apple swaps middle and secondary buttons.
            buttons = (buttons & ~6) | ((buttons & 2) << 1) | ((buttons & 4) >> 1);
            sendPointer(cmd.action == Action::Pointer, cmd.symbol);
            break;
        case Action::Scroll:
            if (mac.supports(23)) {
                stopDownloadForInput();
                pointer = coordinates(cmd.position);
                mac.scroll(channel.output(), pointer.x, pointer.y, cmd.code, int32_t(cmd.symbol));
            }
            break;
        case Action::Mode:
            readOnly = cmd.code != 0;
            if (readOnly) {
                releaseInput();
#ifdef CORGIDESK_FILES
                files.cancel(channel.output());
#endif
                mac.cancel();
            }
            mac.setMode(channel.output(), cmd.code != 0);
            break;
        case Action::Suspend:
            if (video()) break;
            if (mac.supports(9) && paused != bool(cmd.code)) {
                paused = cmd.code;
                if (!paused) requestPicture(!fullPictureNeeded);
                armUpdates();
            }
            break;
        case Action::Character:
            stopDownloadForInput();
            sendCharacter(cmd.symbol);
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
            requestPicture(false);
            break;
        case Action::ClipOff:
#ifdef CORGIDESK_FILES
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
            if (cmd.clipId == session.clipId) transfer(cmd);
            break;
        case Action::Release:
            releaseInput();
            // Only an explicit recovery request sends key-ups for modifiers
            // whose key-down may have happened before an interruption.
            if (cmd.code && !readOnly && mediaReady()) {
                for (auto symbol : {0xffe1, 0xffe2, 0xffe3, 0xffe4, 0xffe7, 0xffe8, 0xffe9, 0xffea, 0xffeb, 0xffec})
                    sendKey(symbol, false);
            }
            break;
        }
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
        for (const auto& key : pressed) sendKey(key.second, false);
        pressed.clear();
        if (buttons) {
            buttons = 0;
            sendPointer(true, 0);
        }
    }

    Point coordinates(Point position) const {
        // Virtual displays use backing pixels, already mapped by the viewport.
        if (video()) return {std::clamp(position.x, 0, desktop.size.x - 1),
                           std::clamp(position.y, 0, desktop.size.y - 1)};
        auto original = [&](int coordinate, int extent) {
            int pixel = std::clamp(coordinate, 0, extent - 1);
            if (pixel == extent - 1 && extent > 1)
                return std::min(65535, int(std::lround(extent / desktop.scale)) - 1);
            return std::min(65535, int(std::lround(pixel / desktop.scale)));
        };
        return {original(position.x, desktop.size.x), original(position.y, desktop.size.y)};
    }

    void sendPointer(bool click, unsigned count) {
        if (click && session.encrypted && mac.supports(16)) {
            channel.click(buttons, pointer.x, pointer.y, count);
            return;
        }
        // Mouse coordinates refer to the original pixels even on a scaled display.
        auto& out = channel.output();
        out.writeU8(5);
        out.writeU8(buttons);
        out.writeU16(pointer.x);
        out.writeU16(pointer.y);
    }

    void armUpdates() {
        mac.pushUpdates(channel.output(), desktop.size.x, desktop.size.y,
                        paused ? UINT32_MAX : policy.interval());
        armed = true;
        if (firstPicture && !refreshing && !firstPicture->deadline)
            firstPicture->deadline = ticks() + 250;
    }

    void checkFirstPicture() {
        if (!firstPicture || !firstPicture->deadline) return;
        auto now = ticks();
        if (now < firstPicture->deadline) return;
        if (!firstPicture->requested) {
            // Let a normal burst of tiles finish before requesting one full update.
            requestPicture(false);
            firstPicture->requested = true;
            firstPicture->deadline = now + 1500;
        } else {
            // A slow or sparse desktop must still become usable.
            firstPicture.reset();
            publish();
        }
    }

    void publishPicture() {
        auto& picture = desktop.picture;
        picture.canSelect = !video() && mac.supports(13) && picture.screens.size() > 1;
        picture.canScale = !video() && mac.supports(8) && desktop.singleDisplay;
        std::lock_guard lock(session.queueMutex);
        session.currentPicture = picture;
    }

    void restoreCombinedDisplay(uint32_t previous) {
        const auto& picture = desktop.picture;
        if (video() || !mac.supports(13) || picture.screens.size() < 2 || !desktop.selectedScreenRemoved(previous))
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

    void adjustScale() {
        if (!desktop.picture.canScale) return;
        int w = int(std::lround(desktop.size.x / desktop.scale));
        int h = int(std::lround(desktop.size.y / desktop.scale));
        int edge = desktop.picture.limit;
        double target = edge > 0 ? std::clamp(double(edge) / std::max(w, h), 0.0625, 1.0) : 1.0;
        if (edge < 0 && desktop.picture.profile == Profile::Bandwidth)
            target = policy.target(w, h);
        if (std::abs(target - desktop.scale) * std::max(w, h) <= 1.0) {
            requestedScale = 0;
        } else if (std::abs(target - requestedScale) * std::max(w, h) > 1.0) {
            mac.setScale(channel.output(), target);
            requestedScale = target;
        }
    }

    void finishUpdate(apple::Buffer& in) {
        if (video()) {
            layoutChanged = resized = updated = false;
            fullPictureNeeded = false;
            return;
        }
        bool changed = false;
        if (desktop.picture.profile == Profile::Bandwidth && updated) {
            auto now = ticks();
            changed = policy.sample(in.pos() - updatePosition, now - updateStarted, now);
        }
        if (layoutChanged || changed) adjustScale();
        if (session.interrupted && !refreshing) {
            layoutChanged = resized = updated = false;
            return;
        }
        if (mac.supports(9)) {
            if (fullPictureNeeded && (!paused || refreshing)) requestPicture(false);
            if (!armed || layoutChanged || resized || changed) armUpdates();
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

    void startDesktop() {
        desktop.resize({mac.width, mac.height}, video());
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
        if (mac.supports(9)) firstPicture.emplace(desktop.size);
        desktop.picture.available = true;
        desktop.picture.profile = session.config.profile;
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
            updateStarted = channel.receipt.started && channel.receipt.position == updatePosition - 4
                                ? channel.receipt.started : ticks();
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
            else if (!dataRect(region, kind)) return false;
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
        if (reply && session.clipboardEnabled && !readOnly) report(std::move(*reply));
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
        activeId = cmd.clipId;
        if (!session.encrypted || !session.clipboardEnabled || !mac.clipboard || readOnly)
            return report({ClipCode::Unsupported});
        auto& out = channel.output();
        if (cmd.action == Action::Copy) return mac.request(out, activeId, {}, PasteType::Copy);
        if (cmd.action == Action::Pull) return mac.request(out, activeId, {});
        if (cmd.action == Action::Push) {
            auto text = checkedText(std::move(cmd.text));
            if (text.code != ClipCode::Text) return report(std::move(text));
            return mac.request(out, activeId, std::move(text.text));
        }
        if (cmd.action == Action::Image) {
            if (cmd.text.size() > imageLimit) return report({ClipCode::TooLarge});
            return mac.request(out, activeId, std::move(cmd.text), PasteType::Image);
        }
#ifdef CORGIDESK_FILES
        if (!session.appleFiles) return report({ClipCode::Unsupported});
        if (cmd.action == Action::Drop) {
            auto at = cmd.position;
            if (!session.appleDrop || paused || resizeDeadline || !mediaReady() ||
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
                stopOnInput = std::move(cmd.stopOnInput);
                if (stopOnInput.stop_requested()) return report({ClipCode::StoppedForInput});
                files.download(out, activeId, cmd.text, std::move(cmd.localPath), std::move(cmd.cache),
                               std::move(cmd.receipt));
            } else {
                files.upload(out, activeId, cmd.localPath, cmd.text, std::move(cmd.plan), std::move(cmd.receipt));
                uploadPacer.beginFile();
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
        if (activeId == session.clipId) session.progress = files.progress();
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
        // finishUpdate requests a full picture at the new dimensions.
        firstPicture.reset();
        desktop.resize(size, video());
        if (refreshing) firstPicture.emplace(size);
        dirty.clear();
        pictured = false;
        resized = true;
        fullPictureNeeded = true;
    }

    bool dataRect(const Box& rectangle, int type) {
#ifdef CORGIDESK_MEDIA
        if (media && type == 1010) return mediaReply();
        if (media && (type == 0 || type == 6 || type == 16)) return skipPixels(rectangle, type);
#endif
        // The last block can leave the socket before its preceding probe returns.
        bool corner = uploadPacer.awaitingReply() && !rectangle.x && !rectangle.y &&
                      rectangle.width == 1 && rectangle.height == 1 && !firstPicture && !desktop.pixels.empty();
        auto previous = corner ? desktop.pixels.front() : 0;
        auto previousScreen = desktop.picture.selected;
        using Result = apple::Desktop::Result;
        switch (desktop.read(channel.input(), type, rectangle)) {
        case Result::Wait: return false;
        case Result::Metadata: break;
        case Result::Layout:
            // Equal dimensions can still describe a different monitor. Retain
            // the full refresh across suspension; a 1x1 probe cannot satisfy it.
            if (session.updates && previousScreen != desktop.picture.selected) {
                fullPictureNeeded = true;
                pictured = false;
                restoreCombinedDisplay(previousScreen);
            }
            resize(desktop.layoutSize);
#ifdef CORGIDESK_MEDIA
            if (media) {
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
            if (corner && uploadPacer.feedback(ticks())) {
                // A timing reply must not change the displayed codec or inflate idle FPS.
                // A real change to the same pixel still needs to be painted.
                if (previous == desktop.pixels.front()) break;
            } else session.encoding = type;
            if (firstPicture && firstPicture->include(rectangle, desktop.size.x))
                firstPicture.reset();
            pictured = updated = true;
            addPatch(dirty, rectangle);
            break;
        }
        return true;
    }

    void publish() {
        if (firstPicture || dirty.empty() || (session.interrupted && !refreshing)) return;
        if (refreshing) checkLink();
        auto [w, h] = desktop.size;
        bool wake = session.frames.publish(w, h, desktop.pixels.data(), w, dirty);
        dirty.clear();
        if (refreshing) {
            link.restored(ticks());
            refreshing = false;
            session.interrupted = false;
            wake = true;
        } else if (!session.updates) link.activity(ticks());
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
    DisplayMode requestedDisplay{};
    uint64_t skipBytes{};
#endif
    uint64_t resizeDeadline{};
    bool readOnly{};
    apple::Channel channel;
    apple::Desktop desktop;
    std::optional<FirstPicture> firstPicture;
    LinkWatch link;
    uint64_t expandMenuAt{};
    bool refreshPending{}, refreshing{}, pendingInput{}, lockPending{};
    apple::Policy policy;
    apple::UploadPacer uploadPacer;
    bool armed{}, paused{}, layoutChanged{}, resized{}, updated{};
    bool fullPictureNeeded{};
    double requestedScale{};
    uint64_t updateStarted{}, updatePosition{};
    int rectangles{}, kind{};
    Box region;
    bool readingRect{}, pictured{};
    bool insideFrame{};
    uint32_t activeId{};
    std::stop_source stopOnInput{std::nostopstate};
    Patches dirty;
    std::map<int, uint32_t> pressed;
    Point pointer;
    int buttons{};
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

void Session::enqueue(Command command) {
    std::lock_guard lock(queueMutex);
    if (!updates || stopping || finished) return;
    if (interrupted && !command.allowedDuringPause()) return;
    switch (command.action) {
    case Action::Image: case Action::Drop: case Action::Path: case Action::Upload: case Action::Download:
    case Action::Copy: case Action::Pull: case Action::Push:
        command.clipId = ++clipId;
        break;
    default: break;
    }
    if (command.action == Action::Move && !commands.empty() &&
        commands.back().action == Action::Move && commands.back().code == command.code) {
        commands.back() = command;
        return;
    }
    if (commands.size() >= 2048) {
        commands.clear();
        commands.push_back({Action::Release});
    }
    commands.push_back(std::move(command));
    wake.signal();
}

void Session::pointer(Point p, int mask, bool movement, unsigned clicks) {
    enqueue({movement ? Action::Move : Action::Pointer, mask, clicks, p});
}

void Session::scroll(Point p, int dx, int dy) {
    enqueue({Action::Scroll, dx, uint32_t(dy), p});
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

void Session::setClipboardEnabled(bool enabled) {
    if (clipboardEnabled.exchange(enabled) == enabled) return;
    {
        std::lock_guard lock(queueMutex);
        ++clipId;
        progress = {};
        clipboard.reset();
    }
    if (!enabled) enqueue({Action::ClipOff});
}

void Session::pullClipboard() {
    if (clipboardEnabled) enqueue({Action::Pull});
}
void Session::copyFromMac() {
    if (clipboardEnabled) enqueue({Action::Copy});
}
void Session::pushClipboard(std::string text) {
    if (clipboardEnabled) enqueue({Action::Push, 0, 0, {}, std::move(text)});
}

void Session::image(std::string png) { enqueue({Action::Image, 0, 0, {}, std::move(png)}); }
void Session::dropAt(Point position, Point frame) {
    if (!clipboardEnabled || !appleDrop) return;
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
    connected = network.addresses();
#else
    enter(Phase::Connecting);
    network.open(config.endpoint, wake.handle);
#endif
    Connection connection(*this, network);

    auto deadline = ticks() + 20000;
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
