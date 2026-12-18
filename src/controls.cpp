#include "window.hpp"

namespace fit {

namespace {
constexpr float left = 32, side = 466, sideWidth = 342;
} // namespace

void Window::homeButton(Id id, Rect r, float radius) {
    if (session && id != Connect && id < AddTab) return;
    buttons.push_back({id, r});
    if (focus == id && GetFocus() == hwnd)
        canvas.outline({r.left - 2, r.top - 2, r.right + 2, r.bottom + 2}, ui.accent, radius + 2, 1.5f);
}

void Window::drawHome() {
    auto& c = canvas;
    const bool busy = session != nullptr;
    if (!devicePage) {
        c.fill(box(434, 72, homeWidth - 434, 402), ui.panel);
        c.line(434, 72, 434, 474, ui.separator);
    }
    c.line(0, 72, homeWidth, 72, ui.separator);
    c.line(0, 474, homeWidth, 474, ui.separator);
    drawBrand(box(left, 16, 40, 40));
    c.label(L"CorgiDesk", box(84, 0, 240, 72), 24, ui.ink, true);
    auto guide = box(236, 19, 132, 34);
    if (hover == Guide || pressed == Guide) c.fill(guide, pressed == Guide ? ui.pressed : ui.hover, 8);
    auto guideColor = busy ? ui.disabled : hover == Guide ? ui.accent : ui.muted;
    c.symbol(L'\uE736', box(247, 19, 20, 34), 16, guideColor, iconAmount(Guide));
    c.center(tr(L"新手教程", L"Setup guide"), box(269, 19, 91, 34), 14, guideColor);
    homeButton(Guide, guide, 8);
    if (!tabbed) {
        auto add = box(380, 18, 38, 36);
        if (hover == AddTab) c.fill(add, ui.hover, 8);
        c.symbol(L'\uE710', add, 17, ui.accent);
        homeButton(AddTab, add, 8);
    }

    const int toolOffset = tabbed ? 82 : 0;
    auto icon = [&](Id id, int x, wchar_t glyph, bool on = false) {
        x += toolOffset;
        auto bounds = box(x - 18, 18, 36, 36);
        if (pressed == id || hover == id)
            c.fill(bounds, pressed == id ? ui.pressed : ui.hover, 9);
        auto color = on || hover == id ? ui.accent : ui.muted;
        float turn = id == Theme ? 26 : id == Chimes ? -10 : 0;
        c.icon(bounds, iconAmount(id), turn, [&] {
            if (id == Language) {
                c.outline(box(x - 12, 26.5f, 24, 19), color, 4, 1.2f);
                c.center(tr(L"EN", L"中"), bounds, chinese ? 12 : 13, color, true);
            } else {
                if (id == Motion) c.outline(box(x - 9, 27, 18, 18), color, 9, 1.2f);
                c.symbol(glyph, bounds, id == Motion ? 10 : 17, color);
            }
        });
        homeButton(id, bounds, 9);
    };
    icon(About, 476, L'\uE946');
    icon(Motion, 520, motion ? L'\uE768' : L'\uE769', motion);
    icon(Chimes, 564, chimes ? L'\uE995' : L'\uE74F', chimes);
    c.line(592 + toolOffset, 26, 592 + toolOffset, 46, ui.separator);
    icon(Privacy, 620, L'\uEA18');
    icon(Language, 664, 0);
    icon(Theme, 708, ui.dark ? L'\uE708' : L'\uE706');

    if (devicePage) {
        drawDevices();
        if (showTip) drawTip(hover);
        return;
    }
    drawLogin();
    if (historyOpen) drawHistory();
    else drawPreferences();
    if (busy) {
        c.dim(box(454 + toolOffset, 0, 280, 71), ui.surface);
        c.dim(box(0, 73, homeWidth, 400), ui.surface);
    }

    auto security = tr(L"仅允许加密会话。无法验证 Mac 身份，请使用可信内网或 VPN。",
                      L"Encryption required. Mac identity unverified. Use a trusted LAN or VPN.");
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
    if (busy && motion) {
        float cycle = float(GetTickCount64() % 1000) * 0.0062831853f;
        for (int i = 0; i < 3; ++i) {
            float lift = std::max(0.f, std::sin(cycle - i * 0.85f));
            c.dot(left + 2 + 8 * i, 515 - 4 * lift, 2.4f, blend(ui.track, ui.accent, lift));
        }
    } else c.symbol(status == ui.danger ? L'\uE783' : symbol, box(left, 474, 20, 80), 17, status, iconAmount(Status));
    const bool failed = !busy && !historyOpen && lastReport && !error.empty() && invalidField == Empty;
    if (busy) {
        c.label(message, box(62, 487, 514, 26), 14, status, true);
        for (int i = 0; i < 5; ++i)
            c.fill(box(62 + i * 64, 524, 58, 4), i <= int(phase) ? ui.accent : ui.track, 2);
    } else if (failed) {
        c.label(message, box(62, 484, 524, 25), 13, status);
        auto link = [&](Id id, float x, float w, const wchar_t* title) {
            auto bounds = box(x, 512, w, 30);
            if (hover == id || pressed == id) c.fill(bounds, ui.wash, 6);
            c.center(title, bounds, 13, ui.accent, true);
            homeButton(id, bounds);
        };
        link(Details, 54, 144, tr(L"查看连接详情", L"Connection details"));
        if (highPerformance && lastReport->failure == Failure::Media)
            link(Standard, 208, 168, tr(L"切换为标准模式", L"Use standard mode"));
        else if (!workspace.transfers.empty())
            link(Tasks, 208, 220, tr(L"查看传输任务", L"View transfer tasks"));
        else if (unfinishedTransfer)
            c.label(tr(L"复制中断，请重新选择项目", L"Copy interrupted. Select items again."),
                    box(210, 512, 365, 30), 13, ui.warning);
    } else if (highPerformance && !historyOpen && error.empty()) {
        c.label(message, box(62, 490, 526, 23), 13, status);
        c.label(security, box(62, 513, 526, 23), 13, ui.muted);
    } else c.label(message, box(62, 474, 526, 80), 13, status);

    auto primary = box(600, 491, 208, 46);
    Id action = historyOpen ? CloseRecent : Connect;
    if (busy || historyOpen) {
        c.fill(primary, pressed == action ? ui.pressed : hover == action ? ui.wash : ui.surface, 9);
        c.outline(primary, ui.border, 9);
        c.center(busy ? tr(L"取消连接", L"Cancel connection") : tr(L"返回设置", L"Back to settings"),
                 primary, 15, ui.ink, true);
    } else {
        c.fill(primary, pressed == Connect ? 0x1646B6 : hover == Connect ? ui.primaryHot : ui.primary, 9);
        auto title = resume ? tr(L"重新连接", L"Reconnect") :
                     highPerformance ? tr(L"连接虚拟显示器", L"Connect virtual display")
                                     : tr(L"连接到 Mac", L"Connect to Mac");
        c.center(title, box(600, 491, 180, 46), 15, white, true);
        float arrow = 700 + c.textWidth(title, 15, true) / 2;
        auto amount = iconAmount(Connect);
        c.symbol(L'\uE72A', box(arrow + 4 * amount, 491, 18, 46), 15, white, amount * 0.5f);
    }
    homeButton(action, primary, 9);
    if (showTip) drawTip(hover);
    else if (GetFocus() == hwnd && focus != Empty) drawTip(focus);
}

void Window::drawLogin() {
    auto& c = canvas;
    c.label(tr(L"连接信息", L"Connection"), box(left, 92, 140, 34), 19, ui.ink, true);
    auto devicesLink = box(178, 92, 106, 34);
    if (hover == DevicesHome) c.fill(devicesLink, ui.hover, 7);
    c.symbol(L'\uE772', box(187, 92, 20, 34), 15, ui.accent);
    c.center(tr(L"设备中心", L"Devices"), box(209, 92, 66, 34), 13, ui.accent);
    homeButton(DevicesHome, devicesLink);
    auto save = box(275, 419, 127, 30);
    if (!history.needsUpgrade()) {
        if (hover == SaveDevice) c.fill(save, ui.wash, 6);
        c.label(tr(L"保存为设备", L"Save as device"), box(275, 419, 120, 30), 13, ui.accent,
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

    auto field = [&](Id id, HWND edit, int row, wchar_t glyph, const wchar_t* name) {
        float y = fieldTop + row * fieldStep;
        bool active = GetFocus() == edit;
        auto bounds = box(left, y, formRight - left, fieldHeight);
        c.label(name, box(left, y - 27, 160, 22), 14, ui.ink);
        auto stroke = invalidField == id ? ui.danger : active ? ui.accent : hover == id ? ui.disabled : ui.border;
        bool emphasized = active || invalidField == id;
        c.outline(bounds, stroke, 8, emphasized ? 1.8f : 1.f);
        c.symbol(glyph, box(left + 12, y, 20, fieldHeight), 16, emphasized ? stroke : ui.muted, iconAmount(id, active));
        homeButton(id, bounds, 8);
    };
    if (targetPort) {
        auto target = box(176, fieldTop - 29, 112, 26);
        if (hover == ReviewTarget) c.fill(target, ui.wash, 6);
        c.center(tr(L"核对目标", L"Check target"), target, 13, ui.accent);
        homeButton(ReviewTarget, target);
    }
    field(Address, address, 0, L'\uE7F4', tr(L"Mac 地址", L"Mac address"));
    auto port = targetPort ? tr(L"端口 ", L"Port ") + std::to_wstring(targetPort)
                              : tr(L"默认端口 5900", L"Default port 5900");
    c.label(port, box(288, fieldTop - 27, 114, 22), 12, ui.muted,
            false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    field(Username, username, 1, L'\uE77B', tr(L"用户名", L"Username"));
    field(Password, password, 2, L'\uE72E', tr(L"密码", L"Password"));
    constexpr float eyeTop = fieldTop + 2 * fieldStep + (fieldHeight - 30) / 2;
    auto eye = box(326, eyeTop, 70, 30);
    if (hover == Reveal || reveal) c.fill(eye, ui.wash, 6);
    c.symbol(reveal ? L'\uED1A' : L'\uE890', box(331, eyeTop, 19, 30), 16, ui.accent, iconAmount(Reveal));
    c.center(reveal ? tr(L"隐藏", L"Hide") : tr(L"显示", L"Show"), box(351, eyeTop, 40, 30), 13, ui.accent);
    homeButton(Reveal, eye, 6);

    auto remember = [&](Id id, float x, bool checked, const wchar_t* text, bool enabled) {
        auto mark = box(x, 391, 16, 16);
        bool hot = enabled && hover == id;
        c.icon(mark, enabled ? iconAmount(id) : 0, 0, [&] {
            c.fill(mark, checked ? ui.primary : enabled ? ui.surface : ui.raised, 4);
            if (checked) c.symbol(L'\uE73E', mark, 11, white);
            else c.outline(mark, hot ? ui.accent : enabled ? ui.track : ui.border, 4);
        });
        c.label(text, box(x + 24, 383, 151, 32), 14, !enabled ? ui.disabled : hot ? ui.accent : ui.ink);
        if (enabled) homeButton(id, box(x - 4, 383, 181, 32));
    };
    remember(RememberAddress, left, rememberAddress, tr(L"记住连接地址", L"Remember address"),
             !history.needsUpgrade());
    remember(RememberAccount, 224, rememberAccount, tr(L"记住用户名", L"Remember username"),
             rememberAddress && !history.needsUpgrade());
    auto hint = history.needsUpgrade()
        ? tr(L"保存已暂停，请在「最近连接」中处理明文记录。",
             L"Saving paused. Open Recent to review plaintext history.")
        : tr(L"本机加密保存，不保存密码。", L"Encrypted locally. No passwords.");
    c.label(hint, box(left, 420, history.needsUpgrade() ? formRight - left : 244, 28), 13, ui.muted);
}

void Window::drawPreferences() {
    auto& c = canvas;
    c.label(tr(L"画面模式", L"Display profile"), box(side, 92, sideWidth, 34), 19, ui.ink, true);
    if (!workspace.transfers.empty() && (!lastReport || error.empty())) {
        auto taskLink = box(side + 196, 92, 146, 34);
        if (hover == Tasks) c.fill(taskLink, ui.wash, 7);
        c.center(tr(L"查看传输任务", L"Transfer tasks"), taskLink, 13, ui.accent);
        homeButton(Tasks, taskLink);
    }
    auto mode = [&](Id id, Profile value, float x, wchar_t glyph, const wchar_t* title,
                    const wchar_t* detail, const wchar_t* resolution) {
        auto bounds = box(x, 140, 108, 64);
        bool selected = profile == value;
        if (selected || hover == id) c.fill(bounds, selected ? ui.selected : ui.wash, 8);
        if (selected) c.outline(bounds, ui.accent, 8, 1.5f);
        c.symbol(glyph, box(x, 146, 108, 28), 19, selected ? ui.accent : ui.muted, iconAmount(id),
                 id == Balanced ? 14 : 0);
        c.center(title, box(x, 172, 108, 26), 13, selected ? ui.accent : ui.ink, selected);
        homeButton(id, bounds, 8);
        if (selected) {
            std::wstring hint = highPerformance ? tr(L"虚拟显示器  ", L"Virtual display  ") +
                                                  std::wstring(resolution) + L"   ·   30 Hz" : detail;
            c.label(hint, box(side, 210, sideWidth, 25), 13, ui.muted);
        }
    };
    mode(Balanced, Profile::Balanced, side, L'\uEC4A', tr(L"均衡", L"Balanced"),
         tr(L"自动调整画质，适合日常办公。", L"Adaptive quality for everyday work."), L"1600 × 900");
    mode(Bandwidth, Profile::Bandwidth, side + 117, L'\uE701', tr(L"省流量", L"Low bandwidth"),
         tr(L"按网速调整分辨率，减少流量消耗。", L"Adaptive resolution for slower connections."), L"1280 × 720");
    mode(Local, Profile::Local, side + 234, L'\uE839', tr(L"局域网", L"Local network"),
         tr(L"优先使用无损画质，适合高速网络。", L"Lossless quality for fast networks."), L"1920 × 1080");

    c.label(tr(L"会话选项", L"Session options"), box(side, 251, sideWidth, 34), 19, ui.ink, true);
    auto option = [&](Id id, int row, const wchar_t* label, bool on) {
        float y = 286 + row * 42;
        auto bounds = box(side - 8, y + 2, sideWidth + 16, 38);
        if (hover == id) c.fill(bounds, pressed == id ? ui.pressed : ui.hover, 7);
        c.label(label, box(side, y, sideWidth - 50, 42), 14, ui.ink);
        float progress = switches[row].at(on, GetTickCount64());
        c.fill(box(770, y + 10, 38, 22), blend(ui.track, ui.primary, progress), 11);
        c.dot(781 + 16 * progress, y + 21, 8, white);
        homeButton(id, bounds);
    };
    option(HighPerformance, 0, tr(L"高性能", L"High Performance"), highPerformance);
    c.label(tr(L"虚拟屏和声音 · UDP", L"Display + audio · UDP"), box(618, 286, 140, 42),
            12, ui.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    option(MacKeys, 1, tr(L"左 Ctrl 映射为 Command", L"Use Left Ctrl as Command"), macKeys);
    option(Clipboard, 2, tr(L"共享剪贴板", L"Share clipboard"), shareClipboard);
    if (readOnly && shareClipboard)
        c.label(tr(L"只读时暂停", L"Paused in view only"), box(621, 370, 137, 42), 12, ui.muted,
                false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    option(ViewOnly, 3, tr(L"只读模式", L"View only"), readOnly);
    if (readOnly)
        c.label(tr(L"键鼠和传输已停用", L"No input or transfers"), box(600, 412, 158, 42), 12, ui.muted,
                false, DWRITE_TEXT_ALIGNMENT_TRAILING);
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
        homeButton(row, entry);
        homeButton(remove, erase);
    }
}

} // namespace fit
