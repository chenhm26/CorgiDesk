#include "window.hpp"

#include <mmsystem.h>
#include <algorithm>
#include <roapi.h>
#include <winstring.h>
#ifdef __MINGW32__
// The same duplicate boolean specialization as in update_feed.cpp.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.ui.viewmanagement.h>

namespace fit {

// Prefer the Windows text setting. A missing WinRT service must not prevent sign-in.
static float systemTextScale() {
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    double factor = 1;
    {
        HSTRING name{};
        HSTRING_HEADER header{};
        constexpr wchar_t type[] = L"Windows.UI.ViewManagement.UISettings";
        ComPtr<IInspectable> object;
        ComPtr<ABI::Windows::UI::ViewManagement::IUISettings2> settings;
        if (SUCCEEDED(WindowsCreateStringReference(type, UINT32(std::size(type) - 1), &header, &name)) &&
            SUCCEEDED(RoActivateInstance(name, &object)) && SUCCEEDED(object.As(&settings))) {
            if (FAILED(settings->get_TextScaleFactor(&factor))) factor = 1;
        }
    }
    RoUninitialize();
    return float(std::clamp(factor, 1., 2.25));
}

Palette windowsPalette(bool dark) {
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) ||
        !(contrast.dwFlags & HCF_HIGHCONTRASTON)) return dark ? darkTheme : lightTheme;
    auto color = [](int id) {
        COLORREF c = GetSysColor(id);
        return Color(RGB(GetBValue(c), GetGValue(c), GetRValue(c)));
    };
    return contrastPalette(color(COLOR_WINDOW), color(COLOR_WINDOWTEXT), color(COLOR_HIGHLIGHT),
                           color(COLOR_HIGHLIGHTTEXT), color(COLOR_GRAYTEXT));
}

void Window::updateAppearance() {
    const float factor = systemTextScale();
    if (factor != textScale) {
        textScale = factor;
        if (!viewing && width > 0) {
            positionHome();
            layoutFields();
        }
    }
    DWORD light = 1, size = sizeof(light);
    systemDark = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                              L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS && !light;
    if (themeMode > 2) themeMode = 0;
    const bool dark = themeMode == 0 ? systemDark : themeMode == 2;
    const auto palette = windowPalette(dark);
    if (ui != palette) {
        ui = palette;
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        if (auto popup = GetWindow(hwnd, GW_ENABLEDPOPUP); popup && popup != hwnd)
            PostMessageW(popup, refreshPalette, 0, 0);
    }
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    motion = enabled && !ui.highContrast;
    if (!motion) {
        movingUntil = hoverEnd = noticeEnd = deviceEntryEnd = 0;
        readOnlySwitch = {};
        displayMark = transportMark = qualityMark = permissionMark = {};
        selectedRow = tabPosition = transferFill = sideReveal = {};
        paintedPanel = 0;
        for (auto& icon : icons) icon = {};
    }
    tickMotion();
}

void Window::setTheme(UINT mode) {
    savePreference(L"Theme", mode);
    for (auto& w : workspace.windows) {
        if (!w->hwnd) continue;
        w->themeMode = mode;
        w->updateAppearance();
        w->redraw();
    }
}

void Window::appMenu(Id anchor) {
    auto menu = CreatePopupMenu();
    if (!menu) return;
    if (anchor == Help || anchor == SideHelp) {
        AppendMenuW(menu, MF_STRING, 511, tr(L"新手教程…", L"Setup guide…"));
        AppendMenuW(menu, MF_STRING, 514, tr(L"出门前检查…", L"Before leaving…"));
        AppendMenuW(menu, MF_STRING, 515, tr(L"黑屏或无法操作…", L"Blank screen or no control…"));
        AppendMenuW(menu, MF_STRING, 512, tr(L"隐私说明…", L"Privacy…"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 513, tr(L"关于 CorgiDesk…", L"About CorgiDesk…"));
    } else if (anchor == Settings || anchor == SideApp) {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0,
                    ui.highContrast ? tr(L"正在使用系统高对比度", L"System high contrast is active") : tr(L"主题", L"Theme"));
        AppendMenuW(menu, MF_STRING, 501, systemDark ? tr(L"跟随系统（深色）", L"System (dark)") :
                                                     tr(L"跟随系统（浅色）", L"System (light)"));
        AppendMenuW(menu, MF_STRING, 502, tr(L"浅色", L"Light"));
        AppendMenuW(menu, MF_STRING, 503, tr(L"深色", L"Dark"));
        CheckMenuRadioItem(menu, 501, 503, themeMode + 501, MF_BYCOMMAND);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (chimes ? MF_CHECKED : 0), 507, tr(L"连接提示音", L"Connection chimes"));
        AppendMenuW(menu, MF_STRING | (preferHardwareDecode ? MF_CHECKED : 0), 516,
                    tr(L"H.264 优先硬解（新连接）", L"Prefer H.264 hardware decoding (new sessions)"));
        AppendMenuW(menu, MF_STRING | (askLockOnLeave ? MF_CHECKED : 0), 517,
                    tr(L"断开前询问锁屏（新控制会话）", L"Ask to lock before leaving (new control sessions)"));
        AppendMenuW(menu, MF_STRING, 87, tr(L"版本更新…", L"Updates…"));
    }
    if (anchor == Language || anchor == SideApp) {
        if (anchor == SideApp) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, tr(L"界面语言 · 本次运行", L"Language · Until exit"));
        AppendMenuW(menu, MF_STRING, 508, tr(L"跟随系统", L"System language"));
        AppendMenuW(menu, MF_STRING, 509, L"简体中文");
        AppendMenuW(menu, MF_STRING, 510, L"English");
        CheckMenuRadioItem(menu, 508, 510, workspace.languageMode + 508, MF_BYCOMMAND);
    }
    auto choice = trackMenu(menu, anchor);
    if (sideOpen && (choice == 87 || (choice >= 511 && choice <= 515))) setSidebar(false);
    applySetting(choice);
}

void Window::applySetting(int choice) {
    if (choice >= 501 && choice <= 503) setTheme(choice - 501);
    else if (choice == 507) toggleChimes();
    else if (choice == 516 || choice == 517) {
        const bool decoder = choice == 516;
        const bool enabled = !(decoder ? preferHardwareDecode : askLockOnLeave);
        savePreference(decoder ? L"HardwareDecode" : L"AskLockOnLeave", enabled);
        for (auto& w : workspace.windows) {
            if (decoder) w->preferHardwareDecode = enabled;
            else w->askLockOnLeave = enabled;
            w->redraw();
        }
    } else if (choice >= 508 && choice <= 510) {
        workspace.languageMode = choice - 508;
        for (auto& w : workspace.windows) {
            if (!w->hwnd) continue;
            w->chinese = choice == 508 ? PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE : choice == 509;
            w->nameFields();
            if (w->viewing) w->updateSystemMenu();
            w->layoutFields();
            w->redraw();
        }
    } else if (choice == 511) showGuide();
    else if (choice == 514) departureCheck();
    else if (choice == 515) troubleshoot();
    else if (choice == 512 || choice == 513) showNotice(choice == 513);
    else if (choice == 87) showUpdates();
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

float Window::follow(MotionValue& value, float target, uint64_t duration) {
    value.move(target, frameTime, motion ? duration : 0);
    if (value.end > frameTime) animateUntil(value.end);
    return value.at(frameTime);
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
    for (auto& w : workspace.windows) {
        w->chimes = chimes;
        w->redraw();
    }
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
