#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"

#include <commctrl.h>
#include <imm.h>
#include <windowsx.h>
#include <algorithm>
#include <bit>

namespace fit {

static constexpr DWORD homeStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                                   WS_MINIMIZEBOX | WS_CLIPCHILDREN;
static constexpr DWORD viewerStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE;

// An IME can replace even the view-only key with VK_PROCESSKEY. Recover it before
// TranslateMessage, leaving candidate selection to the IME only in preview mode.
static void recoverViewerKey(MSG& msg, bool windowsIme, ShortcutKey viewOnly) {
    if (msg.wParam != VK_PROCESSKEY) return;
    if (msg.message != WM_KEYDOWN && msg.message != WM_KEYUP &&
        msg.message != WM_SYSKEYDOWN && msg.message != WM_SYSKEYUP) return;
    UINT key = msg.message == WM_KEYDOWN ? ImmGetVirtualKey(msg.hwnd) : 0;
    if (!key || key == VK_PROCESSKEY)
        key = MapVirtualKeyW((msg.lParam >> 16) & 0xff, MAPVK_VSC_TO_VK);
    if (key && (!windowsIme || viewOnly == ShortcutKey{key, heldModifiers()})) msg.wParam = key;
}

static RECT workArea(HWND hwnd) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
    return info.rcWork;
}

static double monitorRefreshHz(HWND hwnd) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info) ||
        !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) ||
        !(mode.dmFields & DM_DISPLAYFREQUENCY)) return 0;
    return mode.dmDisplayFrequency;
}

std::wstring Window::getText(HWND edit) {
    int length = GetWindowTextLengthW(edit);
    std::wstring value(length + 1, L'\0');
    value.resize(GetWindowTextW(edit, value.data(), length + 1));
    return value;
}

static std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()),
                                nullptr, 0, nullptr, nullptr);
    std::string value(n, '\0');
    if (n) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), int(text.size()),
                               value.data(), n, nullptr, nullptr);
    return value;
}

// EDIT uses a fixed gray for its cue even on a dark background. Keep the native
// cue for accessibility and draw only the empty state in the theme's text color.
static LRESULT CALLBACK editCue(HWND edit, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    const auto& ui = *reinterpret_cast<const Palette*>(data);
    if ((msg != WM_PAINT && msg != WM_PRINTCLIENT) || !ui.dark || GetWindowTextLengthW(edit))
        return DefSubclassProc(edit, msg, wp, lp);
    wchar_t cue[128]{};
    if (!Edit_GetCueBannerText(edit, cue, std::size(cue))) return DefSubclassProc(edit, msg, wp, lp);
    PAINTSTRUCT paint{};
    auto dc = wp ? reinterpret_cast<HDC>(wp) : BeginPaint(edit, &paint);
    RECT bounds{};
    GetClientRect(edit, &bounds);
    auto saved = SaveDC(dc);
    FillRect(dc, &bounds, background(dc, ui.surface));
    SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0)));
    SetTextColor(dc, nativeColor(ui.muted));
    DrawTextW(dc, cue, -1, &bounds, DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(dc, saved);
    if (!wp) EndPaint(edit, &paint);
    return 0;
}

void Window::createFields() {
    auto create = [&](Id id) {
        DWORD style = WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | (id == Password ? ES_PASSWORD : 0);
        HWND edit = CreateWindowExW(0, L"EDIT", L"", style, 0, 0, 1, 1, hwnd,
                                     reinterpret_cast<HMENU>(INT_PTR(id)), nullptr, nullptr);
        if (!edit) throw std::runtime_error("Cannot create input field");
        if (!SetWindowSubclass(edit, editCue, 1, reinterpret_cast<DWORD_PTR>(&ui)))
            throw std::runtime_error("Cannot style input field");
        SendMessageW(edit, EM_SETLIMITTEXT, id == Address ? 270 : 128, 0);
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        return edit;
    };
    address = create(Address);
    username = create(Username);
    password = create(Password);
    search = create(Search);
    homeSearch = create(HomeSearch);
    nameFields();
    layoutFields();
}

void Window::layoutFields() {
    HFONT old = font;
    font = CreateFontW(-px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
    auto move = [&](HWND edit, int x, int y, int w) {
        int top = px(strip() + y - homeScroll);
        // Constrain the native child itself. A window region alone is ignored by
        // redirected child paints (for example task previews and PrintWindow).
        int bottom = top + px(22);
        if (homeOverflow && !viewing) {
            top = std::max(top, px(strip() + headerHeight));
            bottom = std::min(bottom, px(strip() + 474 - homeOverflow));
        }
        MoveWindow(edit, px(x), top, w, std::max(0, bottom - top), TRUE);
    };
    auto place = [&](HWND edit, int row, int right, const wchar_t* cue) {
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(edit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
        int middle = fieldTop + row * fieldStep + fieldHeight / 2;
        if (macList) {
            middle = splitTop + row * splitStep + splitStep / 2;
            auto edge = edit == password ? 708 : edit == username ? 742 : 782;
            move(edit, splitValue, middle - 10, px(edge) - px(splitValue));
        } else move(edit, valueLeft, middle - 10, px(right) - px(valueLeft));
        EnableWindow(edit, !session);
        ShowWindow(edit, viewing || devicePage || filteredOut || (edit == password && useSaved) ? SW_HIDE : SW_SHOWNA);
    };
    place(address, 0, formRight - 14, tr(L"主机名或 IP 地址", L"Hostname or IP address"));
    place(username, 1, formRight - 14, tr(L"Mac 账户短名称", L"Mac short name"));
    place(password, 2, formRight - 84, tr(L"Mac 登录密码", L"Mac login password"));
    SendMessageW(search, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(
        tr(L"搜索别名、分组或地址", L"Search name, group or address")));
    move(search, 68, 97, px(326));
    ShowWindow(search, devicePage ? SW_SHOWNA : SW_HIDE);
    SendMessageW(homeSearch, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(homeSearch, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(tr(L"搜索设备", L"Search devices")));
    move(homeSearch, 52, 131, px(220));
    ShowWindow(homeSearch, macList && !session && !userHelp ? SW_SHOWNA : SW_HIDE);
    showPassword(reveal);
    if (old) DeleteObject(old);
}

void Window::positionHome() {
    RECT area = workArea(hwnd);
    float dpiScale = windowDpi(hwnd) / 96.f;
    float available = float(area.bottom - area.top) - 48 * dpiScale;
    float availableWidth = float(area.right - area.left) - 20 * dpiScale;
    // Keep the header and primary action fixed. Only the body scrolls on short displays.
    scale = std::min({dpiScale * textScale, availableWidth / homeWidth, available / (320 + strip())});
    RECT r{0, 0, px(homeWidth), std::min(px(homeHeight + strip()), int(available))};
    AdjustWindowRectExForDpi(&r, homeStyle, FALSE, 0, GetDpiForWindow(hwnd));
    int w = r.right - r.left, h = r.bottom; // The title is part of the client area.
    int x = (area.left + area.right - w) / 2;
    int y = (area.top + area.bottom - h) / 2;
    if (previousHome.right > previousHome.left) {
        x = previousHome.left;
        y = previousHome.top;
    }
    x = std::clamp(x, int(area.left), std::max(int(area.left), int(area.right) - w));
    y = std::clamp(y, int(area.top), std::max(int(area.top), int(area.bottom) - h));
    SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

void Window::setSize(int w, int h) {
    width = w;
    height = h;
    showTip = false;
    hover = Empty;
    showDetails = false;
    captionHot = 0;
    if (viewing) {
        view.resize(viewportWidth(), std::max(0, h - top()));
        if (virtualFit == VirtualFit::Automatic || virtualFit == VirtualFit::Retina) scheduleDisplay();
    } else if (address && h > 0) {
        int overflow = std::clamp(homeHeight + strip() - int(std::lround(h / scale)), 0, 234);
        if (overflow != homeOverflow) {
            homeOverflow = overflow;
            homeScroll = std::min(homeScroll, overflow);
            layoutFields();
        }
    }
    if (composing) positionIme();
    redraw();
}

void Window::syncHistoryChoices() {
    const auto* entry = history.find(getText(address));
    // A refresh can revoke an old choice, but must never grant a new one.
    if (historyAccount && (!entry || entry->username != *historyAccount)) {
        if (!entry) rememberAddress = false;
        rememberAccount = false;
    }
    historyAccount = entry ? std::optional(entry->username) : std::nullopt;
}

bool Window::reloadHistory() {
    bool ok = history.load();
    syncHistoryChoices();
    return ok;
}

void Window::loadHistory() {
    historyError = !reloadHistory();
    if (historyError)
        error = tr(L"无法读取本机记录。请在「最近连接」中检查。",
                   L"Cannot read local history. Open Recent to check it.");
    if (historyError || !history.needsUpgrade()) return;

    Dialog legacy{Dialog::Legacy, chinese, tr(L"未加密的连接记录", L"Unencrypted history")};
    legacy.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 501, tr(L"本机有未加密的 Mac 地址，可能还包含用户名。\r\n删除后无法恢复。",
            L"This PC stores Mac addresses and possibly usernames in plain text. Deletion is permanent."));
        SetDlgItemTextW(dialog, 502, tr(L"加密保留后，连接时会自动填入这些信息。\r\n保留期从今天起算，90 天未使用的记录会自动清理。",
            L"Encrypted entries will autofill and expire after 90 days of inactivity. The first 90 days start today."));
        SetDlgItemTextW(dialog, 503, tr(L"暂不处理会保留明文文件并暂停保存。\r\n你可以在「最近连接」中重新选择。",
            L"Deciding later keeps the plaintext file and pauses saving. Open Recent to decide later."));
        SetDlgItemTextW(dialog, IDNO, tr(L"删除记录", L"Delete entries"));
        SetDlgItemTextW(dialog, IDCANCEL, tr(L"暂不处理", L"Decide later"));
        SetDlgItemTextW(dialog, IDYES, tr(L"加密并保留", L"Encrypt and keep"));
    };
    auto result = legacy.show(hwnd);
    if (result == -1) historyError = true;
    else if (result == IDYES) historyError = !history.upgrade();
    else if (result == IDNO) historyError = !history.discardLegacy();
    if (historyError)
        error = tr(L"未能处理连接记录，明文文件可能仍在。请检查文件权限。",
                   L"Could not update history. Plaintext may remain. Check file permissions.");
}

void Window::setHistory(bool open) {
    if (open) cancelCheck();
    if (open && macList) expandLogin();
    historyOpen = open;
    playIcon(Recent);
    hover = pressed = focus = Empty;
    buttons.clear();
    if (open) {
        showPassword(false);
        const auto current = getText(address);
        const bool saved = history.find(current) != nullptr;
        const auto savedName = history.usernameFor(current);
        loadHistory();
        if (saved && (!history.find(current) || savedName != history.usernameFor(current)))
            restoreAccount();
        focus = history.entries().empty() ? Recent : RecentRow;
        SetFocus(hwnd);
    } else if (GetFocus() == hwnd) SetFocus(address);
    redraw();
}

void Window::restoreAccount() {
    syncHistoryChoices();
    rememberAddress = historyAccount.has_value();
    rememberAccount = rememberAddress && !historyAccount->empty();
    SetWindowTextW(username, rememberAccount ? historyAccount->c_str() : L"");
    clearPassword();
    redraw();
}

void Window::toggleRemember(Id id) {
    if (history.needsUpgrade()) {
        error = tr(L"保存已暂停，请在「最近连接」中处理明文记录。",
                   L"Saving paused. Open Recent to review plaintext history.");
        return;
    }
    if (id == RememberAccount && !rememberAddress) {
        error = tr(L"用户名按 Mac 保存，请先勾选「记住连接地址」。",
                   L"Select Remember address first to save a username for this Mac.");
        return;
    }
    const auto current = getText(address);
    if (History::normalize(current).empty()) {
        invalidField = Address;
        error = tr(L"请先填写有效的 Mac 地址。", L"Enter a valid Mac address first.");
        SetFocus(address);
        return;
    }
    bool& choice = id == RememberAddress ? rememberAddress : rememberAccount;
    const auto* saved = history.find(current);
    const bool removing = choice && saved && (id == RememberAddress || !saved->username.empty());
    if (removing) {
        bool removed = id == RememberAddress ? history.forget(current) : history.forgetUsername(current);
        if (!removed) {
            error = tr(L"移除失败，原记录仍可能存在。请检查文件权限后重试。",
                       L"Could not remove saved data. Check file permissions and retry.");
            return;
        }
    }
    choice = !choice;
    if (!rememberAddress) rememberAccount = false;
    if (removing) {
        syncHistoryChoices();
        refreshSavedData();
    }
}

void Window::showPassword(bool visible) {
    reveal = visible;
    SendMessageW(password, EM_SETPASSWORDCHAR, reveal ? 0 : 0x25CF, 0);
    InvalidateRect(password, nullptr, TRUE);
}

void Window::clearPassword() {
    SetWindowTextW(password, L"");
    SendMessageW(password, EM_EMPTYUNDOBUFFER, 0, 0);
    showPassword(false);
}

void Window::historyAction(Id id) {
    if (id == Recent || id == CloseRecent) {
        setHistory(id == Recent && !historyOpen);
        return;
    }
    if (!historyOpen) return;
    const auto& entries = history.entries();
    auto current = History::normalize(getText(address));
    bool reset = false;
    if (id == ClearRecent) {
        if (!clearHistory()) return;
    } else {
        bool remove = id >= RemoveRow;
        size_t i = id - (remove ? RemoveRow : RecentRow);
        if (i >= entries.size()) return;
        if (!remove) {
            if (!previousTarget) previousTarget = parseEndpoint(entries[i].address);
            SetWindowTextW(address, entries[i].address.c_str());
            setHistory(false);
            focusNextLoginField();
            return;
        }
        reset = History::same(current, entries[i].address);
        auto target = entries[i].address;
        historyError = !history.forget(target);
        if (!historyError) refreshSavedData(target);
    }
    if (!historyError && reset) SetWindowTextW(address, L"");
    focus = entries.empty() ? Recent : RecentRow;
    hover = Empty;
    buttons.clear();
    redraw();
}

bool Window::reviewTarget(bool connecting) {
    auto endpoint = parseEndpoint(getText(address));
    if (!endpoint) {
        invalidField = Address;
        error = tr(L"请先填写有效的 Mac 地址。", L"Enter a valid Mac address first.");
        SetFocus(address);
        return false;
    }
    auto name = getText(username);
    auto target = endpoint->host;
    if (target.find(L':') != std::wstring::npos) target = L"[" + target + L"]";
    target += L":" + std::to_wstring(endpoint->port);
    std::wstring text = target + L"\r\n" + (name.empty() ? tr(L"未填用户名", L"No username yet") : name);
    text += std::wstring(L"\r\n") + modeName();
    text += std::wstring(L" · ") + profileName(selectedProfile());
    text += readOnly ? tr(L" · 只读", L" · View only") : tr(L" · 可控制", L" · Control");
    text += readOnly ? tr(L"\r\n剪贴板和文件共享关闭", L"\r\nClipboard and file sharing off") :
            shareClipboard ? tr(L"\r\n开启剪贴板和文件传输", L"\r\nClipboard and file transfers on") :
                             tr(L"\r\n关闭剪贴板和文件传输", L"\r\nClipboard and file transfers off");
    text += tr(L"\r\n\r\n共享原屏和兼容 TCP 均无声音。带宽较低时可选省流量。"
               L"虚拟屏幕可能让 Mac 实体屏暂时黑屏。高性能需要双向 UDP，默认静音。\r\n"
               L"没有直达线路时，请先连接可信 VPN 或联系管理员。无公网中继，请勿把共享端口开放到公网。",
               L"\r\n\r\nShare Mac screen and Compatible TCP have no audio. Use Low bandwidth on slow links. "
               L"Virtual displays may blank the Mac screen. High Performance needs two-way UDP and starts muted.\r\n"
               L"No route or relay? Use a trusted VPN or ask your administrator. Keep the sharing port off the public Internet.");
    Dialog panel{Dialog::Target, chinese, tr(L"核对连接目标", L"Check connection target")};
    panel.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 401, tr(L"无法核验 Mac 身份。请核对完整地址、端口和账号。",
            L"Mac identity is unverified. Check the full address, port and account."));
        SetDlgItemTextW(dialog, 402, text.c_str());
        SetDlgItemTextW(dialog, 405, tr(L"请使用可信内网或已验证对端的 VPN。登录后才能协商桌面加密。",
            L"Use a trusted LAN or verified VPN. Desktop encryption is negotiated after login."));
        SetDlgItemTextW(dialog, IDCANCEL, tr(L"返回修改", L"Back to edit"));
        SetDlgItemTextW(dialog, IDOK, connecting ? tr(L"连接", L"Connect") : tr(L"知道了", L"OK"));
    };
    auto result = panel.show(hwnd);
    if (result == -1) error = tr(L"无法打开核对窗口。", L"Could not open target details.");
    return result == IDOK;
}

void Window::beginSession() {
    if (historyOpen || devicePage || filteredOut || session) return;
    if (checkingService()) return cancelCheck();
    cancelCheck();
    userHelp = false;
    error.clear();
    if (auto match = reusableSession(formDevice(), shareClipboard, tcpVirtual)) {
        clearPassword();
        return match->activateTab();
    }
    host = getText(address);
    auto endpoint = parseEndpoint(host);
    auto user = utf8(getText(username));
    if (!endpoint) {
        invalidField = Address;
        error = tr(L"请输入主机名或 IP，可在末尾加 :端口。", L"Enter a host or IP, optionally followed by :port.");
        SetFocus(address);
    } else if (user.empty() || user.size() > 63) {
        invalidField = Username;
        error = tr(L"请填写 Mac 短用户名，最长 63 字节。", L"Enter the Mac short name (up to 63 bytes).");
        SetFocus(username);
    } else {
        const auto network = workspace.network.current();
        const auto account = getText(username);
        // Recheck both the target and the network across nested modal loops.
        if (((previousTarget && previousTarget != endpoint) || network != loginNetwork || !network ||
             canvas.textWidth(host, 15) > formRight - valueLeft - 28 ||
             canvas.textWidth(getText(username), 15) > formRight - valueLeft - 28) &&
            !reviewTarget(true)) return redraw();
        auto changed = [&] {
            if (network == workspace.network.current() && getText(address) == host &&
                getText(username) == account) return false;
            clearPassword();
            error = tr(L"目标或网络已变化，请重新核对。", L"Target or network changed. Check again.");
            return true;
        };
        if (changed()) return redraw();
        if (!checkDuplicate(*endpoint)) return redraw();
        if (changed()) return redraw();
        if ((useSaved || rememberPassword) && (!loginChoice || loginChoice->username != account ||
            !History::same(loginChoice->address, History::normalize(host)) || !network || network != loginNetwork)) {
            resetLogin();
            error = tr(L"目标或网络已变化，请核对后手动输入密码。",
                       L"Target or network changed. Check and enter the password manually.");
            SetFocus(password);
            return redraw();
        }
        auto secret = useSaved ? std::wstring{} : getText(password);
        auto pass = utf8(secret);
        SecureZeroMemory(secret.data(), secret.size() * sizeof(wchar_t));
        if (!useSaved && (pass.empty() || pass.size() > 63)) {
            invalidField = Password;
            error = tr(L"请输入 Mac 登录密码，最长 63 字节。", L"Enter a Mac password of up to 63 bytes.");
            SecureZeroMemory(pass.data(), pass.size());
            SetFocus(password);
        } else {
            PasswordReader read;
            if (useSaved) {
                read = [key = *loginChoice, book = devices, watch = &workspace.network, network]
                    (const SocketAddresses& socket, std::string& result) {
                    return watch->current() == network && book.readPassword(key, passwordRoute(socket), result) &&
                           watch->current() == network;
                };
            } else if (rememberPassword && !pendingPassword.protect(pass)) {
                SecureZeroMemory(pass.data(), pass.size());
                error = tr(L"无法保护临时密码。请取消记住后再连接。",
                           L"Cannot protect the password. Uncheck Remember and try again.");
                return redraw();
            }
            clearPassword();
            sessionUser = account;
            previousTarget = endpoint;
            presetTarget = History::normalize(host);
            loginNetwork = network;
            profile = selectedProfile();
            lastReport.reset();
            focus = Empty;
            SetFocus(hwnd);
            try {
                if (macList) leaveDevices();
                session = std::make_unique<Session>(
                    Options{.endpoint = *endpoint, .username = std::move(user), .password = std::move(pass),
                            .profile = profile, .advertiseClipboard = true, .viewOnly = readOnly,
                            .highPerformance = highPerformance, .tcpVirtual = tcpVirtual,
                            .preferHardwareDecode = preferHardwareDecode,
                            .automaticProfile = autoProfile, .readPassword = std::move(read),
                            .monitorHz = highPerformance || tcpVirtual ? monitorRefreshHz(hwnd) : 0},
                    [window = hwnd] { PostMessageW(window, sessionEvent, 0, 0); });
                session->background = !current();
            } catch (const std::exception&) {
                pendingPassword.clear();
                error = tr(L"无法启动网络线程。", L"Cannot start network thread.");
            }
            layoutFields();
            tickMotion();
        }
    }
    redraw();
}

bool Window::inputPaused() const {
    return viewing && (awaitingRefresh || session->interrupted || session->done() ||
                       interruptions != session->interruptions);
}

void Window::dismissViewerDialogs() {
    if (activeMenu) EndMenu();
    if (auto dialog = GetWindow(hwnd, GW_ENABLEDPOPUP); dialog && dialog != hwnd)
        PostMessageW(dialog, WM_CLOSE, 0, 0);
}

void Window::pauseInput() {
    interruptions = session->interruptions;
    awaitingRefresh = true;
    resetInput();
    dismissViewerDialogs();
    // An already confirmed file keeps its original transaction and receipt.
    if (!richTransfer || fileQueue.empty()) cancelTransfer();
    DragAcceptFiles(hwnd, FALSE);
    notice.clear();
    redraw();
}

void Window::checkSession() {
    if (!session) return;
    // Only pay for a standby after WebView2 has successfully decoded audio.
    if (session->audioFrames) workspace.audioStandby.touch(GetTickCount64());
    if (auto cursor = session->takeCursor()) changeCursor(std::move(cursor));
    if (session->done()) {
        disconnect(session->failure());
    } else if (session->updates) {
        if (!viewing) showViewer();
        if (virtualSession()) checkDisplay();
        if (interruptions != session->interruptions) pauseInput();
        if (clip.enabled() && !inputPaused()) {
            if (auto result = session->takeClipboard()) finishTransfer(std::move(*result));
        }
        redraw();
    } else redraw();
}

void Window::showViewer() {
    interruptions = 0;
    inputClick.reset();
    awaitingRefresh = false;
    viewing = true;
    lockOnLeave = askLockOnLeave && !readOnly && session->encrypted;
    startClipboard();
    if (autoProfile) profile = session->picture().profile;
    restorePicture();
    if (session->mediaActive && session->muted && notice.empty())
        clipNotice(tr(L"Mac 已静音，可在「会话设置」开启声音", L"Mac audio muted. Turn it on in Session settings."));
    scale = windowDpi(hwnd) / 96.f;
    if (cursorImage) updateCursor();
    hover = pressed = focus = Empty;
    buttons.clear();
    GetWindowRect(hwnd, &previousHome);
    layoutFields();
    rememberCheck(true);
    if (session->encrypted && loginNetwork && loginNetwork == workspace.network.current()) {
        if (auto peer = session->addresses()) {
            auto hardware = wakeHardware(*peer);
            if (!hardware.empty() && loginNetwork == workspace.network.current())
                workspace.wakeAddresses.observe(loginNetwork, host, hardware);
        }
    }
    sessionAlias.clear();
    windowsIme = false;
    if (devices.load() && devices.find(host)) {
        if (!devices.connected(host, std::time(nullptr)))
            clipNotice(tr(L"未能更新设备的连接时间", L"Could not save the last connection time"));
        if (auto item = devices.find(host); item && !item->alias.empty())
            sessionAlias = item->alias;
        windowsIme = devices.windowsIme(host, sessionUser);
    }
    refreshShortcutProfile();
    if (workspace.shortcutReadError)
        clipNotice(tr(L"快捷键配置读取失败，已保留原文件并使用默认键位",
                      L"Could not read shortcuts. File preserved. Using defaults."));
    endpointLabel = sessionAlias.empty() ? host : fullAddress(host);
    displayName = sessionAlias.empty() ? host : sessionAlias + L" · " + endpointLabel;
    endpointWidth = canvas.textWidth(endpointLabel, 14, true);
    SetWindowTextW(hwnd, (displayName + L"  ·  CorgiDesk").c_str());
    hostWidth = canvas.textWidth(displayName, 14, true);
    // Keep the port or identifying end of a long hostname after the ellipsis.
    size_t first = endpointLabel.size() - std::min<size_t>(10, endpointLabel.size() / 2);
    if (first && first < endpointLabel.size() && IS_LOW_SURROGATE(endpointLabel[first])) --first;
    hostSuffix = endpointLabel.substr(first);
    suffixWidth = canvas.textWidth(hostSuffix, 14, true);
    SetWindowLongPtrW(hwnd, GWL_STYLE, selected ? viewerStyle : viewerStyle & ~WS_VISIBLE);
    updateSystemMenu();
    RECT area = workArea(hwnd);
    int w = std::min(px(1280), int((area.right - area.left) * 0.91));
    int h = std::min(px(850), int((area.bottom - area.top) * 0.90));
    SetWindowPos(hwnd, nullptr, (area.left + area.right - w) / 2, (area.top + area.bottom - h) / 2,
                 w, h, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    if (GetForegroundWindow() == hwnd) SetFocus(hwnd);
    lastTime = GetTickCount64();
    presented = lastBytes = renderedFrames = 0;
    rate.clear();
    codec.clear();
    rateWidth = codecWidth = 0;
    stats = tr(L"正在统计传输速率…", L"Measuring transfer rate…");
    playIcon(Brand);
    playIcon(Status);
    tickMotion();
    if (current()) playChime(true);
    SetTimer(hwnd, 1, 1000, nullptr);
    // Opening the viewer requires the first actual desktop update.
    finishPassword();
    syncHistoryChoices();
    if (rememberAddress && !history.needsUpgrade()) {
        // Selecting a device can leave the account box unchecked. Only an
        // explicit uncheck in toggleRemember should erase a recent username.
        const auto name = rememberAccount ? sessionUser : history.usernameFor(host);
        if (!history.remember(host, name)) {
            clipNotice(tr(L"连接成功，但未能加密保存记录", L"Connected, but encrypted history could not be saved"));
        } else {
            const auto* entry = history.find(host);
            rememberAddress = entry != nullptr;
            rememberAccount = rememberAccount && entry && entry->username == sessionUser;
            historyAccount = entry ? std::optional(entry->username) : std::nullopt;
        }
    }
}

void Window::setFullscreen(bool enter) {
    if (fullscreen == enter) return;
    resetInput();
    fullscreen = enter;
    revealBar = enter && (sideOpen || focus != Empty);
    hover = pressed = Empty;
    buttons.clear();
    if (enter) {
        GetWindowPlacement(hwnd, &placement);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
        auto& r = info.rcMonitor;
        SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_NOACTIVATE);
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, viewerStyle);
        updateSystemMenu();
        SetWindowPlacement(hwnd, &placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    setSize(width, height);
}

const wchar_t* Window::phaseName(Phase phase) const {
    switch (phase) {
    case Phase::Resolving: return tr(L"查找 Mac", L"Find Mac");
    case Phase::Connecting: return tr(L"连接屏幕共享", L"Connect to Screen Sharing");
    case Phase::Account: return tr(L"验证 Mac 账号", L"Verify Mac account");
    case Phase::Securing: return tr(L"建立加密桌面", L"Set up encrypted desktop");
    case Phase::Waiting: return tr(L"等待首个画面", L"Wait for first picture");
    case Phase::Desktop: return tr(L"远程桌面", L"Remote desktop");
    }
    return L"";
}

const wchar_t* Window::explain(Failure reason, Phase phase) const {
    if (phase == Phase::Resolving && reason == Failure::Timeout)
        return tr(L"查找主机超时。请检查网络，或直接填写 Mac 的 IP 地址。",
                  L"Name lookup timed out. Check the network or enter the Mac’s IP address.");
    if (phase == Phase::Connecting && reason == Failure::Timeout)
        return tr(L"连接超时。请唤醒 Mac，检查网络、端口和屏幕共享。",
                  L"Connection timed out. Wake the Mac and check the network, port and Screen Sharing.");
    if (phase == Phase::Securing && reason == Failure::Protocol)
        return tr(L"无法建立加密桌面，已停止连接。", L"Could not secure the desktop. Connection stopped.");
    if (phase == Phase::Desktop && reason == Failure::Timeout)
        return tr(L"连接已断开。15 秒内未能恢复画面，请核对网络后重新登录。",
                  L"Connection lost. No desktop recovery in 15 s. Check your network and sign in again.");
    switch (reason) {
    case Failure::None: return L"";
    case Failure::Dns: return tr(L"找不到主机，请检查地址或改用 IP。", L"Host not found. Check the name or try the IP address.");
    case Failure::Connect: return tr(L"连接失败，请检查网络、VPN、端口和 Mac 的屏幕共享。", L"Check your network, VPN, port and Mac Screen Sharing.");
    case Failure::Auth: return tr(L"登录失败。用 whoami 核对短用户名，检查共享权限和登录密码。", L"Sign-in failed. Check whoami, Screen Sharing access and the Mac password.");
    case Failure::SavedPassword: return tr(L"网络、目标或凭据已变化。未发送密码，请核对后手动输入。",
        L"Network, target or credential changed. No password sent. Check and enter it manually.");
    case Failure::AppleRequired:
        return tr(L"此设备未提供 Mac 原生屏幕共享。", L"This device does not offer native macOS Screen Sharing.");
    case Failure::EncryptionRequired:
        return tr(L"此 Mac 未提供会话加密，已停止连接。", L"This Mac did not offer session encryption. Connection stopped.");
    case Failure::Method: return tr(L"此设备不支持 Mac 账号登录。", L"This device does not support Mac account login.");
    case Failure::Timeout: return tr(L"等待远程桌面超时，请检查网络和共享权限。", L"Timed out. Check the network and sharing permissions.");
    case Failure::Size: return tr(L"远端分辨率超出限制，请调低分辨率。", L"Desktop too large. Reduce the remote resolution.");
    case Failure::Media: return tr(L"请检查 Mac、UDP 和 Windows 视频解码支持，或改用兼容 TCP。",
                                   L"Check Mac, UDP and Windows video support, or try Compatible TCP.");
    case Failure::VirtualDisplay:
        return tr(L"Mac 未确认虚拟屏幕或完整画面，请切换为共享原屏。",
                  L"Virtual display or full picture not confirmed. Try Share Mac screen.");
    case Failure::MediaNoUdp:
        return tr(L"未收到 UDP 数据。请检查双向 UDP，或改用兼容 TCP。",
                  L"No UDP received. Check both directions or try Compatible TCP.");
    case Failure::MediaNoPicture:
        return tr(L"收到 UDP 数据，但未能显示首帧。请查看连接详情或改用兼容 TCP。",
                  L"UDP arrived without a picture. See details or try Compatible TCP.");
    case Failure::Closed: return tr(L"连接已断开。", L"Connection lost.");
    case Failure::RemoteEnded: return tr(L"Mac 已结束共享，请核对目标后重新登录。",
                                          L"The Mac ended sharing. Check the target and sign in again.");
    case Failure::AppleSession:
        return tr(L"Mac 无法共享当前桌面，请检查账号的屏幕共享权限。",
                  L"Check this account's Screen Sharing permissions on the Mac.");
    case Failure::Protocol: return tr(L"连接中断或数据异常，请重连或尝试局域网模式。",
                                      L"Connection or data error. Reconnect or try Local network.");
    }
    return L"";
}

void Window::disconnect(Failure reason) {
    if (viewing && session && !highPerformance && loginNetwork && loginNetwork == workspace.network.current()) {
        advice = {loginNetwork, session->connectionProgress().elapsed(Phase::Connecting), session->slowUpdates.load()};
    }
    if (session && session->audioFrames) workspace.audioStandby.touch(GetTickCount64());
    if (reason != Failure::None && session) {
        if (reason == Failure::Connect || reason == Failure::Dns) rememberCheck(false);
        lastReport = report(reason);
        if (viewing) {
            unfinishedTransfer = !fileQueue.empty() && !scan;
            auto p = session->picture();
            resume = Resume{profile, p.profile, highPerformance, tcpVirtual, p.lossless, p.selected, p.limit, view.fit() ? 0 : view.scale()};
        }
        if (reason == Failure::RemoteEnded) resume.reset();
    } else {
        resume.reset();
        lastReport.reset();
        unfinishedTransfer = false;
    }
    restoreZoom = 0;
    virtualFit = VirtualFit::Preset;
    displayScheduled = false;
    displayReplies = 0;
    KillTimer(hwnd, displayTimer);
    KillTimer(hwnd, 1);
    DragAcceptFiles(hwnd, FALSE);
    cancelTransfer();
    clip = {};
    shareClipboard = false;
    copyKeys = true;
    forceQuitViaMenu = false;
    notice.clear();
    if (fullscreen) setFullscreen(false);
    bool wasViewing = viewing;
    if (viewing) {
        resetInput();
        dismissViewerDialogs();
        viewing = false;
    }
    windowsIme = pasteSpecial = sideOpen = false;
    paintedPanel = 0;
    sideReveal = {};
    sideFocus = Empty;
    sideItems.clear();
    readOnlySwitch = {};
    session.reset();
    pendingPassword.clear();
    rememberPassword = false;
    if (!wasViewing || reason != Failure::None) useSaved = false;
    changeCursor(nullptr);
    canvas.forgetDesktop();
    preview.reset();
    view.desktop(0, 0);
    if (wasViewing) {
        if (current()) playChime(false);
        if (selected && IsZoomed(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        SetWindowLongPtrW(hwnd, GWL_STYLE, (selected ? homeStyle | WS_VISIBLE : homeStyle) |
                         (IsIconic(hwnd) ? WS_MINIMIZE : 0));
        GetSystemMenu(hwnd, TRUE);
        SetWindowTextW(hwnd, L"CorgiDesk");
        positionHome();
    }
    hover = pressed = focus = Empty;
    buttons.clear();
    error = lastReport ? explain(reason, lastReport->progress.phase) : L"";
    if (lastReport && (lockOnLeave || lockRequested))
        error = tr(L"连接中断，无法确认锁屏结果。请在 Mac 上核对。", L"Connection lost. Lock not confirmed. Check the Mac.");
    lockOnLeave = lockRequested = false;
    playIcon(Brand);
    playIcon(Status);
    tickMotion();
    if (wasViewing && !lastReport) {
        listMacs(false);
        if (motion && macList) {
            deviceEntryEnd = GetTickCount64() + 180;
            animateUntil(deviceEntryEnd);
        }
    }
    if (reason == Failure::Dns || reason == Failure::Connect) expandLogin();
    layoutFields();
    if (current() && GetForegroundWindow() == hwnd) {
        if (useSaved) focusNextLoginField();
        else SetFocus(reason == Failure::Dns || reason == Failure::Connect ? address : password);
    }
    redraw();
}

void Window::paint(HDC print) {
    if (width <= 0 || height <= 0 || IsIconic(hwnd)) return;
    if (print) canvas.preparePrint(print, {0, 0, width, height});
    else canvas.prepare(hwnd, width, height);
    // Re-enable control only after a normal paint of the refreshed desktop.
    bool resuming = viewing && awaitingRefresh && !session->interrupted && interruptions == session->interruptions;
    uint32_t generation{};
    bool updated = viewing && canvas.upload(session->frames, view, generation, print ? nullptr : preview.get());
    if (viewing && restoreZoom && canvas.desktopSize().x) {
        view.zoom(restoreZoom, {viewportWidth() / 2, (height - top()) / 2});
        if (!print) restoreZoom = 0;
    }
    focusLabel.clear();
    canvas.begin(viewing ? ui.letterbox : ui.surface);
    if (viewing) canvas.drawDesktop(view, top());
    buttons.clear();
    canvas.ui(scale, px(strip()));
    frameTime = GetTickCount64();
    if (!viewing) drawHome();
    else if (!fullscreen || revealBar) drawBar();
    canvas.ui(scale);
    if (strip() && (!fullscreen || revealBar)) {
        for (auto& button : buttons) {
            button.rect.top += strip();
            button.rect.bottom += strip();
        }
        drawTabs();
    }
    if (!fullscreen) drawCaption();
    else if (!revealBar && viewing && readOnly) {
        auto text = shortcutHint(tr(L"只读", L"View only"), shortcut::ViewOnly);
        float span = canvas.textWidth(text, 13, true) + 28;
        auto badge = box(width / scale - span - 10, 8, span, 28);
        canvas.fill(badge, ui.warningFill, 7);
        canvas.outline(badge, ui.warning, 7);
        canvas.center(text, badge, 13, ui.warning, true);
    }
    if (viewing && (sideOpen || sideReveal.end > frameTime)) drawSidebar();
    else paintedPanel = 0;
    if (viewing && focus != Empty && sideFocus == Empty) drawToolbarFocus();
    else if (viewing && showTip) drawTip(hover);
    if (viewing && inputPaused()) {
        float span = std::min(430.f, visibleWidth() / scale - 16.f);
        auto panel = box((visibleWidth() / scale - span) / 2, toolsBottom() / scale + 18, span, 66);
        canvas.fill(panel, ui.surface, 10);
        canvas.outline(panel, ui.warning, 10);
        canvas.center(tr(L"连接不稳定，操作已暂停", L"Connection unstable. Input paused."),
                      box(panel.left, panel.top + 7, span, 26), 15, ui.warning, true);
        canvas.center(tr(L"等待刷新画面。恢复后请核对刚才的操作。", L"Waiting for a new picture. Check your last action on return."),
                      box(panel.left, panel.top + 33, span, 24), 13, ui.muted);
    } else if (viewing && virtualSession() &&
               ((highPerformance && !session->mediaActive) || session->picture().resizeStatus == ResizeStatus::Pending)) {
        float span = std::min(350.f, visibleWidth() / scale - 16.f);
        auto panel = box((visibleWidth() / scale - span) / 2, toolsBottom() / scale + 18, span, 40);
        canvas.fill(panel, ui.surface, 9);
        canvas.outline(panel, ui.border, 9);
        canvas.center(tr(L"正在调整虚拟屏，键鼠已暂停", L"Resizing display. Input paused."), panel, 14, ui.ink, true);
    }
    if (viewing && !fileQueue.empty() && (scan || richTransfer)) drawFileMeter();
    else if (viewing && !notice.empty() && noticeKind == NoticeKind::DownloadSaved && !savedDownload.expired())
        drawSavedDownload();
    else if (viewing && !notice.empty()) {
        float w = std::min(noticeWidth, visibleWidth() / scale - 20.f);
        float rise = 10 * (1 - easeOut(frameTime, noticeEnd, 160));
        const bool wrap = noticeWidth > w;
        float h = wrap ? 78.f : 40.f;
        auto r = box((visibleWidth() / scale - w) / 2, height / scale - 26 - h + rise, w, h);
        canvas.fill(r, ui.surface, 9);
        canvas.outline(r, ui.border, 9);
        if (noticeKind == NoticeKind::Success) {
            drawSuccessMark(box(r.left + 16, r.top, 20, h));
            r.left += 24;
        }
        if (wrap) canvas.paragraph(notice, box(r.left + 14, r.top, r.right - r.left - 28, h), 14, ui.ink, true, DWRITE_TEXT_ALIGNMENT_CENTER);
        else canvas.center(notice, r, 14, ui.ink, true);
    }
    HRESULT result = canvas.finish();
    if (print) {
        if (updated || resuming) redraw();
        if (FAILED(result)) throw result;
    } else if (result == D2DERR_RECREATE_TARGET) {
        canvas.reset();
        redraw();
    } else if (FAILED(result)) throw result;
    else {
        if (viewing) session->presented(generation);
        if (updated) {
            ++presented;
            ++renderedFrames;
        }
        announceFocus(focusInfo());
        if (resuming && !session->interrupted && interruptions == session->interruptions && !session->done()) {
            awaitingRefresh = false;
            DragAcceptFiles(hwnd, canTransferFiles());
            clipNotice(tr(L"连接已恢复，请核对刚才的操作", L"Connection restored. Check your last action."));
            PostMessageW(hwnd, sessionEvent, 0, 0);
        }
    }
}

LRESULT Window::dispatch(UINT msg, WPARAM wp, LPARAM lp) {
    // The custom frame handles WM_NCHITTEST itself. Intercept a direct click
    // on a local control before that path can return HTCLIENT to the IME.
    if (msg == WM_NCHITTEST && viewing) {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (ScreenToClient(hwnd, &p)) trackImePointer({int(p.x), int(p.y)});
    }
    if (!fullscreen) {
        if (auto result = frameMessage(msg, wp, lp)) return *result;
    }
    switch (msg) {
    case WM_CREATE:
        scale = windowDpi(hwnd) / 96.f;
        createFields();
        updateAppearance();
        playIcon(Brand);
        playIcon(Status);
        return 0;
    case WM_SYSCOMMAND:
        if (viewing && (wp & 0xfff0) == focusTools) {
            focusToolbar();
            return 0;
        }
        break;
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        updateAppearance();
        break;
    case WM_MEASUREITEM:
        if (activeMenu && measureMenu(*reinterpret_cast<MEASUREITEMSTRUCT*>(lp))) return TRUE;
        break;
    case WM_DRAWITEM:
        if (activeMenu && drawMenu(*reinterpret_cast<DRAWITEMSTRUCT*>(lp))) return TRUE;
        break;
    case WM_DESTROYCLIPBOARD:
        publishedFiles.reset();
        if (noticeKind == NoticeKind::FilesReady) {
            notice.clear();
            redraw();
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            if (IsWindowEnabled(hwnd) && GetWindow(reinterpret_cast<HWND>(lp), GW_OWNER) != hwnd)
                leaveDesktop();
            if (session) session->background = true;
        } else if (selected) {
            if (session) session->background = false;
            if (fileCompletionNotice() && !notice.empty()) showNotice();
            if (displayScheduled) scheduleDisplay();
            if (pendingReview) PostMessageW(hwnd, reviewEvent, 0, 0);
        }
        break;
    case reviewEvent:
        if (pendingReview && current() && !inputPaused()) {
            pendingReview = false;
            reviewUpload();
        }
        return 0;
    case WM_CLOSE:
        if (IsWindowEnabled(hwnd)) closeTab(true);
        return 0;
    case WM_ENDSESSION:
        // By WM_DESTROY the system can already have detached the clipboard owner.
        if (wp && publishedFiles) releaseWindowsFiles(hwnd);
        break;
    case WM_DESTROY:
        probe.reset();
        announceFocus({});
        nameFields(true);
        lookup.reset();
        cancelTransfer();
        publishedFiles.reset();
        session.reset();
        changeCursor(nullptr);
        if (font) DeleteObject(font);
        return 0;
    case WM_NCDESTROY: {
        auto old = hwnd;
        hwnd = nullptr;
        SetWindowLongPtrW(old, GWLP_USERDATA, 0);
        if (std::ranges::none_of(workspace.windows, [](const auto& w) { return w->hwnd != nullptr; }))
            PostQuitMessage(0);
        return DefWindowProcW(old, msg, wp, lp);
    }
    case WM_DPICHANGED: {
        scale = HIWORD(wp) / 96.f;
        if (cursorImage) updateCursor();
        auto r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (!viewing) {
            previousHome = *r;
            positionHome();
        }
        layoutFields();
        setSize(width, height);
        return 0;
    }
    case WM_GETMINMAXINFO:
        if (viewing && !fullscreen) {
            auto size = reinterpret_cast<MINMAXINFO*>(lp);
            size->ptMinTrackSize = {px(680), px(340)};
            return 0;
        }
        break;
    case WM_SIZE:
        if (viewing && session) {
            session->suspend(wp == SIZE_MINIMIZED);
            session->background = !current();
        }
        if (wp != SIZE_MINIMIZED) setSize(LOWORD(lp), HIWORD(lp));
        if (session && !viewing) tickMotion();
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(wp), nativeColor(ui.ink));
        return reinterpret_cast<LRESULT>(background(reinterpret_cast<HDC>(wp), ui.surface));
    case WM_COMMAND:
        if (LOWORD(wp) == HomeSearch && HIWORD(wp) == EN_CHANGE && macList && !session) {
            rowOffset = 0;
            filterHome();
            return 0;
        }
        if (LOWORD(wp) == Search && HIWORD(wp) == EN_CHANGE) {
            if (devicePage != Nearby) cancelLookup();
            rowOffset = 0;
            filterDevices();
            return 0;
        }
        if (HIWORD(wp) == EN_CHANGE && !session && !error.empty() && !historyError) {
            error.clear();
            invalidField = Empty;
            redraw();
        }
        // Both manual edits and selecting a recent address send EN_CHANGE.
        if ((LOWORD(wp) == Address || LOWORD(wp) == Username) && HIWORD(wp) == EN_CHANGE && !session) {
            resetLogin();
            if (LOWORD(wp) == Address) {
                cancelCheck();
                advice = {};
                if (!departure.target.empty() && !History::same(departure.target, fullAddress(getText(address))))
                    departure = {};
                if (targetPort) {
                    shareClipboard = false;
                    copyKeys = true;
                }
                auto endpoint = parseEndpoint(getText(address));
                targetPort = endpoint ? endpoint->port : 0;
            } else {
                if (hasAccount && password) {
                    clearPassword();
                    shareClipboard = false;
                }
                hasAccount = GetWindowTextLengthW(username) != 0;
            }
            resume.reset();
            lastReport.reset();
            unfinishedTransfer = false;
        }
        if (LOWORD(wp) == Address && HIWORD(wp) == EN_CHANGE && password && !session) {
            restoreAccount();
            restoreDevice();
        }
        if (HIWORD(wp) == EN_CHANGE && (LOWORD(wp) == Username || LOWORD(wp) == Address)) redraw();
        if (historyOpen && HIWORD(wp) == EN_SETFOCUS) setHistory(false);
        if (HIWORD(wp) == EN_SETFOCUS && !viewing) revealHome(Id(LOWORD(wp)));
        if (!viewing && LOWORD(wp) == IDOK) action(Connect);
        if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) redraw();
        return 0;
    case WM_PAINT: {
        using Redirected = BOOL (WINAPI*)(HWND);
        static auto redirected = std::bit_cast<Redirected>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowRedirectedForPrint"));
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        const bool print = redirected && redirected(hwnd);
        if (print) {
            // PrintWindow binds a different DC on each call. Keep its software
            // resources separate from the window's accelerated surface.
            if (!preview) preview = std::make_unique<Canvas>();
            lastPreview = GetTickCount64();
            std::swap(canvas, *preview);
            auto viewport = view;
            try {
                paint(ps.hdc);
            } catch (HRESULT) {
                canvas.reset();
                redraw();
                OutputDebugStringW(L"CorgiDesk could not print its client area.\n");
            }
            std::swap(canvas, *preview);
            if (!viewing) preview.reset();
            view = viewport;
        }
        EndPaint(hwnd, &ps);
        if (!print) paint();
        return 0;
    }
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(wp);
        if (selected && IsWindowVisible(hwnd) && !IsIconic(hwnd) && IsWindowEnabled(hwnd) && canTransferFiles())
            nativeTransfer(65, drop);
        DragFinish(drop);
        return 0;
    }
    case scanEvent: uploadScanned(wp); return 0;
    case sessionEvent: checkSession(); return 0;
    case WM_TIMER:
        if (wp == checkTimer) {
            pollCheck();
            return 0;
        }
        if (wp == displayTimer) {
            applyDisplay();
            return 0;
        }
        if (wp == updateTimer) {
            if (workspace.updates.poll() || !workspace.updates.busy()) watchUpdates();
            return 0;
        }
        if (wp == lookupTimer) {
            if (devicePage || macList) pollDevices();
            return 0;
        }
        if (wp == motionTimer) {
            tickMotion();
            return 0;
        }
        if (viewing && wp == clipDelay && pendingCopy && current() && !inputPaused()) {
            KillTimer(hwnd, clipDelay);
            pendingCopy = false;
            if (clipboardSequence(hwnd) != clipSequence) {
                cancelTransfer();
                clipStatus(ClipCode::Changed);
            } else if (copyTarget != session->clipboardTarget()) {
                cancelTransfer();
                clipStatus(ClipCode::ScreenChanged);
            } else if (copyCheck && (!allowFinderKey || !clipboardFocus(hwnd))) {
                cancelClipboardRequest();
                clipNotice(tr(L"已停止取回，本机剪贴板未更改", L"Copy stopped. Windows clipboard unchanged."));
            } else if (finderRequest == FinderRequest::Pick && (!allowFinderKey || !clipboardFocus(hwnd))) {
                finishFinderRequest({ClipCode::Changed});
            } else if (!readOnly && clip.enabled() && (!transferDeadline || finderRequest == FinderRequest::Pick)) {
                transferDeadline = GetTickCount64() + 10000;
                if (finderRequest == FinderRequest::None) session->copyFromMac();
                else session->macFilePath();
            }
        }
        if (wp == clipExpiry && GetTickCount64() >= noticeUntil) {
            KillTimer(hwnd, clipExpiry);
            // Give the user time to see a background copy finish on return.
            if (fileCompletionNotice() && !current()) return 0;
            savedDownload.reset();
            notice.clear();
            redraw();
        }
        if (viewing && wp == 1) {
            auto now = GetTickCount64();
            if (preview && now - lastPreview >= 1000) preview.reset();
            if (session->audioFrames) workspace.audioStandby.touch(now);
            if (pendingFiles && clipboardSequence(hwnd) != clipSequence) {
                cancelTransfer();
                clipStatus(ClipCode::Changed);
            }
            if (!fileQueue.empty() && (richTransfer || scanWorker.joinable())) updateFileMeter(now);
            if (transferDeadline && now >= transferDeadline) {
                if (!pendingDropPaths.empty()) finishDrop({ClipCode::Timeout});
                else {
                    if (activeBatch && fileIndex < fileQueue.size()) fileQueue[fileIndex]->stop(ClipCode::Timeout);
                    cancelTransfer();
                    clipStatus(ClipCode::Timeout);
                }
            }
            statistics();
            if (tabbed && !selected)
                for (auto w : tabs()) if (w->selected) w->redraw();
            if (pendingReview && current() && !inputPaused()) PostMessageW(hwnd, reviewEvent, 0, 0);
            if (!fullscreen && !IsIconic(hwnd)) redraw();
        }
        return 0;
    case WM_INPUTLANGCHANGE:
        cancelComposition();
        break;
    case WM_IME_STARTCOMPOSITION:
        if (viewing && windowsIme) {
            if (focus != Empty || sideFocus != Empty || readOnly || inputPaused() || GetFocus() != hwnd) return 0;
            if (imePasting) cancelComposition();
            else resetInput();
            composing = true;
            positionIme();
        }
        break;
    case WM_IME_NOTIFY:
        if (wp == IMN_OPENCANDIDATE && composing) positionIme();
        break;
    case WM_IME_CHAR:
        // The default IME window converts a committed result to Unicode units.
        // Consume each one here so DefWindowProc cannot forward it again.
        if (viewing) {
            imeCharacter(wchar_t(wp));
            return 0;
        }
        break;
    case WM_IME_ENDCOMPOSITION:
        endComposition();
        break;
    case WM_SETFOCUS:
        redraw();
        break;
    case WM_KILLFOCUS:
        announceFocus({});
        toolbarPointer.reset();
        if (viewing) resetInput();
        else redraw();
        return 0;
    case WM_CANCELMODE: case WM_CAPTURECHANGED:
        if (mask || panning || pressed != Empty) resetInput();
        break; // Let Windows dismiss an open toolbar menu on WM_CANCELMODE.
    case WM_MOUSELEAVE:
        // The candidate UI can interrupt hover without a pointer move. trackImePointer
        // compares the next actual position and button state before cancelling text.
        showTip = false;
        if (hover != Empty) { hover = Empty; redraw(); }
        return 0;
    case WM_MOUSEHOVER:
        if (!fullscreen && pressed == Empty && GET_Y_LPARAM(lp) < (viewing ? toolsBottom() : px(headerHeight + strip()))) {
            hover = hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            showTip = hover != Empty;
            redraw();
        }
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        if (selected) pointer(msg, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, wp);
        return msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP;
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        if (viewing && current()) wheel(msg, {int(p.x), int(p.y)}, wp);
        else if (!viewing && homeOverflow && msg == WM_MOUSEWHEEL)
            scrollHome(homeScroll - 48 * GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA);
        return 0;
    }
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: {
        MSG event{hwnd, msg, wp, lp, 0, {}};
        if (keyboard(event)) return 0;
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK Window::procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    try {
        return self->dispatch(msg, wp, lp);
    } catch (HRESULT hr) {
        self->canvas.reset();
        if (hr == D2DERR_RECREATE_TARGET) self->redraw();
        else if (self->viewing) {
            self->disconnect();
            self->error = self->tr(L"无法显示远端桌面，请调低分辨率。", L"Rendering failed. Reduce the remote resolution.");
        } else PostQuitMessage(2);
    } catch (const std::exception&) {
        PostQuitMessage(2);
    }
    return 0;
}

// GetCurrentInputMessageSource distinguishes touchpads only when the whole UI
// thread opts in. DefWindowProc still translates WM_POINTER into wheel messages.
struct TouchpadRegistration {
    using Register = BOOL (WINAPI*)(BOOL);
    Register registered{};

    TouchpadRegistration() {
        auto user = GetModuleHandleW(L"user32.dll");
        auto fn = GetProcAddress(user, "RegisterTouchpadCapableThread");
        if (!fn) {
            OSVERSIONINFOEXW os{};
            os.dwOSVersionInfoSize = sizeof(os);
            os.dwBuildNumber = 22000;
            if (!VerifyVersionInfoW(&os, VER_BUILDNUMBER,
                                    VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL))) return;
            // Documented Windows 11 ordinal for RegisterTouchpadCapableThread.
            fn = GetProcAddress(user, MAKEINTRESOURCEA(2688));
        }
        if (auto enable = std::bit_cast<Register>(fn); enable && enable(TRUE)) registered = enable;
    }
    ~TouchpadRegistration() { if (registered) registered(FALSE); }
};

int Window::run(HINSTANCE app, int show) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = app;
    wc.lpszClassName = L"CorgiDeskViewer";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(app, MAKEINTRESOURCEW(1));
    if (!RegisterClassW(&wc)) return 2;
    Workspace workspace;
    workspace.shortcutReadError = !workspace.profiles.load();
    TouchpadRegistration touchpad;
    workspace.touchpadAvailable = touchpad.registered != nullptr;
    workspace.app = app;
    const auto module = update::executablePath();
    auto running = CreateFileW(module.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    auto& first = workspace.windows.emplace_back(std::make_unique<Window>(workspace));
    if (!first->create(show, true)) {
        if (running != INVALID_HANDLE_VALUE) CloseHandle(running);
        return 2;
    }
    auto& updates = workspace.updates;
    if (!first->preferences.empty()) {
        auto& settings = workspace.pointerSettings;
        auto read = [&](const wchar_t* key, int fallback) {
            return int(GetPrivateProfileIntW(L"Interface", key, fallback, first->preferences.c_str()));
        };
        settings.mouse = PointerSettings::checked(read(L"MouseScroll", 2));
        settings.touchpad = PointerSettings::checked(read(L"TouchpadScroll", 2));
        settings.scaleCursor = read(L"ScaleCursor", 1) != 0;
    }
    auto mode = first->preferences.empty() ? 0 :
        GetPrivateProfileIntW(L"Interface", L"Updates", 0, first->preferences.c_str());
    if (mode == update::Center::OnStartup || mode == update::Center::Automatic) {
        updates.mode = update::Center::Mode(mode);
        updates.start(false, true);
        first->watchUpdates();
    }
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!msg.hwnd && msg.message == WM_TIMER) workspace.audioStandby.expire(GetTickCount64());
        // The outer loop owns the objects until all nested modal calls unwind.
        std::erase_if(workspace.windows, [](const auto& w) { return !w->hwnd; });
        auto root = GetAncestor(msg.hwnd, GA_ROOT);
        auto it = std::ranges::find_if(workspace.windows, [&](const auto& w) { return w->hwnd == root; });
        Window* owner = it == workspace.windows.end() ? nullptr : it->get();
        if (owner && msg.hwnd != root && !owner->viewing &&
            (msg.message == WM_KEYDOWN || msg.message == WM_KEYUP) && owner->keyboard(msg)) continue;
        if (owner && owner->viewing && msg.hwnd == root)
            recoverViewerKey(msg, owner->windowsIme, owner->activeShortcuts()[shortcut::ViewOnly]);
        if (!owner || !owner->viewing || (owner->windowsIme && owner->focus == Empty && owner->sideFocus == Empty && !owner->readOnly && !owner->inputPaused() &&
                          msg.hwnd == root && msg.message == WM_KEYDOWN && msg.wParam == VK_PROCESSKEY))
            TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (running != INVALID_HANDLE_VALUE) CloseHandle(running);
    // Only normal, user-initiated closure of the final window may install.
    // All session workers and transfers have been stopped by WM_DESTROY.
    if (workspace.normalExit && !msg.wParam && updates.step == update::Center::Ready &&
        std::ranges::none_of(workspace.windows, [](auto& w) { return w->hwnd || w->session; })) {
        try {
            update::install(updates.package, CORGIDESK_VERSION);
        } catch (update::Error reason) {
            MessageBoxW(nullptr, update::problem(reason, workspace.exitChinese), L"CorgiDesk", MB_ICONWARNING);
        } catch (const std::exception&) {
            MessageBoxW(nullptr, update::problem(update::Error::Write, workspace.exitChinese), L"CorgiDesk", MB_ICONWARNING);
        }
    } else updates.cancel();
    return int(msg.wParam);
}

bool Window::create(int show, bool first) {
    selected = first;
    if (!CreateWindowExW(0, L"CorgiDeskViewer", L"CorgiDesk", homeStyle, CW_USEDEFAULT,
                         CW_USEDEFAULT, homeWidth, homeHeight, nullptr, nullptr, workspace.app, this))
        return false;
    positionHome();
    layoutFields();
    if (workspace.updates.busy()) SetTimer(hwnd, updateTimer, 500, nullptr);
    else if (workspace.updates.snoozed()) SetTimer(hwnd, updateTimer, 60000, nullptr);
    if (!first) {
        historyError = !reloadHistory();
        deviceError = !devices.load();
        return true;
    }
    deviceError = !devices.load();
    loadHistory();
    if (!history.needsUpgrade()) listMacs(true, true);
    ShowWindow(hwnd, show == SW_SHOWMAXIMIZED ? SW_SHOWNORMAL : show);
    if (deviceError) error = tr(L"无法读取设备资料，原文件已保留。仍可临时连接。",
                                   L"Cannot read devices. File preserved. You can still connect.");
    redraw();
    // ShowWindow can activate this thread's form before the global foreground
    // changes. Leave a viewer launched without activation alone.
    if (!devicePage && GetActiveWindow() == hwnd) focusNextLoginField();
    return true;
}

} // namespace fit

int WINAPI wWinMain(HINSTANCE app, HINSTANCE, LPWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = 2;
    try {
        result = fit::Window::run(app, show);
    } catch (HRESULT) {
        result = 2;
    }
    if (result) MessageBoxW(nullptr, L"CorgiDesk could not initialize its Windows display.",
                            L"CorgiDesk", MB_ICONERROR);
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
