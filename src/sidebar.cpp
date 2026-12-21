#include "window.hpp"

#include <algorithm>
#include <cmath>

namespace fit {
namespace {
constexpr int sideHeader = 68;
constexpr int resolutionLimits[]{-1, 0, 1280, 960, 800};
}

int Window::panelWidth() const {
    if (!sideOpen || !viewing) return 0;
    return std::min(width, std::clamp(int(std::lround(width * 0.28)), px(300), px(380)));
}

void Window::setSidebar(bool open) {
    if (!viewing || open == sideOpen) return;
    resetInput();
    sideOpen = open;
    sideFocus = open ? SideClose : Empty;
    sideScroll = sideWheel = 0;
    if (open && fullscreen) revealBar = true;
    buttons.clear();
    sideItems.clear();
    setSize(width, height);
    if (open) layoutSidebar();
    SetFocus(hwnd);
}

// Build the visible controls and the keyboard order from the same capability snapshot.
void Window::layoutSidebar() {
    sideItems.clear();
    int y = 0;
    auto section = [&](const wchar_t* title) {
        if (y) y += 15;
        sideItems.push_back({Empty, title, {}, {}, y, 35, false});
        y += 35;
    };
    auto row = [&](Id id, const wchar_t* name, std::wstring value = {}, const wchar_t* note = L"", bool enabled = true) {
        int h = *note ? 56 : 36;
        sideItems.push_back({id, name, std::move(value), note, y, h, enabled});
        y += h;
    };

    const auto p = session->picture();
    const bool paused = inputPaused();
    const bool shared = clip.enabled && !readOnly;
    const auto off = tr(L"已关", L"Off");
    const auto on = tr(L"已开", L"On");
    const auto unavailable = tr(L"不支持", L"Unavailable");
    const auto pausedText = tr(L"已暂停", L"Paused");
    section(tr(L"控制与共享", L"Control and sharing"));
    row(ViewOnly, tr(L"只读模式", L"View only"), readOnly ? on : off, L"", !paused);
    const auto sharingHint = paused ? tr(L"连接不稳定，操作已暂停", L"Connection unstable. Input paused.") :
        readOnly ? tr(L"只读时不能使用键鼠或传输", L"View only blocks input and transfers.") :
        !clip.available ? tr(L"此连接不支持共享", L"Sharing unavailable in this session.") :
        !session->appleFiles ? tr(L"此连接仅支持文字和图片", L"Text and images only on this Mac.") :
        shared ? tr(L"仅当前连接可传输文字、图片和文件", L"Text, images and files in this session.") :
                 tr(L"开启后可传输文字、图片和文件", L"Share text, images and files.");
    row(SideSharing, tr(L"剪贴板与文件", L"Clipboard and files"), shared ? on : off, sharingHint, !paused);

    section(tr(L"画面", L"Display"));
    auto zoom = view.fit() ? std::wstring(tr(L"适应窗口", L"Fit to window")) :
        std::to_wstring(std::lround(view.scale() * 100)) + L"%";
    row(SideZoom, tr(L"本地缩放", L"Local zoom"), zoom);
    if (session->mediaActive) {
        row(SideAudio, tr(L"Mac 声音", L"Mac audio"), session->muted ? tr(L"静音", L"Muted") : tr(L"播放", L"On"),
            session->soundError ? tr(L"请检查 WebView2 和播放设备", L"Check WebView2 and audio output.") : L"", !paused);
    } else {
        const auto quality = p.lossless ? tr(L"无损", L"Lossless") : tr(L"自动", L"Auto");
        row(SideQuality, tr(L"远端画质", L"Remote quality"), p.available ? quality : unavailable,
            p.canScale && p.profile == Profile::Bandwidth ?
                tr(L"省流量 · 本次上传最高约 4 Mb/s", L"Uploads limited to ~4 Mb/s.") : L"", p.available && !paused);
        std::wstring limit = p.limit < 0 ? tr(L"自动", L"Auto") : p.limit ? std::to_wstring(p.limit) + L" px" : tr(L"原始", L"Native");
        row(SideResolution, tr(L"传输分辨率", L"Resolution"), p.canScale ? limit : unavailable,
            p.canScale ? L"" : tr(L"此连接不支持远端缩放", L"Remote scaling is not supported."), p.canScale && !paused);
    }
    if (p.canSelect && p.screens.size() > 1) {
        std::wstring screen = tr(L"全部", L"All");
        for (size_t i = 0; i < p.screens.size(); ++i)
            if (p.screens[i].id == p.selected) screen = std::to_wstring(i + 1);
        row(SideDisplays, tr(L"显示器", L"Displays"), screen, L"", !paused);
    }
    row(Refresh, tr(L"刷新画面", L"Refresh screen"), {}, L"", !paused);
    section(tr(L"输入", L"Input"));
    if (!highPerformance)
        row(SideIme, tr(L"输入法", L"Input method"), windowsIme ? L"Windows" : L"Mac", L"", !paused && !readOnly);
    row(SideShortcuts, tr(L"快捷键", L"Shortcuts"), tr(L"本次运行", L"Until exit"));
    auto noInput = paused ? pausedText : readOnly ? tr(L"只读", L"View only") : !session->encrypted ? unavailable : L"";
    row(SideText, tr(L"发送一段文字…", L"Send text…"),
        *noInput ? noInput : !clip.available ? unavailable : shared ? L"" : tr(L"需开启共享", L"Enable sharing"),
        L"", !*noInput && shared && clip.available);
    row(SideRemote, tr(L"远程操作", L"Remote actions"), noInput, L"", !*noInput);
    y += 16;
    row(SideApp, tr(L"应用设置", L"App settings"), tr(L"所有窗口", L"All windows"));
    row(SideHelp, tr(L"帮助", L"Help"));

    sideLimit = std::max(0, y + 12 + sideHeader - int((height - toolsBottom()) / scale));
    sideScroll = std::clamp(sideScroll, 0, sideLimit);
    if (sideFocus != Empty && sideFocus != SideClose && std::ranges::find(sideItems, sideFocus, &SideItem::id) == sideItems.end())
        sideFocus = SideClose;
}

void Window::scrollSidebar(int offset) {
    int next = std::clamp(offset, 0, sideLimit);
    if (next == sideScroll) return;
    sideScroll = next;
    hover = Empty;
    showTip = false;
    redraw();
}

void Window::drawSidebar() {
    layoutSidebar();
    const float left = visibleWidth() / scale, topY = toolsBottom() / scale;
    const float w = panelWidth() / scale, bottom = height / scale;
    const float edge = left + w - 20, x = left + 20;
    const float body = topY + sideHeader, room = bottom - body;
    auto& c = canvas;
    c.fill(box(left, topY, w, bottom - topY), ui.surface);
    c.line(left, topY, left, bottom, ui.separator);
    c.label(tr(L"会话设置", L"Session settings"), box(x, topY + 10, w - 70, 26), 18, ui.ink, true);
    auto name = sessionAlias.empty() ? host : sessionAlias;
    if (sharesEndpoint()) name = sessionUser + L" · " + name;
    auto scope = tr(L" · 仅本次连接", L" · This session");
    float suffix = c.textWidth(scope, 13) + 1;
    float n = std::min(w - suffix - 40, c.textWidth(name, 13) + 1);
    c.label(name, box(x, topY + 36, n, 23), 13, ui.muted);
    c.label(scope, box(x + n, topY + 36, suffix, 23), 13, ui.muted);
    auto mark = [&](Id id, Rect rect) {
        if (pressed == id || hover == id) c.fill(rect, pressed == id ? ui.pressed : ui.hover, 7);
        if ((sideFocus == id && GetFocus() == hwnd) || (ui.highContrast && hover == id)) c.outline(rect, ui.accent, 7, 2);
        rect.top = std::max(rect.top, id == SideClose ? topY : body);
        rect.bottom = std::min(rect.bottom, bottom);
        buttons.push_back({id, rect});
    };
    auto close = box(edge - 22, topY + 7, 32, 32);
    mark(SideClose, close);
    c.symbol(L'\uE8BB', close, 13, ui.ink);
    if (room <= 0) return;
    c.pushClip(box(left, body, w, room));
    for (const auto& item : sideItems) {
        auto id = item.id;
        float y = body + item.y - sideScroll;
        if (y + item.height <= body || y - 10 >= bottom) continue;
        if (id == SideApp || (id == Empty && item.y))
            c.line(x, y - 8, edge, y - 8, ui.border);
        if (id == Empty) {
            c.label(item.label, box(x, y, w - 40, item.height), 16, ui.ink, true);
            continue;
        }
        if (y >= bottom) continue;
        auto rect = box(left + 10, y + 1, w - 20, item.height - 2);
        if (item.enabled) mark(id, rect);
        else if (sideFocus == id) c.outline(rect, ui.muted, 7, 2);
        Color color = !item.enabled ? ui.muted : id == SideApp || id == SideHelp ? ui.accent : ui.ink;
        float labelX = x;
        if (id == SideApp || id == SideHelp) {
            c.symbol(id == SideApp ? L'\uE713' : L'\uE897', box(x, y, 16, 36), 15, color);
            labelX += 24;
        }
        if (id == ViewOnly) {
            auto track = box(edge - 40, y + 8, 40, 20);
            float fraction = readOnlySwitch.at(readOnly, frameTime);
            c.fill(track, blend(ui.track, ui.primary, fraction), 10);
            c.dot(track.left + 10 + 20 * fraction, y + 18, 7.5f, ui.highContrast && !readOnly ? ui.surface : ui.primaryInk);
        } else if (item.enabled) {
            const bool popup = id == SideZoom || id == SideQuality || id == SideResolution || id == SideAudio ||
                id == SideDisplays || id == SideIme || id == SideRemote || id == SideApp || id == SideHelp;
            auto icon = id == Refresh ? L'\uE72C' : popup ? L'\uE70D' : L'\uE76C';
            c.symbol(icon, box(edge - 14, y, 14, 36), id == Refresh ? 14 : 11, color);
        }
        auto valueWidth = id == ViewOnly ? 40.f : item.value.empty() ? 0.f : c.textWidth(item.value, 13) + 3;
        float valueX = edge - (item.enabled ? 23 : 0) - valueWidth;
        c.label(item.label, box(labelX, y, valueX - labelX - 6, 36), 14, color);
        if (id != ViewOnly && !item.value.empty())
            c.label(item.value, box(valueX, y, valueWidth, 36), 13, item.enabled ? ui.ink : ui.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (!item.note.empty()) c.label(item.note, box(x, y + 31, w - 40, 22), 12, ui.muted);
    }
    if (sideLimit) {
        const float available = std::max(0.f, room - 8);
        const float thumb = available * room / (room + sideLimit);
        c.fill(box(edge + 12, body + 4 + (available - thumb) * sideScroll / sideLimit, 4, thumb), ui.track, 2);
    }
    c.popClip();
}

bool Window::sidebarKey(UINT key, bool down, bool repeat) {
    if (!sideOpen || sideFocus == Empty) return false;
    if (!down) return true;
    if (key == VK_ESCAPE) {
        if (!repeat) setSidebar(false);
    } else if (key == VK_RETURN || key == VK_SPACE) {
        if (!repeat) sideAction(sideFocus);
    } else if (key == VK_PRIOR || key == VK_NEXT) {
        int page = std::max(36, int((height - toolsBottom()) / scale) - sideHeader - 36);
        scrollSidebar(sideScroll + (key == VK_PRIOR ? -page : page));
        sideFocus = SideClose;
    } else if (key == VK_UP || key == VK_DOWN || key == VK_TAB || key == VK_HOME || key == VK_END) {
        std::vector<Id> order{SideClose};
        for (const auto& item : sideItems) if (item.id != Empty) order.push_back(item.id);
        size_t i = std::ranges::find(order, sideFocus) - order.begin();
        bool previous = key == VK_UP || (key == VK_TAB && (shortcutModifiers & MOD_SHIFT));
        sideFocus = key == VK_HOME ? order.front() : key == VK_END ? order.back() :
            order[(i + (previous ? order.size() - 1 : 1)) % order.size()];
        if (sideFocus == SideClose) scrollSidebar(0);
        else {
            auto row = std::ranges::find(sideItems, sideFocus, &SideItem::id);
            int room = int((height - toolsBottom()) / scale) - sideHeader;
            if (row->y < sideScroll + 4) scrollSidebar(row->y - 4);
            else if (row->y + row->height > sideScroll + room - 4)
                scrollSidebar(row->y + row->height - room + 4);
        }
        redraw();
    }
    return true;
}

void Window::sideAction(Id id) {
    if (!sideOpen || !viewing || !session) return;
    if (id == SideClose) return setSidebar(false);
    auto it = std::ranges::find(sideItems, id, &SideItem::id);
    if (it == sideItems.end() || !it->enabled) return;
    if (id == SideApp || id == SideHelp) return appMenu(id);
    if (id != SideZoom && inputPaused()) return;
    switch (id) {
    case SideSharing: configureClipboard(); break;
    case ViewOnly: case Refresh: action(id); break;
    case SideShortcuts:
        // Actions that can send input hand the whole desktop back to the user.
        setSidebar(false);
        showShortcuts();
        break;
    case SideText:
        if (!readOnly && clip.enabled && session->encrypted) {
            setSidebar(false);
            composeText();
        }
        break;
    default: sessionMenu(id); break;
    }
    redraw();
}

void Window::sessionMenu(Id id) {
    auto menu = CreatePopupMenu();
    if (!menu) return;
    auto p = session->picture();
    auto add = [&](int cmd, const std::wstring& text, bool checked = false) {
        AppendMenuW(menu, MF_STRING | (checked ? MF_CHECKED : 0), cmd, text.c_str());
    };
    auto separator = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
    auto radio = [&](int first, int last, int selected) {
        CheckMenuRadioItem(menu, first, last, selected, MF_BYCOMMAND);
    };
    auto note = [&](const std::wstring& text) { AppendMenuW(menu, MF_GRAYED, 0, text.c_str()); };
    switch (id) {
    case SideZoom:
        add(41, shortcutHint(tr(L"适应窗口", L"Fit to window"), shortcut::Fit));
        add(42, shortcutHint(tr(L"实际大小 1:1", L"Actual size 1:1"), shortcut::Original));
        if (view.fit() || view.scale() == 1.) radio(41, 42, view.fit() ? 41 : 42);
        separator();
        add(43, shortcutHint(tr(L"缩小", L"Zoom out"), shortcut::ZoomOut));
        add(44, shortcutHint(tr(L"放大", L"Zoom in"), shortcut::ZoomIn));
        note(tr(L"本地缩放  ", L"Local zoom  ") + std::to_wstring(std::lround(view.scale() * 100)) + L"%");
        break;
    case SideQuality:
        add(1, tr(L"自动画质", L"Automatic quality"));
        add(2, tr(L"无损画质", L"Lossless quality"));
        radio(1, 2, p.lossless ? 2 : 1);
        if (p.canScale) {
            separator();
            add(6, tr(L"省流量 · 本次上传最高约 4 Mb/s", L"Low bandwidth · Uploads up to ~4 Mb/s"),
                p.profile == Profile::Bandwidth);
            add(7, tr(L"恢复原始清晰度并取消上传限速", L"Restore native clarity and remove upload cap"));
        }
        break;
    case SideResolution: {
        add(10, tr(L"按连接模式自动调整", L"Automatic (profile)"));
        add(11, tr(L"原始分辨率", L"Native resolution"));
        int selected = 10;
        for (int i = 0; i < int(std::size(resolutionLimits)); ++i) {
            auto limit = resolutionLimits[i];
            if (i > 1) add(10 + i, tr(L"传输长边上限   ", L"Longest edge   ") + std::to_wstring(limit) + L" px");
            if (p.limit == limit) selected = 10 + i;
        }
        radio(10, 14, selected);
        auto d = canvas.desktopSize();
        separator();
        note(tr(L"当前画面   ", L"Current picture   ") + std::to_wstring(d.x) + L" × " + std::to_wstring(d.y));
        break;
    }
    case SideDisplays: {
        int selected = 20;
        add(20, tr(L"所有显示器", L"All displays"));
        for (size_t i = 0; i < p.screens.size(); ++i) {
            auto& screen = p.screens[i];
            auto label = tr(L"显示器 ", L"Display ") + std::to_wstring(i + 1) + L"   " +
                std::to_wstring(screen.pixels.x) + L" × " + std::to_wstring(screen.pixels.y);
            if (screen.main) label += tr(L"  (主屏)", L"  (main)");
            add(21 + int(i), label);
            if (screen.id == p.selected) selected = 21 + int(i);
        }
        radio(20, 20 + int(p.screens.size()), selected);
        break;
    }
    case SideAudio:
        add(4, tr(L"静音", L"Mute"));
        add(5, tr(L"播放 Mac 声音", L"Play Mac audio"));
        radio(4, 5, session->muted ? 4 : 5);
        if (session->soundError) note(tr(L"请检查 WebView2 和播放设备", L"Check WebView2 and sound output"));
        break;
    case SideIme:
        add(8, tr(L"Windows 输入法", L"Windows IME"));
        add(9, tr(L"Mac 输入法", L"Mac input method"));
        radio(8, 9, windowsIme ? 8 : 9);
        break;
    case SideRemote:
        add(82, tr(L"请求锁屏…", L"Request screen lock…"));
        add(84, tr(L"打开苹果菜单以重启…", L"Open Apple menu to restart…"));
        break;
    default:
        DestroyMenu(menu);
        return;
    }

    int choice = trackMenu(menu, id);
    if (!choice || !viewing || !current() || !sideOpen) return;
    if (id == SideZoom) {
        if (choice == 41) action(Fit);
        if (choice == 42) action(Original);
        if (choice == 43) action(Smaller);
        if (choice == 44) action(Bigger);
        return;
    }
    if (inputPaused()) return;
    if (id == SideRemote && !readOnly && session->encrypted) {
        if (choice == 82 || choice == 84) {
            setSidebar(false);
            remoteAction(choice == 84);
        }
    } else if (id == SideQuality) {
        if (choice == 1 || choice == 2) session->fullQuality(choice == 2);
        if ((choice == 6 || choice == 7) && p.canScale) {
            session->lowBandwidth(choice == 6);
            clipNotice(choice == 6 ? tr(L"省流量 · 上传最高约 4 Mb/s，小字可能变模糊", L"Upload up to ~4 Mb/s. Text may look softer.") :
                                     tr(L"已请求原始分辨率，取消上传限速", L"Native resolution requested. Upload cap removed."));
        }
    } else if (id == SideAudio && session->mediaActive && (choice == 4 || choice == 5)) {
        session->muted = choice == 4;
    } else if (id == SideIme && !readOnly && !highPerformance && (choice == 8 || choice == 9)) {
        windowsIme = choice == 8;
        clipNotice(windowsIme ? tr(L"已切换到 Windows 输入法。若文字未显示，请切回 Mac 输入法",
                                    L"Windows IME on. If text is missing, switch back to Mac input.")
                              : tr(L"已切回 Mac 输入法", L"Using the Mac input method"));
    } else if (id == SideResolution && p.canScale && choice >= 10 && choice <= 14) {
        session->limitPicture(resolutionLimits[choice - 10]);
        clipNotice(tr(L"已请求调整分辨率，请以实际画面为准", L"Resolution requested. Check the resulting picture."));
    } else if (id == SideDisplays && p.canSelect) {
        if (choice == 20) session->selectScreen(0);
        if (choice >= 21 && size_t(choice - 21) < p.screens.size())
            session->selectScreen(p.screens[choice - 21].id);
    }
}

} // namespace fit
