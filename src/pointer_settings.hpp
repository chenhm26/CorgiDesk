#pragma once

#include "viewport.hpp"

namespace fit {

struct PointerSettings {
    // Signed half-steps. A negative setting reverses both axes for this device.
    static constexpr int speeds[]{1, 2, 3, 4, 6};
    static int checked(int setting) {
        for (int speed : speeds)
            if (speed == setting || -speed == setting) return setting;
        return 2;
    }
    int mouse = 2, touchpad = 2;
    bool scaleCursor = true;
};

struct ScrollAccumulator {
    int pending[2][2]{};

    int take(int delta, bool horizontal, bool touchpad, bool precise, const PointerSettings& settings) {
        // One Windows notch (120) is 40 Apple pixel units or one legacy button press.
        auto& remainder = pending[touchpad][horizontal];
        remainder += delta * (touchpad ? settings.touchpad : settings.mouse) * (precise ? 40 : 1);
        const auto distance = remainder / 240;
        remainder %= 240;
        return distance;
    }
};

struct CursorMetrics {
    Point size, hotspot;
};

inline CursorMetrics cursorMetrics(Point size, Point hotspot, float dpiScale) {
    // Match the maximum cursor extent accepted by the decoder, retaining aspect ratio.
    auto factor = std::min(std::max(1.f, dpiScale), 256.f / std::max(size.x, size.y));
    auto scaled = [=](int value) { return int(std::lround(value * factor)); };
    Point target{scaled(size.x), scaled(size.y)};
    return {target, {std::clamp(scaled(hotspot.x), 0, target.x - 1),
                     std::clamp(scaled(hotspot.y), 0, target.y - 1)}};
}

} // namespace fit
