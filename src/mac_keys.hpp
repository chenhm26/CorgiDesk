#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fit {

// macOS Screen Sharing uses X11 keysyms for non-printable keys.
inline constexpr uint32_t commandKey = 0xffeb;

// Wire symbols. Apple's agent interprets Meta_L as Option.
inline constexpr std::array<std::array<uint32_t, 3>, 10> macShortcuts{{
    {commandKey, 0xff09}, {commandKey, ' '}, {0xffe7, commandKey, 0xff1b},
    {0xffc5}, {0xffc6}, {0xffc7}, {0xffc8},
    {0xffe4, 0xffbf}, // Right Control + F2 focuses the menu bar without selecting anything.
    {0xffe4, 0xff51}, {0xffe4, 0xff53} // Control + Left/Right switch Mac Spaces.
}};
inline constexpr size_t previousSpaceChord = 8, nextSpaceChord = 9;

namespace shortcut {
// Entries before Fit also index the Mac wire chords.
enum Action : size_t {
    SwitchApps, Spotlight, ForceQuit, MacF8, MacF9, MacF10, MacF11, FocusMenuBar,
    Fit, Original, ViewOnly, Full, ExitFull, ZoomIn, ZoomOut, Pan,
    NewTab, NextTab, PreviousTab, CloseTab, FetchText, SendText, Copy, Paste, Count
};
static_assert(Fit == previousSpaceChord && nextSpaceChord + 1 == macShortcuts.size());
} // namespace shortcut

} // namespace fit
