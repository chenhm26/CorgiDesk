#pragma once

#include <windows.h>
#include <cstdint>

namespace fit {

// macOS Screen Sharing uses X11 keysyms for non-printable keys.
inline constexpr uint32_t commandKey = 0xffeb;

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
