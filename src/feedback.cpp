#include "window.hpp"

#include <mmsystem.h>

namespace fit {

void Window::updateAppearance() {
    DWORD light = 1, size = sizeof(light);
    systemDark = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                              L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS && !light;
    if (themeMode > 2) themeMode = 0;
    const bool dark = themeMode == 0 ? systemDark : themeMode == 2;
    if (ui.dark != dark) {
        ui = dark ? darkTheme : lightTheme;
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        if (auto popup = GetWindow(hwnd, GW_ENABLEDPOPUP); popup && popup != hwnd)
            PostMessageW(popup, refreshPalette, 0, 0);
    }
    BOOL enabled = TRUE;
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    if (motionMode > 2) motionMode = 0;
    systemMotion = enabled && !(contrast.dwFlags & HCF_HIGHCONTRASTON);
    motion = motionMode == 0 ? systemMotion : motionMode == 1;
    if (!motion) {
        movingUntil = hoverEnd = noticeEnd = 0;
        for (auto& slide : switches) slide = {};
        for (auto& icon : icons) icon = {};
    }
    tickMotion();
}

void Window::setAppearance(Id id, UINT mode) {
    if (id == Theme) themeMode = mode;
    else motionMode = mode;
    savePreference(id == Theme ? L"Theme" : L"Motion", mode);
    updateAppearance();
}

void Window::appearanceMenu(Id id) {
    auto menu = CreatePopupMenu();
    if (!menu) return;
    if (id == Theme) {
        AppendMenuW(menu, MF_STRING, 1, systemDark ? tr(L"跟随系统（深色）", L"Use system setting (dark)")
                                                  : tr(L"跟随系统（浅色）", L"Use system setting (light)"));
        AppendMenuW(menu, MF_STRING, 2, tr(L"浅色", L"Light"));
        AppendMenuW(menu, MF_STRING, 3, tr(L"深色", L"Dark"));
    } else {
        AppendMenuW(menu, MF_STRING, 1, systemMotion ? tr(L"跟随系统（开）", L"Use system setting (on)")
                                                    : tr(L"跟随系统（关）", L"Use system setting (off)"));
        AppendMenuW(menu, MF_STRING, 2, tr(L"开启动效", L"Motion on"));
        AppendMenuW(menu, MF_STRING, 3, tr(L"关闭动效", L"Motion off"));
    }
    CheckMenuRadioItem(menu, 1, 3, (id == Theme ? themeMode : motionMode) + 1, MF_BYCOMMAND);
    int choice = trackMenu(menu, id);
    if (choice >= 1 && choice <= 3) setAppearance(id, choice - 1);
}

void Window::tickMotion() {
    if (!motion || IsIconic(hwnd)) KillTimer(hwnd, motionTimer);
    else if (GetTickCount64() < movingUntil) SetTimer(hwnd, motionTimer, 16, nullptr);
    else if (session && !viewing) SetTimer(hwnd, motionTimer, 33, nullptr);
    else KillTimer(hwnd, motionTimer);
    redraw();
}

void Window::animateUntil(uint64_t end) {
    if (!motion || end <= movingUntil) return;
    movingUntil = end;
    tickMotion();
}

void Window::playIcon(Id id) {
    if (!motion || id == Empty) return;
    icons[id].play(GetTickCount64());
    animateUntil(icons[id].until());
}

float Window::iconAmount(Id id, bool active, bool down) {
    if (!motion) return 0;
    auto& icon = icons[id];
    bool hot = active || hover == id || (focus == id && GetFocus() == hwnd);
    icon.move(down || pressed == id ? -1.f : hot ? 1.f : 0.f, frameTime);
    if (icon.until() > frameTime) animateUntil(icon.until());
    return icon.at(frameTime);
}

void Window::drawBrand(Rect bounds) {
    canvas.icon(bounds, iconAmount(Brand), -6, [&] { canvas.drawAppIcon(bounds); });
}

void Window::slideSwitch(int row, bool before) {
    if (!motion) return;
    switches[row].start(before, GetTickCount64());
    animateUntil(switches[row].end);
}

void Window::playChime(bool connected) const {
    if (!chimes) return;
    // Two short, original tones. Remote Mac audio uses a separate waveOut stream.
    if (!PlaySoundW(MAKEINTRESOURCEW(connected ? 41 : 42), GetModuleHandleW(nullptr),
                    SND_RESOURCE | SND_ASYNC | SND_NODEFAULT))
        OutputDebugStringW(L"CorgiDesk could not play the connection chime.\n");
}

void Window::toggleChimes() {
    chimes = !chimes;
    if (!chimes) PlaySoundW(nullptr, nullptr, 0);
    savePreference(L"Chimes", chimes);
    redraw();
}

void Window::savePreference(const wchar_t* key, int value) {
    if (preferences.empty() || !WritePrivateProfileStringW(L"Interface", key,
                                                           std::to_wstring(value).c_str(), preferences.c_str())) {
        auto problem = tr(L"设置仅本次生效，无法写入本机。",
                          L"Setting changed for this session only. Unable to save it on this PC.");
        if (viewing) clipNotice(problem);
        else error = problem;
    }
}

} // namespace fit
