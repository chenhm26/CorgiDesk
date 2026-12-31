#include "window.hpp"
#include "keyboard.hpp"
#include "native_image.hpp"
#include "windows_clip.hpp"
#include <imm.h>

namespace fit {

void Window::changeCursor(std::unique_ptr<CursorImage> image) {
    cursorImage = std::move(image);
    updateCursor();
}

void Window::updateCursor() {
    auto old = remoteCursor;
    remoteCursor = cursorImage ? makeCursor(*cursorImage, workspace.pointerSettings.scaleCursor ? scale : 1.f) : nullptr;
    POINT p{};
    bool inside = GetCursorPos(&p) && WindowFromPoint(p) == hwnd && ScreenToClient(hwnd, &p) &&
                  viewing && !panning && !readOnly && !inSidebar({int(p.x), int(p.y)}) && view.remote(p.x, p.y - top());
    if (inside || (old && GetCursor() == old))
        SetCursor(inside && remoteCursor ? remoteCursor : LoadCursorW(nullptr, IDC_ARROW));
    if (old) DestroyIcon(old);
}

Window::Id Window::hit(Point p) const {
    float x = p.x / scale, y = p.y / scale;
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        auto& r = it->rect;
        if (it->inBody && (y < strip() + headerHeight || y >= strip() + 474 - homeOverflow)) continue;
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
    if (viewing && motion) {
        readOnlySwitch.start(readOnly, GetTickCount64());
        animateUntil(readOnlySwitch.end);
    }
    readOnly = !readOnly;
    if (readOnly) {
        lockOnLeave = false;
        shareClipboard = false;
    }
    if (viewing) {
        session->viewOnly(readOnly);
        if (readOnly) {
            // Revoke before resuming control can accept another file or paste.
            cancelTransfer();
            clip.scope = ClipboardScope::Off;
            applyClipboard();
            clipNotice(tr(L"只读模式已开启，键鼠和共享已关闭", L"View only. Input and sharing are off."));
        } else {
            clipNotice(tr(L"已恢复控制，共享仍关闭", L"Control restored. Sharing remains off."));
        }
    }
    redraw();
}

// Keep native menu text, state and keyboard navigation. Only replace the paint
// and spacing, and leave high-contrast menus entirely under Windows control.
static void prepareMenu(HMENU menu, std::vector<std::pair<HMENU, UINT>>& rows) {
    for (int i = 0, n = GetMenuItemCount(menu); i < n; ++i) {
        MENUITEMINFOW item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_FTYPE | MIIM_DATA;
        if (!GetMenuItemInfoW(menu, i, TRUE, &item)) continue;
        item.fType |= MFT_OWNERDRAW;
        item.dwItemData = rows.size();
        rows.emplace_back(menu, UINT(i));
        SetMenuItemInfoW(menu, i, TRUE, &item);
        if (auto sub = GetSubMenu(menu, i)) prepareMenu(sub, rows);
    }
}

static HBRUSH styleMenu(HMENU menu, Color surface, std::vector<std::pair<HMENU, UINT>>& rows) {
    MENUINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND | MIM_STYLE | MIM_APPLYTOSUBMENUS;
    info.dwStyle = MNS_NOCHECK;
    info.hbrBack = CreateSolidBrush(nativeColor(surface));
    if (!info.hbrBack) return nullptr;
    if (!SetMenuInfo(menu, &info)) {
        DeleteObject(info.hbrBack);
        return nullptr;
    }
    prepareMenu(menu, rows);
    return info.hbrBack;
}

namespace {
wchar_t menuGlyph(UINT command) {
    switch (command) {
    case 501: return L'\uE7F4'; // System theme
    case 502: return L'\uE706';
    case 503: return L'\uE708';
    case 507: return L'\uE767';
    case 516: return L'\uE714';
    case 517: return L'\uE72E';
    case 87:  return L'\uE72C';
    case 511: return L'\uE736';
    case 512: return L'\uEA18';
    case 513: return L'\uE946';
    default:  return 0;
    }
}

struct MenuRow {
    wchar_t label[256]{};
    UINT command;
    wchar_t glyph;
    int top, bottom;

    MenuRow(HMENU menu, UINT index) : command(GetMenuItemID(menu, index)), glyph(menuGlyph(command)),
        top(index == 0 ? 5 : 0), bottom(int(index) + 1 == GetMenuItemCount(menu) ? 5 : 0) {
        GetMenuStringW(menu, index, label, std::size(label), MF_BYPOSITION);
    }

    bool heading() const { return command == 0 && *label; }
    int size() const { return heading() ? 12 : 14; }
    int left() const { return glyph ? 42 : 16; }
    bool toggle() const { return command == 507 || command == 516 || command == 517; }
    int right() const { return toggle() ? 60 : heading() ? 16 : 36; }
};
} // namespace

bool Window::measureMenu(MEASUREITEMSTRUCT& item) {
    if (item.CtlType != ODT_MENU || item.itemData >= menuRows.size()) return false;
    auto [menu, index] = menuRows[item.itemData];
    MenuRow row(menu, index);
    float text = canvas.textWidth(row.label, row.size(), true);
    item.itemWidth = px(std::max(174, row.left() + int(text) + row.right()));
    item.itemHeight = px(row.top + (!*row.label ? 11 : row.heading() ? 28 : 38) + row.bottom);
    return true;
}

bool Window::drawMenu(const DRAWITEMSTRUCT& item) const {
    if (item.CtlType != ODT_MENU || item.itemData >= menuRows.size()) return false;
    auto [menu, index] = menuRows[item.itemData];
    if (reinterpret_cast<HMENU>(item.hwndItem) != menu) return false;
    MenuRow row(menu, index);
    auto r = item.rcItem;
    const float w = (r.right - r.left) / scale;
    const float y = float(row.top), h = (r.bottom - r.top) / scale - y - row.bottom;
    const bool disabled = item.itemState & (ODS_DISABLED | ODS_GRAYED);
    const bool hot = !disabled && (item.itemState & ODS_SELECTED);
    const bool checked = item.itemState & ODS_CHECKED;
    const bool toggle = row.toggle();
    const bool selected = checked && !toggle;
    try {
        // A popup can repaint during a session. Keep its DC separate from the desktop surface.
        auto c = canvas;
        c.preparePrint(item.hDC, r);
        c.begin(ui.surface);
        c.ui(scale);
        if (!*row.label) {
            c.line(16, h / 2, w - 16, h / 2, ui.separator);
        } else {
            if (hot || selected)
                c.fill(box(5, y + 1, w - 10, h - 2), hot ? ui.hover : ui.wash, 7);
            if (row.glyph)
                c.symbol(row.glyph, box(15, y, 18, h), 16, selected ? ui.accent : ui.muted);
            const auto ink = row.heading() ? ui.muted : disabled ? ui.disabled : selected ? ui.accent : ui.ink;
            c.label(row.label, box(row.left(), y, w - row.left() - row.right(), h),
                    row.size(), ink, selected || row.heading());
            if (toggle) {
                auto track = box(w - 50, y + h / 2 - 9, 34, 18);
                c.fill(track, checked ? ui.primary : ui.track, 9);
                c.dot(track.left + (checked ? 25 : 9), y + h / 2, 6.5f, ui.primaryInk);
            } else if (selected) {
                c.symbol(L'\uE73E', box(w - 32, y, 18, h), 14, ui.accent);
            }
        }
        if (SUCCEEDED(c.finish())) return true;
    } catch (HRESULT) {
        OutputDebugStringW(L"CorgiDesk: Direct2D could not draw a menu row.\n");
    }
    // Keep the menu usable if the display driver cannot bind the popup DC.
    OutputDebugStringW(L"CorgiDesk: using basic menu rendering.\n");
    auto saved = SaveDC(item.hDC);
    FillRect(item.hDC, &r, background(item.hDC, hot ? ui.hover : ui.surface));
    SelectObject(item.hDC, font);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, nativeColor(disabled ? ui.disabled : ui.ink));
    r.left += px(16);
    if (checked) {
        RECT check{r.right - px(32), r.top, r.right - px(12), r.bottom};
        DrawFrameControl(item.hDC, &check, DFC_MENU, DFCS_MENUCHECK);
        r.right = check.left;
    }
    DrawTextW(item.hDC, row.label, -1, &r, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(item.hDC, saved);
    return true;
}

int Window::trackMenu(HMENU menu, Id anchor) {
    auto before = interruptions;
    // Keep the login dropdowns over the mode panel, clear of the address and Recent.
    const UINT alignment = anchor == Settings ? TPM_LEFTALIGN : anchor == Help ? TPM_CENTERALIGN : TPM_RIGHTALIGN;
    POINT at{};
    for (const auto& button : buttons) {
        if (button.id == anchor) {
            const auto& r = button.rect;
            float x = r.right;
            if (alignment == TPM_LEFTALIGN) x = r.left;
            if (alignment == TPM_CENTERALIGN) x = (r.left + r.right) / 2;
            at = {std::lround(x * scale), viewing && anchor != TabList && anchor < SideClose
                ? toolsBottom() : std::lround((r.bottom + 5) * scale)};
            break;
        }
    }
    ClientToScreen(hwnd, &at);
    resetInput();
    auto brush = ui.highContrast ? nullptr : styleMenu(menu, ui.surface, menuRows);
    activeMenu = anchor;
    if (!viewing) redraw();
    int choice = TrackPopupMenu(menu, alignment | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, hwnd, nullptr);
    activeMenu = Empty;
    if (!viewing) redraw();
    menuRows.clear();
    DestroyMenu(menu);
    if (brush) DeleteObject(brush);
    if (!viewing || anchor == TransferMenu || anchor == Settings || anchor == Help || anchor == SideHelp ||
        anchor == SideApp || anchor == SideZoom || anchor == TabList)
        return IsWindow(hwnd) ? choice : 0;
    return session && viewing && !inputPaused() && interruptions == before ? choice : 0;
}

const wchar_t* Window::transferRestriction(bool media) const {
    if (inputPaused()) return tr(L"连接不稳定，传输已暂停", L"Connection unstable. Transfers paused.");
    if (!session->encrypted) return tr(L"传图片和文件需要加密连接", L"Images and files require encryption");
    if (readOnly) return tr(L"关闭只读模式后可传输", L"Turn off view only to transfer");
    if (!clip.available) return tr(L"此 Mac 未提供原生剪贴板", L"Mac clipboard unavailable");
    if (!clip.enabled()) return tr(L"本次连接未开启共享", L"Sharing is off for this session");
    if (media && !clip.full())
        return tr(L"仅文字互传，可在共享设置中开启图片和文件", L"Text only. Enable images and files in sharing settings.");
    return nullptr;
}

int Window::chooseTransfer(bool busy) {
    auto menu = CreatePopupMenu();
    if (!menu) return 0;
    auto reason = transferRestriction(true);
    bool images = !reason && !busy, files = images && session->appleFiles;
    auto branch = [&](const wchar_t* name, bool available) {
        auto sub = CreatePopupMenu();
        if (sub && !AppendMenuW(menu, MF_POPUP | (available ? 0 : MF_GRAYED), reinterpret_cast<UINT_PTR>(sub), name)) {
            DestroyMenu(sub);
            sub = nullptr;
        }
        return sub;
    };
    AppendMenuW(menu, files ? MF_STRING : MF_GRAYED, 69, tr(L"文件管理器…", L"File manager…"));
    AppendMenuW(menu, MF_STRING, 70, tr(L"传输任务…", L"Transfer tasks…"));
    if (busy) {
        AppendMenuW(menu, MF_STRING, 64, tr(L"取消当前传输", L"Cancel current transfer"));
    } else if (auto send = branch(tr(L"发送到 Mac", L"Send to Mac"), files)) {
        AppendMenuW(send, MF_STRING, 63, tr(L"选择文件…", L"Choose files…"));
        AppendMenuW(send, MF_STRING, 67, tr(L"选择文件夹…", L"Choose a folder…"));
        AppendMenuW(send, MF_STRING, 65, tr(L"已复制的项目…", L"Copied Windows items…"));
        AppendMenuW(send, MF_STRING, 68, tr(L"发往访达所选文件夹…", L"Send to selected Finder folder…"));
    }
    if (auto receive = branch(tr(L"接收到 Windows", L"Receive on Windows"), files)) {
        AppendMenuW(receive, MF_STRING, 66, tr(L"从访达复制到剪贴板…", L"Copy from Finder to clipboard…"));
        AppendMenuW(receive, MF_STRING, 62, tr(L"将访达已复制项目另存为…", L"Save items copied in Finder as…"));
    }
    if (auto image = branch(tr(L"剪贴板图片", L"Clipboard image"), images)) {
        AppendMenuW(image, MF_STRING, 61, tr(L"复制到 Mac", L"Copy to Mac"));
        AppendMenuW(image, MF_STRING, 60, tr(L"复制到 Windows", L"Copy to Windows"));
    }
    AppendMenuW(menu, inputPaused() ? MF_GRAYED : MF_STRING, 71, tr(L"共享设置…", L"Sharing settings…"));
    if (!reason && !files) reason = busy ? tr(L"当前传输结束后可继续", L"Wait for the current transfer") :
        tr(L"此 Mac 仅支持剪贴板图片和文字", L"This Mac supports clipboard images and text only");
    if (reason) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_GRAYED, 0, reason);
    }
    return trackMenu(menu, TransferMenu);
}

void Window::transferMenu() {
    const auto before = interruptions;
    while (viewing && session && current() && before == interruptions) {
        const bool busy = transferDeadline || pendingCopy;
        const int choice = chooseTransfer(busy);
        if (choice == 70) return showTasks();
        if (!choice || !viewing || !session || !current() || inputPaused() || before != interruptions) return;
        if (choice == 71) {
            const bool shared = clip.full();
            configureClipboard();
            // A new grant returns to a fresh menu. Only a new selection can initiate a transfer.
            if (!shared && clip.full()) continue;
            return;
        }
        if (choice == 64 && busy && (transferDeadline || pendingCopy)) return nativeTransfer(64);
        if (transferRestriction(true) || transferDeadline || pendingCopy || busy) return;
        if (choice == 69 && session->appleFiles) return showFileManager();
        if (choice == 60 || choice == 61 || (session->appleFiles && choice >= 62 && choice <= 68 && choice != 64))
            nativeTransfer(choice);
        return;
    }
}

void Window::action(Id id) {
    if (!selected || !hwnd || !IsWindowEnabled(hwnd)) return;
    if (id >= AddTab && id < TabEnd) return tabAction(id);
    playIcon(id);
    if (id == Brand) return openDevices();
    if (id == Sidebar) return setSidebar(!sideOpen);
    if (id >= SideClose && id < IconCount) return sideAction(id);
    if (id == Settings || id == Help || id == Language) return appMenu(id);
    if (id == Details) return showDiagnostics();
    if (id == Tasks) return showTasks();
    if (viewing && id == OpenFolder) {
        auto item = savedDownload.lock();
        if (!item || noticeKind != NoticeKind::DownloadSaved || notice.empty() || GetTickCount64() >= noticeUntil)
            return;
        notice.clear();
        savedDownload.reset();
        return openTransferFolder(*item);
    }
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
        case HomeSearch: SetFocus(homeSearch); break;
        case ClearHomeFilter:
            SetWindowTextW(homeSearch, L"");
            SetFocus(homeSearch);
            break;
        case RememberPassword: case RemovePassword: case ChangePassword: return passwordAction(id);
        case WatchMac: case ControlMac:
            if ((id == WatchMac) != readOnly) toggleReadOnly();
            break;
        case RememberAddress: case RememberAccount: toggleRemember(id); break;
        case Guide: showGuide(); break;
        case UserHelp:
            userHelp = !userHelp;
            if (macList) layoutFields();
            if (userHelp) customizeModes = false;
            break;
        case MyMacs: listMacs(!devices.find(getText(address)) && !history.find(getText(address)), true); break;
        case LoginOptions: expandLogin(); break;
        case TestConnection: testConnection(); break;
        case CancelTest:
            if (checkingService()) cancelCheck();
            break;
        case CheckDetails: checkDetails(); break;
        case ReviewTarget: reviewTarget(false); break;
        case Reveal: showPassword(!reveal); break;
        case CustomizeModes:
            userHelp = false;
            customizeModes = !customizeModes;
            break;
        case UseRecommendation:
            tcpVirtual = virtualSession();
            highPerformance = false;
            autoProfile = true;
            resume.reset();
            if (focus == UseRecommendation) focus = CustomizeModes;
            break;
        case Balanced: case Bandwidth: case Local:
            autoProfile = false;
            profile = id == Balanced ? Profile::Balanced : id == Bandwidth ? Profile::Bandwidth : Profile::Local;
            break;
        case CtrlInfo: explainCtrl = !explainCtrl; break;
        case CopyKeys:
            if (shareClipboard && macKeys && !readOnly) copyKeys = !copyKeys;
            break;
        case HighPerformance: case TcpVirtual:
            if (!virtualSession()) break;
            if (id == HighPerformance) {
                profile = selectedProfile();
                autoProfile = false;
            }
            [[fallthrough]];
        case StandardMode: case VirtualDisplay:
            if (selectedChoice(id) != id) {
                playIcon(Status);
                highPerformance = id == HighPerformance;
                tcpVirtual = id == TcpVirtual || id == VirtualDisplay;
                resume.reset();
            }
            break;
        case Standard: case RetryTcp:
            highPerformance = false;
            tcpVirtual = id == RetryTcp;
            resume.reset();
            clearPassword();
            SetFocus(password);
            break;
        case MacKeys: macKeys = !macKeys; break;
        case Clipboard:
            if (!readOnly) {
                shareClipboard = !shareClipboard;
            }
            break;
        case ViewOnly: toggleReadOnly(); break;
        case Connect:
            if (session) disconnect();
            else beginSession();
            break;
        default: return;
        }
    } else {
        if (inputPaused() && id != Disconnect && id != CancelFiles && id != Full && id != TransferMenu &&
            id != Fit && id != Original && id != Smaller && id != Bigger) return;
        switch (id) {
        case ViewOnly: toggleReadOnly(); break;
        case Full: setFullscreen(!fullscreen); break;
        case Fit: view.adapt(); break;
        case Original: view.original(); break;
        case Smaller: case Bigger:
            view.zoom(view.scale() * (id == Bigger ? 1.2 : 1.0 / 1.2),
                      {viewportWidth() / 2, (height - top()) / 2});
            break;
        case Refresh: session->refresh(); break;
        case TransferMenu: transferMenu(); break;
        case BackToReview: chooseFolder(false); break;
        case UseFolder: chooseFolder(true); break;
        case CancelFiles:
            if (!fileQueue.empty()) nativeTransfer(64);
            break;
        case QuickText: toggleTextSharing(); break;
        case Clipboard: configureClipboard(); break;
        case DisconnectOptions: disconnectMenu(); break;
        case Disconnect: requestDisconnect(lockOnLeave); break;
        default: return;
        }
    }
    redraw();
}

void Window::positionIme() {
    if (visibleWidth() <= 0 || height <= top()) return;
    auto context = ImmGetContext(hwnd);
    if (!context) return;
    auto anchor = view.inputAnchor(inputClick);
    // Reserve room for a horizontal Pinyin list. Windows makes the final
    // placement decision for other IMEs and small windows.
    const int line = px(22);
    const int listHeight = px(110);
    const int x = std::clamp(anchor.x, 0, std::max(0, visibleWidth() - px(600)));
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
    if (p.x < 0 || p.x >= width || p.y < 0 || (p.y >= toolsBottom() && !inSidebar(p))) {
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
    imeResult.clear();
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
    if (pasteSpecial) {
        // The default IME window delivers the committed text one UTF-16 unit
        // at a time. Keep its prefix until we know which path the result needs.
        if (unit >= 32 && (unit < 0x7f || unit >= 0xa0) && imeResult.size() <= clipLimit)
            imeResult += unit;
        return;
    }
    if (IS_HIGH_SURROGATE(unit)) {
        highSurrogate = unit;
        return;
    }
    if (IS_LOW_SURROGATE(unit)) {
        if (highSurrogate) {
            session->character(0x10000 + ((highSurrogate - 0xd800) << 10) + unit - 0xdc00);
            if (clip.enabled())
                clipNotice(tr(L"若出现漏字，可在「输入法」中选「特殊字符用粘贴」",
                              L"Missing text? Choose Paste special characters under Input method."));
            else
                clipNotice(tr(L"若字符未显示，可在 Mac 应用中选「编辑 → 表情与符号」",
                              L"Missing character? In the Mac app, choose Edit → Emoji & Symbols."));
        }
    } else session->character(unit);
    highSurrogate = 0;
}

void Window::endComposition() {
    bool commit = composing && !imeResult.empty() && viewing && current() && windowsIme &&
                  pasteSpecial && !transferRestriction() && GetFocus() == hwnd;
    composing = false;
    highSurrogate = 0;
    if (commit) {
        if (imePasting) deferIme({std::move(imeResult)});
        else sendImeText(imeResult);
    }
    imeResult.clear();
}

void Window::sendImeText(std::wstring_view text) {
    auto special = [](wchar_t c) {
        return IS_HIGH_SURROGATE(c) || IS_LOW_SURROGATE(c) || c == 0xfe0f || c == 0x200d;
    };
    if (text.size() > clipLimit) return clipStatus(ClipCode::TooLarge);
    if (!std::ranges::any_of(text, special)) {
        for (auto c : text) session->character(c);
        return;
    }
    auto data = fromWindows(text);
    if (data.code != ClipCode::Text) return clipStatus(data.code);
    if (transferDeadline || pendingCopy || !clipboardFocus(hwnd))
        return clipNotice(tr(L"暂时无法粘贴，请核对文稿后重试", L"Cannot paste now. Check the document before retrying."));
    imePasting = true;
    transferDeadline = GetTickCount64() + 10000;
    session->pushClipboard(std::move(data.text));
}

// Do not let the next committed word or keystroke overtake a verified paste.
void Window::deferIme(ImeEvent event) {
    if (afterPaste.size() < 128) {
        afterPaste.push_back(std::move(event));
        return;
    }
    cancelImePaste();
    clipNotice(tr(L"待输入内容过多，已取消粘贴。请核对文稿", L"Too much pending input. Paste canceled. Check the document."));
}

void Window::cancelImePaste() {
    // Invalidate the outstanding read-back token as soon as the target changes.
    if (imePasting) cancelClipboardRequest();
}

void Window::finishImePaste() {
    imePasting = false;
    while (!imePasting && !afterPaste.empty()) {
        auto event = std::move(afterPaste.front());
        afterPaste.pop_front();
        if (!event.text.empty()) sendImeText(event.text);
        else session->key(event.key, event.symbol, event.symbol != 0, event.repeat);
    }
}

void Window::resetInput() {
    ++inputRevision;
    cancelImePaste();
    cancelComposition();
    showTip = false;
    leftCtrlDown = pasteOnSuccess = allowFinderKey = false;
    heldKeys.clear();
    shortcutModifiers = panKey = 0;
    pressed = Empty;
    panning = false;
    mask = 0;
    scrollDeltas = {};
    lastButton = 0;
    if (GetCapture() == hwnd) ReleaseCapture();
    if (viewing) session->release();
}

void Window::pointer(UINT msg, Point p, WPARAM flags) {
    if (fullscreen && msg == WM_MOUSEMOVE && !mask && !panning && pressed == Empty) {
        bool show = focus != Empty || sideOpen || activeMenu || choosingFolder || p.y < px(4) || (revealBar && p.y < px(barHeight + strip()));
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
    if (mouseTrigger(msg, flags)) {
        ++inputRevision;
        cancelImePaste();
        pasteOnSuccess = allowFinderKey = false;
    }
    if (inSidebar(p) && (mask || panning)) {
        resetInput();
        return;
    }
    if (!sideOpen && inSidebar(p) && pressed == Empty) return;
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
            if (hit(p) == id) {
                if (inSidebar(p)) sideAction(id);
                else action(id);
            }
            redraw();
        }
        return;
    }
    auto target = hit(p);
    if (!mask && target == FilePanel) return;
    if (!mask && (!viewing || p.y < toolsBottom() || inSidebar(p) || target == CancelFiles ||
                  target == BackToReview || target == UseFolder || target == OpenFolder)) {
        if (msg == WM_RBUTTONUP && devicePage && target >= DeviceRow && target < DeviceEnd) {
            deviceAction(Id(MoreRow + (target - DeviceRow) % 4));
        } else if (msg == WM_RBUTTONUP && (target == Disconnect || target == DisconnectOptions)) {
            disconnectMenu();
        } else if (msg == WM_LBUTTONDOWN) {
            if (inSidebar(p)) {
                resetInput();
                sideFocus = target == Empty ? SideClose : target;
            }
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
    if (msg != WM_MOUSEMOVE) {
        if ((focus != Empty || sideFocus != Empty) && mouseTrigger(msg, flags)) {
            focus = sideFocus = Empty;
            shortcutModifiers = 0;
            redraw();
        }
        SetFocus(hwnd);
    }
    if (auto key = mouseTrigger(msg, flags); key && !mask && GetFocus() == hwnd) {
        auto binding = findShortcut(activeShortcuts(), {key, shortcutModifiers | mouseModifiers(flags)});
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
        session->pointer(*point, mask, true, 0, canvas.desktopSize());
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
    session->pointer(*point, mask, false, clickCount, canvas.desktopSize());
    if (!mask && GetCapture() == hwnd) ReleaseCapture();
}

bool Workspace::touchpadInput() const {
    INPUT_MESSAGE_SOURCE source{};
    return touchpadAvailable && GetCurrentInputMessageSource(&source) && source.deviceType == IMDT_TOUCHPAD;
}

void Window::wheel(UINT msg, Point p, WPARAM flags) {
    bool touchpad = workspace.touchpadInput();
    if (inSidebar(p)) {
        if (sideOpen && msg == WM_MOUSEWHEEL) {
            sideWheel += 64 * GET_WHEEL_DELTA_WPARAM(flags);
            scrollSidebar(sideScroll - sideWheel / WHEEL_DELTA);
            sideWheel %= WHEEL_DELTA;
        }
        return;
    }
    if (inputPaused()) return;
    ++inputRevision;
    cancelImePaste();
    pasteOnSuccess = false;
    auto target = hit(p);
    if (p.y < toolsBottom() || panning || target == FilePanel || target == CancelFiles ||
        target == BackToReview || target == UseFolder || target == OpenFolder) return;
    int delta = GET_WHEEL_DELTA_WPARAM(flags);
    if (!mask && delta && msg == WM_MOUSEWHEEL && GetFocus() == hwnd) {
        auto binding = findShortcut(activeShortcuts(), {mouseTrigger(msg, flags), shortcutModifiers | mouseModifiers(flags)});
        if (binding == shortcut::ZoomIn || binding == shortcut::ZoomOut) {
            for (auto& key : heldKeys) key.used = true;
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
    bool precise = session->preciseScroll;
    int distance = scrollDeltas.take(delta, horizontal, touchpad, precise, workspace.pointerSettings);
    if (precise) {
        // Apple counts left and up as positive.
        if (distance) session->scroll(*point, horizontal ? -distance : 0, horizontal ? 0 : distance, canvas.desktopSize());
        return;
    }
    int button = horizontal ? (distance > 0 ? 64 : 32) : (distance > 0 ? 8 : 16);
    for (int i = 0; i < std::abs(distance); ++i) {
        session->pointer(*point, mask | button, false, 0, canvas.desktopSize());
        session->pointer(*point, mask, false, 0, canvas.desktopSize());
    }
}

void Window::changeFocus(bool backwards) {
    if (buttons.empty()) return;
    auto current = GetFocus() == hwnd ? focus : static_cast<Id>(GetDlgCtrlID(GetFocus()));
    int count = int(buttons.size()), index = -1;
    for (int i = 0; i < count; ++i) {
        if (buttons[i].id == current && (!backwards || index < 0)) index = i;
    }
    // Only the checked radio in each visible group participates in tab order.
    do {
        index = (index + (backwards ? count - 1 : 1)) % count;
        focus = buttons[index].id;
    } while (focus != selectedChoice(focus) ||
             (count > 1 && focus == current && focus >= DeviceRow && focus < StarRow));
    if (focus == Address || focus == Username || focus == Password || focus == Search || focus == HomeSearch) {
        HWND edit = GetDlgItem(hwnd, focus);
        SetFocus(edit);
        SendMessageW(edit, EM_SETSEL, 0, -1);
    } else SetFocus(hwnd);
    revealHome(focus);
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
    const bool tabCommand = id >= shortcut::NewTab && id <= shortcut::CloseTab;
    if (tabCommand && !tabbed && id != shortcut::NewTab) return false;
    if (id == shortcut::ExitFull && !fullscreen) return false;
    if (repeat) return true;
    for (auto& key : heldKeys) key.used = true;
    if (tabCommand) {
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
        if (mask || (image.width <= viewportWidth() && image.height <= height - top())) return false;
        panKey = activeShortcuts()[id].key;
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
    const auto binding = findShortcut(activeShortcuts(), {key, mods});
    if (!viewing && binding >= shortcut::NewTab && binding <= shortcut::CloseTab &&
        (msg.hwnd == hwnd || (key >= VK_F1 && key <= VK_F12) || (mods & MOD_ALT) ||
         ((mods & MOD_CONTROL) && (key == VK_TAB || key == VK_NEXT || key == VK_PRIOR)))) {
        // Never steal text or editing shortcuts from login and search fields.
        if (runShortcut(binding, !down || repeat, {})) return true;
    }
    if (!viewing) {
        if (key == VK_ESCAPE && checkingService()) {
            if (down && !repeat) cancelCheck();
            return true;
        }
        if (macList && !session && !userHelp && mods == MOD_CONTROL && key == 'K') {
            if (down && !repeat) {
                SetFocus(homeSearch);
                SendMessageW(homeSearch, EM_SETSEL, 0, -1);
            }
            return true;
        }
        if (homeOverflow && !mods && (key == VK_PRIOR || key == VK_NEXT)) {
            if (down) scrollHome(key == VK_PRIOR ? 0 : homeOverflow);
            return true;
        }
        if (homeOverflow && down && (msg.hwnd == address || msg.hwnd == username || msg.hwnd == password ||
                                     msg.hwnd == search || msg.hwnd == homeSearch))
            revealHome(Id(GetDlgCtrlID(msg.hwnd)));
        if (macList && !session && msg.hwnd == homeSearch && (key == VK_RETURN || key == VK_DOWN || key == VK_ESCAPE)) {
            if (down && !repeat) {
                if (key == VK_ESCAPE) SetWindowTextW(homeSearch, L"");
                else if (rowOffset < rows.size()) chooseMac(rows[rowOffset]);
            }
            return true;
        }
        if (macList && !session && msg.hwnd == hwnd && (focus == WatchMac || focus == ControlMac) &&
            (key == VK_LEFT || key == VK_RIGHT)) {
            if (down && !repeat) action(focus = focus == WatchMac ? ControlMac : WatchMac);
            return true;
        }
        if (userHelp && !session && key == VK_ESCAPE) {
            if (down && !repeat) action(UserHelp);
            return true;
        }
        if (macList && !session && key == VK_ESCAPE) {
            if (down && !repeat) {
                if (GetWindowTextLengthW(homeSearch)) SetWindowTextW(homeSearch, L"");
                else expandLogin();
            }
            return true;
        }
        if ((devicePage || (macList && !session && !userHelp && msg.hwnd == hwnd &&
                            focus >= DeviceRow && focus < StarRow && (key == VK_UP || key == VK_DOWN))) && down && !repeat) {
            if (key == VK_ESCAPE) {
                showDevices(Empty);
                return true;
            }
            if (key == VK_UP || key == VK_DOWN) {
                if (rows.empty()) return true;
                int index = focus >= DeviceRow && focus < StarRow ? int(rowOffset) + focus - DeviceRow : -1;
                index = index < 0 ? 0 : (index + (key == VK_DOWN ? 1 : -1) + int(rows.size())) % int(rows.size());
                auto previous = rowOffset;
                rowOffset = size_t(index / 4 * 4);
                if (rowOffset != previous && devicePage != Nearby) {
                    cancelLookup();
                    checkDevices();
                }
                focus = Id(DeviceRow + index % 4);
                SetFocus(hwnd);
                revealHome(focus);
                redraw();
                return true;
            }
            if ((key == VK_APPS || (key == VK_F10 && (mods & MOD_SHIFT))) &&
                msg.hwnd == hwnd && focus >= DeviceRow && focus < DeviceEnd) {
                deviceAction(Id(MoreRow + (focus - DeviceRow) % 4));
                return true;
            }
            if (key == VK_DELETE && msg.hwnd == hwnd && focus >= DeviceRow && focus < StarRow) {
                auto index = rowOffset + focus - DeviceRow;
                if (index < rows.size() && devicePage != Nearby) {
                    if (devicePage == DeviceHistory) removeRecent(rows[index].address);
                    else forgetDevice(rows[index]);
                }
                return true;
            }
            if (key == VK_RETURN && (msg.hwnd == search || focus == Empty)) {
                if (rowOffset < rows.size()) deviceAction(DeviceRow);
                return true;
            }
        }
        if (msg.hwnd == hwnd && (focus == StandardMode || focus == VirtualDisplay ||
                               focus == TcpVirtual || focus == HighPerformance) &&
            (key == VK_LEFT || key == VK_RIGHT)) {
            if (down && !repeat) {
                if (focus == StandardMode || focus == VirtualDisplay)
                    focus = focus == StandardMode ? VirtualDisplay : StandardMode;
                else focus = focus == TcpVirtual ? HighPerformance : TcpVirtual;
                action(focus);
            }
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
                revealHome(focus);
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
    if (down && key == VK_SPACE && msg.message == WM_SYSKEYDOWN && (msg.lParam & (1 << 29)) &&
        !(mods & (MOD_CONTROL | MOD_SHIFT)) && binding == shortcut::Count && !composing) {
        if (!repeat) {
            resetInput();
            if (fullscreen) focusToolbar();
            else SendMessageW(hwnd, WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE);
        }
        return true;
    }
    if (focus != Empty || (sideOpen && sideFocus != Empty)) {
        if (modifier) {
            if (down) shortcutModifiers |= modifier;
            else shortcutModifiers &= ~modifier;
        }
        if (binding >= shortcut::Fit && binding <= shortcut::CloseTab && binding != shortcut::ExitFull &&
            binding != shortcut::Pan && key != VK_ESCAPE && runShortcut(binding, !down || repeat, {})) return true;
        return sideFocus != Empty ? sidebarKey(key, down, repeat) : toolbarKey(key, down, repeat);
    }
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
    if (down && !repeat) {
        ++inputRevision;
        if (modifier || binding != shortcut::Count || key == VK_ESCAPE) cancelImePaste();
        pasteOnSuccess = allowFinderKey = false;
    }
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
            // Tab switching, Alt+Space and local zoom must not tap modifiers on the Mac.
            // An active remote drag still needs modifier changes immediately.
            heldKeys.push_back({id, keysym(key, msg.lParam, macKeys)});
            bool local = modifier == MOD_ALT;
            const auto& keys = activeShortcuts();
            for (size_t i = 0; i < keys.size() && !local; ++i) {
                if (!tabbed && i >= shortcut::NextTab && i <= shortcut::CloseTab) continue;
                local = (keys[i].modifiers & modifier) != 0;
            }
            if (mask || !local) forwardModifiers();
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
    if (!down || symbol) {
        if (imePasting) deferIme({{}, id, symbol, repeat});
        else session->key(id, symbol, down, repeat);
    }
    return true;
}

} // namespace fit
