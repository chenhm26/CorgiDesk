#pragma once

#include "canvas.hpp"

namespace fit {

// The same colors are used by Direct2D and by native Windows controls.
struct Palette {
    bool dark;
    Color surface, panel, raised, hover, pressed;
    Color ink, muted, disabled, separator, border, track;
    Color accent, primary, primaryHot, wash, selected;
    Color secure, warning, warningFill, danger, dangerFill, dangerBorder;
    Color letterbox;
    Color primaryInk{0xFFFFFF};
    bool highContrast{};
    bool operator==(const Palette&) const = default;
};

constexpr Palette lightTheme{
    .dark = false,
    .surface = 0xFFFFFF, .panel = 0xF5F8FD, .raised = 0xEFF3FA, .hover = 0xE6EDFA, .pressed = 0xD7E4FB,
    .ink = 0x182337, .muted = 0x596981, .disabled = 0x758299,
    .separator = 0xDEE5F0, .border = 0xC6D0E0, .track = 0xA6B3C8,
    .accent = 0x245FE0, .primary = 0x245FE0, .primaryHot = 0x1B55D4, .wash = 0xEBF2FF, .selected = 0xE2ECFF,
    .secure = 0x007661, .warning = 0x975109, .warningFill = 0xFFF1D8,
    .danger = 0xB72B39, .dangerFill = 0xFFF0F1, .dangerBorder = 0xF0BFC5,
    .letterbox = 0xE3E9F2
};
constexpr Palette darkTheme{
    .dark = true,
    .surface = 0x152033, .panel = 0x101929, .raised = 0x23324A, .hover = 0x2A3C57, .pressed = 0x354D70,
    .ink = 0xEDF3FC, .muted = 0xB1C1D9, .disabled = 0x8B9BB3,
    .separator = 0x2F405A, .border = 0x475C7A, .track = 0x576A85,
    .accent = 0x8AB7FF, .primary = 0x3069E4, .primaryHot = 0x3971EA, .wash = 0x203C64, .selected = 0x1E3B68,
    .secure = 0x69E0BE, .warning = 0xFFCA73, .warningFill = 0x503C22,
    .danger = 0xFFADB2, .dangerFill = 0x402936, .dangerBorder = 0x824654,
    .letterbox = 0x0D1422
};
constexpr Palette contrastPalette(Color page, Color ink, Color highlight, Color selectedText, Color disabled) {
    return {
        .dark = page < ink,
        .surface = page, .panel = page, .raised = page, .hover = page, .pressed = page,
        .ink = ink, .muted = ink, .disabled = disabled, .separator = ink, .border = ink, .track = ink,
        .accent = ink, .primary = highlight, .primaryHot = highlight, .wash = page, .selected = page,
        .secure = ink, .warning = ink, .warningFill = page, .danger = ink, .dangerFill = page, .dangerBorder = ink,
        .letterbox = page, .primaryInk = selectedText, .highContrast = true
    };
}

Palette windowsPalette(bool dark);
Palette windowPalette(bool dark);
UINT windowDpi(HWND window);

constexpr COLORREF nativeColor(Color color) {
    return RGB(color >> 16, color >> 8, color);
}

inline HBRUSH background(HDC dc, Color color) {
    SetBkColor(dc, nativeColor(color));
    SetDCBrushColor(dc, nativeColor(color));
    return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
}

} // namespace fit
