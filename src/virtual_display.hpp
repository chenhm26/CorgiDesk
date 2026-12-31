#pragma once

#include "viewport.hpp"

namespace fit {

inline constexpr unsigned minimumVirtualHz = 60;

// Use the local monitor at connection time. Unknown rates and 59.94 Hz
// displays still request the 60 Hz baseline.
inline unsigned virtualDisplayHz(double monitorHz) {
    if (!(monitorHz >= minimumVirtualHz && monitorHz <= UINT16_MAX)) return minimumVirtualHz;
    return static_cast<unsigned>(std::round(monitorHz));
}

struct DisplayMode {
    Point pixels{}, logical{};
    bool operator==(const DisplayMode&) const = default;
    bool validRequest() const {
        if (logical.x < 320 || logical.y < 200 || pixels.x > 3840 || pixels.y > 2160 ||
            (logical.x | logical.y) & 1) return false;
        return pixels == logical || retina();
    }
    bool retina() const { return logical.x > 0 && pixels.x == 2LL * logical.x && pixels.y == 2LL * logical.y; }
};

enum class ResizeStatus { Stable, Pending, Adjusted, TimedOut };

// The viewport is in physical Windows pixels. At 150% and above, keep
// the desktop's logical size in DIPs and ask the Mac to render it at 2x.
inline std::optional<DisplayMode> matchDisplay(Point area, unsigned dpi, bool forceRetina) {
    if (area.x <= 0 || area.y <= 0 || !dpi) return {};
    int scale = forceRetina || dpi >= 144 ? 2 : 1;
    double ratio = std::min({scale == 2 ? 96.0 / dpi : 1.0,
                             (3840 / scale) / double(area.x), (2160 / scale) / double(area.y)});
    auto even = [ratio](int n) { return int(std::lround(n * ratio)) & ~1; };
    Point logical{even(area.x), even(area.y)};
    DisplayMode mode{{scale * logical.x, scale * logical.y}, logical};
    if (!mode.validRequest()) return {};
    return mode;
}

} // namespace fit
