#include "window.hpp"
#include "dialog.hpp"

#include <algorithm>

namespace fit {
namespace {
std::wstring stamp(std::time_t time, bool date) {
    std::tm local{};
    wchar_t value[32]{};
    if (time && !localtime_s(&local, &time))
        std::wcsftime(value, std::size(value), date ? L"%Y-%m-%d %H:%M" : L"%H:%M:%S", &local);
    return value;
}
} // namespace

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
        if (w.get() == this || !w->hwnd) continue;
        auto target = History::normalize(getText(w->address));
        bool deleted = History::same(removed, target) || (cleared && w->history.find(target));
        w->historyError = !w->reloadHistory();
        w->deviceError = !w->devices.load();
        if (deleted) {
            w->rememberAddress = w->rememberAccount = false;
            if (!w->session) SetWindowTextW(w->address, L"");
        }
        if (w->devicePage) w->filterDevices();
        w->redraw();
    }
}

bool Window::clearHistory() {
    auto title = tr(L"清空记录", L"Clear history");
    if (!confirmDelete(title, tr(L"只删除最近连接，已保存设备和收藏将保留。\r\n此操作无法撤销。",
        L"Deletes recent connections only. Your devices and favorites will stay. This cannot be undone."), title))
        return false;
    bool reset = history.find(getText(address));
    historyError = !history.clear();
    if (!historyError) refreshSavedData({}, true);
    if (!historyError && reset) SetWindowTextW(address, L"");
    return !historyError;
}

void Window::forgetDevice(const Device& item) {
    auto target = item.address;
    if (!confirmDelete(tr(L"忘记此 Mac", L"Forget this Mac"),
        tr(L"移除此设备、收藏和关联历史，已连接的桌面仍可使用。\r\n",
           L"Remove this device, favorite and history. Open sessions stay connected.\r\n") + fullAddress(target),
        tr(L"忘记", L"Forget"))) return;
    bool removedDevice = devices.forget(target);
    bool removedHistory = history.forget(target);
    if (!removedDevice || !removedHistory)
        error = tr(L"未能彻底移除，请检查文件权限后重试。", L"Removal incomplete. Check file permissions and retry.");
    refreshSavedData(target);
    if (History::same(target, History::normalize(getText(address)))) SetWindowTextW(address, L"");
    filterDevices();
}

void Window::showDevices(Id page) {
    lookup.reset();
    nearby.clear();
    KillTimer(hwnd, lookupTimer);
    historyOpen = false;
    devicePage = page;
    focus = hover = pressed = Empty;
    rowOffset = 0;
    buttons.clear();
    error.clear();
    SetWindowTextW(search, L"");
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
        if (page == Nearby) checkDevices();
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

void Window::checkDevices() {
    error.clear();
    lookup = std::make_unique<Lookup>();
    checkNetwork = workspace.network.current();
    if (devicePage == Nearby) {
        nearby.clear();
        filterDevices();
        if (!lookup->browse()) {
            lookup.reset();
            error = tr(L"无法启动附近查找，请手填地址。", L"Discovery unavailable. Enter an address manually.");
        }
    } else {
        std::vector<std::wstring> targets;
        for (size_t i = rowOffset; i < std::min(rows.size(), rowOffset + 4); ++i)
            targets.push_back(rows[i].address);
        lookup->check(std::move(targets));
    }
}

void Window::pollDevices() {
    if (checkNetwork != workspace.network.current()) {
        lookup.reset();
        checks.clear();
        nearby.clear();
        checkNetwork = workspace.network.current();
        filterDevices();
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
            std::erase_if(checks, [&](auto& old) { return History::same(old.address, check.address); });
            checks.push_back(std::move(check));
        }
        state->checks.clear();
        done = state->done;
    }
    if (done) lookup.reset();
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

void Window::selectDevice(const Device& item) {
    // Selecting a device never begins authentication or inherits a clipboard grant.
    bool discovered = devicePage == Nearby;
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
    SetWindowTextW(address, item.address.c_str());
    SetWindowTextW(username, item.username.c_str());
    rememberAccount = rememberAddress && !item.username.empty() && history.usernameFor(item.address) == item.username;
    if (discovered) rememberAddress = rememberAccount = false;
    clearPassword();
    profile = item.profile;
    highPerformance = item.highPerformance;
    readOnly = item.viewOnly;
    macKeys = item.macKeys;
    shareClipboard = false;
    SetFocus(item.username.empty() ? username : password);
    redraw();
}

void Window::editDevice(Device item, bool existing) {
    auto previous = existing ? item.address : L"";
    auto title = existing ? tr(L"编辑设备", L"Edit device") : tr(L"保存为设备", L"Save as device");
    Dialog editor{Dialog::DeviceEditor, chinese, title};
    auto quality = [&] {
        return item.profile == Profile::Local ? tr(L"默认画质 · 局域网  ›", L"Default quality · Local network  ›") :
               item.profile == Profile::Bandwidth ? tr(L"默认画质 · 省流量  ›", L"Default quality · Low bandwidth  ›") :
               tr(L"默认画质 · 均衡  ›", L"Default quality · Balanced  ›");
    };
    bool ready = false;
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
        flag(806, tr(L"收藏", L"Favorite"), item.favorite);
        flag(807, tr(L"仅查看", L"View only"), item.viewOnly);
        flag(808, tr(L"左 Ctrl 映射为 Command", L"Left Ctrl as Command"), item.macKeys);
        flag(809, tr(L"高性能虚拟屏（预览）", L"High performance (preview)"), item.highPerformance);
        set(810, quality());
        set(405, tr(L"在此电脑加密保存以上资料和最近成功时间，直到手动删除。\r\n不保存密码或共享授权。最近连接单独管理。",
                    L"Encrypted here with the last successful connection time until deleted. No password or sharing permission. Recent history is separate."));
        set(IDOK, tr(L"保存", L"Save"));
        set(IDCANCEL, tr(L"取消", L"Cancel"));
        ready = true;
    };
    editor.command = [&](HWND dialog, int id, int event) {
        if (id == 803 && ready && event == EN_CHANGE) {
            SetDlgItemTextW(dialog, 804, L"");
            CheckDlgButton(dialog, 805, BST_UNCHECKED);
            return true;
        }
        if (id == 810) {
            item.profile = Profile((int(item.profile) + 1) % 3);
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
        if (!item.address.empty() && devices.save(item, previous)) return false;
        editor.invalidPath = true;
        SetDlgItemTextW(dialog, 405, tr(L"无法保存。请检查地址、用户名长度、重复设备和文件权限。",
            L"Cannot save. Check the address, username length, duplicates and file permissions."));
        return true;
    };
    auto result = editor.show(hwnd);
    if (result == -1) error = tr(L"无法打开设备编辑窗口。", L"Cannot open the device editor.");
    if (result == IDOK) {
        clearPassword();
        deviceError = false;
        refreshSavedData();
        if (devicePage) {
            if (existing && History::same(History::normalize(getText(address)), previous))
                SetWindowTextW(address, L"");
            filterDevices();
        } else selectDevice(item);
    }
    redraw();
}

void Window::deviceAction(Id id) {
    if (id == DevicesHome) return showDevices(MyDevices);
    if (id == SaveDevice) {
        Device item;
        item.address = History::normalize(getText(address));
        item.username = getText(username);
        item.profile = profile;
        item.viewOnly = readOnly;
        item.macKeys = macKeys;
        item.highPerformance = highPerformance;
        auto saved = devices.find(item.address);
        if (saved) {
            item.alias = saved->alias;
            item.group = saved->group;
            item.favorite = saved->favorite;
            if (item.username != saved->username) item.username.clear();
        }
        return editDevice(item, saved != nullptr);
    }
    if (!devicePage) return;
    if (id == Search) SetFocus(search);
    else if (id == DeviceBack) return showDevices(Empty);
    else if (id >= Favorites && id <= Nearby) return showDevices(id);
    else if (id == NewConnection) return selectDevice(Device{});
    else if (id == CheckDevices) checkDevices();
    else if (id == ClearHistory) {
        if (clearHistory()) filterDevices();
    } else if (id == NextPage || id == PreviousPage) {
        if (id == NextPage && rowOffset + 4 < rows.size()) rowOffset += 4;
        if (id == PreviousPage && rowOffset >= 4) rowOffset -= 4;
        filterDevices();
    } else if (id >= DeviceRow && id < DeviceEnd) {
        auto index = rowOffset + (id - DeviceRow) % 4;
        if (index >= rows.size()) return;
        auto item = rows[index];
        if (id < StarRow) return selectDevice(item);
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
            if (devicePage == DeviceHistory)
                AppendMenuW(menu, MF_STRING, 2, tr(L"仅移除这条历史", L"Remove from recent"));
            if (saved && !item.group.empty())
                AppendMenuW(menu, MF_STRING, 3, tr(L"删除此分组…", L"Delete this group…"));
            if (devicePage != Nearby)
                AppendMenuW(menu, MF_STRING, 4, tr(L"忘记此 Mac…", L"Forget this Mac…"));
            auto choice = trackMenu(menu, id);
            if (choice == 1) showGuide();
            if (choice == 2) {
                historyError = !history.forget(item.address);
                if (!historyError) refreshSavedData(item.address);
                if (!historyError && History::same(History::normalize(getText(address)), item.address))
                    SetWindowTextW(address, L"");
            }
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
        const auto color = primary ? white : id == ClearHistory ? ui.danger :
                           active || hot || id == CheckDevices ? ui.accent : ui.muted;
        c.center(text, r, rowAction ? 13 : 14, color, primary || active);
        if (active) {
            const float span = c.textWidth(text, 14, true) + 8;
            c.fill(box((r.left + r.right - span) / 2, r.bottom - 1, span, 3), ui.primary, 1);
        }
        homeButton(id, r);
    };
    auto field = box(32, 88, 380, 38);
    c.outline(field, GetFocus() == search ? ui.accent : ui.border, 8);
    c.symbol(L'\uE721', box(40, 88, 25, 38), 15, ui.muted);
    homeButton(Search, field);
    bool finding = devicePage == Nearby;
    link(CheckDevices, box(424, 88, 154, 38), finding ? tr(L"重新查找", L"Find again") :
         lookup ? tr(L"正在检查…", L"Checking…") : tr(L"刷新本页状态", L"Check this page"));
    link(NewConnection, box(624, 88, 184, 38), tr(L"＋  新建连接", L"＋  New connection"), true);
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
        c.label(name, box(84, y + 6, 282, 26), 15, ui.ink, true);
        auto line = item.alias.empty() ? item.group : fullAddress(item.address);
        if (!item.alias.empty() && !item.group.empty()) line += L"  ·  " + item.group;
        if (line.empty()) line = tr(L"未分组", L"Ungrouped");
        c.label(line, box(84, y + 32, 294, 24), 13, ui.muted);
        std::wstring status = tr(L"未检查", L"Unchecked");
        auto color = ui.muted;
        for (auto& check : checks) {
            if (!History::same(check.address, item.address)) continue;
            status = check.reachable ? tr(L"刚刚可达", L"Reachable") : tr(L"暂不可达", L"Unreachable");
            status += L"  ·  " + stamp(check.checked, false);
            color = check.reachable ? ui.secure : ui.warning;
        }
        for (auto& tab : workspace.windows) {
            if (!tab->hwnd || !tab->session || !History::same(History::normalize(tab->host), item.address)) continue;
            bool live = tab->viewing && !tab->inputPaused();
            status = live ? tr(L"已连接", L"Connected") : tab->viewing ? tr(L"已暂停", L"Paused") :
                     tr(L"连接中", L"Connecting");
            color = live ? ui.secure : ui.accent;
            if (live) break;
        }
        const float statusY = item.lastUsed ? y + 7 : y + 20;
        c.dot(392, statusY + 12, 3, color);
        c.label(status, box(402, statusY, 190, 24), 13, color, color != ui.muted);
        if (item.lastUsed)
            c.label(tr(L"最近 ", L"Last ") + stamp(item.lastUsed, true), box(402, y + 32, 192, 24), 12, ui.muted);
        homeButton(row, box(78, y + 2, 518, 60));
        auto connect = box(599, y + 14, 72, 36);
        c.fill(connect, hover == row ? ui.surface : ui.wash, 7);
        c.center(tr(L"连接", L"Connect"), connect, 13, ui.accent, true);
        buttons.push_back({row, connect});
        link(Id(EditRow + offset), box(676, y + 14, 62, 36),
             saved ? tr(L"编辑", L"Edit") : tr(L"保存", L"Save"));
        link(Id(MoreRow + offset), box(740, y + 14, 60, 36), tr(L"更多", L"More"));
    }
    std::wstring hint = finding ? tr(L"仅本轮有效，请核对设备身份。离开后清除结果。", L"Check identity on your Mac. Leaving clears these results.") :
        tr(L"连接前可核对目标和权限。刷新仅检查本页端口。", L"Refresh checks only the ports listed on this page.");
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
