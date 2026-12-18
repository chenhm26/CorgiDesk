#include "window.hpp"
#include "keyboard.hpp"
#include <imm.h>

namespace fit {

static HCURSOR makeCursor(const CursorImage& image) {
    int w = image.size.x, h = image.size.y;
    if (!w || !h) return nullptr;
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = w;
    header.biHeight = -h;
    header.biPlanes = 1;
    header.biBitCount = 32;
    void* bits{};
    auto color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) return nullptr;
    auto dst = static_cast<uint8_t*>(bits);
    for (size_t i = 0; i < image.rgba.size(); i += 4) {
        auto src = image.rgba.data() + i;
        // RFB supplies straight RGBA. Windows alpha cursors use premultiplied BGRA.
        dst[i] = src[2] * src[3] / 255;
        dst[i + 1] = src[1] * src[3] / 255;
        dst[i + 2] = src[0] * src[3] / 255;
        dst[i + 3] = src[3];
    }
    auto mask = CreateBitmap(w, h, 1, 1, nullptr);
    ICONINFO icon{FALSE, DWORD(image.hotspot.x), DWORD(image.hotspot.y), mask, color};
    auto result = mask ? CreateIconIndirect(&icon) : nullptr;
    DeleteObject(color);
    if (mask) DeleteObject(mask);
    return result;
}

void Window::changeCursor(const CursorImage* image) {
    auto old = remoteCursor;
    remoteCursor = image ? makeCursor(*image) : nullptr;
    POINT p{};
    bool inside = GetCursorPos(&p) && WindowFromPoint(p) == hwnd && ScreenToClient(hwnd, &p) &&
                  viewing && !panning && !readOnly && view.remote(p.x, p.y - top());
    if (inside || (old && GetCursor() == old))
        SetCursor(inside && remoteCursor ? remoteCursor : LoadCursorW(nullptr, IDC_ARROW));
    if (old) DestroyIcon(old);
}

Window::Id Window::hit(Point p) const {
    float x = p.x / scale, y = p.y / scale;
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        auto& r = it->rect;
        if (r.left <= x && x < r.right && r.top <= y && y < r.bottom) return it->id;
    }
    return Empty;
}

void Window::setHover(Point p) {
    auto next = hit(p);
    if (next != hover) {
        hover = next;
        showTip = false;
        hoverEnd = 0;
        if (motion && viewing && p.y < top() && hover != Empty) {
            hoverEnd = GetTickCount64() + 120;
            animateUntil(hoverEnd);
        }
        if (hover != Empty) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 450};
            if (p.y < (viewing ? toolsBottom() : px(headerHeight + strip()))) track.dwFlags |= TME_HOVER;
            TrackMouseEvent(&track);
        }
        redraw();
    }
    if (hover == Address || hover == Username || hover == Password)
        SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
    else if (hover != Empty)
        SetCursor(LoadCursorW(nullptr, hover == FilePanel ? IDC_ARROW : IDC_HAND));
}

void Window::toggleReadOnly() {
    resetInput();
    readOnly = !readOnly;
    if (viewing) {
        session->viewOnly(readOnly);
        cancelTransfer();
        applyClipboard();
        if (clip.enabled)
            clipNotice(readOnly ? tr(L"只读模式已暂停剪贴板共享", L"View only pauses clipboard sharing")
                                : tr(L"剪贴板共享已恢复", L"Clipboard sharing resumed"));
    }
    redraw();
}

// Keep native menu text, state and keyboard navigation. Only replace the paint
// and spacing, and leave high-contrast menus entirely under Windows control.
static HBRUSH styleMenu(HMENU menu, Color surface) {
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    if (contrast.dwFlags & HCF_HIGHCONTRASTON) return nullptr;
    MENUINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND | MIM_STYLE;
    info.dwStyle = MNS_NOCHECK;
    info.hbrBack = CreateSolidBrush(nativeColor(surface));
    if (!info.hbrBack) return nullptr;
    if (!SetMenuInfo(menu, &info)) {
        DeleteObject(info.hbrBack);
        return nullptr;
    }
    for (int i = 0, n = GetMenuItemCount(menu); i < n; ++i) {
        MENUITEMINFOW item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_FTYPE | MIIM_DATA;
        if (!GetMenuItemInfoW(menu, i, TRUE, &item)) continue;
        item.fType |= MFT_OWNERDRAW;
        item.dwItemData = i;
        SetMenuItemInfoW(menu, i, TRUE, &item);
    }
    return info.hbrBack;
}

bool Window::measureMenu(MEASUREITEMSTRUCT& item) const {
    if (item.CtlType != ODT_MENU) return false;
    wchar_t label[128]{};
    int n = GetMenuStringW(activeMenu, UINT(item.itemData), label, std::size(label), MF_BYPOSITION);
    auto dc = GetDC(hwnd);
    auto old = SelectObject(dc, font);
    SIZE text{};
    GetTextExtentPoint32W(dc, label, n, &text);
    SelectObject(dc, old);
    ReleaseDC(hwnd, dc);
    item.itemWidth = std::max(px(162), int(text.cx) + px(46));
    item.itemHeight = px(n ? 34 : 9);
    return true;
}

bool Window::drawMenu(const DRAWITEMSTRUCT& item) const {
    if (item.CtlType != ODT_MENU || reinterpret_cast<HMENU>(item.hwndItem) != activeMenu) return false;
    auto dc = item.hDC;
    auto saved = SaveDC(dc);
    RECT r = item.rcItem;
    int mid = (r.top + r.bottom) / 2;
    FillRect(dc, &r, background(dc, ui.surface));
    wchar_t label[128]{};
    if (!GetMenuStringW(activeMenu, UINT(item.itemData), label, std::size(label), MF_BYPOSITION)) {
        RECT line{r.left + px(12), mid, r.right - px(12), mid + px(1)};
        FillRect(dc, &line, background(dc, ui.separator));
    } else {
        bool disabled = item.itemState & (ODS_DISABLED | ODS_GRAYED);
        if (!disabled && (item.itemState & ODS_SELECTED)) {
            RECT hover = r;
            InflateRect(&hover, -px(4), -px(1));
            SelectObject(dc, GetStockObject(NULL_PEN));
            SelectObject(dc, background(dc, ui.hover));
            RoundRect(dc, hover.left, hover.top, hover.right, hover.bottom, px(12), px(12));
        }
        if (item.itemState & ODS_CHECKED) {
            auto pen = CreatePen(PS_SOLID, px(2), nativeColor(ui.accent));
            auto old = SelectObject(dc, pen);
            MoveToEx(dc, r.left + px(11), mid, nullptr);
            LineTo(dc, r.left + px(15), mid + px(4));
            LineTo(dc, r.left + px(23), mid - px(4));
            SelectObject(dc, old);
            DeleteObject(pen);
        }
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, nativeColor(disabled ? ui.disabled : ui.ink));
        r.left += px(32);
        DrawTextW(dc, label, -1, &r, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    RestoreDC(dc, saved);
    return true;
}

int Window::trackMenu(HMENU menu, Id anchor) {
    auto before = interruptions;
    POINT at{};
    for (const auto& button : buttons) {
        if (button.id == anchor) {
            at = {std::lround(button.rect.right * scale),
                  viewing && anchor != TabList ? toolsBottom() : std::lround((button.rect.bottom + 3) * scale)};
            break;
        }
    }
    ClientToScreen(hwnd, &at);
    resetInput();
    auto brush = styleMenu(menu, ui.surface);
    activeMenu = menu;
    int choice = TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, hwnd, nullptr);
    activeMenu = nullptr;
    DestroyMenu(menu);
    if (brush) DeleteObject(brush);
    if (anchor == Motion || anchor == Theme || anchor == TabList || devicePage) return IsWindow(hwnd) ? choice : 0;
    return session && viewing && !inputPaused() && interruptions == before ? choice : 0;
}

void Window::pictureMenu() {
    auto menu = CreatePopupMenu();
    if (!menu) return;
    auto p = session->picture();
    auto item = [&](int id, const wchar_t* label, bool checked = false) {
        AppendMenuW(menu, MF_STRING | (checked ? MF_CHECKED : 0), id, label);
    };
    auto separator = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
    if (session->mediaActive) {
        item(4, tr(L"静音 Mac 声音", L"Mute Mac audio"), session->muted);
        if (session->soundError)
            AppendMenuW(menu, MF_DISABLED, 0, tr(L"无声音，请检查 WebView2 和播放设备", L"No audio. Check WebView2 and sound output"));
    } else {
        item(1, tr(L"自适应画质 · Apple DCT", L"Adaptive · Apple DCT"), !p.lossless);
        item(2, tr(L"无损画质 · Apple Zlib", L"Full · Apple Zlib"), p.lossless);
    }
    constexpr int edges[]{-1, 0, 1280, 960, 800};
    if (p.canScale) {
        separator();
        item(6, tr(L"省流量 · 仅本次连接", L"Low bandwidth for this session"),
             p.profile == Profile::Bandwidth && p.limit < 0 && !p.lossless);
        item(7, tr(L"恢复原始清晰度", L"Restore native clarity"));
        separator();
        item(10, tr(L"按连接模式自动调整", L"Automatic (profile)"), p.limit < 0);
        item(11, tr(L"原始分辨率", L"Native resolution"), !p.limit);
        for (int i = 2; i < 5; ++i) {
            auto label = tr(L"传输长边上限   ", L"Longest edge   ") + std::to_wstring(edges[i]) + L" px";
            item(10 + i, label.c_str(), p.limit == edges[i]);
        }
    }
    if (p.canSelect) {
        separator();
        item(20, tr(L"所有显示器", L"All displays"), !p.selected);
        for (size_t i = 0; i < p.screens.size(); ++i) {
            auto& s = p.screens[i];
            auto label = tr(L"显示器 ", L"Display ") + std::to_wstring(i + 1) + L"   " +
                         std::to_wstring(s.pixels.x) + L" × " + std::to_wstring(s.pixels.y);
            if (s.main) label += tr(L"  (主屏)", L"  (main)");
            item(21 + int(i), label.c_str(), s.id == p.selected);
        }
    }
    separator();
    if (!highPerformance) item(8, tr(L"Windows 输入法", L"Windows IME"), windowsIme);
    item(80, tr(L"快捷键…", L"Shortcuts…"));
    if (!readOnly && clip.enabled && session->encrypted) item(81, tr(L"发送一段文字…", L"Send text…"));
    item(3, tr(L"刷新画面", L"Refresh"));
    item(5, tr(L"连接提示音", L"Connection chimes"), chimes);
    int choice = trackMenu(menu, PictureMenu);
    if (choice == 80) return showShortcuts();
    if (choice == 81) return composeText();
    if (choice == 1 || choice == 2) session->fullQuality(choice == 2);
    if (choice == 3) session->refresh();
    if (choice == 4) session->muted = !session->muted;
    if (choice == 5) toggleChimes();
    if (choice == 8) {
        windowsIme = !windowsIme;
        SetFocus(hwnd);
        clipNotice(windowsIme ? tr(L"已切换到 Windows 输入法。若文字未显示，请切回 Mac 输入法",
                                    L"Windows IME on. If text is missing, switch back to Mac input.")
                              : tr(L"已切回 Mac 输入法", L"Using the Mac input method"));
    }
    if (choice == 6 || choice == 7) {
        session->lowBandwidth(choice == 6);
        clipNotice(choice == 6 ? tr(L"已请求省流量模式，小字可能变模糊", L"Low bandwidth requested. Text may look softer.") :
                                 tr(L"已请求原始分辨率", L"Native resolution requested."));
    }
    if (choice >= 10 && choice < 15) session->limitPicture(edges[choice - 10]);
    if (choice == 20) session->selectScreen(0);
    if (choice >= 21 && size_t(choice - 21) < p.screens.size())
        session->selectScreen(p.screens[choice - 21].id);
}

const wchar_t* Window::transferRestriction() const {
    if (inputPaused()) return tr(L"连接不稳定，传输已暂停", L"Connection unstable. Transfers paused.");
    if (!session->encrypted) return tr(L"传图片和文件需要加密连接", L"Images and files require encryption");
    if (readOnly) return tr(L"关闭只读模式后可传输", L"Turn off view only to transfer");
    if (!clip.available) return tr(L"此 Mac 未提供原生剪贴板", L"Mac clipboard unavailable");
    if (!clip.enabled) return tr(L"请在顶栏「剪贴板」中开启共享", L"Enable sharing in Clipboard on the toolbar");
    return nullptr;
}

void Window::transferMenu() {
    if (auto reason = transferRestriction()) {
        if (!workspace.transfers.empty()) return showTasks();
        return clipNotice(reason);
    }
    auto menu = CreatePopupMenu();
    if (!menu) return;
    if (transferDeadline || pendingCopy) {
        if (activeBatch) AppendMenuW(menu, MF_STRING, 70, tr(L"查看任务…", L"View tasks…"));
        AppendMenuW(menu, MF_STRING, 64, tr(L"取消传输", L"Cancel transfer"));
    } else {
        if (session->appleFiles) {
            AppendMenuW(menu, MF_STRING, 69, tr(L"文件管理器…", L"File manager…"));
            AppendMenuW(menu, MF_STRING, 70, tr(L"查看任务…", L"View tasks…"));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 63, tr(L"选择文件发送到 Mac…", L"Send files to Mac…"));
            AppendMenuW(menu, MF_STRING, 67, tr(L"选择文件夹发送到 Mac…", L"Send folders to Mac…"));
            AppendMenuW(menu, MF_STRING, 65, tr(L"发送 Windows 已复制的项目…", L"Send copied Windows items…"));
            AppendMenuW(menu, MF_STRING, 68, tr(L"发送到访达选中的文件夹…", L"Send copied items to selected Finder folder…"));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 66, tr(L"从访达复制文件和文件夹…", L"Copy files and folders from Finder…"));
            AppendMenuW(menu, MF_STRING, 62, tr(L"另存访达已复制的项目…", L"Save items copied in Finder…"));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(menu, MF_STRING, 61, tr(L"发送剪贴板图片到 Mac", L"Send clipboard image to Mac"));
        AppendMenuW(menu, MF_STRING, 60, tr(L"取回 Mac 剪贴板图片", L"Get clipboard image from Mac"));
    }
    int choice = trackMenu(menu, TransferMenu);
    if (choice == 69) showFileManager();
    if (choice == 70) showTasks();
    if (choice >= 60 && choice <= 68) nativeTransfer(choice);
}

void Window::action(Id id) {
    if (!selected || !hwnd || !IsWindowEnabled(hwnd)) return;
    if (id >= AddTab && id < TabEnd) return tabAction(id);
    if (id != Motion) playIcon(id);
    if (id == Theme) {
        setAppearance(id, ui.dark ? 1 : 2);
        return;
    }
    if (id == Details) return showDiagnostics();
    if (id == Tasks) return showTasks();
    if (!viewing) {
        if (session && id != Connect) return;
        error.clear();
        invalidField = Empty;
        if (id >= Search && id < DeviceEnd) return deviceAction(id);
        if (id >= Recent && id < RecentEnd) {
            historyAction(id);
            return;
        }
        switch (id) {
        case Address: SetFocus(address); break;
        case Username: SetFocus(username); break;
        case Password: SetFocus(password); break;
        case Language: chinese = !chinese; layoutFields(); break;
        case Motion: setAppearance(id, motion ? 2 : 1); playIcon(id); break;
        case Chimes: toggleChimes(); break;
        case RememberAddress: case RememberAccount: toggleRemember(id); break;
        case About: case Privacy: showNotice(id == About); break;
        case Guide: showGuide(); break;
        case ReviewTarget: reviewTarget(false); break;
        case Reveal: showPassword(!reveal); break;
        case Balanced: profile = Profile::Balanced; break;
        case HighPerformance:
            playIcon(Status);
            slideSwitch(0, highPerformance);
            highPerformance = !highPerformance;
            break;
        case Standard:
            highPerformance = false;
            resume.reset();
            clearPassword();
            SetFocus(password);
            break;
        case Bandwidth: profile = Profile::Bandwidth; break;
        case Local: profile = Profile::Local; break;
        case MacKeys: slideSwitch(1, macKeys); macKeys = !macKeys; break;
        case Clipboard: slideSwitch(2, shareClipboard); shareClipboard = !shareClipboard; break;
        case ViewOnly: slideSwitch(3, readOnly); toggleReadOnly(); break;
        case Connect:
            if (session) disconnect();
            else beginSession();
            break;
        default: return;
        }
    } else {
        if (inputPaused() && id != Disconnect && id != CancelFiles && id != Full &&
            id != Fit && id != Original && id != Smaller && id != Bigger) return;
        switch (id) {
        case ViewOnly: toggleReadOnly(); break;
        case Full: setFullscreen(!fullscreen); break;
        case Fit: view.adapt(); break;
        case Original: view.original(); break;
        case Smaller: case Bigger:
            view.zoom(view.scale() * (id == Bigger ? 1.2 : 1.0 / 1.2),
                      {width / 2, (height - top()) / 2});
            break;
        case Refresh: session->refresh(); break;
        case PictureMenu: pictureMenu(); break;
        case TransferMenu: transferMenu(); break;
        case BackToReview: chooseFolder(false); break;
        case UseFolder: chooseFolder(true); break;
        case CancelFiles:
            if (!fileQueue.empty()) nativeTransfer(64);
            break;
        case Clipboard: configureClipboard(); break;
        case Disconnect: if (confirmClose(false) && session) disconnect(); break;
        default: return;
        }
    }
    redraw();
}

void Window::positionIme() {
    if (width <= 0 || height <= top()) return;
    auto context = ImmGetContext(hwnd);
    if (!context) return;
    auto anchor = view.inputAnchor(inputClick);
    // Reserve room for a horizontal Pinyin list. Windows makes the final
    // placement decision for other IMEs and small windows.
    const int line = px(22);
    const int listHeight = px(110);
    const int x = std::clamp(anchor.x, 0, std::max(0, width - px(600)));
    int y = anchor.y + top() + px(12);
    if (y + listHeight > height) y = top() + anchor.y - listHeight;
    y = std::clamp(y, top(), std::max(top(), height - line));
    COMPOSITIONFORM composition{CFS_POINT, {x, y}, {}};
    CANDIDATEFORM candidates{0, CFS_EXCLUDE, {x, y}, {x, y, x + 1, y + line}};
    ImmSetCompositionWindow(context, &composition);
    ImmSetCandidateWindow(context, &candidates);
    ImmReleaseContext(hwnd, context);
}

void Window::trackImePointer(Point p) {
    if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= toolsBottom()) {
        toolbarPointer.reset();
        return;
    }
    // The candidate window can trigger another hit test and mouse move
    // without moving the pointer. A click at that same spot still counts.
    if (composing && (toolbarPointer != p || (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
                      (GetAsyncKeyState(VK_RBUTTON) & 0x8000)))
        cancelComposition();
    toolbarPointer = p;
}

void Window::cancelComposition() {
    highSurrogate = 0;
    if (!composing) return;
    composing = false;
    if (auto context = ImmGetContext(hwnd)) {
        ImmNotifyIME(context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmReleaseContext(hwnd, context);
    }
}

void Window::imeCharacter(wchar_t unit) {
    if (!viewing || !windowsIme || !composing || readOnly || inputPaused() || GetFocus() != hwnd) return;
    if (IS_HIGH_SURROGATE(unit)) {
        highSurrogate = unit;
        return;
    }
    if (IS_LOW_SURROGATE(unit)) {
        if (highSurrogate) {
            session->character(0x10000 + ((highSurrogate - 0xd800) << 10) + unit - 0xdc00);
            clipNotice(tr(L"若字符未显示，可在 Mac 应用中选「编辑 → 表情与符号」",
                          L"Missing character? In the Mac app, choose Edit → Emoji & Symbols."));
        }
    } else session->character(unit);
    highSurrogate = 0;
}

void Window::resetInput() {
    cancelComposition();
    showTip = false;
    leftCtrlDown = pasteOnSuccess = allowFinderKey = false;
    heldKeys.clear();
    shortcutModifiers = panKey = 0;
    pressed = Empty;
    panning = false;
    mask = wheelDelta = horizontalDelta = 0;
    lastButton = 0;
    if (GetCapture() == hwnd) ReleaseCapture();
    if (viewing) session->release();
}

void Window::pointer(UINT msg, Point p, WPARAM flags) {
    if (fullscreen && msg == WM_MOUSEMOVE && !mask && !panning && pressed == Empty) {
        bool show = p.y < px(4) || (revealBar && p.y < px(barHeight + strip()));
        if (show != revealBar) {
            revealBar = show;
            buttons.clear();
            redraw();
        }
    }
    // Microsoft Pinyin can commit the raw preedit and consume the first click
    // before WM_LBUTTONDOWN. Cancel when the pointer enters our local controls.
    if (msg == WM_MOUSEMOVE) trackImePointer(p);
    if (composing && mouseTrigger(msg, flags)) cancelComposition();
    // Releasing a bound mouse button is part of the same copy/paste gesture.
    if (mouseTrigger(msg, flags)) pasteOnSuccess = allowFinderKey = false;
    if (panning) {
        if (msg == WM_MOUSEMOVE) {
            view.pan(p.x - last.x, p.y - last.y);
            last = p;
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            redraw();
        } else if ((msg == WM_MBUTTONUP && panKey == VK_MBUTTON) ||
                   (msg == WM_LBUTTONUP && panKey == VK_LBUTTON) ||
                   (msg == WM_RBUTTONUP && panKey == VK_RBUTTON) ||
                   (msg == WM_XBUTTONUP && panKey == mouseTrigger(WM_XBUTTONDOWN, flags))) {
            panning = false;
            ReleaseCapture();
        }
        return;
    }
    if (msg == WM_MOUSEMOVE) setHover(p);
    if (pressed != Empty) {
        if (msg == WM_LBUTTONUP) {
            Id id = pressed;
            pressed = Empty;
            ReleaseCapture();
            if (hit(p) == id) action(id);
            redraw();
        }
        return;
    }
    auto target = hit(p);
    if (!mask && target == FilePanel) return;
    if (!mask && (!viewing || p.y < toolsBottom() || target == CancelFiles ||
                  target == BackToReview || target == UseFolder)) {
        if (msg == WM_RBUTTONUP && (target == Motion || target == Theme)) {
            appearanceMenu(target);
        } else if (msg == WM_LBUTTONDOWN) {
            showTip = false;
            pressed = target;
            focus = Empty;
            if (pressed != Empty) SetCapture(hwnd);
            else if (historyOpen) setHistory(false);
            redraw();
        }
        return;
    }
    if (!viewing || inputPaused() || !current()) return;

    Point local{p.x, p.y - top()};
    auto point = view.remote(local.x, local.y, mask != 0);
    if (!point) return;
    if (remoteCursor && !readOnly) SetCursor(remoteCursor);
    if (msg != WM_MOUSEMOVE) SetFocus(hwnd);
    if (auto key = mouseTrigger(msg, flags); key && !mask && GetFocus() == hwnd) {
        auto binding = findShortcut(workspace.shortcuts, {key, shortcutModifiers | mouseModifiers(flags)});
        if (runShortcut(binding, false, p)) return;
    }
    if (readOnly) return;
    int next = mask;
    switch (msg) {
    case WM_LBUTTONDOWN:
        inputClick = point;
        next |= 1;
        break;
    case WM_LBUTTONUP: next &= ~1; break;
    case WM_MBUTTONDOWN: next |= 2; break;
    case WM_MBUTTONUP: next &= ~2; break;
    case WM_RBUTTONDOWN: next |= 4; break;
    case WM_RBUTTONUP: next &= ~4; break;
    case WM_MOUSEMOVE:
        session->pointer(*point, mask, true);
        return;
    default: return;
    }
    if (next == mask) return;
    if (next) forwardModifiers();
    if (!mask && next) SetCapture(hwnd);
    if (next & ~mask) {
        DWORD now = GetMessageTime();
        auto button = next & ~mask;
        bool repeated = button == lastButton && now - lastClick <= GetDoubleClickTime() &&
                        std::abs(p.x - clickPoint.x) * 2 <= GetSystemMetrics(SM_CXDOUBLECLK) &&
                        std::abs(p.y - clickPoint.y) * 2 <= GetSystemMetrics(SM_CYDOUBLECLK);
        clickCount = repeated ? std::min(7u, clickCount + 1) : 1;
        clickPoint = p;
        lastClick = now;
        lastButton = button;
    }
    mask = next;
    session->pointer(*point, mask, false, clickCount);
    if (!mask && GetCapture() == hwnd) ReleaseCapture();
}

void Window::wheel(UINT msg, Point p, WPARAM flags) {
    if (inputPaused()) return;
    pasteOnSuccess = false;
    auto target = hit(p);
    if (p.y < toolsBottom() || panning || target == FilePanel || target == CancelFiles ||
        target == BackToReview || target == UseFolder) return;
    int delta = GET_WHEEL_DELTA_WPARAM(flags);
    if (!mask && delta && msg == WM_MOUSEWHEEL && GetFocus() == hwnd) {
        auto binding = findShortcut(workspace.shortcuts, {mouseTrigger(msg, flags), shortcutModifiers | mouseModifiers(flags)});
        if (binding == shortcut::ZoomIn || binding == shortcut::ZoomOut) {
            double amount = std::abs(delta) / double(WHEEL_DELTA);
            view.zoom(view.scale() * std::pow(1.15, binding == shortcut::ZoomIn ? amount : -amount), {p.x, p.y - top()});
            redraw();
            return;
        }
        if (view.remote(p.x, p.y - top()) && runShortcut(binding, false, p)) return;
    }
    p.y -= top();
    auto point = view.remote(p.x, p.y);
    if (!point || readOnly) return;
    forwardModifiers();
    bool horizontal = msg == WM_MOUSEHWHEEL;
    auto& pending = horizontal ? horizontalDelta : wheelDelta;
    if (session->preciseScroll) {
        // Keep sub-notch touchpad movement. Apple counts left and up as positive.
        pending += delta * 40;
        int distance = pending / WHEEL_DELTA;
        pending %= WHEEL_DELTA;
        if (distance) session->scroll(*point, horizontal ? -distance : 0, horizontal ? 0 : distance);
        return;
    }
    pending += delta;
    while (std::abs(pending) >= WHEEL_DELTA) {
        int button = horizontal ? (pending > 0 ? 64 : 32) : (pending > 0 ? 8 : 16);
        session->pointer(*point, mask | button);
        session->pointer(*point, mask);
        pending += pending > 0 ? -WHEEL_DELTA : WHEEL_DELTA;
    }
}

void Window::changeFocus(bool backwards) {
    if (buttons.empty()) return;
    auto current = GetFocus() == hwnd ? focus : static_cast<Id>(GetDlgCtrlID(GetFocus()));
    int count = int(buttons.size()), index = -1;
    for (int i = 0; i < count; ++i) {
        if (buttons[i].id == current && (!backwards || index < 0)) index = i;
    }
    // The three display profiles form one tab stop. Arrows move within it.
    auto selected = profile == Profile::Balanced ? Balanced : profile == Profile::Bandwidth ? Bandwidth : Local;
    do {
        index = (index + (backwards ? count - 1 : 1)) % count;
        focus = buttons[index].id;
    } while ((focus >= Balanced && focus <= Local && focus != selected) ||
             (count > 1 && focus == current && focus >= DeviceRow && focus < StarRow));
    if (focus == Address || focus == Username || focus == Password || focus == Search) {
        HWND edit = GetDlgItem(hwnd, focus);
        SetFocus(edit);
        SendMessageW(edit, EM_SETSEL, 0, -1);
    } else SetFocus(hwnd);
    redraw();
}

void Window::forwardModifiers() {
    for (auto& key : heldKeys) {
        if (key.forwarded) continue;
        session->key(key.id, key.symbol, true);
        key.forwarded = true;
        if (key.symbol == commandKey) leftCtrlDown = true;
    }
}

bool Window::runShortcut(shortcut::Action id, bool repeat, Point point) {
    if (id == shortcut::Count) return false;
    if (id >= shortcut::NewTab && id <= shortcut::CloseTab) {
        if (!tabbed && id != shortcut::NewTab) return false;
        if (repeat) return true;
        if (id == shortcut::NewTab) newTab();
        else if (id == shortcut::CloseTab) closeTab(false);
        else {
            auto groupTabs = tabs();
            auto index = size_t(std::ranges::find(groupTabs, this) - groupTabs.begin());
            index += id == shortcut::PreviousTab ? groupTabs.size() - 1 : 1;
            groupTabs[index % groupTabs.size()]->activateTab();
        }
        return true;
    }
    if (id == shortcut::ExitFull && !fullscreen) return false;
    if (repeat) return true;
    for (auto& key : heldKeys) key.used = true;
    if (id >= shortcut::Fit && id <= shortcut::Full) {
        static constexpr Id actions[]{Fit, Original, ViewOnly, Full};
        action(actions[id - shortcut::Fit]);
    } else if (id == shortcut::ExitFull) {
        setFullscreen(false);
    } else if (inputPaused()) {
        return true;
    } else if (id == shortcut::ZoomIn || id == shortcut::ZoomOut) {
        action(id == shortcut::ZoomIn ? Bigger : Smaller);
    } else if (id == shortcut::Pan) {
        auto image = view.bounds();
        if (mask || (image.width <= width && image.height <= height - top())) return false;
        panKey = workspace.shortcuts[id].key;
        panning = true;
        last = point;
        SetCapture(hwnd);
    } else if (id >= shortcut::FetchText) {
        return clipboardShortcut(id);
    } else if (!readOnly && !mask) {
        // Session::shortcut releases remote input. Restore held modifiers only
        // when the next ordinary keystroke or pointer action needs them.
        for (auto& key : heldKeys) key.forwarded = false;
        leftCtrlDown = false;
        sendMacShortcut(id, forceQuitViaMenu);
    }
    return true;
}

bool Window::keyboard(MSG& msg) {
    if (!selected || !IsWindowEnabled(hwnd)) return true;
    UINT key = UINT(msg.wParam);
    bool down = msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN;
    bool repeat = (msg.lParam & (1 << 30)) != 0;
    const UINT modifier = shortcutModifier(key);
    const UINT mods = heldModifiers() | shortcutModifiers;
    const auto binding = findShortcut(workspace.shortcuts, {key, mods});
    if (!viewing && binding >= shortcut::NewTab && binding <= shortcut::CloseTab &&
        (msg.hwnd == hwnd || (key >= VK_F1 && key <= VK_F12) || (mods & MOD_ALT) ||
         ((mods & MOD_CONTROL) && (key == VK_TAB || key == VK_NEXT || key == VK_PRIOR)))) {
        // Never steal text or editing shortcuts from login and search fields.
        if (runShortcut(binding, !down || repeat, {})) return true;
    }
    if (!viewing) {
        if (devicePage && down && !repeat) {
            if (key == VK_ESCAPE) {
                showDevices(Empty);
                return true;
            }
            if (key == VK_UP || key == VK_DOWN) {
                if (rows.empty()) return true;
                int index = focus >= DeviceRow && focus < StarRow ? int(rowOffset) + focus - DeviceRow : -1;
                index = index < 0 ? 0 : (index + (key == VK_DOWN ? 1 : -1) + int(rows.size())) % int(rows.size());
                rowOffset = size_t(index / 4 * 4);
                focus = Id(DeviceRow + index % 4);
                SetFocus(hwnd);
                redraw();
                return true;
            }
            if (key == VK_DELETE && msg.hwnd == hwnd && focus >= DeviceRow && focus < StarRow) {
                auto index = rowOffset + focus - DeviceRow;
                if (index < rows.size() && devicePage != Nearby) forgetDevice(rows[index]);
                return true;
            }
            if (key == VK_RETURN && (msg.hwnd == search || focus == Empty)) {
                if (rowOffset < rows.size()) deviceAction(DeviceRow);
                return true;
            }
        }
        if (msg.hwnd == hwnd && (focus == Motion || focus == Theme) &&
            (key == VK_APPS || (key == VK_F10 && GetKeyState(VK_SHIFT) < 0))) {
            if (down && !repeat) appearanceMenu(focus);
            return true;
        }
        if (msg.hwnd == hwnd && focus >= Balanced && focus <= Local && (key == VK_LEFT || key == VK_RIGHT)) {
            if (down && !repeat) {
                if (key == VK_LEFT) focus = focus == Balanced ? Local : Id(focus - 1);
                else focus = focus == Local ? Balanced : Id(focus + 1);
                action(focus);
            }
            return true;
        }
        if (!session && !historyOpen && msg.hwnd == address && key == VK_DOWN) {
            if (down && !repeat) setHistory(true);
            return true;
        }
        if (historyOpen && down) {
            int count = int(history.entries().size());
            int row = focus - RecentRow;
            if (key == VK_ESCAPE) {
                setHistory(false);
                return true;
            }
            if ((key == VK_UP || key == VK_DOWN) && count) {
                if (row < 0 || row >= count) row = key == VK_UP ? 0 : count - 1;
                focus = Id(RecentRow + (row + count + (key == VK_UP ? -1 : 1)) % count);
                hover = Empty;
                redraw();
                return true;
            }
            if (key == VK_DELETE && row >= 0 && row < count) {
                if (!repeat) historyAction(Id(RemoveRow + row));
                return true;
            }
        }
        if (key == VK_TAB) {
            if (down) changeFocus(GetKeyState(VK_SHIFT) < 0);
        } else if (key == VK_RETURN || (key == VK_SPACE && msg.hwnd == hwnd)) {
            if (down && !repeat) {
                if (msg.hwnd == hwnd && focus != Empty) action(focus);
                else action(Connect);
            }
        } else if (key == VK_ESCAPE && session) {
            if (down) disconnect();
        } else return false;
        return true;
    }
    if (!current() || GetFocus() != hwnd) return true;
    if (key == VK_F4 && (msg.lParam & (1 << 29))) return false;
    if (key == VK_ESCAPE && choosingFolder && !composing) {
        if (down && !repeat) chooseFolder(false);
        return true;
    }
    if (windowsIme && (composing || key == VK_PROCESSKEY)) {
        // Microsoft Pinyin may deliver only the release of the view-only key.
        // A release can stop control but must never restore it.
        if (binding == shortcut::ViewOnly && !readOnly && (!down || !repeat)) action(ViewOnly);
        return true;
    }
    if (panning && !down && key == panKey) {
        panning = false;
        ReleaseCapture();
        return true;
    }
    if (modifier) {
        if (down) shortcutModifiers |= modifier;
        else shortcutModifiers &= ~modifier;
    }
    if (down && !repeat) pasteOnSuccess = allowFinderKey = false;
    if (down && binding != shortcut::Count) {
        POINT cursor{};
        if (binding == shortcut::Pan) {
            GetCursorPos(&cursor);
            ScreenToClient(hwnd, &cursor);
        }
        if (runShortcut(binding, repeat, {int(cursor.x), int(cursor.y)})) return true;
    }
    if (readOnly || inputPaused()) return true;
    int id = int(key) | (int((msg.lParam >> 16) & 0x1ff) << 8);
    if (modifier) {
        auto held = std::ranges::find(heldKeys, id, &HeldModifier::id);
        if (down && !repeat && held == heldKeys.end()) {
            // Wait for a possible custom shortcut before forwarding its modifiers.
            heldKeys.push_back({id, keysym(key, msg.lParam, macKeys)});
            bool custom = false;
            for (size_t i = 0; i < workspace.shortcuts.size(); ++i)
                if (workspace.shortcuts[i] != defaultShortcuts[i] && (workspace.shortcuts[i].modifiers & modifier))
                    custom = true;
            if (!custom) forwardModifiers();
        } else if (!down && held != heldKeys.end()) {
            if (!held->used && !held->forwarded) session->key(id, held->symbol, true);
            if (held->symbol == commandKey) leftCtrlDown = false;
            session->key(id, 0, false);
            heldKeys.erase(held);
        }
        return true;
    }
    if (down && !repeat) forwardModifiers();
    auto symbol = down ? keysym(key, msg.lParam, macKeys, leftCtrlDown) : 0;
    if (!down || symbol) session->key(id, symbol, down, repeat);
    return true;
}

} // namespace fit
