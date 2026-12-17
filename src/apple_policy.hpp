#pragma once

#include <algorithm>
#include <cstdint>

namespace fit::apple {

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
