// Linked only to clipboard_fixture. Never change the desktop's DPI or theme.
#include "src/theme.hpp"

namespace fit {

Palette windowPalette(bool dark) {
    wchar_t name[16]{};
    if (GetEnvironmentVariableW(L"CORGIDESK_TEST_COLOR", name, 16) < 16) {
        const std::wstring_view color(name);
        if (color == L"black") return contrastPalette(0, 0xFFFFFF, 0x00FFFF, 0, 0x989898);
        if (color == L"white") return contrastPalette(0xFFFFFF, 0, 0x410D65, 0xFFFFFF, 0x646464);
        if (color == L"light" || color == L"dark") return dark ? darkTheme : lightTheme;
    }
    return windowsPalette(dark);
}

UINT windowDpi(HWND window) {
    wchar_t value[8]{};
    if (GetEnvironmentVariableW(L"CORGIDESK_TEST_DPI", value, 8) < 8) {
        const int dpi = _wtoi(value);
        if (dpi >= 96 && dpi <= 192) return UINT(dpi);
    }
    return GetDpiForWindow(window);
}

} // namespace fit
