#include "window.hpp"

#include <algorithm>
#include <cmath>

namespace fit {
namespace {
constexpr int sideHeader = 68;
constexpr int resolutionLimits[]{-1, 0, 1280, 960, 800};

std::wstring dimensions(Point size) {
    return std::to_wstring(size.x) + L" × " + std::to_wstring(size.y);
}

const wchar_t* audioHint(AudioState state, bool chinese) {
    if (state == AudioState::OutputError)
        return chinese ? L"请在 Windows 中选择声音输出设备" : L"Check Windows audio output.";
    if (state == AudioState::Unavailable)
        return chinese ? L"请检查连接和 WebView2" : L"Check the connection and WebView2.";
    return L"";
}
}

void Window::scheduleDisplay() {
    displayScheduled = true;
    SetTimer(hwnd, displayTimer, 350, nullptr);
}

void Window::applyDisplay() {
    if (!viewing || !displayScheduled || !current()) {
        KillTimer(hwnd, displayTimer);
        return;
    }
    auto p = session->picture();
    // Keep only the latest window size. Let the current request finish and
    // avoid changing the coordinate space under a drag or an open dialog.
    if (!virtualSession() || (highPerformance && !session->mediaActive) || p.resizeStatus == ResizeStatus::Pending ||
        mask || panning || activeMenu || composing || !heldKeys.empty() ||
        !pendingDropPaths.empty() || !IsWindowEnabled(hwnd)) return;
    KillTimer(hwnd, displayTimer);
    displayScheduled = false;
    if (!p.canResize || inputPaused() || virtualFit == VirtualFit::Hold) return;
    if (noticeKind == NoticeKind::Display) notice.clear();
    auto preset = virtualPreset(tcpVirtual ? p.profile : profile);
    std::optional<DisplayMode> desired = DisplayMode{preset, preset};
    if (virtualFit != VirtualFit::Preset) {
        // Opening the temporary settings panel should not move Mac windows.
        desired = matchDisplay({width, height - top()}, windowDpi(hwnd), virtualFit == VirtualFit::Retina);
    }
    if (!desired) {
        clipNotice(tr(L"请放大窗口后再调整虚拟屏", L"Enlarge the window to resize the virtual display."),
                   NoticeKind::Display);
    } else if (*desired != p.display) {
        inputClick.reset();
        session->resizeDisplay(*desired);
    }
}

void Window::checkDisplay() {
    auto p = session->picture();
    if (displayReplies == p.resizeReplies) return;
    displayReplies = p.resizeReplies;
    if (p.resizeStatus != ResizeStatus::TimedOut && p.resizeStatus != ResizeStatus::Adjusted) {
        if (noticeKind == NoticeKind::Display) notice.clear();
        return;
    }
    virtualFit = VirtualFit::Hold;
    displayScheduled = false;
    KillTimer(hwnd, displayTimer);
    clipNotice(p.resizeStatus == ResizeStatus::TimedOut ?
        tr(L"Mac 未回应，已暂停跟随窗口", L"Mac did not respond. Window matching paused.") :
        tr(L"已采用 Mac 返回的尺寸，暂停跟随窗口", L"Using the size returned by the Mac. Window matching paused."),
        NoticeKind::Display);
}

int Window::panelWidth() const {
    return std::min(width, std::clamp(int(std::lround(width * 0.28)), px(300), px(380)));
}

void Window::setSidebar(bool open) {
    if (!viewing || open == sideOpen) return;
    resetInput();
    const auto now = GetTickCount64();
    if (!sideReveal.initialized) sideReveal.move(float(sideOpen), now, 0);
    sideReveal.move(float(open), now, motion ? 210 : 0);
    animateUntil(sideReveal.end);
    sideOpen = open;
    sideFocus = open ? SideClose : Empty;
    if (open) sideScroll = sideWheel = 0;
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
    const bool shared = clip.enabled() && !readOnly;
    const auto off = tr(L"已关", L"Off");
    const auto on = tr(L"已开", L"On");
    const auto unavailable = tr(L"不支持", L"Unavailable");
    const auto pausedText = tr(L"已暂停", L"Paused");
    section(tr(L"控制与共享", L"Control and sharing"));
    row(ViewOnly, tr(L"只读模式", L"View only"), readOnly ? on : off, L"", !paused);
    const auto sharingHint = paused ? tr(L"连接不稳定，操作已暂停", L"Connection unstable. Input paused.") :
        readOnly ? tr(L"只读时不能使用键鼠或传输", L"View only blocks input and transfers.") :
        !clip.available ? tr(L"此连接不支持共享", L"Sharing unavailable in this session.") :
        clip.textOnly() ? tr(L"仅传文字，点此选择图片和文件", L"Text only. Choose images and files here.") :
        !session->appleFiles ? tr(L"此连接仅支持文字和图片", L"Text and images only on this Mac.") :
        shared ? tr(L"仅当前连接可传输文字、图片和文件", L"Text, images and files in this session.") :
                 tr(L"开启后可传输文字、图片和文件", L"Share text, images and files.");
    row(SideSharing, tr(L"剪贴板与文件", L"Clipboard and files"),
        clip.textOnly() ? tr(L"仅文字", L"Text only") : shared ? on : off, sharingHint, !paused);

    section(tr(L"画面", L"Display"));
    auto zoom = view.fit() ? std::wstring(tr(L"适应窗口", L"Fit to window")) :
        std::to_wstring(std::lround(view.scale() * 100)) + L"%";
    row(SideZoom, tr(L"本地缩放", L"Local zoom"), zoom);
    if (highPerformance) {
        const auto state = currentCodec().audioState();
        const auto label = state == AudioState::Muted ? tr(L"静音", L"Muted") :
                           state == AudioState::Waiting ? tr(L"等待声音", L"Waiting") :
                           state == AudioState::Playing ? tr(L"播放", L"On") : tr(L"无法播放", L"No audio");
        row(SideAudio, tr(L"Mac 声音", L"Mac audio"), label, audioHint(state, chinese), !paused);
    } else {
        const auto quality = p.lossless ? tr(L"无损", L"Lossless") :
            p.profile == Profile::Bandwidth ? tr(L"省流量", L"Low bandwidth") :
            autoProfile ? tr(L"自动", L"Auto") : profileName(p.profile);
        row(SideQuality, tr(L"远端画质", L"Remote quality"), p.available ? quality : unavailable,
            p.profile == Profile::Bandwidth && (tcpVirtual || p.canScale) ?
                tr(L"省流量 · 本次上传最高约 4 Mb/s", L"Uploads limited to ~4 Mb/s.") : L"", p.available && !paused);
    }
    if (virtualSession()) {
        bool pending = (highPerformance && !session->mediaActive) || p.resizeStatus == ResizeStatus::Pending;
        auto label = !p.canResize ? unavailable : pending ? tr(L"调整中…", L"Resizing…") :
            virtualFit == VirtualFit::Automatic ? tr(L"跟随窗口", L"Match window") :
            virtualFit == VirtualFit::Retina ? L"Retina 2×" :
            virtualFit == VirtualFit::Hold ? tr(L"已暂停", L"Paused") : tr(L"固定", L"Fixed");
        auto actual = dimensions(p.display.pixels) + L" px";
        if (p.display.retina()) actual += L"  ·  " + dimensions(p.display.logical) + L" pt";
        row(SideResolution, tr(L"虚拟屏", L"Virtual display"), label, actual.c_str(),
            p.canResize && !pending && !paused);
    } else {
        std::wstring limit = p.limit < 0 ? tr(L"自动", L"Auto") : p.limit ? std::to_wstring(p.limit) + L" px" : tr(L"原始", L"Native");
        if (p.limit < 0 && p.scaled) limit = tr(L"自动 · 已缩图", L"Auto · Reduced");
        else if (p.limit < 0 && p.profile != Profile::Bandwidth && (!autoProfile || p.lossless))
            limit = tr(L"原始", L"Native");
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
    row(SidePointer, tr(L"鼠标和触控板", L"Mouse and touchpad"), {}, L"", !paused);
    row(SideIme, tr(L"输入法", L"Input method"), windowsIme ? L"Windows" : L"Mac",
        pasteSpecial ? tr(L"特殊字符用粘贴", L"Paste special characters") : L"", !paused && !readOnly);
    row(SideShortcuts, tr(L"快捷键", L"Shortcuts"), deviceKeys ? tr(L"此设备", L"This Mac") : tr(L"本机通用", L"PC defaults"));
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
    // Reflow the desktop once in setSidebar(). Only move the painted controls
    // here. A closing panel blocks the pixels it still covers, including drops.
    const auto reveal = sideReveal.initialized ? sideReveal.at(frameTime) : float(sideOpen);
    paintedPanel = int(std::lround(panelWidth() * reveal));
    layoutSidebar();
    const float left = (width - paintedPanel) / scale, topY = toolsBottom() / scale;
    const float w = panelWidth() / scale, bottom = height / scale;
    const float edge = left + w - 20, x = left + 20;
    const float body = topY + sideHeader, room = bottom - body;
    auto& c = canvas;
    c.fill(box(left, topY, w, bottom - topY), ui.surface);
    c.line(left, topY, left, bottom, ui.separator);
    c.label(tr(L"会话设置", L"Session settings"), box(x, topY + 10, w - 70, 26), 18, ui.ink, true);
    auto name = sessionAlias.empty() ? host : sessionAlias;
    if (sharesEndpoint()) name = sessionUser + L" · " + name;
    auto scope = tr(L" · 当前连接", L" · Current session");
    float suffix = c.textWidth(scope, 13) + 1;
    float n = std::min(w - suffix - 40, c.textWidth(name, 13) + 1);
    c.label(name, box(x, topY + 36, n, 23), 13, ui.muted);
    c.label(scope, box(x + n, topY + 36, suffix, 23), 13, ui.muted);
    auto mark = [&](Id id, Rect rect) {
        if (!sideOpen) return;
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
                id == SideDisplays || id == SidePointer || id == SideIme || id == SideRemote || id == SideApp || id == SideHelp;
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
        if (!readOnly && clip.enabled() && session->encrypted) {
            setSidebar(false);
            composeText();
        }
        break;
    default: sessionMenu(id); break;
    }
    redraw();
}

void Window::adjustPointer(int choice) {
    auto& settings = workspace.pointerSettings;
    const auto old = settings;
    if (choice == 120) settings.scaleCursor = !settings.scaleCursor;
    else if (choice == 121) settings = {};
    else {
        bool touchpad = choice >= 110;
        int index = choice - (touchpad ? 110 : 100);
        int& speed = touchpad ? settings.touchpad : settings.mouse;
        if (index == 5) speed = -speed;
        else if (index >= 0 && index < int(std::size(settings.speeds)))
            speed = (speed < 0 ? -1 : 1) * settings.speeds[index];
    }
    if (settings.mouse != old.mouse) savePreference(L"MouseScroll", settings.mouse);
    if (settings.touchpad != old.touchpad) savePreference(L"TouchpadScroll", settings.touchpad);
    if (settings.scaleCursor != old.scaleCursor) savePreference(L"ScaleCursor", settings.scaleCursor);
    for (auto& w : workspace.windows) {
        w->scrollDeltas = {};
        if (settings.scaleCursor != old.scaleCursor && w->cursorImage) w->updateCursor();
    }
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
        add(1, tr(L"自动编码", L"Automatic encoding"));
        add(2, tr(L"无损画质", L"Lossless quality"));
        radio(1, 2, p.lossless ? 2 : 1);
        if (tcpVirtual && p.canResize && p.resizeStatus != ResizeStatus::Pending) {
            separator();
            const auto normal = profile == Profile::Local ? Profile::Local : Profile::Balanced;
            add(6, tr(L"省流量 · 固定 ", L"Low bandwidth · Fixed ") + dimensions(virtualPreset(Profile::Bandwidth)),
                p.profile == Profile::Bandwidth);
            add(7, tr(L"取消省流量 · 固定 ", L"Disable low bandwidth · Fixed ") + dimensions(virtualPreset(normal)));
        } else if (p.canScale) {
            separator();
            add(6, tr(L"省流量 · 本次上传最高约 4 Mb/s", L"Low bandwidth · Uploads up to ~4 Mb/s"),
                p.profile == Profile::Bandwidth);
            add(7, tr(L"恢复原始清晰度并取消上传限速", L"Restore native clarity and remove upload cap"));
        }
        break;
    case SideResolution: {
        if (virtualSession()) {
            add(15, tr(L"固定为连接预设   ", L"Fixed preset   ") + dimensions(virtualPreset(tcpVirtual ? p.profile : profile)));
            add(16, tr(L"跟随窗口 · 自动选择 Retina", L"Match window · Automatic Retina"));
            add(17, tr(L"跟随窗口 · Retina 2×", L"Match window · Retina 2×"));
            if (virtualFit != VirtualFit::Hold) radio(15, 17, 15 + int(virtualFit));
            separator();
            note(tr(L"渲染尺寸   ", L"Rendered size   ") + dimensions(p.display.pixels) + L" px");
            note(tr(L"逻辑尺寸   ", L"Logical size   ") + dimensions(p.display.logical) + L" pt");
            note(tr(L"自动模式下，Windows 缩放 ≥ 150% 时使用 2×", L"Automatic uses 2× at 150% Windows scaling or above"));
            break;
        }
        add(10, p.profile != Profile::Bandwidth && (!autoProfile || p.lossless) ?
            tr(L"按连接预设 · 原始", L"Use preset · Native") :
            tr(L"按连接模式自动调整", L"Automatic (profile)"));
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
    case SideAudio: {
        add(4, tr(L"静音", L"Mute"));
        add(5, tr(L"播放 Mac 声音", L"Play Mac audio"));
        radio(4, 5, session->muted ? 4 : 5);
        if (auto hint = audioHint(currentCodec().audioState(), chinese); *hint) note(hint);
        break;
    }
    case SidePointer: {
        const auto& settings = workspace.pointerSettings;
        auto scroll = [&](int base, const wchar_t* name, int speed, bool enabled) {
            auto sub = CreatePopupMenu();
            if (!sub) return;
            if (!AppendMenuW(menu, MF_POPUP | (enabled ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(sub), name)) {
                DestroyMenu(sub);
                return;
            }
            const wchar_t* labels[]{L"0.5×", L"1×", L"1.5×", L"2×", L"3×"};
            static_assert(std::size(labels) == std::size(PointerSettings::speeds));
            int selected = 1;
            for (int i = 0; i < int(std::size(labels)); ++i) {
                AppendMenuW(sub, MF_STRING, base + i, labels[i]);
                if (settings.speeds[i] == std::abs(speed)) selected = i;
            }
            CheckMenuRadioItem(sub, base, base + 4, base + selected, MF_BYCOMMAND);
            AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(sub, MF_STRING | (speed < 0 ? MF_CHECKED : 0), base + 5,
                        tr(L"反向滚动", L"Reverse scrolling"));
        };
        scroll(100, tr(L"鼠标滚轮", L"Mouse wheel"), settings.mouse, true);
        scroll(110, tr(L"触控板滚动", L"Touchpad scrolling"), settings.touchpad, workspace.touchpadAvailable);
        add(122, tr(L"在本机试滚…", L"Test scrolling locally…"));
        note(tr(L"未识别的触控板沿用鼠标设置", L"Unrecognized touchpads use mouse settings"));
        separator();
        add(120, tr(L"指针大小跟随 Windows 缩放", L"Scale pointer with Windows"), settings.scaleCursor);
        add(121, tr(L"恢复鼠标和触控板默认设置", L"Restore pointer defaults"));
        break;
    }
    case SideIme:
        add(8, tr(L"Windows 输入法", L"Windows IME"));
        add(9, tr(L"Mac 输入法", L"Mac input method"));
        add(10, tr(L"Windows 输入法 · 特殊字符用粘贴", L"Windows IME · Paste special characters"));
        if (auto saved = devices.find(host); saved && !sessionUser.empty() && saved->username == sessionUser)
            note(tr(L"此账号会记住普通输入法。特殊字符粘贴仅限本次。", L"Regular input is saved for this account. Special paste is temporary."));
        if (transferRestriction()) {
            EnableMenuItem(menu, 10, MF_BYCOMMAND | MF_GRAYED);
            note(tr(L"特殊字符粘贴需开启本次共享", L"Turn on sharing to paste special characters"));
        } else {
            note(tr(L"含表情或生僻字的输入会替换 Mac 剪贴板", L"Text with emoji or rare characters replaces the Mac clipboard"));
        }
        radio(8, 10, pasteSpecial ? 10 : windowsIme ? 8 : 9);
        break;
    case SideRemote:
        add(91, tr(L"释放按键和鼠标", L"Release keys and mouse buttons"));
        add(92, tr(L"上一个桌面   Control + ←", L"Previous Space   Control + ←"));
        add(93, tr(L"下一个桌面   Control + →", L"Next Space   Control + →"));
        separator();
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
    if (id == SidePointer) {
        if (choice == 122) previewScroll();
        else adjustPointer(choice);
    } else if (id == SideRemote && !readOnly && session->encrypted) {
        if (choice == 91) {
            session->release(true);
            clipNotice(tr(L"已请求释放按键和鼠标", L"Requested release of keys and mouse buttons."));
        } else if (choice == 92 || choice == 93) {
            session->shortcut(choice == 92 ? previousSpaceChord : nextSpaceChord);
        } else if (choice == 82 || choice == 84) {
            setSidebar(false);
            remoteAction(choice == 84);
        }
    } else if (id == SideQuality) {
        if (choice == 1 || choice == 2) session->fullQuality(choice == 2);
        if ((choice == 6 || choice == 7) && (p.canScale || tcpVirtual)) {
            session->lowBandwidth(choice == 6);
            if (tcpVirtual) {
                virtualFit = VirtualFit::Preset;
                view.adapt();
                scheduleDisplay();
                return;
            }
            clipNotice(choice == 6 ? tr(L"省流量 · 上传最高约 4 Mb/s，小字可能变模糊", L"Upload up to ~4 Mb/s. Text may look softer.") :
                                     tr(L"已请求原始分辨率，取消上传限速", L"Native resolution requested. Upload cap removed."));
        }
    } else if (id == SideAudio && session->mediaActive && (choice == 4 || choice == 5)) {
        if (choice == 5 && session->muted) session->audioOutput = AudioState::Waiting;
        session->muted = choice == 4;
    } else if (id == SideIme && !readOnly && choice >= 8 && choice <= 10) {
        if (choice == 10 && transferRestriction()) return;
        windowsIme = choice != 9;
        pasteSpecial = choice == 10;
        if (pasteSpecial)
            return clipNotice(tr(L"特殊字符用粘贴。本次输入会替换 Mac 剪贴板，请勿输入敏感内容",
                                 L"Special characters use the Mac clipboard. Avoid sensitive text."));
        if (auto saved = devices.find(host); saved && !sessionUser.empty() && saved->username == sessionUser) {
            if (!devices.setWindowsIme(host, sessionUser, windowsIme))
                return clipNotice(tr(L"本次已切换输入法，未能保存选择", L"Input method changed for this session only."));
            return clipNotice(windowsIme ? tr(L"此账号下次仍用 Windows 输入法", L"Windows IME saved for this account.")
                                         : tr(L"此账号已恢复 Mac 输入法", L"Mac input restored for this account."));
        }
        clipNotice(windowsIme ? tr(L"已切换到 Windows 输入法。若文字未显示，请切回 Mac 输入法",
                                    L"Windows IME on. If text is missing, switch back to Mac input.")
                              : tr(L"已切回 Mac 输入法", L"Using the Mac input method"));
    } else if (id == SideResolution && virtualSession() && p.canResize && choice >= 15 && choice <= 17) {
        if (noticeKind == NoticeKind::Display) notice.clear();
        virtualFit = VirtualFit(choice - 15);
        view.adapt();
        scheduleDisplay();
        redraw();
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
