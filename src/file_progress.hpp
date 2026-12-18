#pragma once
#include <cstdint>
#include <cstddef>
#include <atomic>
#include <string>

namespace fit {

// The worker can finish before the UI processes the notification (e.g. on
// disconnect). Publish the final name or remaining staging path before stage.
struct FileReceipt {
    enum Stage { Pending, Sent, Complete, Residue };
    std::atomic<Stage> stage{Pending};
    std::wstring name;
};

struct FileProgress {
    uint64_t bytes{}, total{};
    bool ready{};
    size_t items{}, itemCount{};
    std::wstring currentName{};
};

// The viewer samples the worker once a second. Repainting or seeing the same
// byte count again must not keep a stalled transfer alive.
class FileMeter {
public:
    explicit FileMeter(uint64_t now = 0) : start(now), activity(now) {}

    void update(FileProgress next, uint64_t now) {
        if (!next.ready || (progress.ready && next.bytes <= progress.bytes && next.items <= progress.items)) return;
        progress = next;
        activity = now;
    }
    uint64_t deadline() const { return activity + 180000; }
    uint64_t rate(uint64_t now) const {
        if (now <= start || now - activity >= 3000) return 0;
        return progress.bytes * 1000 / (now - start);
    }
    uint64_t remaining(uint64_t now) const {
        auto speed = rate(now);
        return speed ? (progress.total - progress.bytes + speed - 1) / speed : 0;
    }

    FileProgress progress;

private:
    uint64_t start, activity;
};

} // namespace fit
