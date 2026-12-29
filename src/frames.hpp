#pragma once

#include "viewport.hpp"
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace fit {

using Patches = std::vector<Box>;

// Bound the number of Direct2D uploads even if the UI misses several frames.
inline void addPatch(Patches& patches, Box r) {
    if (!patches.empty()) {
        auto& last = patches.back();
        if (last.contains(r.x, r.y) && last.contains(r.x + r.width - 1, r.y + r.height - 1))
            return;
        if (last.x == r.x && last.width == r.width && last.y + last.height == r.y) {
            last.height += r.height;
            return;
        }
    }
    if (patches.size() < 96) {
        patches.push_back(r);
        return;
    }
    for (auto& p : patches) {
        int right = std::max(r.x + r.width, p.x + p.width);
        int bottom = std::max(r.y + r.height, p.y + p.height);
        r.x = std::min(r.x, p.x);
        r.y = std::min(r.y, p.y);
        r.width = right - r.x;
        r.height = bottom - r.y;
    }
    patches.assign(1, r);
}

// The network worker publishes complete rectangles. The UI keeps a full copy
// so it can recreate its bitmap after losing the graphics device.
class Frames {
public:
    bool publish(int w, int h, const uint32_t* source, int stride, const Patches& changes, DisplayKey display = {}) {
        std::lock_guard lock(mutex);
        const bool wake = pending.empty();
        if (width != w || height != h || current != display) {
            current = display;
            width = w;
            height = h;
            pixels.resize(size_t(w) * h);
            pending.assign(1, {0, 0, w, h});
            copy(pending.front(), source, stride);
        } else {
            for (auto& r : changes) {
                copy(r, source, stride);
                addPatch(pending, r);
            }
        }
        return wake && !pending.empty();
    }

    enum ReadMode { Present, Snapshot };

    template<typename Upload>
    void read(Upload upload, ReadMode mode = Present) {
        readDisplay([&](int w, int h, const uint32_t* data, const Patches& changes, DisplayKey) {
            upload(w, h, data, changes);
        }, mode);
    }

    // Metadata can advance before the next complete image. Pair the selection
    // with its pixels under this lock, including on a redirected window paint.
    template<typename Upload>
    void readDisplay(Upload upload, ReadMode mode = Present) {
        std::lock_guard lock(mutex);
        if (!width) return;
        upload(width, height, pixels.data(), pending, current);
        if (mode == Present) pending.clear();
    }

private:
    void copy(const Box& r, const uint32_t* source, int stride) {
        if (r.width == width && stride == width) {
            auto offset = r.y * width;
            std::memcpy(pixels.data() + offset, source + offset, size_t(r.width) * r.height * 4);
            return;
        }
        for (int y = r.y; y < r.y + r.height; ++y)
            std::memcpy(pixels.data() + y * width + r.x, source + y * stride + r.x, size_t(r.width) * 4);
    }

    std::mutex mutex;
    DisplayKey current;
    int width{}, height{};
    std::vector<uint32_t> pixels;
    Patches pending;
};

} // namespace fit
