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
    .surface = 0xFFFFFF, .panel = 0xF5F5F7, .raised = 0xEBEBEF, .hover = 0xE6E6EB, .pressed = 0xDADAE1,
    .ink = 0x1D1D1F, .muted = 0x626269, .disabled = 0x787880,
    .separator = 0xDEDEE3, .border = 0xC9C9D0, .track = 0x96969F,
    .accent = 0x0064CE, .primary = 0x006ADB, .primaryHot = 0x005FC8, .wash = 0xEBF4FF, .selected = 0xDDEBFF,
    .secure = 0x27713E, .warning = 0x975109, .warningFill = 0xFFF1D8,
    .danger = 0xB72B39, .dangerFill = 0xFFF0F1, .dangerBorder = 0xF0BFC5,
    .letterbox = 0xE3E9F2
};
constexpr Palette darkTheme{
    .dark = true,
    .surface = 0x1C1C1E, .panel = 0x242426, .raised = 0x333336, .hover = 0x38383D, .pressed = 0x444448,
    .ink = 0xF5F5F7, .muted = 0xB9B9C1, .disabled = 0x92929B,
    .separator = 0x3D3D42, .border = 0x515158, .track = 0x77777F,
    .accent = 0x75B5FF, .primary = 0x006ADB, .primaryHot = 0x076DDC, .wash = 0x233854, .selected = 0x233F66,
    .secure = 0x9AD89D, .warning = 0xFFCA73, .warningFill = 0x503C22,
    .danger = 0xFFADB2, .dangerFill = 0x402936, .dangerBorder = 0x824654,
    .letterbox = 0x101012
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
