#pragma once

#include "viewport.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace fit {

using Patches = std::vector<Box>;

// Reaching the upload limit need not make distant edits a full-screen copy.
// Keep each rectangle whole, grouping nearby origins into at most 48 areas.
inline void compactPatches(Patches& patches, Box next) {
    auto include = [](Box& a, const Box& b) {
        int right = std::max(a.x + a.width, b.x + b.width);
        int bottom = std::max(a.y + a.height, b.y + b.height);
        a.x = std::min(a.x, b.x);
        a.y = std::min(a.y, b.y);
        a.width = right - a.x;
        a.height = bottom - a.y;
    };
    Box bounds = next;
    for (const auto& p : patches) include(bounds, p);
    const auto area = int64_t(bounds.width) * bounds.height;
    // For small or dense changes, a single upload is still preferable.
    if (area <= 64 * 64) {
        patches.assign(1, bounds);
        return;
    }
    constexpr int columns = 8, rows = 6;
    std::array<Box, columns * rows> groups{};
    auto group = [&](const Box& p) {
        int x = (p.x - bounds.x) * columns / bounds.width;
        int y = (p.y - bounds.y) * rows / bounds.height;
        auto& cell = groups[y * columns + x];
        if (cell.width) include(cell, p);
        else cell = p;
    };
    for (const auto& p : patches) group(p);
    group(next);
    patches.clear();
    int64_t grouped = 0;
    for (const auto& p : groups) {
        if (!p.width) continue;
        patches.push_back(p);
        grouped += int64_t(p.width) * p.height;
    }
    if (grouped * 2 >= area) patches.assign(1, bounds);
}

// Bound the number of Direct2D uploads even if the UI misses several frames.
inline void addPatch(Patches& patches, Box r) {
    if (r.width <= 0 || r.height <= 0) return;
    // Merge a row of tiles, then merge completed rows. Only the fallback
    // at the upload limit can include gaps between rectangles.
    while (!patches.empty()) {
        const auto& last = patches.back();
        const int right = r.x + r.width, bottom = r.y + r.height;
        const int lastRight = last.x + last.width, lastBottom = last.y + last.height;
        if (last.x <= r.x && last.y <= r.y && lastRight >= right && lastBottom >= bottom) return;
        const bool covers = r.x <= last.x && r.y <= last.y && right >= lastRight && bottom >= lastBottom;
        const bool row = r.y == last.y && r.height == last.height && r.x <= lastRight && last.x <= right;
        const bool column = r.x == last.x && r.width == last.width && r.y <= lastBottom && last.y <= bottom;
        if (!covers && !row && !column) break;
        r.x = std::min(r.x, last.x);
        r.y = std::min(r.y, last.y);
        r.width = std::max(right, lastRight) - r.x;
        r.height = std::max(bottom, lastBottom) - r.y;
        patches.pop_back();
    }
    if (patches.size() < 96) {
        patches.push_back(r);
        return;
    }
    compactPatches(patches, r);
}

// The network worker publishes complete rectangles. The UI keeps a full copy
// so it can recreate its bitmap after losing the graphics device.
class Frames {
public:
    bool publish(int w, int h, const uint32_t* source, int stride, const Patches& changes,
                 DisplayKey display = {}, uint32_t generation = 0) {
        std::lock_guard lock(mutex);
        const bool wake = pending.empty();
        if (width != w || height != h || current != display) {
            // Construct contiguous frames directly from the decoded image.
            // Zero-filling a new 4K buffer first would write another 32 MiB.
            if (stride == w) pixels.assign(source, source + size_t(w) * h);
            else pixels.resize(size_t(w) * h);
            pending.assign(1, {0, 0, w, h});
            current = display;
            width = w;
            height = h;
            if (stride != w) copy(pending.front(), source, stride);
        } else {
            for (auto r : changes) {
                if (generation != screenGeneration || trimMargins(r, source, stride))
                    copy(r, source, stride);
                // Identical pixels can still complete a refresh or reconnection.
                addPatch(pending, r);
            }
        }
        screenGeneration = generation;
        return wake && !pending.empty();
    }

    enum ReadMode { Present, Snapshot };

    template<typename Upload>
    uint32_t read(Upload upload, ReadMode mode = Present) {
        return readDisplay([&](int w, int h, const uint32_t* data, const Patches& changes, DisplayKey) {
            upload(w, h, data, changes);
        }, mode);
    }

    // Metadata can advance before the next complete image. Pair the selection
    // with its pixels under this lock, including on a redirected window paint.
    template<typename Upload>
    uint32_t readDisplay(Upload upload, ReadMode mode = Present) {
        std::lock_guard lock(mutex);
        if (!width) return 0;
        upload(width, height, pixels.data(), pending, current);
        if (mode == Present) pending.clear();
        return screenGeneration;
    }

private:
    // A video frame or a large desktop rectangle can contain wide, static
    // margins. Compare only the columns outside the known changed interval.
    // Dense frames normally leave this loop after the first row.
    bool trimMargins(Box& r, const uint32_t* source, int stride) const {
        constexpr int block = 64;
        if (r.width < 4 * block || int64_t(r.width) * r.height < 512 * 512) return true;
        int left = r.width, right = 0;
        for (int y = r.y; y < r.y + r.height; ++y) {
            const auto* old = pixels.data() + y * width + r.x;
            const auto* next = source + y * stride + r.x;
            auto same = [&](int x, int count) {
                return std::memcmp(old + x, next + x, size_t(count) * sizeof(uint32_t)) == 0;
            };
            if (left && !same(0, left)) {
                int x = 0;
                while (x + block < left && same(x, block)) x += block;
                left = x;
            } else if (!right) {
                continue;
            }
            if (!right || (right < r.width && !same(right, r.width - right))) {
                int end = r.width;
                while (end - block > right && same(end - block, block)) end -= block;
                right = end;
            }
            if (!left && right == r.width) return true;
        }
        if (!right) return false;
        r.x += left;
        r.width = right - left;
        return true;
    }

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
    uint32_t screenGeneration{};
    int width{}, height{};
    std::vector<uint32_t> pixels;
    Patches pending;
};

} // namespace fit
