#pragma once

#include <windows.h>
#include <array>
#include <cstdint>

namespace fit {

// macOS Screen Sharing uses X11 keysyms for non-printable keys.
inline constexpr uint32_t commandKey = 0xffeb;

// Wire symbols. Apple's agent interprets Meta_L as Option.
inline constexpr std::array<std::array<uint32_t, 3>, 8> macShortcuts{{
    {commandKey, 0xff09}, {commandKey, ' '}, {0xffe7, commandKey, 0xff1b},
    {0xffc5}, {0xffc6}, {0xffc7}, {0xffc8},
    {0xffe4, 0xffbf} // Right Control + F2 focuses the menu bar without selecting anything.
}};

namespace shortcut {
// Entries before Fit also index the Mac wire chords.
enum Action : size_t {
    SwitchApps, Spotlight, ForceQuit, MacF8, MacF9, MacF10, MacF11, FocusMenuBar,
    Fit, Original, ViewOnly, Full, ExitFull, ZoomIn, ZoomOut, Pan,
    NewTab, NextTab, PreviousTab, CloseTab, FetchText, SendText, Copy, Paste, Count
};
static_assert(Fit == macShortcuts.size());
inline constexpr UINT wheelUp = 256, wheelDown = 257;
} // namespace shortcut

struct ShortcutKey {
    UINT key{}, modifiers{};
    bool operator==(const ShortcutKey&) const = default;
};

using ShortcutKeys = std::array<ShortcutKey, shortcut::Count>;
inline constexpr ShortcutKeys defaultShortcuts{{
    {}, {}, {}, {}, {}, {}, {}, {},
    {VK_F8}, {VK_F9}, {VK_F10}, {VK_F11}, {VK_ESCAPE},
    {shortcut::wheelUp, MOD_CONTROL}, {shortcut::wheelDown, MOD_CONTROL}, {VK_MBUTTON},
    {VK_F12}, {VK_TAB, MOD_CONTROL}, {VK_TAB, MOD_CONTROL | MOD_SHIFT}, {VK_F4, MOD_CONTROL},
    {VK_F6}, {VK_F7}, {'C', MOD_CONTROL}, {'V', MOD_CONTROL}
}};

inline UINT shortcutModifier(UINT key) {
    switch (key) {
    case VK_CONTROL: return MOD_CONTROL;
    case VK_SHIFT: return MOD_SHIFT;
    case VK_MENU: return MOD_ALT;
    default: return 0;
    }
}

inline UINT heldModifiers() {
    UINT flags = 0;
    for (UINT vk : {VK_CONTROL, VK_SHIFT, VK_MENU})
        if (GetKeyState(vk) < 0) flags |= shortcutModifier(vk);
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) flags |= MOD_WIN;
    return flags;
}

inline UINT mouseTrigger(UINT msg, WPARAM flags) {
    switch (msg) {
    case WM_LBUTTONDOWN: return VK_LBUTTON;
    case WM_RBUTTONDOWN: return VK_RBUTTON;
    case WM_MBUTTONDOWN: return VK_MBUTTON;
    case WM_XBUTTONDOWN: return HIWORD(flags) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
    case WM_MOUSEWHEEL: return short(HIWORD(flags)) > 0 ? shortcut::wheelUp : shortcut::wheelDown;
    default: return 0;
    }
}

inline UINT mouseModifiers(WPARAM flags) {
    return heldModifiers() | (flags & MK_CONTROL ? MOD_CONTROL : 0) | (flags & MK_SHIFT ? MOD_SHIFT : 0);
}

inline shortcut::Action findShortcut(const ShortcutKeys& keys, ShortcutKey trigger) {
    if (trigger.key)
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == trigger) return shortcut::Action(i);
    return shortcut::Count;
}

inline bool validShortcut(ShortcutKey trigger) {
    auto [key, mods] = trigger;
    if (mods & ~(MOD_CONTROL | MOD_ALT | MOD_SHIFT)) return false;
    if (key == VK_LBUTTON || key == VK_RBUTTON) return mods != 0;
    if ((mods & MOD_ALT) && (key == VK_F4 || key == VK_TAB || key == VK_ESCAPE)) return false;
    if ((mods & (MOD_CONTROL | MOD_ALT)) == (MOD_CONTROL | MOD_ALT) && key == VK_DELETE) return false;
    if (key == VK_ESCAPE && (mods & MOD_CONTROL)) return false;
    return (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') ||
           (key >= VK_F1 && key <= VK_F12) || (key >= VK_NUMPAD0 && key <= VK_DIVIDE) ||
           (key >= VK_SPACE && key <= VK_DOWN) || (key >= VK_OEM_1 && key <= VK_OEM_3) ||
           (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102 ||
           key == VK_BACK || key == VK_TAB || key == VK_RETURN || key == VK_ESCAPE ||
           key == VK_INSERT || key == VK_DELETE || key == VK_MBUTTON || key == VK_XBUTTON1 ||
           key == VK_XBUTTON2 || key == shortcut::wheelUp || key == shortcut::wheelDown;
}

enum class KeyConflict { None, Reserved, Duplicate };

inline KeyConflict checkShortcuts(const ShortcutKeys& keys) {
    for (size_t i = 0; i < keys.size(); ++i) {
        const auto key = keys[i];
        if (!key.key) continue;
        if (!validShortcut(key) || (i == shortcut::Pan && key.key >= shortcut::wheelUp))
            return KeyConflict::Reserved;
        if (findShortcut(keys, key) != i) return KeyConflict::Duplicate;
    }
    return KeyConflict::None;
}

inline uint32_t keysym(UINT key, LPARAM flags, bool macKeys, bool leftCtrlDown = false) {
    const bool extended = flags & (1 << 24);
    const auto scan = UINT((flags >> 16) & 0xff);
    if (key >= VK_F1 && key <= VK_F24) return 0xffbe + key - VK_F1;
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return 0xffb0 + key - VK_NUMPAD0;
    switch (key) {
    case VK_CONTROL: return extended ? 0xffe4 : (macKeys ? commandKey : 0xffe3);
    case VK_SHIFT: return scan == 0x36 ? 0xffe2 : 0xffe1;
    case VK_MENU: return extended ? 0xffea : 0xffe9;
    case VK_LWIN: return commandKey;
    case VK_RWIN: return 0xffec;
    case VK_BACK: return 0xff08;
    case VK_TAB: return 0xff09;
    case VK_RETURN: return extended ? 0xff8d : 0xff0d;
    case VK_PAUSE: return 0xff13;
    case VK_CAPITAL: return 0xffe5;
    case VK_ESCAPE: return 0xff1b;
    case VK_PRIOR: return 0xff55;
    case VK_NEXT: return 0xff56;
    case VK_END: return 0xff57;
    case VK_HOME: return 0xff50;
    case VK_LEFT: return 0xff51;
    case VK_UP: return 0xff52;
    case VK_RIGHT: return 0xff53;
    case VK_DOWN: return 0xff54;
    case VK_SNAPSHOT: return 0xff61;
    case VK_INSERT: return 0xff63;
    case VK_DELETE: return 0xffff;
    case VK_APPS: return 0xff67;
    case VK_NUMLOCK: return 0xff7f;
    case VK_SCROLL: return 0xff14;
    case VK_MULTIPLY: return 0xffaa;
    case VK_ADD: return 0xffab;
    case VK_SUBTRACT: return 0xffad;
    case VK_DECIMAL: return 0xffae;
    case VK_DIVIDE: return 0xffaf;
    }

    BYTE state[256]{};
    if (!GetKeyboardState(state)) return 0;
    // Command shortcuts honor an explicit Shift, independently of Caps Lock.
    if (macKeys && leftCtrlDown) state[VK_CAPITAL] = 0;
    state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_RCONTROL] = 0;
    state[VK_MENU] = state[VK_LMENU] = state[VK_RMENU] = 0;
    wchar_t text[4]{};
    int count = ToUnicode(key, scan, state, text, 4, 4);
    if (count != 1 || text[0] < 32) return 0;
    return text[0] <= 255 ? text[0] : 0x01000000u | text[0];
}

} // namespace fit
