#include "theme.hpp"

namespace fit {

Palette windowPalette(bool dark) {
    return windowsPalette(dark);
}

UINT windowDpi(HWND window) {
    return GetDpiForWindow(window);
}

} // namespace fit
