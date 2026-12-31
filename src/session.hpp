#pragma once

#include "endpoint.hpp"
#include "cliptext.hpp"
#include "codec_status.hpp"
#include "file_progress.hpp"
#include "frames.hpp"
#include "viewport.hpp"
#include "virtual_display.hpp"
#include "wake.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <stop_token>
#include <thread>

namespace fit {

enum class Profile { Balanced, Bandwidth, Local };
// TCP connect through the complete sharing banner, excluding DNS. A slow
// response is a conservative hint, never a measurement of available bandwidth.
inline constexpr Profile recommendedProfile(uint64_t responseMs, bool virtualDisplay, bool slowUpdates = false) {
    // A TCP virtual display keeps its initial geometry as the link fills up.
    // Start smaller sooner. Shared screens can adapt the transmitted resolution.
    const uint64_t thresholdMs = virtualDisplay ? 60 : 120;
    return slowUpdates || responseMs >= thresholdMs ? Profile::Bandwidth : Profile::Balanced;
}

inline Point virtualPreset(Profile profile) {
    return profile == Profile::Bandwidth ? Point{1280, 720} :
           profile == Profile::Local ? Point{1920, 1080} : Point{1600, 900};
}
enum class Failure { None, Dns, Connect, Timeout, Auth, SavedPassword, Method, Size, Protocol, Closed,
                     AppleRequired, AppleSession, EncryptionRequired, Media, RemoteEnded, MediaNoUdp, MediaNoPicture, VirtualDisplay };

enum class Phase { Resolving, Connecting, Account, Securing, Waiting, Desktop };

struct ConnectionProgress {
    Phase phase = Phase::Resolving;
    std::array<uint64_t, size_t(Phase::Desktop) + 1> started{};
    uint64_t until{};

    uint64_t elapsed(Phase step) const {
        if (step > phase || size_t(step) >= started.size()) return 0;
        auto end = step == phase || step == Phase::Desktop ? until : started[size_t(step) + 1];
        return end - started[size_t(step)];
    }
};

struct SocketAddresses;
using PasswordReader = std::function<bool(const SocketAddresses&, std::string&)>;

struct Options {
    Endpoint endpoint;
    std::string username;
    std::string password;
    Profile profile = Profile::Balanced;
    bool advertiseClipboard{}; // Protocol support only. Transfers require setClipboardEnabled().
    bool viewOnly{};
    bool highPerformance{}, tcpVirtual{};
    bool preferHardwareDecode = true;
    bool automaticProfile{};
    PasswordReader readPassword{};
    double monitorHz{};
};

struct CursorImage {
    Point size, hotspot;
    std::vector<uint8_t> rgba;
};

struct Picture {
    struct Screen {
        uint32_t id;
        Point pixels;
        bool main;
        Point origin{};
        bool operator==(const Screen&) const = default;
    };
    std::vector<Screen> screens;
    uint32_t selected{}; // 0 = combined
    int limit = -1; // profile default, 0 = native, positive = longest edge
    Profile profile = Profile::Balanced;
    bool available{}, canSelect{}, canScale{}, scaled{}, lossless{};
    bool canResize{};
    DisplayMode display{};
    ResizeStatus resizeStatus{};
    unsigned resizeReplies{};
};

class ClipboardFiles;
struct UploadPlan;

class Session {
public:
    Session(Options options, std::function<void()> notify);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Only a successful window paint can retarget input after a screen switch.
    void presented(uint32_t generation) { displayedGeneration = generation; }
    void pointer(Point position, int buttons, bool movement = false, unsigned clicks = 0, Point frame = {});
    void scroll(Point position, int dx, int dy, Point frame = {});
    void viewOnly(bool enabled);
    void suspend(bool paused);
    void key(int id, uint32_t symbol, bool down, bool repeat = false);
    void character(uint32_t codepoint);
    void shortcut(size_t index);
    void openAppleMenu();
    void lockScreen();
    std::atomic<unsigned> locksSent{};
    void release(bool resetModifiers = false);
    void refresh();
    unsigned virtualRefreshHz() const { return virtualDisplayHz(config.monitorHz); }
    Picture picture();
    void selectScreen(uint32_t id);
    void resizeDisplay(DisplayMode mode);
    void limitPicture(int edge);
    void fullQuality(bool enabled);
    void lowBandwidth(bool enabled);
    void setClipboardScope(ClipboardScope scope);
    void setClipboardEnabled(bool enabled) { setClipboardScope(enabled ? ClipboardScope::All : ClipboardScope::Off); }
    void pullClipboard();
    void copyFromMac();
    void pushClipboard(std::string text);
    void image(std::string png = {});
    void dropAt(Point position, Point frame);
    void macFilePath();
    void downloadFile(std::string path, std::wstring destination,
                      std::shared_ptr<ClipboardFiles> cache = {}, std::shared_ptr<FileReceipt> receipt = {},
                      std::stop_source stopOnInput = std::stop_source{std::nostopstate});
    void uploadFile(std::wstring source, std::string directory = "~/Downloads",
                    std::shared_ptr<const UploadPlan> plan = {}, std::shared_ptr<FileReceipt> receipt = {});
    FileProgress fileProgress();
    // A delayed clipboard read must still belong to its original target.
    uint32_t clipboardTarget() const { return targetRevision; }
    void cancelClipboardRequest();
    std::optional<ClipResult> takeClipboard();
    void stop();
    std::unique_ptr<CursorImage> takeCursor();
    ConnectionProgress connectionProgress();
    void framePublished();

    // Published by the first frame. Neither address changes during a session.
    const SocketAddresses* addresses() const { return updates ? connected.get() : nullptr; }
    bool done() const { return finished.load(); }
    Failure failure() const { return done() ? reason : Failure::None; }
    std::string detail() const { return done() ? message : ""; }

    Frames frames;
    std::atomic<uint64_t> updates{}, bytes{};
    std::atomic<uint64_t> rttUs{}, decodeUs{}, videoReceived{}, videoMissing{}, videoRecovered{}, keyRequests{};
    std::atomic<uint64_t> videoUnits{}, waitingSince{}, recoveryMs{}, updateMs{};
    std::atomic<uint32_t> pushIntervalUs{}, reorderWaitMs{};
    std::atomic<bool> slowUpdates{};
    std::atomic<bool> interrupted{};
    std::atomic<unsigned> interruptions{};
    std::atomic<int> encoding{-1};
    std::atomic<bool> appleClipboard{}, appleFiles{}, appleDrop{}, encrypted{}, preciseScroll{};
    bool silent() const { return muted || background; }
    std::atomic<bool> mediaActive{}, hardwareDecode{}, muted{}, background{}, soundError{};
    std::atomic<AudioState> audioOutput{AudioState::Waiting};
    std::atomic<uint64_t> audioFrames{};

private:
    class Connection;
    enum class Action { Move, Pointer, KeyDown, KeyRepeat, KeyUp, Character, Shortcut, LockScreen,
                        Release, Refresh, ClipOff, Pull, Copy, Push, ResizeDisplay,
                        Scroll, Mode, Suspend, SelectScreen, Limit, Quality, Bandwidth, Image, Drop, Path, Upload, Download };
    struct Command {
        Action action;
        bool allowedDuringPause() const {
            return action == Action::ClipOff || action == Action::Mode || action == Action::Suspend;
        }
        int code{};
        uint32_t symbol{};
        Point position{};
        std::string text{};
        uint32_t clipId{};
        std::wstring localPath{};
        std::shared_ptr<ClipboardFiles> cache{};
        std::shared_ptr<const UploadPlan> plan{};
        std::shared_ptr<FileReceipt> receipt{};
        std::stop_source stopOnInput{std::nostopstate};
        Point frame{};
        std::u32string followingCharacters{};
        uint32_t screenGeneration{};
    };
    std::optional<Command> takeQueuedTransfer();
    std::optional<Command> invalidateTransfer();
    void enqueue(Command command);
    void enter(Phase phase);
    void run();
    void communicate();

    Options config;
    std::function<void()> notify;
    std::mutex queueMutex;
    std::vector<Command> commands;
    Picture currentPicture;
    std::atomic<uint32_t> publishedGeneration{}, displayedGeneration{};
    std::unique_ptr<CursorImage> cursor;
    std::atomic<ClipboardScope> clipboardScope{ClipboardScope::Off};
    std::atomic<uint32_t> clipId{};
    std::atomic<uint32_t> targetRevision{};
    std::optional<uint32_t> clipboardRevision;
    std::optional<ClipResult> clipboard;
    FileProgress progress;
    ConnectionProgress timing;
    std::unique_ptr<SocketAddresses> connected;
    Wake wake;
    std::atomic<bool> stopping{}, finished{};
    Failure reason = Failure::None;
    std::string message;
    std::thread worker;
};

} // namespace fit
