#include "window.hpp"

namespace fit {

namespace {
constexpr float left = 32, side = 466, sideWidth = 342;
} // namespace

void Window::scrollHome(int offset) {
    int next = std::clamp(offset, 0, homeOverflow);
    if (viewing || homeScroll == next) return;
    homeScroll = next;
    hover = Empty;
    showTip = false;
    layoutFields();
    redraw();
}

void Window::revealHome(Id id) {
    if (!homeOverflow || viewing) return;
    for (const auto& hit : buttons) {
        if (hit.id != id || !hit.inBody) continue;
        int start = int(hit.rect.top) - strip(), end = int(hit.rect.bottom) - strip();
        if (start < headerHeight + 6) scrollHome(homeScroll + start - headerHeight - 6);
        else if (end > 468 - homeOverflow) scrollHome(homeScroll + end - 468 + homeOverflow);
        return;
    }
}

size_t Window::beginHomeBody() {
    canvas.pushClip(box(0, headerHeight, homeWidth, 402 - homeOverflow));
    canvas.ui(scale, px(strip() - homeScroll));
    return buttons.size();
}

void Window::endHomeBody(size_t first) {
    canvas.popClip();
    for (size_t i = first; i < buttons.size(); ++i) {
        auto& hit = buttons[i];
        hit.rect.top -= homeScroll;
        hit.rect.bottom -= homeScroll;
        hit.inBody = true;
    }
    if (homeOverflow) {
        canvas.ui(scale, px(strip()));
        float size = 390.f - homeOverflow;
        canvas.fill(box(homeWidth - 9, headerHeight + 6 + size * homeScroll / 402, 4, size * size / 402), ui.track, 2);
    }
    canvas.ui(scale, px(strip() - homeOverflow));
}

void Window::homeButton(Id id, Rect r, float radius, std::wstring_view name) {
    if (focus == id) focusLabel = name;
    if (session && id != Connect && id < AddTab) return;
    auto hit = r;
    if (r.top >= 474) {
        hit.top -= homeOverflow;
        hit.bottom -= homeOverflow;
    }
    buttons.push_back({id, hit});
    if ((focus == id && GetFocus() == hwnd) || (ui.highContrast && hover == id))
        canvas.outline({r.left - 2, r.top - 2, r.right + 2, r.bottom + 2}, ui.accent, radius + 2, 1.5f);
}

void Window::drawHome() {
    auto& c = canvas;
    const bool busy = session != nullptr;
    if (probe && probe->network != workspace.network.current()) {
        cancelCheck();
        error = tr(L"网络已变化，请重新测试。", L"Network changed. Test again.");
    }
    if (!macList || userHelp || filteredOut) selectedRow = {};
    if (!macList || filteredOut) permissionMark = {};
    if (devicePage || historyOpen || macList) displayMark = {};
    if (!customizeModes || devicePage || historyOpen || macList) qualityMark = transportMark = {};
    else if (!virtualSession()) transportMark = {};
    if (macList) {
        c.fill(box(0, 72, loginShift, 402 - homeOverflow), ui.panel);
        c.line(loginShift, 72, loginShift, 474 - homeOverflow, ui.separator);
    } else if (!devicePage) {
        c.fill(box(434, 72, homeWidth - 434, 402 - homeOverflow), ui.panel);
        c.line(434, 72, 434, 474 - homeOverflow, ui.separator);
    }
    c.line(0, 72, homeWidth, 72, ui.separator);
    c.line(0, 474 - homeOverflow, homeWidth, 474 - homeOverflow, ui.separator);
    drawBrand(box(left, 16, 40, 40));
    c.label(L"CorgiDesk", box(84, 0, 146, 72), 24, ui.ink, true);
    const float shift = tabbed ? 71.f : 0.f;
    auto command = [&](Id id, float x, float span, wchar_t glyph, const wchar_t* name) {
        x += shift;
        auto r = box(x, 18, span, 36);
        const bool open = activeMenu == id;
        const bool hot = open || hover == id || pressed == id;
        if (hot && !busy) c.fill(r, open ? ui.wash : pressed == id ? ui.pressed : ui.hover, 8);
        auto color = busy ? ui.disabled : hot ? ui.accent : ui.ink;
        float label = c.textWidth(name, 14);
        auto start = x + (span - 24 - label - (id == Language ? 16 : 0)) / 2;
        c.symbol(glyph, box(start, 18, 18, 36), 16, color, iconAmount(id));
        c.label(name, box(start + 24, 18, label + 4, 36), 14, color);
        if (id == Language) c.symbol(open ? L'\uE70E' : L'\uE70D', box(start + 29 + label, 18, 11, 36), 10, color);
        homeButton(id, r, 8, id == Language ? tr(L"界面语言，简体中文", L"Language, English") : name);
    };
    if (devicePage) {
        c.line(226, 25, 226, 47, ui.separator);
        c.label(tr(L"设备中心", L"Devices"), box(246, 0, 150, 72), 17, ui.muted, true);
        auto create = box(445 + shift, 17, 184, 38);
        c.fill(create, hover == NewConnection ? ui.primaryHot : ui.primary, 8);
        c.center(tr(L"新建连接", L"New connection"), create, 14, ui.primaryInk, true);
        homeButton(NewConnection, create);
    } else {
        if (!tabbed) {
            auto add = box(225, 18, 38, 36);
            if (hover == AddTab) c.fill(add, ui.hover, 8);
            c.symbol(L'\uE710', add, 17, ui.accent, iconAmount(AddTab));
            homeButton(AddTab, add, 8);
        }
        command(DevicesHome, 272, 100, L'\uE772', tr(L"设备中心", L"Devices"));
        command(Guide, 375, 111, L'\uE736', tr(L"新手教程", L"Setup guide"));
        command(Settings, 489, 83, L'\uE713', tr(L"设置", L"Settings"));
        command(Help, 575, 64, L'\uE897', tr(L"帮助", L"Help"));
    }
    command(Language, 644, 93, L'\uE774', tr(L"中文", L"English"));
    if (devicePage) {
        drawDevices();
        c.ui(scale, px(strip()));
        if (showTip) drawTip(hover);
        return;
    }
    auto first = beginHomeBody();
    if (macList) drawMacList();
    else {
        drawLogin();
        if (historyOpen) drawHistory();
        else drawPreferences();
    }
    if (busy) {
        c.dim(box(0, 73, homeWidth, 400), ui.surface);
    }

    endHomeBody(first);
    if (filteredOut) {
        c.label(tr(L"按 Esc 清除搜索", L"Press Esc to clear the search"), box(left, 474, 400, 80), 14, ui.muted);
        c.ui(scale, px(strip()));
        return;
    }
    auto security = tr(L"仅允许加密会话。无法验证 Mac 身份，请使用可信内网或 VPN。",
                      L"Encryption required. Mac identity unverified. Use a trusted LAN or VPN.");
    auto existing = !busy && !historyOpen && workspace.windows.size() > 1 ? reusableSession(formDevice(), shareClipboard, tcpVirtual) : nullptr;
    auto message = security;
    std::wstring progress;
    auto phase = busy ? session->connectionProgress().phase : Phase::Resolving;
    Color status = ui.muted;
    wchar_t symbol = L'\uEA18';
    if (historyOpen) {
        symbol = L'\uE765';
        message = history.entries().empty()
            ? tr(L"按 Esc 返回会话设置", L"Press Esc to return to session settings")
            : tr(L"↑ ↓ 选择      Enter 填入      Esc 返回", L"↑ ↓ Select      Enter Fill in      Esc Back");
        if (historyError) {
            status = ui.danger;
            message = tr(L"无法读写历史，请检查本机文件权限。", L"Could not access history. Check local file permissions.");
        }
    } else if (busy) {
        status = ui.accent;
        symbol = L'\uE895';
        progress = std::to_wstring(std::min(5, int(phase) + 1)) + L" / 5    " + phaseName(phase) + L"…";
        message = progress.c_str();
    } else if (tcpVirtual) {
        status = ui.warning;
        symbol = L'\uE7BA';
        message = tr(L"实验功能，仅使用 TCP，无声音。Mac 实体屏可能暂时黑屏。",
                     L"Experimental. TCP only, no audio. The Mac screen may go blank.");
    } else if (highPerformance) {
        status = ui.warning;
        symbol = L'\uE7BA';
        message = tr(L"需要双向 UDP，连接期间 Mac 实体屏可能暂时黑屏。",
                     L"Requires two-way UDP. The Mac screen may go blank during use.");
    }
    if (!error.empty() && !busy) {
        message = error.c_str();
        status = ui.danger;
    }
    const bool testing = checkingService();
    const bool showCheck = probe && error.empty() && !historyOpen && !busy;
    if ((busy || testing) && motion) {
        float cycle = float(GetTickCount64() % 1000) * 0.0062831853f;
        for (int i = 0; i < 3; ++i) {
            float lift = std::max(0.f, std::sin(cycle - i * 0.85f));
            c.dot(left + 2 + 8 * i, 515 - 4 * lift, 2.4f, blend(ui.track, ui.accent, lift));
        }
    } else if (!showCheck)
        c.symbol(status == ui.danger ? L'\uE783' : symbol, box(left, 474, 20, 80), 17, status, iconAmount(Status));
    const bool failed = !busy && !historyOpen && lastReport && !error.empty() && invalidField == Empty;
    if (busy) {
        c.label(message, box(62, 487, 514, 26), 14, status, true);
        for (int i = 0; i < 5; ++i)
            c.fill(box(62 + i * 64, 524, 58, 4), i <= int(phase) ? ui.accent : ui.track, 2);
    } else if (showCheck) {
        drawCheckResult();
        if (virtualSession() && probe->status != ScreenCheck::Incompatible)
            c.label(message, box(62, 506, 522, 21), 12, ui.warning);
        const bool extraLine = virtualSession() || probe->status == ScreenCheck::Incompatible;
        c.label(security, box(62, extraLine ? 527 : 515, 522, 22), 12, ui.muted);
    } else if (failed) {
        c.label(message, box(62, 484, 524, 25), 13, status);
        auto link = [&](Id id, float x, float w, const wchar_t* title) {
            auto bounds = box(x, 512, w, 30);
            if (hover == id || pressed == id) c.fill(bounds, ui.wash, 6);
            c.center(title, bounds, 13, ui.accent, true);
            homeButton(id, bounds, 7, title);
        };
        link(Details, 54, 144, tr(L"查看连接详情", L"Connection details"));
        auto reason = lastReport->failure;
        const bool mediaFailure = highPerformance && (reason == Failure::Media || reason == Failure::MediaNoUdp ||
                                                      reason == Failure::MediaNoPicture);
        if (tcpVirtual || mediaFailure) {
            link(Standard, 208, 168, tr(L"切换为共享原屏", L"Share Mac screen"));
            if (mediaFailure) link(RetryTcp, 382, 188, tr(L"改用兼容 TCP", L"Use Compatible TCP"));
        } else if (!workspace.transfers.empty())
            link(Tasks, 208, 220, tr(L"查看传输任务", L"View transfer tasks"));
        else if (unfinishedTransfer)
            c.label(tr(L"复制中断，请重新选择项目", L"Copy interrupted. Select items again."),
                    box(210, 512, 365, 30), 13, ui.warning);
    } else if (existing && error.empty()) {
        auto label = existing->sessionUser + L"  ·  " + existing->tabPermission() +
            (existing->clip.textOnly() ? tr(L"  ·  仅文字互传", L"  ·  Text only") :
             existing->clip.enabled() ? tr(L"  ·  共享已开", L"  ·  Sharing on") : tr(L"  ·  共享已关", L"  ·  Sharing off"));
        c.label(label, box(62, 490, 526, 23), 13, ui.secure, true);
        c.label(security, box(62, 513, 526, 23), 13, ui.muted);
    } else if (virtualSession() && !historyOpen && error.empty()) {
        c.label(message, box(62, 490, 526, 23), 13, status);
        c.label(security, box(62, 513, 526, 23), 13, ui.muted);
    } else if (!historyOpen && error.empty()) {
        c.label(security, box(62, 490, 526, 23), 13, ui.muted);
        c.label(tr(L"如需声音，请选「虚拟屏幕 → 自定义 → 高性能 UDP」。",
                   L"For audio, choose Virtual display → Customize → High perf. UDP."),
                box(62, 513, 526, 23), 13, ui.muted);
    } else c.label(message, box(62, 474, 526, 80), 13, status);

    auto primary = box(600, 491, 208, 46);
    // A press on Cancel must never turn into Connect if the check finishes before release.
    const Id action = testing ? CancelTest : historyOpen ? CloseRecent : Connect;
    const bool reconnect = resume || (lastReport && lastReport->failure == Failure::RemoteEnded);
    std::wstring title = testing ? tr(L"取消测试", L"Cancel test") :
                       busy ? tr(L"取消连接", L"Cancel connection") : historyOpen ? tr(L"返回设置", L"Back to settings") :
                       existing ? tr(L"返回会话", L"Return to session") : reconnect ? tr(L"重新连接", L"Reconnect") :
                       virtualSession() ? tr(L"连接虚拟屏幕", L"Connect virtual display") : tr(L"连接到 Mac", L"Connect to Mac");
    if (macList && !busy && !testing && !existing && !reconnect && !virtualSession()) {
        if (auto item = devices.find(getText(address)); item && !item->alias.empty()) {
            auto named = tr(L"连接到 ", L"Connect to ") + item->alias;
            if (c.textWidth(named, 15, true) <= 159) title = named;
        }
    }
    if (busy || testing || historyOpen) {
        c.fill(primary, pressed == action ? ui.pressed : hover == action ? ui.wash : ui.surface, 9);
        c.outline(primary, ui.border, 9);
        c.center(title, primary, 15, ui.ink, true);
    } else {
        c.fill(primary, pressed == Connect && !ui.highContrast ? 0x1646B6 : hover == Connect ? ui.primaryHot : ui.primary, 9);
        c.center(title, box(600, 491, 180, 46), 15, ui.primaryInk, true);
        float arrow = 700 + c.textWidth(title, 15, true) / 2;
        auto amount = iconAmount(Connect);
        c.symbol(L'\uE72A', box(arrow + 4 * amount, 491, 18, 46), 15, ui.primaryInk, amount * 0.5f);
    }
    homeButton(action, primary, 9, title);
    c.ui(scale, px(strip()));
    if (showTip) drawTip(hover);
    else if (GetFocus() == hwnd && focus != Empty) drawTip(focus);
}

void Window::drawCheckButton(Rect bounds) {
    const bool pending = checkingService();
    const bool ready = probe && probe->status == ScreenCheck::Ready;
    auto label = pending ? tr(L"检查中…", L"Checking…") :
                 probe ? tr(L"重新测试", L"Test again") : tr(L"测试连接", L"Test connection");
    if (hover == TestConnection || pressed == TestConnection) canvas.fill(bounds, ui.wash, 6);
    auto text = bounds;
    if (probe) {
        text.left += 18;
        auto icon = box((text.left + text.right - canvas.textWidth(label, 13, true)) / 2 - 19,
                        bounds.top, 16, bounds.bottom - bounds.top);
        canvas.symbol(pending ? L'\uE711' : ready ? L'\uE73E' : L'\uE895', icon, 13,
                      ready ? ui.secure : ui.accent, iconAmount(TestConnection));
    }
    canvas.center(label, text, 13, ui.accent, true);
    homeButton(TestConnection, bounds, 6, pending ? tr(L"取消测试", L"Cancel test") : label);
}

void Window::drawCheckResult() {
    const auto state = probe->status;
    const bool ready = state == ScreenCheck::Ready;
    const bool pending = state == ScreenCheck::Pending;
    const auto color = pending ? ui.accent : ready ? ui.secure : ui.danger;
    if (!pending || !motion)
        canvas.symbol(pending ? L'\uE895' : ready ? L'\uE73E' : L'\uE783', box(left, 474, 20, 80), 17, color);
    std::wstring summary = checkTitle(state);
    if (ready) summary += L"  ·  " + std::to_wstring(probe->elapsed) + L" ms";
    const bool warning = state == ScreenCheck::Incompatible;
    const float y = virtualSession() || warning ? 480 : 490;
    canvas.label(summary, box(62, y, 404, 26), 14, color, true);
    if (warning) canvas.label(tr(L"请核对地址和端口，切勿在此地址输入密码。",
                                 L"Check the address and port. Do not enter a password here."),
                              box(62, 506, 522, 21), 13, ui.danger);
    if (pending) return;
    auto details = box(474, 484, 108, 32);
    auto label = tr(L"测试详情", L"Test details");
    if (hover == CheckDetails || pressed == CheckDetails) canvas.fill(details, ui.wash, 6);
    canvas.center(label, details, 13, ui.accent, true);
    homeButton(CheckDetails, details, 6, label);
}

void Window::drawSetup() {
    auto& c = canvas;
    const wchar_t* steps[] = {
        userHelp ? tr(L"在 Mac 上打开访达", L"Open Finder on your Mac") :
                   tr(L"打开 Mac「系统设置」", L"Open System Settings on your Mac"),
        userHelp ? tr(L"在菜单栏点「前往」→「个人」", L"Choose Go → Home in the menu bar") :
                   tr(L"选择「通用」→「共享」", L"Choose General → Sharing"),
        userHelp ? tr(L"窗口顶部的文件夹名就是短用户名", L"The folder name is your short name") :
                   tr(L"开启并授权「屏幕共享」", L"Allow your account in Screen Sharing")
    };
    const float start = macList ? 177 : 182;
    const float x = macList ? 20 : side + 4;
    if (!macList && !userHelp && chinese)
        c.drawHomeImage(Canvas::HomeImage::Setup, box(688, 190, 128, 73));
    for (int i = 0; i < 3; ++i) {
        auto y = start + i * (macList ? 46 : 30);
        auto mark = box(x, y + 4, 22, 22);
        c.fill(mark, ui.highContrast ? ui.primary : ui.selected, 6);
        c.center(std::to_wstring(i + 1), mark, 13, ui.highContrast ? ui.primaryInk : ui.accent, true);
        if (macList) c.paragraph(steps[i], box(x + 32, y, 232, 45), 14, ui.ink);
        else c.label(steps[i], box(x + 32, y, 302, 30), 14, ui.ink);
    }
}

namespace {
Canvas::HomeImage deviceImage(std::wstring_view label) {
    return FindStringOrdinal(FIND_FROMSTART, label.data(), int(label.size()), L"book", 4, TRUE) >= 0 ||
           label.find(L"笔记本") != label.npos ? Canvas::HomeImage::Laptop : Canvas::HomeImage::Mini;
}
}

void Window::drawMacList() {
    auto& c = canvas;
    auto link = [&](Id id, Rect r, const wchar_t* name) {
        if (hover == id || pressed == id) c.fill(r, pressed == id ? ui.pressed : ui.wash, 7);
        c.center(name, r, 13, ui.accent, true);
        homeButton(id, r, 7, name);
    };
    auto target = History::normalize(getText(address));
    c.label(userHelp ? tr(L"查找 Mac 用户名", L"Find your short name") : tr(L"我的 Mac", L"My Macs"),
            box(22, 80, userHelp ? 264 : 120, 36), 18, ui.ink, true);
    if (userHelp) {
        drawSetup();
        link(Guide, box(20, 332, 156, 34), tr(L"打开新手教程", L"Open setup guide"));
    } else {
        if (rows.size() > 4) {
            if (rowOffset) link(PreviousPage, box(122, 82, 28, 32), L"‹");
            auto page = std::to_wstring(rowOffset / 4 + 1) + L" / " + std::to_wstring((rows.size() + 3) / 4);
            c.center(page, box(150, 82, 46, 32), 12, ui.muted);
            if (rowOffset + 4 < rows.size()) link(NextPage, box(196, 82, 28, 32), L"›");
        }
        if (!rows.empty() && !lookup) link(CheckDevices, box(225, 82, 65, 32), tr(L"刷新", L"Refresh"));
        else if (lookup) c.center(tr(L"检查中…", L"Checking…"), box(220, 82, 72, 32), 12, ui.muted);
        auto field = box(18, 124, 268, 35);
        c.fill(field, ui.surface, 8);
        c.outline(field, GetFocus() == homeSearch ? ui.accent : ui.border, 8, GetFocus() == homeSearch ? 1.8f : 1.f);
        c.symbol(L'\uE721', box(26, 124, 21, 35), 15, ui.muted);
        homeButton(HomeSearch, field, 8, tr(L"搜索设备", L"Search devices"));
        if (rows.empty()) {
            c.center(tr(L"没有匹配的设备", L"No matching devices"), box(12, 226, 280, 36), 16, ui.ink, true);
            c.center(tr(L"试试别名、分组或地址", L"Try a name, group or address"), box(12, 262, 280, 28), 13, ui.muted);
        }
        const auto end = std::min(rows.size(), rowOffset + 4);
        size_t selectedIndex = rowOffset;
        while (selectedIndex < end && !History::same(target, rows[selectedIndex].address)) ++selectedIndex;
        if (selectedIndex < end) {
            const float y = follow(selectedRow, 168.f + 58 * int(selectedIndex - rowOffset));
            const float entry = easeOut(frameTime, deviceEntryEnd, 180);
            c.fill(box(12, y, loginShift - 24, 55), blend(ui.wash, ui.selected, entry), 9);
        } else selectedRow = {};
        for (size_t i = rowOffset; i < end; ++i) {
            const auto& item = rows[i];
            auto id = Id(DeviceRow + i - rowOffset);
            bool active = i == selectedIndex;
            auto y = 168.f + 58 * int(i - rowOffset);
            auto bounds = box(12, y, loginShift - 24, 55);
            if (!active && hover == id && frameTime >= selectedRow.end) c.fill(bounds, ui.hover, 9);
            auto endpoint = fullAddress(item.address);
            auto& title = item.alias.empty() ? endpoint : item.alias;
            c.drawHomeImage(deviceImage(title), box(22, y + 10, 48, 33));
            c.label(title, box(82, y + 4, 175, 24), 14, ui.ink, true);
            if (active) c.symbol(L'\uE73E', box(258, y, 22, 55), 15, ui.accent);
            std::wstring status = devices.find(item.address) ? tr(L"已保存", L"Saved") : tr(L"最近连接", L"Recent");
            if (deviceSession(item.address)) status = tr(L"会话中", L"In session");
            else for (const auto& check : checks) {
                if (!History::same(check.address, item.address)) continue;
                status = check.reachable ? tr(L"可达", L"Reachable") : tr(L"暂不可达", L"Unreachable");
                break;
            }
            auto detail = item.alias.empty() ? deviceTime(item.lastUsed, true) : endpoint;
            if (!detail.empty()) status += L"  ·  " + detail;
            c.label(status, box(82, y + 28, 182, 21), 12, ui.muted);
            homeButton(id, bounds, 9, title + L" · " + status);
        }
    }
    c.line(18, 409, loginShift - 18, 409, ui.separator);
    link(Nearby, box(12, 416, 147, 40), tr(L"查找附近的 Mac", L"Find nearby Macs"));
    link(NewConnection, box(162, 416, 132, 40), tr(L"＋ 手动输入", L"+ Enter address"));
    if (filteredOut) {
        c.symbol(L'\uE721', box(344, 192, 456, 60), 34, ui.disabled);
        c.center(rows.empty() ? tr(L"换个名称或地址再试", L"Try another name or address") :
                 tr(L"请从左侧选择要连接的 Mac", L"Choose a Mac from the list"),
                 box(344, 258, 456, 38), 17, ui.ink, true);
        link(ClearHomeFilter, box(482, 306, 180, 38), tr(L"清除搜索", L"Clear search"));
        return;
    }
    const auto saved = devices.find(target);
    auto title = saved && !saved->alias.empty() ? saved->alias : target;
    if (title.empty()) title = tr(L"新建连接", L"New connection");
    // Never cross-fade the old address, password or permission with the new one.
    const float entry = easeOut(frameTime, std::max(selectedRow.end, deviceEntryEnd), 180);
    c.drawHomeImage(deviceImage(title), box(341 + 6 * (1 - entry), 89, 94, 65));
    c.label(title, box(452, 89, 217, 34), 20, blend(ui.muted, ui.ink, entry), true);
    std::wstring detail = saved ? tr(L"已保存的设备", L"Saved device") :
        history.find(target) ? tr(L"最近连接", L"Recent connection") : tr(L"手动输入", L"Manual entry");
    if (deviceSession(target)) detail = tr(L"会话中", L"In session");
    else if (saved && saved->lastUsed)
        detail = tr(L"上次使用  ", L"Last used  ") + deviceTime(saved->lastUsed, true);
    if (targetPort && detail.size() < 16) detail += tr(L"  ·  端口 ", L"  ·  Port ") + std::to_wstring(targetPort);
    c.label(detail, box(452, 123, 216, 26), 13, ui.muted);
    link(SaveDevice, box(673, 88, 127, 33), saved ? tr(L"编辑设备", L"Edit device") : tr(L"保存为设备", L"Save as device"));
    if (targetPort) drawCheckButton(box(673, 124, 127, 33));
    drawSplitFields();
    drawPasswordChoice(splitLeft, 340, splitRight);
    c.fill(box(splitLeft, 377, 272, 38), ui.raised, 9);
    drawChoices(permissionMark, {
        {ControlMac, box(347, 377, 133, 38), tr(L"远程控制", L"Control")},
        {WatchMac, box(480, 377, 133, 38), tr(L"仅查看屏幕", L"View only")}
    });
    link(LoginOptions, box(633, 377, 167, 38), tr(L"连接选项  ›", L"Connection options  ›"));
    auto summary = std::wstring(virtualSession() ? tr(L"虚拟屏幕", L"Virtual display") :
                                                   tr(L"共享原屏", L"Mac screen"));
    summary += L"  ·  " + std::wstring(profileName(selectedProfile()));
    if (shareClipboard) summary += tr(L"  ·  共享已开", L"  ·  Sharing on");
    else if (readOnly) summary += tr(L"  ·  无法操作或传文件", L"  ·  No input or files");
    else summary += tr(L"  ·  剪贴板与文件共享已关", L"  ·  Clipboard and files off");
    c.label(summary, box(splitLeft, 423, 322, 30), 13, readOnly ? ui.warning : ui.muted);
    if (targetPort) link(ReviewTarget, box(673, 422, 127, 32), tr(L"核对目标", L"Check target"));
}

void Window::drawPasswordChoice(float x, float y, float right) {
    if (historyOpen || history.needsUpgrade()) return;
    auto& c = canvas;
    bool stored = loginChoice && !loginChoice->revision.empty();
    float end = stored ? right - (chinese ? 90 : 128) : right;
    if (useSaved) {
        c.symbol(L'\uE73E', box(x, y - 16, 18, 32), 14, ui.secure);
        c.label(tr(L"本机已记住", L"Saved on this PC"), box(x + 24, y - 16, end - x - 24, 32), 13, ui.muted);
    } else {
        bool enabled = targetPort && GetWindowTextLengthW(username);
        auto name = stored ? tr(L"登录后更新密码", L"Update") :
                             tr(L"在本机记住密码", L"Remember password");
        auto mark = box(x, y - 8, 16, 16);
        c.fill(mark, rememberPassword ? ui.primary : enabled ? ui.surface : ui.raised, 4);
        if (rememberPassword) c.symbol(L'\uE73E', mark, 11, ui.primaryInk);
        else c.outline(mark, !enabled ? ui.border : hover == RememberPassword ? ui.accent : ui.track, 4);
        c.label(name, box(x + 24, y - 16, end - x - 24, 32), 13,
                !enabled ? ui.disabled : hover == RememberPassword ? ui.accent : ui.ink);
        if (enabled) homeButton(RememberPassword, box(x - 4, y - 16, end - x, 32), 7, name);
    }
    if (stored) {
        auto r = box(end, y - 16, right - end, 32);
        auto name = tr(L"移除密码", L"Remove password");
        if (hover == RemovePassword) c.fill(r, ui.dangerFill, 6);
        c.center(name, r, 13, ui.danger);
        homeButton(RemovePassword, r, 6, name);
    }
}

void Window::drawSplitFields() {
    auto& c = canvas;
    c.outline(box(splitLeft, splitTop, splitRight - splitLeft, splitStep * 3), ui.border, 11);
    auto field = [&](Id id, HWND edit, int row, wchar_t glyph, const wchar_t* name) {
        float y = splitTop + row * splitStep;
        auto r = box(splitLeft, y, splitRight - splitLeft, splitStep);
        if (row) c.line(splitLeft + 14, y, splitRight - 14, y, ui.separator);
        bool active = GetFocus() == edit;
        if (active || invalidField == id)
            c.outline(r, invalidField == id ? ui.danger : ui.accent, 9, 1.7f);
        c.symbol(glyph, box(splitLeft + 13, y, 20, splitStep), 16, active ? ui.accent : ui.muted);
        c.label(name, box(splitLeft + 43, y, 88, splitStep), 14, ui.ink);
        if (id == Password && useSaved) {
            c.label(tr(L"使用已保存的密码", L"Using saved password"), box(splitValue, y, 217, splitStep), 14, ui.muted);
        } else homeButton(id, r, 9, name);
    };
    field(Address, address, 0, L'\uE7F4', tr(L"Mac 地址", L"Host"));
    field(Username, username, 1, L'\uE77B', tr(L"短用户名", L"Short name"));
    field(Password, password, 2, L'\uE72E', tr(L"密码", L"Password"));
    auto action = useSaved ? ChangePassword : Reveal;
    auto name = useSaved ? tr(L"改用其他", L"Change") : reveal ? tr(L"隐藏", L"Hide") : tr(L"显示", L"Show");
    auto button = box(713, 275, 78, 33);
    if (hover == action || reveal) c.fill(button, ui.wash, 6);
    c.center(name, button, 13, ui.accent);
    homeButton(action, button, 6, useSaved ? tr(L"改用其他密码", L"Enter another password") : name);
    auto help = box(747, 229, 41, 32);
    c.symbol(L'\uE897', help, 15, ui.accent);
    homeButton(UserHelp, help, 6, tr(L"查找短用户名", L"Find short name"));
}

void Window::drawLoginFields() {
    auto& c = canvas;
    auto link = [&](Id id, Rect bounds, const wchar_t* title) {
        if (hover == id || pressed == id) c.fill(bounds, ui.wash, 6);
        c.center(title, bounds, 13, ui.accent, true);
        homeButton(id, bounds, 6, title);
    };
    auto field = [&](Id id, HWND edit, int row, wchar_t glyph, const wchar_t* name) {
        float y = fieldTop + row * fieldStep;
        bool active = GetFocus() == edit;
        auto bounds = box(left, y, formRight - left, fieldHeight);
        c.label(name, box(left, y - 27, 160, 22), 14, ui.ink);
        auto stroke = invalidField == id ? ui.danger : active ? ui.accent : hover == id ? ui.disabled : ui.border;
        bool emphasized = active || invalidField == id;
        c.outline(bounds, stroke, 8, emphasized ? 1.8f : 1.f);
        c.symbol(glyph, box(left + 12, y, 20, fieldHeight), 16, emphasized ? stroke : ui.muted, iconAmount(id, active));
        if (id != Password || !useSaved) homeButton(id, bounds, 8);
    };
    if (targetPort) {
        drawCheckButton(box(120, fieldTop - 29, 102, 26));
        link(ReviewTarget, box(224, fieldTop - 29, 88, 26), tr(L"核对目标", L"Check target"));
    }
    field(Address, address, 0, L'\uE7F4', tr(L"Mac 地址", L"Mac address"));
    auto port = targetPort ? tr(L"端口 ", L"Port ") + std::to_wstring(targetPort)
                              : tr(L"默认端口 5900", L"Default port 5900");
    c.label(port, box((targetPort ? 312 : 288), fieldTop - 27, targetPort ? 90 : 114, 22), 12, ui.muted,
            false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    field(Username, username, 1, L'\uE77B', tr(L"Mac 短用户名", L"Mac short name"));
    field(Password, password, 2, L'\uE72E', tr(L"密码", L"Password"));
    constexpr float eyeTop = fieldTop + 2 * fieldStep + (fieldHeight - 30) / 2;
    auto eye = box(326, eyeTop, 70, 30);
    if (useSaved) {
        c.label(tr(L"使用已保存的密码", L"Using saved password"), box(valueLeft, eyeTop, 230, 30), 14, ui.muted);
        link(ChangePassword, eye, tr(L"改用其他", L"Change"));
    } else {
        if (hover == Reveal || reveal) c.fill(eye, ui.wash, 6);
        c.symbol(reveal ? L'\uED1A' : L'\uE890', box(331, eyeTop, 19, 30), 16, ui.accent, iconAmount(Reveal));
        c.center(reveal ? tr(L"隐藏", L"Hide") : tr(L"显示", L"Show"), box(351, eyeTop, 40, 30), 13, ui.accent);
        homeButton(Reveal, eye, 6);
    }
    // Keep address → account → password consecutive in the keyboard order.
    if (!historyOpen) link(UserHelp, box(252, fieldTop + fieldStep - 29, 150, 26),
        userHelp ? tr(L"收起用户名帮助", L"Close name help") : tr(L"在哪里看？", L"Where to find it?"));
}

void Window::drawLogin() {
    auto& c = canvas;
    auto link = [&](Id id, Rect bounds, const wchar_t* title) {
        if (hover == id || pressed == id) c.fill(bounds, ui.wash, 6);
        c.center(title, bounds, 13, ui.accent, true);
        homeButton(id, bounds, 6, title);
    };
    if ((!devices.entries().empty() || !history.entries().empty()) && !history.needsUpgrade() && !historyOpen)
        link(MyMacs, box(left, 92, 110, 34), tr(L"‹  我的 Mac", L"‹  My Macs"));
    else c.label(tr(L"连接到 Mac", L"Connect"), box(left, 92, 114, 34), 19, ui.ink, true);
    link(Nearby, box(149, 92, 140, 34), tr(L"查找附近的 Mac", L"Find nearby Macs"));
    auto save = box(275, 419, 127, 30);
    if (!history.needsUpgrade()) {
        if (hover == SaveDevice) c.fill(save, ui.wash, 6);
        c.label(devices.find(getText(address)) ? tr(L"编辑设备…", L"Edit device…") :
                tr(L"保存为设备…", L"Save as device…"), box(275, 419, 120, 30), 13, ui.accent,
                false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        homeButton(SaveDevice, save);
    }
    auto recent = box(292, 92, 110, 34);
    if (historyOpen || pressed == Recent || hover == Recent)
        c.fill(recent, pressed == Recent ? ui.pressed : historyOpen ? ui.wash : ui.hover, 7);
    float recentAmount = iconAmount(Recent);
    c.symbol(L'\uE81C', box(301, 92, 18, 34), 15, ui.accent, recentAmount, -18);
    c.center(tr(L"最近连接", L"Recent"), box(320, 92, 66, 34), 13, ui.accent, historyOpen);
    if (historyOpen) c.symbol(L'\uE711', box(386, 92, 12, 34), 10, ui.accent, recentAmount);
    homeButton(Recent, recent);

    drawLoginFields();

    auto remember = [&](Id id, float x, bool checked, const wchar_t* text, bool enabled) {
        auto mark = box(x, 391, 16, 16);
        bool hot = enabled && hover == id;
        c.icon(mark, enabled ? iconAmount(id) : 0, 0, [&] {
            c.fill(mark, checked ? ui.primary : enabled ? ui.surface : ui.raised, 4);
            if (checked) c.symbol(L'\uE73E', mark, 11, ui.primaryInk);
            else c.outline(mark, hot ? ui.accent : enabled ? ui.track : ui.border, 4);
        });
        c.label(text, box(x + 24, 383, 151, 32), 14, !enabled ? ui.disabled : hot ? ui.accent : ui.ink);
        if (enabled) homeButton(id, box(x - 4, 383, 181, 32), 7, text);
    };
    remember(RememberAddress, left, rememberAddress, tr(L"记住连接地址", L"Remember address"),
             !history.needsUpgrade());
    remember(RememberAccount, 224, rememberAccount, tr(L"记住用户名", L"Remember username"),
             rememberAddress && !history.needsUpgrade());
    if (history.needsUpgrade())
        c.label(tr(L"保存已暂停，请在「最近连接」中处理明文记录。",
                   L"Saving paused. Open Recent to review plaintext history."), box(left, 420, formRight - left, 28), 13, ui.muted);
    else drawPasswordChoice(left, 434, 278);
}

void Window::drawChoices(Marker& marker, std::initializer_list<Choice> choices) {
    if (!choices.size()) return;
    const auto selected = selectedChoice(choices.begin()->id);
    const auto current = std::ranges::find(choices, selected, &Choice::id);
    if (current == choices.end()) return;
    for (const auto& [id, r, name] : choices) {
        if (hover == id && id != selected)
            canvas.fill({r.left, r.top + 3, r.right, r.bottom - 3}, pressed == id ? ui.pressed : ui.hover, 6);
    }
    const auto r = current->bounds;
    const Rect inset{follow(marker.left, r.left), r.top + 3, follow(marker.right, r.right), r.bottom - 3};
    const bool preset = selected >= Balanced && selected <= Local;
    canvas.fill(inset, ui.highContrast ? ui.primary : preset ? ui.selected : ui.dark ? ui.border : ui.surface, 6);
    if (!ui.highContrast) canvas.outline(inset, preset ? ui.accent : ui.border, 6);
    for (const auto& [id, bounds, name] : choices) {
        const auto color = id != selected ? ui.muted : ui.highContrast ? ui.primaryInk : ui.ink;
        canvas.center(name, bounds, 13, color, id == selected);
        homeButton(id, bounds, 6, name);
    }
}

void Window::drawUseRecommendation(float y) {
    auto bounds = box(side + 247, y, 88, 30);
    const auto label = tr(L"用推荐", L"Use auto");
    if (hover == UseRecommendation) canvas.fill(bounds, ui.wash, 6);
    canvas.center(label, bounds, 13, ui.accent, true);
    homeButton(UseRecommendation, bounds, 6, label);
}

void Window::drawConnectionSummary(Profile choice) {
    auto& c = canvas;
    const auto summary = box(side, 176, sideWidth, 102);
    if (userHelp || (!targetPort && devices.entries().empty() && history.entries().empty() &&
                     !deviceError && !historyError && !history.needsUpgrade() && autoProfile && !virtualSession()))
        return drawSetup();
    c.fill(summary, ui.raised, 9);
    if (ui.highContrast) c.outline(summary, ui.border, 9);
    const bool measured = hasAdvice();
    const auto tag = !autoProfile ? tr(L"手动", L"Manual") :
                     measured ? tr(L"推荐", L"Recommended") : tr(L"自动", L"Auto");
    const auto name = profileName(choice);
    c.label(name, box(side + 14, 181, 150, 30), 16, ui.ink, true);
    const float x = side + 24 + c.textWidth(name, 16, true);
    auto chip = box(x, 186, c.textWidth(tag, 12, true) + 16, 21);
    c.fill(chip, ui.highContrast ? ui.primary : ui.selected, 5);
    c.center(tag, chip, 12, ui.highContrast ? ui.primaryInk : ui.accent, true);
    if (!autoProfile) drawUseRecommendation(181);

    std::wstring detail = tr(L"共享 Mac 当前桌面   ·   无声音", L"Current Mac desktop   ·   No audio");
    if (virtualSession()) {
        const auto size = virtualPreset(choice);
        detail = highPerformance ? tr(L"高性能 UDP", L"High perf. UDP") : tr(L"兼容 TCP", L"Compatible TCP");
        detail += L"   ·   " + std::to_wstring(size.x) + L" × " + std::to_wstring(size.y);
        detail += highPerformance ? tr(L"   ·   可开启声音", L"   ·   Audio") : tr(L"   ·   无声音", L"   ·   No audio");
    }
    c.label(detail, box(side + 14, 213, sideWidth - 28, 26), 14, ui.ink);

    std::wstring hint;
    if (!targetPort)
        hint = tr(L"填好地址后，可先测试连接查看画质建议。", L"Enter an address to test and preview quality.");
    else if (!measured)
        hint = autoProfile ? tr(L"自动选画质，连上后随网络调节更新频率。", L"Auto quality with adaptive updates.") :
                             tr(L"测试连接可查看建议，保留当前设置。", L"Test connection for advice. Settings are kept.");
    else {
        hint = advice.slowUpdates ? tr(L"上次画面传输较慢", L"Slow updates last time") :
            std::wstring(tr(L"服务响应 ", L"Response ")) + std::to_wstring(*advice.responseMs) + L" ms";
        if (autoProfile)
            hint += choice == Profile::Bandwidth ? tr(L"   ·   优先操作流畅", L"   ·   Favor responsiveness") :
                                                   tr(L"   ·   适合日常办公", L"   ·   For everyday work");
        else {
            hint += tr(L"   ·   建议 ", L"   ·   Try ");
            if (highPerformance) hint += L"TCP + ";
            hint += profileName(suggestion());
        }
    }
    c.label(hint, box(side + 14, 242, sideWidth - 28, 26), 13, ui.muted);
}

void Window::drawConnectionModes() {
    auto& c = canvas;
    c.label(tr(L"显示方式", L"Display"), box(side, 92, 200, 34), 19, ui.ink, true);
    if (!workspace.transfers.empty() && (!lastReport || error.empty())) {
        auto taskLink = box(side + 92, 92, 144, 34);
        if (hover == Tasks) c.fill(taskLink, ui.wash, 7);
        c.center(tr(L"查看传输任务", L"Transfer tasks"), taskLink, 13, ui.accent);
        homeButton(Tasks, taskLink);
    }
    auto group = [&](float x, float y) {
        auto bounds = box(x, y, side + sideWidth - x, 36);
        c.fill(bounds, ui.raised, 8);
        if (ui.highContrast) c.outline(bounds, ui.border, 8);
    };
    group(side, 128);
    drawChoices(displayMark, {
        {StandardMode, box(side + 3, 128, 168, 36), tr(L"共享原屏", L"Share Mac screen")},
        {VirtualDisplay, box(side + 171, 128, 168, 36), tr(L"虚拟屏幕", L"Virtual display")}
    });

    auto toggle = box(side + 240, 92, 102, 34);
    const auto toggleName = customizeModes ? tr(L"收起", L"Collapse") : tr(L"自定义", L"Customize");
    if (hover == CustomizeModes) c.fill(toggle, ui.wash, 7);
    c.center(toggleName, box(side + 242, 92, 82, 34), 14, ui.accent);
    c.symbol(customizeModes ? L'\uE70E' : L'\uE70D', box(side + 319, 92, 20, 34), 11, ui.accent);
    homeButton(CustomizeModes, toggle, 7, toggleName);

    const auto choice = selectedProfile();
    if (!customizeModes) return drawConnectionSummary(choice);

    constexpr float start = side + 76;
    if (virtualSession()) {
        c.label(tr(L"传输方式", L"Transport"), box(side, 171, 74, 36), 14, ui.ink);
        group(start, 171);
        drawChoices(transportMark, {
            {TcpVirtual, box(start + 3, 171, 130, 36), tr(L"兼容 TCP", L"Compatible TCP")},
            {HighPerformance, box(start + 133, 171, 130, 36), tr(L"高性能 UDP", L"High perf. UDP")}
        });
    } else {
        c.label(tr(L"查看 Mac 现有桌面，使用 TCP，无声音。", L"Current Mac desktop over TCP, without audio."),
                box(side, 171, sideWidth, 36), 13, ui.muted);
    }

    c.label(tr(L"画面预设", L"Picture"), box(side, 214, 74, 36), 14, ui.ink);
    group(start, 214);
    const float first = chinese ? 86.f : 76.f, last = chinese ? 86.f : 64.f;
    drawChoices(qualityMark, {
        {Balanced, box(start + 3, 214, first, 36), tr(L"均衡", L"Balanced")},
        {Bandwidth, box(start + 3 + first, 214, 260 - first - last, 36), tr(L"省流量", L"Low bandwidth")},
        {Local, box(side + sideWidth - 3 - last, 214, last, 36), tr(L"局域网", L"LAN")}
    });
    auto detail = choice == Profile::Bandwidth ? tr(L"自动调整分辨率，上传最高约 4 Mb/s。", L"Adaptive. Upload up to ~4 Mb/s.") :
                  choice == Profile::Local ? tr(L"优先无损画质，适合高速网络。", L"Prefer lossless on a fast network.") :
                  tr(L"自动调整画质，适合日常办公。", L"Adaptive quality for everyday work.");
    std::wstring description = detail;
    if (virtualSession()) {
        auto size = virtualPreset(choice);
        description = std::to_wstring(size.x) + L" × " + std::to_wstring(size.y) +
            (tcpVirtual ? tr(L"   ·   可跟随窗口   ·   无声音", L"   ·   Resizable   ·   No audio") :
             preferHardwareDecode ? tr(L" · H.264 优先硬解 · 可开声音", L" · H.264 HW preferred · Audio") :
                                    tr(L" · H.264 软件解码 · 可开声音", L" · H.264 software · Audio"));
    }
    if (!autoProfile) drawUseRecommendation(253);
    c.label(description, box(side, 256, autoProfile ? sideWidth : 246, 24), 13, ui.muted);
}

void Window::drawPreferences() {
    drawConnectionModes();
    auto& c = canvas;
    c.line(side, 289, side + sideWidth, 289, ui.separator);
    c.label(tr(L"权限与键盘", L"Permissions and keyboard"), box(side, 297, sideWidth, 32), 17, ui.ink, true);
    auto option = [&](Id id, int y, const wchar_t* label, bool checked, bool disabled = false) {
        auto x = id == CopyKeys ? 700.f : side;
        auto end = id == MacKeys ? 768.f : id == Clipboard && shareClipboard ? 689.f : 814.f;
        auto row = box(x - 6, y - 18, end - x + 6, 36);
        if (hover == id && !disabled) c.fill(row, pressed == id ? ui.pressed : ui.hover, 7);
        auto mark = box(x, y - 8, 16, 16);
        c.fill(mark, checked ? ui.primary : disabled ? ui.raised : ui.surface, 4);
        if (checked) c.symbol(L'\uE73E', mark, 11, ui.primaryInk, iconAmount(id));
        else c.outline(mark, disabled ? ui.border : hover == id ? ui.accent : ui.track, 4);
        c.label(label, box(x + 26, y - 18, end - x - 26, 36), 14, disabled ? ui.muted : ui.ink);
        if (!disabled) homeButton(id, row, 7, label);
    };
    option(ViewOnly, 350, tr(L"仅查看屏幕", L"View only"), readOnly);
    if (readOnly)
        c.label(tr(L"只读时不能使用键鼠或传输", L"No input or transfers"), box(577, 332, 230, 36), 13,
                ui.warning, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    option(Clipboard, 391, tr(L"共享剪贴板与文件", L"Share clipboard and files"), shareClipboard, readOnly);
    if (shareClipboard) option(CopyKeys, 391, L"Ctrl+C / V", macKeys && copyKeys, !macKeys);
    option(MacKeys, 430, tr(L"左 Ctrl 映射为 Command", L"Map Left Ctrl to Command"), macKeys);
    auto info = box(771, 412, 37, 36);
    if (hover == CtrlInfo) c.fill(info, ui.hover, 7);
    c.symbol(explainCtrl ? L'\uE70E' : L'\uE70D', info, 14, ui.accent);
    homeButton(CtrlInfo, info);
    if (explainCtrl)
        c.label(macKeys ? tr(L"左 Ctrl 发送 ⌘，右 Ctrl 发送 Control。", L"Left Ctrl sends Command. Right Ctrl sends Control.") :
                          tr(L"左右 Ctrl 均发送 Control。", L"Both Ctrl keys send Control."),
                box(side, 448, sideWidth, 22), 12, ui.muted);
    else if (shareClipboard)
        c.label(macKeys && copyKeys ? tr(L"左 Ctrl+C / V 可跨设备复制粘贴。", L"Left Ctrl+C / V copies and pastes across devices.") :
                                      tr(L"使用 F6 / F7 手动收发文字。", L"Use F6 / F7 to transfer text manually."),
                box(side, 448, sideWidth, 22), 12, ui.muted);
}

void Window::drawHistory() {
    auto& c = canvas;
    const auto& entries = history.entries();
    int count = int(entries.size());
    c.label(tr(L"最近连接", L"Recent connections"), box(side, 92, 197, 34), 19, ui.ink, true);
    auto amount = std::to_wstring(count) + L" / " + std::to_wstring(History::limit);
    c.label(amount, box(side + (chinese ? 88 : 188), 92, 58, 34), 13, ui.muted);
    if (count || historyError) {
        auto clear = box(732, 93, 76, 32);
        if (hover == ClearRecent) c.fill(clear, ui.dangerFill, 7);
        c.center(tr(L"清空记录", L"Clear all"), clear, 13, ui.danger);
        homeButton(ClearRecent, clear);
    }
    if (!count) {
        c.symbol(L'\uE81C', box(side, 192, sideWidth, 62), 38, ui.disabled, iconAmount(Recent), -12);
        c.center(historyError ? tr(L"无法读取历史记录", L"Cannot read history")
                              : tr(L"还没有保存的地址", L"No saved addresses"),
                 box(side, 262, sideWidth, 30), 16, ui.ink, true);
        auto help = tr(L"勾选「记住连接地址」并成功连接后即可查看。",
                       L"Select Remember address and connect to a Mac.");
        if (history.needsUpgrade())
            help = tr(L"保存已暂停。重新打开「最近连接」可处理明文记录。",
                      L"Saving paused. Reopen Recent to review entries.");
        if (historyError)
            help = tr(L"请检查文件权限，或清空损坏的记录后重试。",
                      L"Check permissions or clear the damaged history.");
        c.center(help, box(side - 10, 294, sideWidth + 20, 24), 13, ui.muted);
        return;
    }
    float rowHeight = std::min(50.f, 320.f / count);
    for (int i = 0; i < count; ++i) {
        float y = 136 + i * rowHeight;
        auto row = Id(RecentRow + i), remove = Id(RemoveRow + i);
        auto entry = box(side - 8, y + 2, 294, rowHeight - 4);
        auto erase = box(756, y + 2, 60, rowHeight - 4);
        bool chosen = focus == row;
        if (i && !chosen && focus != row - 1) c.line(side, y, side + sideWidth, y, ui.separator);
        if (chosen || hover == row) c.fill(entry, chosen ? ui.selected : ui.surface, 7);
        c.symbol(L'\uE7F4', box(side, y, 20, rowHeight), 16, chosen ? ui.accent : ui.muted, iconAmount(row, chosen));
        const auto& item = entries[i];
        float start = side + 30;
        float available = item.username.empty() ? 251 : 173;
        // Keep the port and the distinguishing end of a long host visible.
        size_t limit = item.username.empty() ? 30 : 20;
        auto addressText = item.address.size() <= limit ? item.address :
            item.address.substr(0, limit - 11) + L"…" + item.address.substr(item.address.size() - 10);
        c.label(addressText, box(start, y, available, rowHeight), 13, chosen ? ui.accent : ui.ink, chosen);
        if (!item.username.empty())
            c.label(item.username, box(677, y, 68, rowHeight), 12, ui.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (hover == remove) c.fill(erase, ui.dangerFill, 7);
        c.center(tr(L"移除", L"Remove"), erase, 12, hover == remove || focus == remove ? ui.danger : ui.muted);
        homeButton(row, entry, 7, item.address);
        homeButton(remove, erase, 7, item.address);
    }
}

} // namespace fit
