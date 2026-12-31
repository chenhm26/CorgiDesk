#include "window.hpp"
#include "dialog.hpp"

#include <algorithm>

namespace fit {

std::wstring Window::deviceTime(std::time_t time, bool date) {
    std::tm local{};
    wchar_t value[32]{};
    if (time && !localtime_s(&local, &time))
        std::wcsftime(value, std::size(value), date ? L"%Y-%m-%d %H:%M" : L"%H:%M:%S", &local);
    return value;
}

bool Window::confirmDelete(const std::wstring& title, const std::wstring& text, const wchar_t* accept) {
    Dialog panel{Dialog::Clear, chinese, title};
    panel.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 501, text.c_str());
        SetDlgItemTextW(dialog, IDNO, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(dialog, IDYES, accept);
    };
    auto result = panel.show(hwnd);
    if (result == -1) error = tr(L"无法打开确认窗口。", L"Could not open the confirmation.");
    return result == IDYES;
}

void Window::refreshSavedData(std::wstring_view removed, bool cleared) {
    // An in-flight login must not silently opt back into history after deletion.
    for (auto& w : workspace.windows) {
        if (!removed.empty() && History::same(w->departure.target, fullAddress(removed))) w->departure = {};
        if (w.get() == this || !w->hwnd) continue;
        auto target = History::normalize(getText(w->address));
        bool deleted = History::same(removed, target) || (cleared && w->history.find(target));
        w->historyError = !w->reloadHistory();
        w->deviceError = !w->devices.load();
        if (!w->session && w->loginChoice && !w->loginChoice->revision.empty() &&
            w->devices.login(target, getText(w->username)) != w->loginChoice) w->resetLogin();
        w->refreshShortcutProfile();
        if (deleted) {
            w->rememberAddress = w->rememberAccount = false;
            if (!w->session) SetWindowTextW(w->address, L"");
        }
        if (w->devicePage) w->filterDevices();
        else if (w->macList && !w->session) w->listMacs(deleted);
        w->redraw();
    }
}

bool Window::clearHistory() {
    auto title = tr(L"清空记录", L"Clear history");
    if (!confirmDelete(title, tr(L"仅删除最近连接。设备、收藏和单独保存的密码会保留。\r\n此操作无法撤销。",
        L"Devices, favorites and saved passwords will remain. Deleting recent connections cannot be undone."), title))
        return false;
    bool reset = history.find(getText(address));
    historyError = !history.clear();
    if (!historyError) refreshSavedData({}, true);
    if (!historyError && reset) SetWindowTextW(address, L"");
    return !historyError;
}

void Window::removeRecent(std::wstring target) {
    historyError = !history.forget(target);
    if (!historyError) {
        refreshSavedData(target);
        if (History::same(History::normalize(getText(address)), target)) SetWindowTextW(address, L"");
    }
    filterDevices();
}

void Window::forgetDevice(const Device& item) {
    auto target = item.address;
    if (!confirmDelete(tr(L"忘记此 Mac", L"Forget this Mac"),
        tr(L"移除设备、密码、收藏和历史。已连接的桌面仍可使用。\r\n",
           L"Remove device, password, favorite and history. Open sessions stay connected.\r\n") + fullAddress(target),
        tr(L"忘记", L"Forget"))) return;
    workspace.wakeAddresses.forget(target);
    bool removedDevice = devices.forget(target);
    bool removedKeys = workspace.profiles.forget(target);
    bool removedHistory = history.forget(target);
    if (!removedDevice || !removedHistory || !removedKeys)
        error = tr(L"移除未完成。请检查凭据管理器和文件权限后重试。", L"Removal incomplete. Check Credential Manager and file access.");
    refreshSavedData(target);
    if (History::same(target, History::normalize(getText(address)))) SetWindowTextW(address, L"");
    filterDevices();
}

void Window::cancelLookup() {
    lookup.reset();
    checking.clear();
}

void Window::leaveDevices() {
    if (devicePage && devicePage != Nearby) {
        workspace.lastDevicePage = devicePage;
        workspace.lastOffset = rowOffset;
        workspace.lastSearch = getText(search);
    }
    cancelLookup();
    nearby.clear();
    KillTimer(hwnd, lookupTimer);
}

void Window::showDevices(Id page, bool restore) {
    cancelCheck();
    leaveDevices();
    macList = userHelp = filteredOut = false;
    if (restore && workspace.lastDevicePage) page = Id(workspace.lastDevicePage);
    historyOpen = false;
    devicePage = page;
    homeScroll = 0;
    focus = hover = pressed = Empty;
    rowOffset = 0;
    buttons.clear();
    error.clear();
    SetWindowTextW(search, restore ? workspace.lastSearch.c_str() : L"");
    if (restore) rowOffset = workspace.lastOffset;
    showPassword(false);
    layoutFields();
    if (page) {
        deviceError = !devices.load();
        historyError = !reloadHistory();
        if (checkNetwork != workspace.network.current()) checks.clear();
        checkNetwork = workspace.network.current();
        filterDevices();
        SetFocus(search);
        SetTimer(hwnd, lookupTimer, 400, nullptr);
        if (selected) checkDevices();
    } else {
        rows.clear();
        SetFocus(address);
    }
    redraw();
}

void Window::filterDevices() {
    rows.clear();
    if (!devicePage) return;
    auto query = getText(search);
    if (devicePage == DeviceHistory) {
        for (const auto& recent : history.entries()) {
            Device row;
            if (auto saved = devices.find(recent.address)) row = *saved;
            row.address = recent.address;
            row.username = recent.username;
            row.lastUsed = recent.lastUsed;
            if (row.matches(query)) rows.push_back(std::move(row));
        }
    } else {
        for (const auto& item : devicePage == Nearby ? nearby : devices.entries()) {
            if ((devicePage != Favorites || item.favorite) && item.matches(query)) rows.push_back(item);
        }
    }
    if (rowOffset >= rows.size()) rowOffset = rows.empty() ? 0 : (rows.size() - 1) / 4 * 4;
    focus = rows.empty() ? NewConnection : DeviceRow;
    hover = pressed = Empty;
    buttons.clear();
    redraw();
}

Window* Window::deviceSession(std::wstring_view endpoint) const {
    Window* match = nullptr;
    for (const auto& tab : workspace.windows) {
        if (!tab->hwnd || !tab->session || !History::same(History::normalize(tab->host), endpoint)) continue;
        if (tab->viewing && !tab->inputPaused()) return tab.get();
        if (!match || tab->viewing) match = tab.get();
    }
    return match;
}

const wchar_t* Window::checkTitle(ScreenCheck result) const {
    switch (result) {
    case ScreenCheck::Pending: return tr(L"正在检查地址、端口和屏幕共享…", L"Checking address, port and Screen Sharing…");
    case ScreenCheck::Ready: return tr(L"收到 Mac 屏幕共享响应", L"Mac Screen Sharing responded");
    case ScreenCheck::UnknownHost: return tr(L"找不到主机", L"Host not found");
    case ScreenCheck::Unreachable: return tr(L"无法连接到这个端口", L"Could not reach this port");
    case ScreenCheck::TimedOut: return tr(L"响应超时", L"Response timed out");
    case ScreenCheck::Incompatible: return tr(L"服务不兼容", L"Incompatible service");
    case ScreenCheck::Closed: return tr(L"对方提前断开", L"Connection closed early");
    default: return tr(L"无法完成测试", L"Check unavailable");
    }
}

void Window::showCheck(HWND d, const std::wstring& target, ScreenCheck result) const {
    const auto title = checkTitle(result);
    auto show = [&](const wchar_t* next) {
        if (target.empty()) {
            SetDlgItemTextW(d, 402, (std::wstring(title) + L"\r\n" + next).c_str());
            return;
        }
        SetDlgItemTextW(d, 401, title);
        SetDlgItemTextW(d, 402, (target + L"\r\n\r\n" + next).c_str());
    };
    switch (result) {
    case ScreenCheck::Pending:
        return show(tr(L"可随时取消。", L"You can cancel at any time."));
    case ScreenCheck::Ready:
        if (!target.empty() && hasAdvice()) {
            auto summary = std::wstring(tr(L"服务响应 ", L"Service response ")) + std::to_wstring(*advice.responseMs) + L" ms";
            if (advice.slowUpdates) summary += tr(L" · 上次画面传输较慢", L" · Slow picture updates last time");
            summary += tr(L"\r\n推荐使用", L"\r\nRecommended: ");
            if (virtualSession()) summary += tr(L"兼容 TCP · ", L"Compatible TCP · ");
            summary += profileName(suggestion());
            summary += autoProfile ? tr(L"（已采用）", L" (applied)") :
                                     tr(L"（保留当前设置）", L" (current settings kept)");
            summary += tr(L"\r\n\r\n请核对地址，再填写短用户名和 Mac 登录密码。\r\n在 Mac 终端运行 whoami 可查看短用户名。"
                          L"\r\n\r\n本次未测试带宽、账号权限或 UDP。",
                          L"\r\n\r\nCheck the address, then enter your Mac short name and password. Run whoami in Terminal to find your short name."
                          L"\r\n\r\nBandwidth, account access and UDP were not tested.");
            return show(summary.c_str());
        }
        return show(tr(L"核对地址后，返回填写短用户名和 Mac 登录密码。在 Mac 终端运行 whoami 可查看短用户名。\r\n\r\n本次未检查账号权限或高性能模式的 UDP 连接。",
                        L"Check the address, then go back and enter your Mac short name and login password. Run whoami in Terminal on the Mac to see the short name.\r\n\r\nAccount access and High Performance UDP were not tested."));
    case ScreenCheck::UnknownHost:
        return show(tr(L"检查主机名，或填入 Mac 当前的 IP 地址。跨网时请先连上可信 VPN。",
                        L"Check the name or use the Mac’s current IP address. If you are away, connect to a trusted VPN first."));
    case ScreenCheck::Unreachable:
        return show(tr(L"核对地址和端口（默认 5900）。请唤醒 Mac，在「系统设置 → 通用 → 共享」检查屏幕共享。",
                        L"Check the address and port (default 5900). Wake the Mac and check Screen Sharing in System Settings → General → Sharing."));
    case ScreenCheck::TimedOut:
        return show(tr(L"请唤醒 Mac，检查两台电脑能否互访。访客 Wi-Fi 可能禁止设备互访。也请检查屏幕共享和防火墙。",
                        L"Wake the Mac. Guest Wi-Fi can isolate devices. Check network access, Screen Sharing and the firewall."));
    case ScreenCheck::Incompatible:
        return show(tr(L"端口可达，收到的响应与 Mac 原生屏幕共享不符。请核对设备及端口，切勿在此地址输入密码。",
                        L"The port responded with a different protocol. Check the Mac and port before entering a password."));
    case ScreenCheck::Closed:
        return show(tr(L"没有收到完整的屏幕共享响应。请核对端口、共享设置和 VPN 连接后重试。",
                        L"No complete Screen Sharing response. Check the port, sharing settings and VPN before retrying."));
    case ScreenCheck::Error:
        return show(tr(L"请检查本机网络状态，稍后重试。", L"Check this PC’s network and try again later."));
    }
}

void Window::cancelCheck() {
    if (!probe) return;
    KillTimer(hwnd, checkTimer);
    probe.reset();
    if (focus == CheckDetails || focus == CancelTest) focus = TestConnection;
    nameFields();
    redraw();
}

void Window::testConnection() {
    if (session || devicePage || filteredOut) return;
    if (checkingService()) return cancelCheck();
    if (historyOpen) setHistory(false);
    error.clear();
    invalidField = Empty;
    const auto hostText = getText(address);
    const auto endpoint = parseEndpoint(hostText);
    if (!endpoint) {
        invalidField = Address;
        error = tr(L"请先填写有效的 Mac 地址。", L"Enter a valid Mac address first.");
        SetFocus(address);
        return;
    }
    auto& check = probe.emplace();
    check.network = workspace.network.current();
    check.address = hostText;
    advice.responseMs.reset();
    focus = TestConnection;
    SetFocus(hwnd);
    revealHome(TestConnection);
    nameFields();
    redraw();
    if (!SetTimer(hwnd, checkTimer, 50, nullptr)) {
        cancelCheck();
        error = tr(L"无法启动连接测试。", L"Could not start the connection check.");
        return;
    }
    try {
        check.worker = std::jthread([&check, peer = *endpoint](std::stop_token stop) {
            check.reply = checkScreenSharing(peer, stop, &check.elapsed);
        });
    } catch (const std::system_error&) {
        check.reply = ScreenCheck::Error;
        pollCheck();
    }
}

void Window::pollCheck() {
    if (!checkingService()) return;
    if (workspace.network.current() != probe->network || getText(address) != probe->address) {
        cancelCheck();
        error = tr(L"目标或网络已变化，请重新测试。", L"Target or network changed. Test again.");
        return;
    }
    const auto status = probe->reply.load();
    if (status == ScreenCheck::Pending) {
        if (motion) redraw();
        return;
    }
    KillTimer(hwnd, checkTimer);
    probe->status = status;
    if (focus == CancelTest) focus = TestConnection;
    nameFields();
    if (status == ScreenCheck::Ready) {
        advice = {probe->network, probe->elapsed, advice.network == probe->network && advice.slowUpdates};
        playIcon(TestConnection);
        // Never redirect typing if the user already moved to another field.
        if (focus == TestConnection && current() && GetFocus() == hwnd) focusNextLoginField();
    }
    redraw();
}

void Window::checkDetails() {
    if (!probe || checkingService()) return;
    const auto target = fullAddress(probe->address);
    const auto status = probe->status;
    const bool ready = status == ScreenCheck::Ready;
    auto changed = [&] {
        return !probe || probe->network != workspace.network.current() || fullAddress(getText(address)) != target;
    };
    if (changed()) return cancelCheck();
    Dialog panel{Dialog::Target, chinese, tr(L"测试连接", L"Test connection")};
    panel.initialize = [&](HWND d) {
        showCheck(d, target, status);
        SetDlgItemTextW(d, 405, tr(L"仅检查服务响应，不发送账号或密码。无法核验 Mac 身份。",
            L"This check sends no credentials. It cannot verify the Mac’s identity."));
        if (ready) {
            SetDlgItemTextW(d, IDOK, !GetWindowTextLengthW(username) ? tr(L"返回填写账号", L"Enter user") :
                !useSaved && !GetWindowTextLengthW(password) ? tr(L"返回填写密码", L"Enter password") :
                tr(L"返回连接页", L"Continue"));
            ShowWindow(GetDlgItem(d, IDCANCEL), SW_HIDE);
            SendMessageW(d, DM_SETDEFID, IDOK, 0);
        } else {
            SetDlgItemTextW(d, IDOK, tr(L"重新测试", L"Test again"));
            SetDlgItemTextW(d, IDCANCEL, tr(L"返回", L"Back"));
        }
    };
    panel.tick = [&](HWND d) {
        if (changed()) EndDialog(d, IDCANCEL);
    };
    auto choice = panel.show(hwnd);
    if (changed()) cancelCheck();
    else if (choice == -1) error = tr(L"无法打开测试详情。", L"Cannot open test details.");
    else if (choice == IDOK) {
        if (ready) focusNextLoginField();
        else testConnection();
    }
}

void Window::checkDevices() {
    if ((!devicePage && !macList) || !selected || (lookup && devicePage != Nearby)) return;
    error.clear();
    auto generation = workspace.network.current();
    if (!generation || generation != checkNetwork) checks.clear();
    checkNetwork = generation;
    if (devicePage == Nearby) {
        lookup = std::make_unique<Lookup>();
        nearby.clear();
        filterDevices();
        if (!lookup->browse()) {
            lookup.reset();
            error = tr(L"无法启动附近查找，请手填地址。", L"Discovery unavailable. Enter an address manually.");
        }
    } else {
        for (size_t i = rowOffset; i < std::min(rows.size(), rowOffset + 4); ++i) {
            const auto& target = rows[i].address;
            if (deviceSession(target) ||
                std::ranges::any_of(checking, [&](auto& other) { return History::same(other, target); })) continue;
            std::erase_if(checks, [&](auto& check) { return History::same(check.address, target); });
            checking.push_back(target);
        }
        if (checking.empty()) return;
        lookup = std::make_unique<Lookup>();
        lookup->check(checking);
        // A completed local check must not turn the second click of a double-click into another request.
        SetTimer(hwnd, lookupTimer, 400, nullptr);
    }
}

void Window::pollDevices() {
    if (checkNetwork != workspace.network.current()) {
        cancelLookup();
        checks.clear();
        workspace.wakeAddresses.changed(workspace.network.current());
        nearby.clear();
        checkNetwork = workspace.network.current();
        if (devicePage) filterDevices();
        error = tr(L"网络已切换，请重新刷新。", L"Network changed. Refresh to check again.");
        return;
    }
    if (!lookup) {
        if (tabbed && selected) redraw();
        return;
    }
    auto state = lookup->results;
    bool done{};
    {
        std::lock_guard lock(state->mutex);
        if (state->failed)
            error = tr(L"查找未完成。请检查网络或手填地址。", L"Check incomplete. Check the network or enter an address.");
        if (devicePage == Nearby && nearby != state->nearby) {
            nearby = state->nearby;
            filterDevices();
        }
        for (auto& check : state->checks) {
            std::erase_if(checking, [&](auto& item) { return History::same(item, check.address); });
            if (deviceSession(check.address)) continue;
            std::erase_if(checks, [&](auto& old) { return History::same(old.address, check.address); });
            checks.push_back(std::move(check));
        }
        state->checks.clear();
        done = state->done;
    }
    if (done) cancelLookup();
    redraw();
}

void Window::rememberCheck(bool reachable) {
    if (!loginNetwork || loginNetwork != workspace.network.current()) return;
    if (checkNetwork != loginNetwork) checks.clear();
    checkNetwork = loginNetwork;
    auto target = History::normalize(host);
    std::erase_if(checks, [&](auto& old) { return History::same(old.address, target); });
    checks.push_back({target, reachable, std::time(nullptr)});
}

Device Window::formDevice() const {
    Device item;
    item.address = History::normalize(getText(address));
    item.username = getText(username);
    item.profile = selectedProfile();
    item.viewOnly = readOnly;
    item.macKeys = macKeys;
    item.highPerformance = highPerformance;
    return item;
}

void Window::restoreDevice() {
    auto target = History::normalize(getText(address));
    if (!presetTarget.empty() && !History::same(presetTarget, target)) {
        autoProfile = true;
        profile = Profile::Balanced;
        tcpVirtual = highPerformance = readOnly = false;
        macKeys = true;
        presetTarget.clear();
    }
    if (target.empty()) return;
    if (auto saved = devices.find(target)) {
        autoProfile = false;
        profile = saved->profile;
        tcpVirtual = false;
        highPerformance = saved->highPerformance;
        readOnly = saved->viewOnly;
        macKeys = saved->macKeys;
        if (!rememberAccount && !saved->username.empty()) SetWindowTextW(username, saved->username.c_str());
        presetTarget = target;
    } else if (auto live = deviceSession(target); live && live->viewing && !live->sharesEndpoint() &&
               live->loginNetwork && live->loginNetwork == workspace.network.current() &&
               (!rememberAccount || getText(username) == live->sessionUser)) {
        // Show the current access level without copying a username, password or sharing grant.
        tcpVirtual = false;
        autoProfile = !live->highPerformance;
        highPerformance = live->highPerformance;
        readOnly = live->readOnly;
        presetTarget = target;
    }
    if (readOnly) shareClipboard = false;
}

Window* Window::reusableSession(const Device& item, bool sharing, bool virtualTcp) const {
    auto endpoint = parseEndpoint(item.address);
    auto network = workspace.network.current();
    if (!endpoint || !network) return nullptr;
    Window* match = nullptr;
    for (const auto& owner : workspace.windows) {
        auto& w = *owner;
        if (&w == this || !w.hwnd || !w.session || !History::same(item.address, History::normalize(w.host))) continue;
        // With no account on the form only a unique session is unambiguous.
        if (item.username.empty() && w.sharesEndpoint()) return nullptr;
        SessionTarget request{*endpoint, item.username.empty() ? w.sessionUser : item.username,
                              item.highPerformance, item.viewOnly, sharing, network, macKeys && copyKeys, virtualTcp};
        SessionTarget live{*endpoint, w.sessionUser, w.highPerformance, w.readOnly, w.clip.enabled(), w.loginNetwork,
                           w.macKeys && w.clip.shortcuts, w.tcpVirtual, w.clip.textOnly()};
        if (!differences(live, request, w.viewing && !w.inputPaused() && IsWindowEnabled(w.hwnd)).empty()) continue;
        if (match) return nullptr;
        match = &w;
    }
    return match;
}

void Window::focusNextLoginField() {
    if (filteredOut) {
        SetFocus(homeSearch);
        return;
    }
    auto next = !parseEndpoint(getText(address)) ? address : !GetWindowTextLengthW(username) ? username :
                !useSaved && !GetWindowTextLengthW(password) ? password : hwnd;
    focus = next == hwnd ? Connect : Empty;
    SetFocus(next);
    revealHome(next == hwnd ? Connect : Id(GetDlgCtrlID(next)));
    redraw();
}

void Window::filterHome() {
    if (checkingService()) cancelCheck();
    selectedRow = {};
    cancelLookup();
    rows = devices.homeRows(history);
    auto query = getText(homeSearch);
    std::erase_if(rows, [&](const Device& item) { return !item.matches(query); });
    auto selected = History::normalize(getText(address));
    bool hidden = !query.empty() && std::ranges::none_of(rows, [&](const Device& item) {
        return History::same(item.address, selected);
    });
    if (hidden != filteredOut) {
        filteredOut = hidden;
        showPassword(false);
        layoutFields();
    }
    rowOffset = 0;
    hover = pressed = Empty;
    buttons.clear();
    redraw();
}

void Window::listMacs(bool preselect, bool refresh) {
    if (devicePage || historyOpen || session || history.needsUpgrade()) return;
    auto items = devices.homeRows(history);
    if (items.empty()) return expandLogin();
    const auto target = History::normalize(getText(address));
    auto chosen = std::find_if(items.begin(), items.end(), [&](const Device& d) {
        return History::same(d.address, target);
    });
    // Never silently substitute a different device for an in-progress login.
    if (!preselect && chosen == items.end()) return expandLogin();
    auto index = preselect ? size_t{} : size_t(chosen - items.begin());
    leaveDevices();
    rows = std::move(items);
    selectedRow = {};
    rowOffset = index / 4 * 4;
    macList = true;
    if (preselect) SetWindowTextW(homeSearch, L"");
    else if (GetWindowTextLengthW(homeSearch)) {
        filterHome();
        for (size_t i = 0; i < rows.size(); ++i)
            if (History::same(rows[i].address, target)) rowOffset = i / 4 * 4;
    }
    userHelp = false;
    buttons.clear();
    hover = pressed = focus = Empty;
    homeScroll = 0;
    layoutFields();
    if (preselect) chooseMac(rows.front());
    if (refresh) checkDevices();
    redraw();
}

void Window::expandLogin() {
    if (!macList) return;
    leaveDevices();
    macList = userHelp = filteredOut = false;
    rows.clear();
    buttons.clear();
    hover = pressed = focus = Empty;
    homeScroll = 0;
    layoutFields();
    focusNextLoginField();
}

void Window::chooseMac(const Device& item) {
    if (filteredOut) {
        filteredOut = false;
        layoutFields();
    }
    if (!previousTarget) previousTarget = parseEndpoint(item.address);
    auto account = item.username;
    if (auto saved = devices.find(item.address); saved && saved->username != account &&
        devices.login(item.address, saved->username)) account = saved->username;
    if (!History::same(History::normalize(getText(address)), item.address) || getText(username) != account) {
        SetWindowTextW(address, item.address.c_str());
        SetWindowTextW(username, account.c_str());
        rememberAccount = rememberAddress && !account.empty() && history.usernameFor(item.address) == account;
        clearPassword();
        shareClipboard = false;
    }
    if (!GetWindowTextLengthW(password)) selectLogin();
    userHelp = false;
    focusNextLoginField();
}

void Window::selectDevice(const Device& item) {
    // Selecting a device never begins authentication or inherits a clipboard grant.
    bool discovered = devicePage == Nearby;
    bool fromBook = devicePage == MyDevices || devicePage == Favorites;
    if (discovered && std::count_if(nearby.begin(), nearby.end(), [&](const Device& other) {
            return History::same(other.alias, item.alias);
        }) > 1) {
        Dialog panel{Dialog::Target, chinese, tr(L"附近有重名设备", L"Duplicate names nearby")};
        panel.initialize = [&](HWND dialog) {
            SetDlgItemTextW(dialog, 401, tr(L"请在 Mac 上核对名称、地址和端口。", L"Check the name, host and port on the Mac."));
            SetDlgItemTextW(dialog, 402, (item.alias + L"\r\n" + fullAddress(item.address)).c_str());
            SetDlgItemTextW(dialog, 405, tr(L"附近发现不能验证设备身份。", L"Discovery does not verify the Mac's identity."));
            SetDlgItemTextW(dialog, IDCANCEL, tr(L"取消", L"Cancel"));
            SetDlgItemTextW(dialog, IDOK, tr(L"已核对", L"Checked"));
        };
        if (panel.show(hwnd) != IDOK) return;
    }
    showDevices(Empty);
    if (!previousTarget) previousTarget = parseEndpoint(item.address);
    SetWindowTextW(address, item.address.c_str());
    SetWindowTextW(username, item.username.c_str());
    rememberAccount = rememberAddress && !item.username.empty() && history.usernameFor(item.address) == item.username;
    if (discovered) rememberAddress = rememberAccount = false;
    clearPassword();
    if (fromBook) selectLogin();
    presetTarget = item.address;
    autoProfile = !item.highPerformance && !devices.find(item.address);
    profile = item.profile;
    tcpVirtual = false;
    highPerformance = item.highPerformance;
    readOnly = item.viewOnly;
    macKeys = item.macKeys;
    shareClipboard = false;
    focusNextLoginField();
    redraw();
}

static int pickOption(HWND dialog, int button, const std::vector<std::wstring>& labels, int selected = -1) {
    auto menu = CreatePopupMenu();
    if (!menu) return -1;
    for (size_t i = 0; i < labels.size(); ++i)
        AppendMenuW(menu, MF_STRING | (int(i) == selected ? MF_CHECKED : 0), i + 1, labels[i].c_str());
    RECT bounds{};
    GetWindowRect(GetDlgItem(dialog, button), &bounds);
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, bounds.left, bounds.bottom, 0, dialog, nullptr);
    DestroyMenu(menu);
    return chosen - 1;
}

const wchar_t* Window::hardwareSource(const std::vector<WakeAddress>& candidates) const {
    if (candidates.size() > 1) return tr(L"地址冲突，请选择或输入", L"Conflicting addresses. Choose or type one");
    if (candidates.empty()) return tr(L"未识别，可手填", L"Not detected. Enter manually");
    return candidates.front().manual ? tr(L"本次指定", L"Manually set") : tr(L"自动识别", L"Detected");
}

std::wstring Window::chooseHardware(HWND dialog, int button, const std::vector<WakeAddress>& candidates) const {
    std::vector<std::wstring> labels;
    for (auto& entry : candidates)
        labels.push_back(entry.value + (entry.manual ? tr(L"  ·  本次指定", L"  ·  Manual") :
                                                       tr(L"  ·  自动识别", L"  ·  Detected")));
    int chosen = pickOption(dialog, button, labels);
    if (chosen < 0 || size_t(chosen) >= candidates.size()) return {};
    return candidates[chosen].value;
}

void Window::editDevice(Device item, bool existing) {
    auto previous = existing ? item.address : L"";
    bool requestPassword = false;
    auto passwordAvailable = [&] { return !devicePage && !historyOpen && !useSaved && !rememberPassword; };
    auto title = existing ? tr(L"编辑设备", L"Edit device") : tr(L"保存为设备", L"Save as device");
    Dialog editor{Dialog::DeviceEditor, chinese, title};
    auto quality = [&] {
        return item.profile == Profile::Local ? tr(L"默认画质 · 局域网  ›", L"Default quality · Local network  ›") :
               item.profile == Profile::Bandwidth ? tr(L"默认画质 · 省流量  ›", L"Default quality · Low bandwidth  ›") :
               tr(L"默认画质 · 均衡  ›", L"Default quality · Balanced  ›");
    };
    const auto network = workspace.network.current();
    auto candidates = workspace.wakeAddresses.get(network, item.address);
    bool ready = false, hardwareEdited = false;
    auto labelHardware = [&](HWND dialog) {
        std::wstring label = tr(L"唤醒用网卡地址 · ", L"Wake MAC · ");
        label += hardwareSource(candidates);
        SetDlgItemTextW(dialog, 816, label.c_str());
        ShowWindow(GetDlgItem(dialog, 818), candidates.size() > 1 ? SW_SHOWNA : SW_HIDE);
    };
    editor.initialize = [&](HWND dialog) {
        auto set = [&](int id, const wchar_t* value) { SetDlgItemTextW(dialog, id, value); };
        set(811, tr(L"设备别名", L"Name"));
        set(812, tr(L"分组（可不填）", L"Group (optional)"));
        set(813, tr(L"Mac 地址与端口（默认 5900）", L"Host and port (default 5900)"));
        set(814, tr(L"Mac 短用户名", L"Mac short name"));
        for (int i = 0; i < 4; ++i)
            SendDlgItemMessageW(dialog, 801 + i, EM_SETLIMITTEXT, i == 2 ? 270 : 64, 0);
        set(801, item.alias.c_str());
        set(802, item.group.c_str());
        set(803, item.address.c_str());
        set(804, item.username.c_str());
        auto flag = [&](int id, const wchar_t* name, bool enabled) {
            set(id, name);
            CheckDlgButton(dialog, id, enabled ? BST_CHECKED : BST_UNCHECKED);
        };
        flag(805, tr(L"为此设备保存用户名", L"Save username for device"), existing && !item.username.empty());
        flag(819, tr(L"登录后记住密码", L"Remember after sign-in"), false);
        EnableWindow(GetDlgItem(dialog, 819), passwordAvailable() && !item.username.empty());
        flag(806, tr(L"收藏", L"Favorite"), item.favorite);
        flag(807, tr(L"仅查看", L"View only"), item.viewOnly);
        flag(808, tr(L"左 Ctrl 映射为 Command", L"Left Ctrl as Command"), item.macKeys);
        flag(809, tr(L"虚拟屏幕 · 高性能 UDP", L"Virtual · High perf. UDP"), item.highPerformance);
        set(810, quality());
        labelHardware(dialog);
        if (candidates.size() == 1) set(815, candidates.front().value.c_str());
        set(818, tr(L"选择地址…", L"Choose…"));
        set(817, tr(L"清除", L"Clear"));
        set(405, tr(L"唤醒地址在切网或退出时清除。密码可在连接页单独勾选。\r\n更改地址、端口或已保存的账号会移除原密码。",
                    L"Wake MAC clears on exit or network change. Remember passwords on the login page. Changing the host, port or saved account removes the password."));
        set(IDOK, tr(L"保存", L"Save"));
        set(IDCANCEL, tr(L"取消", L"Cancel"));
        ready = true;
    };
    editor.tick = [&](HWND dialog) {
        if (network == workspace.network.current()) return;
        workspace.wakeAddresses.changed(workspace.network.current());
        error = tr(L"网络已变化，请重新编辑。", L"Network changed. Reopen the editor.");
        EndDialog(dialog, IDCANCEL);
    };
    editor.command = [&](HWND dialog, int id, int event) {
        if (id == 819 && event == BN_CLICKED && IsDlgButtonChecked(dialog, 819) == BST_CHECKED) {
            CheckDlgButton(dialog, 805, BST_CHECKED);
            return true;
        }
        if (id == 805 && event == BN_CLICKED && IsDlgButtonChecked(dialog, 805) != BST_CHECKED)
            CheckDlgButton(dialog, 819, BST_UNCHECKED);
        if (id == 804 && ready && event == EN_CHANGE) {
            auto enabled = passwordAvailable() && GetWindowTextLengthW(GetDlgItem(dialog, 804));
            if (!enabled) CheckDlgButton(dialog, 819, BST_UNCHECKED);
            EnableWindow(GetDlgItem(dialog, 819), enabled);
        }
        if (id == 803 && ready && event == EN_CHANGE) {
            SetDlgItemTextW(dialog, 804, L"");
            CheckDlgButton(dialog, 805, BST_UNCHECKED);
            CheckDlgButton(dialog, 819, BST_UNCHECKED);
            if (existing) CheckDlgButton(dialog, 807, BST_CHECKED);
            SetDlgItemTextW(dialog, 815, L"");
            candidates.clear();
            hardwareEdited = false;
            labelHardware(dialog);
            return true;
        }
        if (id == 815 && ready && event == EN_CHANGE) {
            hardwareEdited = true;
            SetDlgItemTextW(dialog, 816, GetWindowTextLengthW(GetDlgItem(dialog, 815)) ?
                tr(L"唤醒用网卡地址 · 本次指定", L"Wake MAC · Manual") :
                tr(L"保存后，本次运行不再自动填回", L"Save to stop autofill for this run"));
            return true;
        }
        if (id == 817 || id == 818) {
            auto value = id == 818 ? chooseHardware(dialog, 818, candidates) : L"";
            if (id == 818 && value.empty()) return true;
            SetDlgItemTextW(dialog, 815, value.c_str());
            hardwareEdited = true;
            return true;
        }
        if (id == 810) {
            int choice = pickOption(dialog, 810, {tr(L"均衡", L"Balanced"), tr(L"省流量", L"Low bandwidth"),
                                                tr(L"局域网", L"Local network")}, int(item.profile));
            if (choice < 0 || choice > 2) return true;
            item.profile = Profile(choice);
            SetDlgItemTextW(dialog, 810, quality());
            return true;
        }
        if (id != IDOK) return false;
        auto checked = [&](int i) { return IsDlgButtonChecked(dialog, i) == BST_CHECKED; };
        auto value = [&](int i) { return getText(GetDlgItem(dialog, i)); };
        item.alias = value(801);
        item.group = value(802);
        item.address = History::normalize(value(803));
        item.username = checked(805) ? value(804) : L"";
        item.favorite = checked(806);
        item.viewOnly = checked(807);
        item.macKeys = checked(808);
        item.highPerformance = checked(809);
        auto hardware = value(815);
        if (hardwareEdited && !hardware.empty() && (!network || !wakePacket(hardware))) {
            editor.invalidPath = true;
            SetDlgItemTextW(dialog, 405, !network ?
                tr(L"无法确认当前网络，请清空网卡地址。", L"Network unavailable. Clear the wake MAC to save.") :
                tr(L"网卡地址无效。可输入 02:12:34:56:78:9A 或 02123456789A。", L"Invalid MAC. Try 02:12:34:56:78:9A or 02123456789A."));
            SetFocus(GetDlgItem(dialog, 815));
            return true;
        }
        if (network != workspace.network.current()) {
            editor.tick(dialog);
            return true;
        }
        if (!item.address.empty() && devices.save(item, previous)) {
            requestPassword = passwordAvailable() && checked(819) && !item.username.empty();
            if (existing && !History::same(previous, item.address)) {
                workspace.wakeAddresses.forget(previous);
                if (!history.forget(previous))
                    error = tr(L"原地址的历史记录未清除，请在最近连接中移除。", L"Remove the old address from Recent.");
                if (!workspace.profiles.forget(previous))
                    error = tr(L"设备已更新，旧地址的快捷键未能清除。", L"Device updated. Could not remove old shortcuts.");
            }
            if (hardwareEdited) workspace.wakeAddresses.assign(network, item.address, hardware);
            return false;
        }
        editor.invalidPath = true;
        SetDlgItemTextW(dialog, 405, tr(L"无法保存。请检查地址、用户名长度、重复设备和文件权限。",
            L"Cannot save. Check the address, username length, duplicates and file permissions."));
        return true;
    };
    auto result = editor.show(hwnd);
    if (result == -1) error = tr(L"无法打开设备编辑窗口。", L"Cannot open the device editor.");
    if (result == IDOK) {
        deviceError = false;
        if (loginChoice && History::same(loginChoice->address, previous) &&
                           (!History::same(loginChoice->address, item.address) ||
                            item.username != loginChoice->username)) resetLogin();
        refreshSavedData();
        if (devicePage) {
            clearPassword();
            if (existing && !History::same(previous, item.address) && History::same(History::normalize(getText(address)), previous))
                SetWindowTextW(address, L"");
            filterDevices();
        } else if (History::same(History::normalize(getText(address)), item.address) &&
                   (item.username.empty() || getText(username) == item.username)) {
            // Leave the password in its original edit control. It is never
            // copied into the device model or into the saved preferences.
            presetTarget = item.address;
            autoProfile = false;
            profile = item.profile;
            if (highPerformance != item.highPerformance) tcpVirtual = false;
            highPerformance = item.highPerformance;
            macKeys = item.macKeys;
            readOnly = item.viewOnly;
            if (readOnly) shareClipboard = false;
            listMacs(false);
            focusNextLoginField();
        } else {
            selectDevice(item);
            listMacs(false);
            focusNextLoginField();
        }
        if (requestPassword) passwordAction(RememberPassword);
    }
    redraw();
}

void Window::deviceAction(Id id) {
    if (id == DevicesHome) return showDevices(MyDevices, true);
    if (id == Nearby && !devicePage) return showDevices(Nearby);
    if (id == SaveDevice) {
        auto item = formDevice();
        auto saved = devices.find(item.address);
        if (saved) {
            item.alias = saved->alias;
            item.group = saved->group;
            item.favorite = saved->favorite;
            item.username = saved->username;
        }
        return editDevice(item, saved != nullptr);
    }
    if (macList) {
        if (id >= DeviceRow && id < StarRow) {
            auto index = rowOffset + id - DeviceRow;
            if (index < rows.size()) chooseMac(rows[index]);
        } else if (id == NewConnection) {
            selectDevice(Device{});
        } else if (id == CheckDevices) {
            checkDevices();
        } else if (id == NextPage || id == PreviousPage) {
            if (id == NextPage && rowOffset + 4 < rows.size()) rowOffset += 4;
            else if (id == PreviousPage && rowOffset >= 4) rowOffset -= 4;
            else return;
            cancelLookup();
            checkDevices();
            focus = DeviceRow;
            buttons.clear();
            redraw();
        }
        return;
    }
    if (!devicePage) return;
    if (id == Search) SetFocus(search);
    else if (id == DeviceBack) return showDevices(Empty);
    else if (id >= Favorites && id <= Nearby) {
        if (id != devicePage) showDevices(id);
        return;
    }
    else if (id == NewConnection) return selectDevice(Device{});
    else if (id == CheckDevices) checkDevices();
    else if (id == ClearHistory) {
        if (clearHistory()) filterDevices();
    } else if (id == NextPage || id == PreviousPage) {
        auto previous = rowOffset;
        if (id == NextPage && rowOffset + 4 < rows.size()) rowOffset += 4;
        if (id == PreviousPage && rowOffset >= 4) rowOffset -= 4;
        if (previous == rowOffset) return;
        filterDevices();
        if (devicePage != Nearby) {
            cancelLookup();
            checkDevices();
        }
    } else if (id >= DeviceRow && id < DeviceEnd) {
        auto index = rowOffset + (id - DeviceRow) % 4;
        if (index >= rows.size()) return;
        auto item = rows[index];
        if (id < StarRow) {
            if (devicePage != Nearby) {
                if (auto match = reusableSession(item, false)) {
                    clearPassword();
                    return match->activateTab();
                }
            }
            return selectDevice(item);
        }
        if (id >= WakeRow) return wakeDevice(item);
        auto saved = devices.find(item.address);
        if (saved) item = *saved;
        if (id < EditRow) {
            item.favorite = !item.favorite;
            if (!saved) return editDevice(item, false);
            if (!devices.setFavorite(item.address, item.favorite)) {
                deviceError = !devices.load();
                error = tr(L"无法更新收藏，请重新核对设备。", L"Could not update favorites. Check the device again.");
            } else refreshSavedData();
            filterDevices();
        } else if (id < MoreRow) return editDevice(item, saved != nullptr);
        else {
            auto menu = CreatePopupMenu();
            if (!menu) return;
            AppendMenuW(menu, MF_STRING, 1, tr(L"连接排查与 Mac 设置", L"Connection help and setup"));
            AppendMenuW(menu, MF_STRING, 5, tr(L"唤醒…", L"Wake…"));
            if (devicePage != Nearby || (saved && !item.group.empty())) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            if (devicePage == DeviceHistory)
                AppendMenuW(menu, MF_STRING, 2, tr(L"仅移除这条历史", L"Remove from recent"));
            if (saved && !item.group.empty())
                AppendMenuW(menu, MF_STRING, 3, tr(L"删除此分组…", L"Delete this group…"));
            if (devicePage != Nearby)
                AppendMenuW(menu, MF_STRING, 4, tr(L"忘记此 Mac…", L"Forget this Mac…"));
            auto choice = trackMenu(menu, id);
            if (choice == 5) return wakeDevice(item);
            if (choice == 1) showGuide();
            if (choice == 2) return removeRecent(item.address);
            if (choice == 3 && confirmDelete(tr(L"删除分组", L"Delete group"), item.group +
                tr(L"\r\n保留分组内的所有设备，移回未分组。", L"\r\nKeep all its devices without a group."),
                tr(L"删除分组", L"Delete group")) && !devices.removeGroup(item.group))
                error = tr(L"无法删除分组。", L"Could not remove group.");
            if (choice == 4) return forgetDevice(item);
            if (choice == 3) refreshSavedData();
            filterDevices();
        }
    }
    redraw();
}

void Window::drawDevices() {
    auto& c = canvas;
    auto link = [&](Id id, Rect r, const wchar_t* text, bool primary = false) {
        bool hot = hover == id || pressed == id;
        if (primary || hot)
            c.fill(r, primary ? (hot ? ui.primaryHot : ui.primary) : ui.hover, 7);
        const bool active = id == devicePage;
        const bool rowAction = id >= EditRow && id < DeviceEnd;
        const auto color = id == CheckDevices && lookup && devicePage != Nearby ? ui.disabled :
                           primary ? ui.primaryInk : id == ClearHistory ? ui.danger :
                           active || hot || id == CheckDevices ? ui.accent : ui.muted;
        c.center(text, r, rowAction ? 13 : 14, color, primary || active);
        if (active) {
            const float span = c.textWidth(text, 14, true) + 8;
            c.fill(box((r.left + r.right - span) / 2, r.bottom - 1, span, 3), ui.primary, 1);
        }
        if (id != CheckDevices || !lookup || devicePage == Nearby) homeButton(id, r, 7, text);
    };
    auto first = beginHomeBody();
    auto field = box(32, 88, 380, 38);
    c.outline(field, GetFocus() == search ? ui.accent : ui.border, 8);
    c.symbol(L'\uE721', box(40, 88, 25, 38), 15, ui.muted);
    homeButton(Search, field);
    bool finding = devicePage == Nearby;
    link(CheckDevices, box(424, 88, 154, 38), finding ? tr(L"重新查找", L"Find again") :
         lookup ? tr(L"正在检查…", L"Checking…") : tr(L"刷新本页状态", L"Check this page"));
    c.line(32, 175, 808, 175, ui.separator);
    link(Favorites, box(32, 140, 102, 33), tr(L"收藏", L"Favorites"));
    link(MyDevices, box(140, 140, 116, 33), tr(L"我的设备", L"My devices"));
    link(DeviceHistory, box(262, 140, 106, 33), tr(L"最近连接", L"Recent"));
    link(Nearby, box(374, 140, 174, 33), tr(L"查找附近的 Mac", L"Find nearby Macs"));
    if (devicePage == DeviceHistory && !history.entries().empty())
        link(ClearHistory, box(690, 140, 118, 33), tr(L"清空历史", L"Clear history"));
    if (rows.empty()) {
        c.symbol(finding ? L'\uE701' : L'\uE7F4', box(32, 230, 776, 60), 38, ui.disabled);
        auto text = GetWindowTextLengthW(search) ? tr(L"没有匹配的设备", L"No matches") :
                    finding ? tr(L"暂未发现附近的 Mac", L"No nearby Macs found yet") :
                    devicePage == Favorites ? tr(L"还没有收藏", L"No favorites yet") :
                    tr(L"还没有设备记录", L"No devices here yet");
        c.center(text, box(32, 298, 776, 34), 18, ui.ink, true);
        c.center(finding ? tr(L"跨网络可能无法发现。选「新建连接」手填地址。", L"Other networks may be out of reach. Use New connection to enter an address.") :
                 tr(L"可以新建连接，或在连接页选择「保存为设备」。", L"Start a new connection or select Save as device on the connection page."),
                 box(32, 336, 776, 26), 14, ui.muted);
    }
    for (size_t i = rowOffset; i < std::min(rows.size(), rowOffset + 4); ++i) {
        auto& item = rows[i];
        int offset = int(i - rowOffset);
        float y = 184 + offset * 72;
        auto row = Id(DeviceRow + offset), star = Id(StarRow + offset);
        bool marked = hover == row || (GetFocus() == hwnd && focus == row);
        auto card = box(32, y, 776, 64);
        if (offset) c.line(78, y - 4, 808, y - 4, ui.separator);
        if (marked) c.fill(card, ui.selected, 9);
        auto starBox = box(38, y + 12, 36, 40);
        auto saved = devices.find(item.address);
        bool favorite = saved && saved->favorite;
        c.symbol(favorite ? L'\uE735' : L'\uE734', starBox, 18, favorite || hover == star ? ui.accent : ui.muted);
        homeButton(star, starBox);
        auto name = item.alias.empty() ? fullAddress(item.address) : item.alias;
        c.label(name, box(84, y + 6, 208, 26), 15, ui.ink, true);
        auto line = item.alias.empty() ? item.group : fullAddress(item.address);
        if (!item.alias.empty() && !item.group.empty()) line += L"  ·  " + item.group;
        if (line.empty()) line = tr(L"未分组", L"Ungrouped");
        c.label(line, box(84, y + 32, 208, 24), 13, ui.muted);
        std::wstring status = tr(L"未检查", L"Unchecked");
        auto color = ui.muted;
        bool unreachable = false;
        for (auto& check : checks) {
            if (!History::same(check.address, item.address)) continue;
            if (finding) break;
            unreachable = !check.reachable;
            status = check.reachable ? tr(L"端口可达", L"Port reachable") : tr(L"暂不可达", L"Unreachable");
            status += L"  ·  " + deviceTime(check.checked, false);
            color = check.reachable ? ui.secure : ui.warning;
        }
        if (std::ranges::any_of(checking, [&](auto& address) { return History::same(address, item.address); })) {
            status = tr(L"检查中…", L"Checking…");
            color = ui.accent;
        }
        auto tab = deviceSession(item.address);
        if (tab) {
            bool live = tab->viewing && !tab->inputPaused();
            status = live ? tr(L"已连接", L"Connected") : tab->viewing ? tr(L"已暂停", L"Paused") :
                     tr(L"连接中", L"Connecting");
            if (live && tab->readOnly) status = tr(L"已连接 · 只读", L"Connected · View only");
            color = live ? ui.secure : ui.accent;
        }
        const float statusY = item.lastUsed ? y + 7 : y + 20;
        c.dot(303, statusY + 12, 3, color);
        c.label(status, box(312, statusY, 168, 24), 13, color, color != ui.muted);
        if (item.lastUsed)
            c.label(tr(L"最近 ", L"Last ") + deviceTime(item.lastUsed, true), box(312, y + 32, 172, 24), 12, ui.muted);
        homeButton(row, box(78, y + 2, 394, 60), 7, status);
        auto hints = workspace.wakeAddresses.get(workspace.network.current(), item.address);
        if (unreachable && !tab) {
            auto wake = box(482, y + (hints.empty() ? 14 : 5), 106, 36);
            link(Id(WakeRow + offset), wake, tr(L"唤醒…", L"Wake…"));
        }
        if (!hints.empty()) {
            auto name = hints.size() > 1 ? tr(L"地址待核对", L"Check MAC") :
                        hints.front().manual ? tr(L"本次指定", L"Manual MAC") : tr(L"自动识别", L"Detected");
            c.center(name, box(482, y + (unreachable && !tab ? 36 : 20), 106, 24), 12, ui.muted);
        }
        auto connect = box(599, y + 14, 72, 36);
        c.fill(connect, hover == row ? ui.surface : ui.wash, 7);
        bool reuse = !finding && tab && reusableSession(item, false);
        c.center(reuse ? tr(L"返回会话", L"Return") : tr(L"连接…", L"Connect…"), connect, 13, ui.accent, true);
        buttons.push_back({row, connect});
        link(Id(EditRow + offset), box(676, y + 14, 62, 36),
             saved ? tr(L"编辑…", L"Edit…") : tr(L"保存…", L"Save…"));
        link(Id(MoreRow + offset), box(740, y + 14, 60, 36), tr(L"更多", L"More"));
    }
    endHomeBody(first);
    std::wstring hint = finding ? tr(L"仅本轮有效，请核对设备身份。离开后清除结果。", L"Check identity on your Mac. Leaving clears these results.") :
        tr(L"进页仅检查一次端口。暂不可达不代表已关机。", L"One port check on entry. Unreachable doesn’t mean off.");
    if (deviceError || historyError) hint = tr(L"资料读取失败，仍可临时连接。", L"Cannot read saved data. You can still connect.");
    if (!error.empty()) hint = error;
    c.label(hint, box(32, 481, 434, 63), 13, error.empty() && !deviceError && !historyError ? ui.muted : ui.danger);
    if (rowOffset) link(PreviousPage, box(466, 494, 42, 36), L"‹");
    if (rows.size() > 4)
        c.center(std::to_wstring(rowOffset / 4 + 1) + L" / " + std::to_wstring((rows.size() + 3) / 4),
                 box(508, 494, 68, 36), 13, ui.muted);
    if (rowOffset + 4 < rows.size()) link(NextPage, box(576, 494, 42, 36), L"›");
    link(DeviceBack, box(644, 494, 164, 36), tr(L"返回连接页   Esc", L"Back to form   Esc"));
}

} // namespace fit
