#pragma once

#include "endpoint.hpp"
#include "cliptext.hpp"
#include "file_progress.hpp"
#include "frames.hpp"
#include "viewport.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <stop_token>
#include <thread>

namespace fit {

enum class Profile { Balanced, Bandwidth, Local };
enum class Failure { None, Dns, Connect, Timeout, Auth, Method, Size, Protocol, Closed,
                     AppleRequired, AppleSession, EncryptionRequired, Media, RemoteEnded };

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

struct Options {
    Endpoint endpoint;
    std::string username;
    std::string password;
    Profile profile = Profile::Balanced;
    bool advertiseClipboard{}; // Protocol support only. Transfers require setClipboardEnabled().
    bool viewOnly{};
    bool highPerformance{};
};

struct CursorImage {
    Point size, hotspot;
    std::vector<uint8_t> rgba;
};

struct Picture {
    struct Screen { uint32_t id; Point pixels; bool main; };
    std::vector<Screen> screens;
    uint32_t selected{}; // 0 = combined
    int limit = -1; // profile default, 0 = native, positive = longest edge
    Profile profile = Profile::Balanced;
    bool available{}, canSelect{}, canScale{}, lossless{};
};

struct SocketAddresses;
class ClipboardFiles;
struct UploadPlan;

class Session {
public:
    Session(Options options, std::function<void()> notify);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    void pointer(Point position, int buttons, bool movement = false, unsigned clicks = 0);
    void scroll(Point position, int dx, int dy);
    void viewOnly(bool enabled);
    void suspend(bool paused);
    void key(int id, uint32_t symbol, bool down, bool repeat = false);
    void character(uint32_t codepoint);
    void shortcut(size_t index);
    void openAppleMenu();
    void lockScreen();
    std::atomic<unsigned> locksSent{};
    void release();
    void refresh();
    Picture picture();
    void selectScreen(uint32_t id);
    void limitPicture(int edge);
    void fullQuality(bool enabled);
    void lowBandwidth(bool enabled);
    void setClipboardEnabled(bool enabled);
    void pullClipboard();
    void copyFromMac();
    void pushClipboard(std::string text);
    void image(std::string png = {});
    void macFilePath();
    void downloadFile(std::string path, std::wstring destination,
                      std::shared_ptr<ClipboardFiles> cache = {}, std::shared_ptr<FileReceipt> receipt = {},
                      std::stop_source stopOnInput = std::stop_source{std::nostopstate});
    void uploadFile(std::wstring source, std::string directory = "~/Downloads",
                    std::shared_ptr<const UploadPlan> plan = {}, std::shared_ptr<FileReceipt> receipt = {});
    FileProgress fileProgress();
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
    std::atomic<bool> interrupted{};
    std::atomic<unsigned> interruptions{};
    std::atomic<int> encoding{-1};
    std::atomic<bool> appleClipboard{}, appleFiles{}, encrypted{}, preciseScroll{};
    bool silent() const { return muted || background; }
    std::atomic<bool> mediaActive{}, muted{}, background{}, soundError{};
    std::atomic<uint64_t> audioFrames{};

private:
    class Connection;
    enum class Action { Move, Pointer, KeyDown, KeyRepeat, KeyUp, Character, Shortcut, LockScreen,
                        Release, Refresh, ClipOff, Pull, Copy, Push,
                        Scroll, Mode, Suspend, SelectScreen, Limit, Quality, Bandwidth, Image, Path, Upload, Download };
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
    };
    void enqueue(Command command);
    void enter(Phase phase);
    void run();
    void communicate();

    Options config;
    std::function<void()> notify;
    std::mutex queueMutex;
    std::vector<Command> commands;
    Picture currentPicture;
    std::unique_ptr<CursorImage> cursor;
    std::atomic<bool> clipboardEnabled{};
    std::atomic<uint32_t> clipId{};
    std::optional<ClipResult> clipboard;
    FileProgress progress;
    ConnectionProgress timing;
    std::unique_ptr<SocketAddresses> connected;
    void* wake{};
    std::atomic<bool> stopping{}, finished{};
    Failure reason = Failure::None;
    std::string message;
    std::thread worker;
};

} // namespace fit
