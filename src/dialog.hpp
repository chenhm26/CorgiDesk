#pragma once

#include <windows.h>
#include <functional>
#include <string>

namespace fit {

class Canvas;
struct Palette;

// Synchronous Win32 modal. The caller owns the data and handles its specific
// actions. The frame owns sizing, theme, keyboard defaults and dismissal.
struct Dialog {
    enum Kind { About, Privacy, Clipboard, Send, Receive, Legacy, Clear, Guide, Target, Diagnostics, DeviceEditor, Sessions } kind;
    bool chinese;
    std::wstring title;
    std::wstring footer{};
    std::function<void(HWND)> initialize{};
    std::function<void(HWND)> applyTheme{};
    std::function<bool(HWND, int, int)> command{};
    bool invalidPath{};
    int selectedFolder{};
    int guidePage{};

    INT_PTR show(HWND owner);
    void drawGuide(Canvas& canvas, const Palette& ui) const;
};

} // namespace fit
