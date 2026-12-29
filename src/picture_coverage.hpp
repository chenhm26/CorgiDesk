#pragma once

#include "viewport.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace fit {

// Only decoded, in-bounds rectangles count towards the first usable picture.
// Track 64 pixels at a time. Overlaps can never fill a gap elsewhere.
class PictureCoverage {
public:
    explicit PictureCoverage(Point size) : size(size), stride((size.x + 63) / 64) {}

    bool include(Box r) {
        if (r.width == size.x && r.height == size.y) return true;
        if (!r.width || !r.height) return false;
        if (covered.empty()) covered.resize(stride * size.y);

        const int end = r.x + r.width;
        const int first = r.x / 64, last = (end - 1) / 64;
        const uint64_t left = UINT64_MAX << (r.x % 64);
        // Include padding in the final word only when we reach the right edge.
        const uint64_t right = end == size.x ? UINT64_MAX : UINT64_MAX >> (63 - (end - 1) % 64);
        for (int y = r.y; y < r.y + r.height; ++y) {
            auto row = covered.data() + y * stride;
            if (first == last) {
                row[first] |= left & right;
            } else {
                row[first] |= left;
                std::fill(row + first + 1, row + last, UINT64_MAX);
                row[last] |= right;
            }
        }
        while (next < covered.size() && covered[next] == UINT64_MAX) ++next;
        return next == covered.size();
    }

private:
    Point size;
    size_t stride;
    std::vector<uint64_t> covered;
    size_t next{};
};

} // namespace fit
