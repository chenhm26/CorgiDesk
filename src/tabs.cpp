#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"

#include <algorithm>

namespace fit {

std::vector<Window*> Window::tabs() const {
    std::vector<Window*> result;
    for (auto& w : workspace.windows)
        if (w->hwnd && w->group == group) result.push_back(w.get());
    return result;
}

bool Window::current() const {
    return selected && hwnd && !IsIconic(hwnd) && GetActiveWindow() == hwnd;
}

void Window::leaveDesktop() {
    if (session) session->background = true;
    if (!viewing) {
        showPassword(false);
        return;
    }
    resetInput();
    // A queued copy already has its Finder paths. Keep receiving into the
    // local cache, but never carry a pending Finder shortcut across a switch.
    if (choosingFolder || finderRequest != FinderRequest::None ||
        (fileQueue.empty() && (pendingCopy || transferDeadline)))
        cancelTransfer();
}

void Window::updateTabs() {
    bool multiple = std::ranges::count_if(workspace.windows, [](auto& w) { return w->hwnd != nullptr; }) > 1;
    for (auto& w : workspace.windows) {
        if (!w->hwnd) continue;
        w->drawnTabs.clear();
        w->buttons.clear();
        if (w->tabbed != multiple) {
            w->tabbed = multiple;
            if (!w->viewing) {
                w->positionHome();
                w->layoutFields();
            }
            w->setSize(w->width, w->height);
        }
        w->redraw();
    }
}

void Window::activateTab() {
    if (!hwnd || !IsWindowEnabled(hwnd)) return;
    for (auto w : tabs()) {
        if (w == this || !w->selected) continue;
        if (!IsWindowEnabled(w->hwnd)) return;
        tabPosition = w->tabPosition;
        if (w->fullscreen) w->setFullscreen(false);
        if (viewing && w->viewing) {
            focus = w->focus != Empty ? Sidebar : Empty;
            sideOpen = w->sideOpen;
            sideReveal = {};
            paintedPanel = 0;
            sideFocus = sideOpen && w->sideFocus != Empty ? SideClose : Empty;
            sideScroll = sideWheel = 0;
            setSize(width, height);
        }
        if (w->viewing && viewing && !IsIconic(w->hwnd) && !IsZoomed(w->hwnd) && !IsZoomed(hwnd)) {
            RECT bounds{};
            GetWindowRect(w->hwnd, &bounds);
            SetWindowPos(hwnd, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (w->devicePage || w->macList) {
            w->leaveDevices();
            if (w->devicePage == Nearby) w->devicePage = MyDevices;
        }
        w->leaveDesktop();
        if (w->checkingService()) w->cancelCheck();
        w->selected = false;
        ShowWindow(w->hwnd, SW_HIDE);
    }
    bool entering = !selected;
    selected = true;
    if (macList && !session && entering) listMacs(false, true);
    if (devicePage && entering) {
        deviceError = !devices.load();
        historyError = !reloadHistory();
        filterDevices();
        SetTimer(hwnd, lookupTimer, 400, nullptr);
        checkDevices();
    }
    ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
    SetActiveWindow(hwnd);
    if (macList && !session) focusNextLoginField();
    else SetFocus(viewing || session ? hwnd : devicePage ? search : address);
    if (session) {
        session->background = !current();
        PostMessageW(hwnd, sessionEvent, 0, 0);
    }
    hover = pressed = Empty;
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
}

void Window::openDevices() {
    for (auto* other : tabs()) {
        if (other->devicePage) return other->activateTab();
    }
    if (!viewing && !session) return showDevices(MyDevices, true);
    newTab(true);
}

void Window::newTab(bool devicesHome) {
    auto item = std::make_unique<Window>(workspace);
    item->group = group;
    item->chinese = chinese;
    item->tabbed = true;
    if (!item->create(SW_HIDE, false)) {
        auto text = tr(L"无法新建标签。", L"Could not open a tab.");
        if (viewing) clipNotice(text);
        else error = text;
        return redraw();
    }
    auto next = item.get();
    workspace.windows.push_back(std::move(item));
    updateTabs();
    next->activateTab();
    if (devicesHome) next->showDevices(MyDevices, true);
}

bool Window::sharesEndpoint(bool sameAccount) const {
    if (!session) return false;
    const auto target = History::normalize(host);
    return std::ranges::any_of(workspace.windows, [&](const auto& other) {
        return other.get() != this && other->hwnd && other->session &&
               (!sameAccount || sessionUser == other->sessionUser) &&
               History::same(target, History::normalize(other->host));
    });
}

std::wstring Window::tabTitle() const {
    if (viewing) return displayName;
    if (devicePage) return tr(L"设备中心", L"Devices");
    auto target = getText(address);
    if (target.empty()) return tr(L"新建连接", L"New connection");
    if (auto d = devices.find(target); d && !d->alias.empty()) return d->alias + L" · " + fullAddress(target);
    return fullAddress(target);
}

std::wstring Window::tabDescription() const {
    auto title = tabTitle();
    if (sharesEndpoint()) {
        title = sessionUser + L" · " + title;
        if (sharesEndpoint(true)) {
            title += std::wstring(L" · ") + modeName();
            const bool sharing = viewing ? clip.enabled() : shareClipboard;
            title += viewing && clip.textOnly() ? tr(L" · 仅文字互传", L" · Text only") :
                     !readOnly && sharing ? tr(L" · 共享开启", L" · Sharing on") : tr(L" · 共享关闭", L" · Sharing off");
        }
    }
    return title + L"  ·  " + tabStatus();
}

std::wstring Window::tabPermission() const {
    return readOnly ? tr(L"仅查看", L"View only") : tr(L"控制", L"Control");
}

std::wstring Window::tabStatus() const {
    if (!session && !lastReport) return tr(L"等待连接", L"Not connected");
    std::wstring text = tabPermission() + L"  ·  ";
    if (!session) return text + tr(L"已断开", L"Disconnected");
    if (!viewing) return text + tr(L"连接中", L"Connecting");
    if (inputPaused()) return text + tr(L"已暂停", L"Paused");
    if (pendingReview) return text + tr(L"等待确认", L"Review required");
    if (!fileQueue.empty()) {
        if (scan) return text + tr(L"检查文件", L"Checking");
        auto p = fileMeter.progress;
        text += std::to_wstring(fileIndex + 1) + L"/" + std::to_wstring(fileQueue.size());
        if (p.total) text += L"  " + std::to_wstring(p.bytes * 100 / p.total) + L"%";
        return text;
    }
    return text + tr(L"已连接", L"Connected");
}

void Window::drawTabs() {
    auto groupTabs = tabs();
    const float w = width / scale;
    const float captions = fullscreen ? 0.f : (viewing ? 3.f : 2.f) * captionWidth();
    const float moveX = w - captions - 96;
    const int count = int(groupTabs.size());
    const int capacity = std::clamp(int((moveX - 104) / 190), 1, 8);
    const int active = int(std::ranges::find(groupTabs, this) - groupTabs.begin());
    const int start = std::max(0, active - capacity + 1);
    const int shown = std::min(count, capacity);
    const float span = std::min(264.f, (moveX - 104 - (count > capacity ? 36 : 0)) / shown);
    canvas.fill(box(0, 0, w, strip()), ui.panel);
    canvas.line(0, strip() - 1, w, strip() - 1, ui.separator);

    drawDeviceButton(float(strip()));
    if (!tabbed) {
        tabPosition = {};
        drawnTabs.clear();
        drawSingleTitle(w - captions - 16, true);
        return;
    }
    auto tabButton = [&](Id id, Rect bounds) {
        if (viewing) buttons.push_back({id, bounds});
        else homeButton(id, bounds, 6);
    };
    auto tool = [&](Id id, Rect bounds, wchar_t glyph) {
        const bool hot = hover == id || pressed == id;
        if (hot) canvas.fill(bounds, id == CloseTab ? ui.dangerFill : ui.hover, 6);
        const auto color = hot ? (id == CloseTab ? ui.danger : ui.accent) : ui.muted;
        if (glyph) canvas.symbol(glyph, bounds, id == AddTab ? 15 : 11, color);
        else canvas.center(count > 1 ? tr(L"拆出", L"Detach") : tr(L"合并", L"Merge"), bounds, 13, color);
        tabButton(id, bounds);
    };
    drawnTabs.clear();
    for (int i = 0; i < shown; ++i) {
        auto item = groupTabs[start + i];
        auto id = Id(TabRow + i);
        drawnTabs.push_back(item);
        const float x = 52 + i * span;
        auto bounds = box(x, 3, span - 6, 38);
        const bool current = item == this;
        if (current || hover == id) canvas.fill(bounds, current ? ui.raised : ui.hover, 6);
        if (current) {
            const float index = follow(tabPosition, float(i));
            canvas.fill(box(52 + std::min(index, float(shown - 1)) * span, 41, span - 6, 3), ui.primary, 1);
        }
        else if (i + 1 < shown) canvas.line(x + span - 3, 11, x + span - 3, 33, ui.border);
        tabButton(id, bounds);

        auto title = item->viewing && !item->sessionAlias.empty() ? item->sessionAlias : item->tabTitle();
        const bool sameHost = item->sharesEndpoint();
        if (sameHost) title = item->sessionUser + L" · " + title;
        const float end = bounds.right - (current ? 36 : 12);
        const bool steady = item->viewing && !item->inputPaused() && !item->pendingReview && item->fileQueue.empty();
        std::wstring status;
        if (steady) status = item->readOnly ? tr(L"只读", L"View only") : tr(L"控制中", L"Control");
        else if (item->session || item->lastReport) status = item->tabStatus();
        const float statusWidth = steady ? (item->chinese ? 43 : 60) : 0;
        const bool stacked = !status.empty() && (!steady || end - x - statusWidth < 146);
        const float titleWidth = end - x - 12 - (stacked || status.empty() ? 0 : statusWidth + 10);
        auto name = box(x + 12, stacked ? 2 : 4, titleWidth, stacked ? 20 : 36);
        const auto color = current || hover == id ? ui.ink : ui.muted;
        if (item->viewing && item->sessionAlias.empty() && (sameHost || item->hostWidth > titleWidth) &&
            titleWidth > item->suffixWidth + 24 && canvas.textWidth(title, 13, current) > titleWidth) {
            name.right -= item->suffixWidth;
            canvas.label(item->hostSuffix, box(name.right, name.top, item->suffixWidth, name.bottom - name.top),
                         13, color, current, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        canvas.label(title, name, 13, color, current);
        if (!status.empty()) {
            const bool warning = item->readOnly || item->pendingReview || item->inputPaused();
            auto r = stacked ? box(x + 12, 22, end - x - 12, 18) : box(end - statusWidth, 4, statusWidth, 36);
            canvas.label(status, r, 12, warning ? ui.warning : !item->fileQueue.empty() ? ui.accent : item->viewing ? ui.secure : ui.muted);
        }
        if (current) tool(CloseTab, box(x + span - 39, 7, 30, 30), L'\uE8BB');
    }
    tool(AddTab, box(52 + shown * span, 6, 36, 32), L'\uE710');
    if (count > capacity) tool(TabList, box(moveX - 36, 6, 32, 32), L'\uE70D');
    tool(MoveTab, box(moveX, 6, 78, 32), 0);
    if (!viewing && GetFocus() == hwnd && focus >= AddTab && focus < TabEnd) drawTip(focus);
}

void Window::tabAction(Id id) {
    if (id == AddTab) return newTab();
    if (id == CloseTab) return closeTab(false);
    if (id >= TabRow && id < TabEnd) {
        auto index = size_t(id - TabRow);
        if (index < drawnTabs.size() && drawnTabs[index] != this) drawnTabs[index]->activateTab();
        return;
    }
    auto others = tabs();
    std::erase(others, this);
    if (id == TabList) {
        auto menu = CreatePopupMenu();
        if (!menu) return;
        for (size_t i = 0; i < others.size(); ++i)
            AppendMenuW(menu, MF_STRING, i + 1, others[i]->tabDescription().c_str());
        auto choice = trackMenu(menu, id);
        if (choice > 0 && size_t(choice) <= others.size()) others[choice - 1]->activateTab();
        return;
    }
    if (id != MoveTab) return;
    if (fullscreen) setFullscreen(false);
    resetInput();
    if (!others.empty()) {
        group = workspace.nextGroup++;
        others.front()->activateTab();
        RECT r{};
        GetWindowRect(hwnd, &r);
        SetWindowPos(hwnd, HWND_TOP, r.left + px(28), r.top + px(28), 0, 0, SWP_NOSIZE);
    } else {
        for (auto& w : workspace.windows) {
            if (w.get() == this || !w->hwnd || !w->selected || !IsWindowEnabled(w->hwnd)) continue;
            group = w->group;
            break;
        }
    }
    updateTabs();
    activateTab();
}

bool Window::confirmClose(bool all) {
    auto affected = all ? tabs() : std::vector<Window*>{this};
    bool transfer = false;
    std::wstring list;
    for (auto tab : affected) {
        if (!tab->hwnd || !IsWindowEnabled(tab->hwnd)) return false;
        list += tab->tabTitle();
        if (tab->session) list += L"  ·  " + tab->sessionUser;
        list += L"  ·  " + tab->tabStatus() + L"\r\n";
        if (!tab->fileQueue.empty() || tab->pendingCopy || tab->transferDeadline) {
            transfer = true;
            list += L"    " + (tab->fileTitle.empty() ? tr(L"剪贴板传输", L"Clipboard transfer") : tab->fileTitle) + L"\r\n";
        }
    }
    if (affected.size() == 1 && !transfer) return true;
    Dialog panel{Dialog::Sessions, chinese,
                 transfer ? tr(L"传输尚未完成", L"Transfer in progress") : tr(L"关闭此窗口？", L"Close this window?")};
    panel.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 401, tr(L"将关闭以下标签，断开其中的连接。", L"These tabs will close and their sessions will disconnect."));
        SetDlgItemTextW(dialog, 402, list.c_str());
        SetDlgItemTextW(dialog, 405, tr(L"其他窗口不会断开。普通断开不会锁定或注销 Mac。",
            L"Other windows stay connected. Disconnecting does not lock or sign out of the Mac."));
        SetDlgItemTextW(dialog, IDCANCEL, transfer ? tr(L"保持连接，让传输完成", L"Stay connected to finish") : tr(L"取消", L"Cancel"));
        SetDlgItemTextW(dialog, IDOK, transfer ? tr(L"停止传输并断开", L"Stop transfers and disconnect") : tr(L"全部断开并关闭", L"Disconnect and close tabs"));
    };
    return panel.show(hwnd) == IDOK;
}

void Window::closeWindow() {
    if (publishedFiles) releaseWindowsFiles(hwnd);
    DestroyWindow(hwnd);
}

void Window::closeTab(bool all) {
    // Never send keys to a hidden tab or silently bypass its lock preference.
    if (all) {
        for (auto w : tabs()) {
            if (w != this && w->viewing && w->lockOnLeave) {
                w->activateTab();
                w->clipNotice(tr(L"此标签已选离开时锁屏，请单独核对并断开", L"Check this tab and disconnect it separately to lock it."));
                return;
            }
        }
    }
    if (!confirmClose(all) || !hwnd) return;
    if (lockOnLeave && !lockBeforeLeaving()) return;
    if (!confirmCleanup(all)) return;
    auto other = tabs();
    std::erase(other, this);
    if (all) {
        for (auto w : other) w->closeWindow();
    } else if (!other.empty() && selected) other.front()->activateTab();
    closeWindow();
    updateTabs();
}

bool Window::checkDuplicate(const Endpoint& target) {
    SessionTarget request{target, getText(username), highPerformance, readOnly, shareClipboard, workspace.network.current(), macKeys && copyKeys, tcpVirtual};
    Window* match{};
    size_t matches{};
    std::wstring details;
    auto compare = [&](Window& w) {
        auto ep = parseEndpoint(w.host);
        if (!ep) return std::vector{Difference::Unavailable};
        SessionTarget live{*ep, w.sessionUser, w.highPerformance, w.readOnly,
                           w.viewing ? w.clip.enabled() : w.shareClipboard, w.loginNetwork,
                           w.macKeys && (w.viewing ? w.clip.shortcuts : w.copyKeys), w.tcpVirtual,
                           w.viewing && w.clip.textOnly()};
        return differences(live, request, w.viewing && !w.inputPaused() && IsWindowEnabled(w.hwnd));
    };
    auto name = [&](Difference difference) {
        switch (difference) {
        case Difference::Address: return tr(L"地址", L"Host");
        case Difference::Port: return tr(L"端口", L"Port");
        case Difference::Account: return tr(L"账号", L"Account");
        case Difference::Mode: return tr(L"画面模式", L"Display mode");
        case Difference::Control: return tr(L"控制权限", L"Control access");
        case Difference::Sharing: return tr(L"共享范围", L"Sharing");
        case Difference::Network: return tr(L"网络已改变或无法确认", L"Network changed or unknown");
        default: return tr(L"状态无法确认", L"Session unavailable");
        }
    };
    for (auto& owner : workspace.windows) {
        auto& w = *owner;
        if (&w == this || !w.hwnd || !w.session) continue;
        auto ep = parseEndpoint(w.host);
        if (!ep || !History::same(ep->host, target.host)) continue;
        auto diff = compare(w);
        if (diff.empty()) {
            ++matches;
            match = &w;
            continue;
        }
        details += w.tabTitle() + L"  ·  " + w.sessionUser + L"  ·  " + w.tabStatus() + L"\r\n";
        details += tr(L"差异：", L"Different: ");
        for (size_t i = 0; i < diff.size(); ++i) {
            if (i) details += L" / ";
            details += name(diff[i]);
        }
        details += L"\r\n";
    }
    if (!matches && details.empty()) return true;
    if (matches > 1) {
        match = nullptr;
        details = std::to_wstring(matches) + tr(L" 个已有标签与本次设置一致。", L" open tabs match these settings.") +
                  (details.empty() ? L"" : L"\r\n\r\n" + details);
    }
    auto text = fullAddress(host) + L"  ·  " + request.username +
                L"  ·  " + modeName() +
                (readOnly ? tr(L"  ·  仅查看", L"  ·  View only") : tr(L"  ·  控制", L"  ·  Control")) +
                (shareClipboard ? tr(L"  ·  已选共享", L"  ·  Sharing selected") : tr(L"  ·  不共享", L"  ·  Sharing off"));
    text += L"\r\n\r\n" + (match ? match->tabTitle() + L"  ·  " + match->tabStatus() : details);
    Dialog panel{Dialog::Sessions, chinese, tr(L"已有同地址的会话", L"Open session at this host")};
    panel.initialize = [&](HWND dialog) {
        auto prompt = tr(L"请核对本次设置与已有连接的差异。", L"Review the differences before opening another connection.");
        if (matches > 1)
            prompt = tr(L"多个标签的设置一致。请取消后自行选择标签，或新建连接。",
                        L"Multiple tabs match. Cancel to choose a tab, or open a new connection.");
        else if (match)
            prompt = tr(L"账号、模式、权限和网络一致，可返回现有桌面。",
                        L"Account, mode, permissions and network match. You can return to the open desktop.");
        SetDlgItemTextW(dialog, 401, prompt);
        SetDlgItemTextW(dialog, 402, text.c_str());
        SetDlgItemTextW(dialog, 405, tr(L"不会改变现有会话的控制或共享权限。请核对 Mac 身份。",
            L"Existing permissions will not change. Verify the Mac's identity."));
        SetDlgItemTextW(dialog, IDCANCEL, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(dialog, IDOK, match ? tr(L"返回已有标签", L"Go to existing tab") :
            tr(L"按本次设置新建连接", L"Connect with these settings"));
    };
    if (panel.show(hwnd) != IDOK) return false;
    // A modal runs its own message loop. Check the session again after consent.
    if (request.network != workspace.network.current() || request.endpoint != parseEndpoint(getText(address)) ||
        request.username != getText(username) || request.viewOnly != readOnly ||
        request.highPerformance != highPerformance || request.tcpVirtual != tcpVirtual || request.sharing != shareClipboard ||
        (request.sharing && request.copyKeys != (macKeys && copyKeys)) ||
        (match && reusableSession(formDevice(), shareClipboard, tcpVirtual) != match)) {
        clearPassword();
        error = tr(L"连接状态已变化，请重新核对。", L"Connection state changed. Check again.");
        return false;
    }
    if (!match) return true;
    clearPassword();
    match->activateTab();
    return false;
}

} // namespace fit
