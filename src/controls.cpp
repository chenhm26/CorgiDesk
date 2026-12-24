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
    if (!devicePage) {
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
    drawLogin();
    if (historyOpen) drawHistory();
    else drawPreferences();
    if (busy) {
        c.dim(box(0, 73, homeWidth, 400), ui.surface);
    }

    endHomeBody(first);
    auto security = tr(L"仅允许加密会话。无法验证 Mac 身份，请使用可信内网或 VPN。",
                      L"Encryption required. Mac identity unverified. Use a trusted LAN or VPN.");
    auto existing = !busy && !historyOpen && workspace.windows.size() > 1 ? reusableSession(formDevice(), shareClipboard) : nullptr;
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
            homeButton(id, bounds, 7, title);
        };
        link(Details, 54, 144, tr(L"查看连接详情", L"Connection details"));
        if (highPerformance && (lastReport->failure == Failure::Media || lastReport->failure == Failure::MediaNoUdp))
            link(Standard, 208, 168, tr(L"切换为标准模式", L"Use standard mode"));
        else if (!workspace.transfers.empty())
            link(Tasks, 208, 220, tr(L"查看传输任务", L"View transfer tasks"));
        else if (unfinishedTransfer)
            c.label(tr(L"复制中断，请重新选择项目", L"Copy interrupted. Select items again."),
                    box(210, 512, 365, 30), 13, ui.warning);
    } else if (existing && error.empty()) {
        auto label = existing->sessionUser + L"  ·  " + existing->tabPermission() +
            (existing->clip.enabled ? tr(L"  ·  共享已开", L"  ·  Sharing on") : tr(L"  ·  共享已关", L"  ·  Sharing off"));
        c.label(label, box(62, 490, 526, 23), 13, ui.secure, true);
        c.label(security, box(62, 513, 526, 23), 13, ui.muted);
    } else if (highPerformance && !historyOpen && error.empty()) {
        c.label(message, box(62, 490, 526, 23), 13, status);
        c.label(security, box(62, 513, 526, 23), 13, ui.muted);
    } else if (!historyOpen && error.empty()) {
        c.label(security, box(62, 490, 526, 23), 13, ui.muted);
        c.label(tr(L"仅 TCP 或带宽低？选标准模式和省流量。标准模式无声音。",
                   L"TCP only or slow link? Use Standard + Low bandwidth. No audio."),
                box(62, 513, 526, 23), 13, ui.muted);
    } else c.label(message, box(62, 474, 526, 80), 13, status);

    auto primary = box(600, 491, 208, 46);
    Id action = historyOpen ? CloseRecent : Connect;
    const auto title = busy ? tr(L"取消连接", L"Cancel connection") : historyOpen ? tr(L"返回设置", L"Back to settings") :
                       existing ? tr(L"返回会话", L"Return to session") : resume ? tr(L"重新连接", L"Reconnect") :
                       highPerformance ? tr(L"连接虚拟显示器", L"Connect virtual display") : tr(L"连接到 Mac", L"Connect to Mac");
    if (busy || historyOpen) {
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

void Window::drawLogin() {
    auto& c = canvas;
    auto saved = devices.find(getText(address));
    c.label(saved && !saved->alias.empty() ? saved->alias.c_str() : tr(L"连接信息", L"Connection"),
            box(left, 92, 114, 34), 19, ui.ink, true);
    auto link = [&](Id id, Rect bounds, const wchar_t* title) {
        if (hover == id || pressed == id) c.fill(bounds, ui.wash, 6);
        c.center(title, bounds, 13, ui.accent, true);
        homeButton(id, bounds, 6, title);
    };
    link(Nearby, box(149, 92, 140, 34), tr(L"查找附近的 Mac", L"Find nearby Macs"));
    auto save = box(275, 419, 127, 30);
    if (!history.needsUpgrade()) {
        if (hover == SaveDevice) c.fill(save, ui.wash, 6);
        c.label(tr(L"保存为设备…", L"Save as device…"), box(275, 419, 120, 30), 13, ui.accent,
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
        link(TestConnection, box(120, fieldTop - 29, 102, 26), tr(L"测试连接", L"Test connection"));
        link(ReviewTarget, box(224, fieldTop - 29, 88, 26), tr(L"核对目标", L"Check target"));
    }
    field(Address, address, 0, L'\uE7F4', tr(L"Mac 地址", L"Mac address"));
    auto port = targetPort ? tr(L"端口 ", L"Port ") + std::to_wstring(targetPort)
                              : tr(L"默认端口 5900", L"Default port 5900");
    c.label(port, box(targetPort ? 312 : 288, fieldTop - 27, targetPort ? 90 : 114, 22), 12, ui.muted,
            false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    field(Username, username, 1, L'\uE77B', tr(L"Mac 短用户名", L"Mac short name"));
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
    auto hint = history.needsUpgrade()
        ? tr(L"保存已暂停，请在「最近连接」中处理明文记录。",
             L"Saving paused. Open Recent to review plaintext history.")
        : rememberAddress ? tr(L"取消勾选将移除对应记录。", L"Uncheck to remove that entry.") :
          tr(L"本机加密保存，不保存密码。", L"Encrypted locally. No passwords.");
    c.label(hint, box(left, 420, history.needsUpgrade() ? formRight - left : 244, 28), 13, ui.muted);
}

void Window::drawConnectionModes() {
    auto& c = canvas;
    c.label(tr(L"连接模式", L"Connection mode"), box(side, 92, 200, 34), 19, ui.ink, true);
    if (!workspace.transfers.empty() && (!lastReport || error.empty())) {
        auto taskLink = box(side + 196, 92, 146, 34);
        if (hover == Tasks) c.fill(taskLink, ui.wash, 7);
        c.center(tr(L"查看传输任务", L"Transfer tasks"), taskLink, 13, ui.accent);
        homeButton(Tasks, taskLink);
    }
    auto mode = [&](Id id, Rect r, const wchar_t* name, const wchar_t* note) {
        const bool preview = id == HighPerformance, selected = preview == highPerformance;
        const auto color = selected ? ui.accent : ui.ink;
        const float x = r.left + 12;
        const int titleSize = chinese ? 14 : 13;
        c.fill(r, pressed == id ? ui.pressed : selected ? ui.wash : hover == id ? ui.hover : ui.surface, 9);
        c.outline(r, selected ? ui.accent : hover == id ? ui.track : ui.border, 9, selected ? 1.6f : 1.f);
        c.label(name, box(x, r.top + 7, r.right - x - 26, 22), titleSize, color, true);
        if (preview) {
            auto tag = tr(L"预览", L"Preview");
            auto badge = box(x + c.textWidth(name, titleSize, true) + 6, r.top + 9, c.textWidth(tag, 11) + 8, 18);
            c.fill(badge, selected ? ui.surface : ui.raised, 5);
            c.center(tag, badge, 11, selected ? ui.accent : ui.muted);
        }
        if (selected) {
            c.dot(r.right - 19, r.top + 18, 8, ui.primary);
            c.symbol(L'\uE73E', box(r.right - 27, r.top + 10, 16, 16), 10, ui.primaryInk);
        }
        c.label(note, box(x, r.top + 31, r.right - x - 8, 22), 13, ui.muted);
        homeButton(id, r, 9, name);
        if (focus == id) {
            if (preview) focusLabel += tr(L"（预览）", L" (preview)");
            focusLabel += L" · ";
            focusLabel += note;
        }
    };
    const float standard = chinese ? 166.f : 126.f;
    mode(StandardMode, box(side, 132, standard, 60), tr(L"标准", L"Standard"),
         tr(L"共享 Mac 屏幕 · TCP", L"Mac screen · TCP"));
    mode(HighPerformance, box(side + standard + 10, 132, sideWidth - standard - 10, 60),
         tr(L"高性能", L"High performance"), tr(L"虚拟显示器 · 双向 UDP", L"Virtual display · Two-way UDP"));
}

void Window::drawPicturePresets() {
    auto& c = canvas;
    c.label(tr(L"画面预设", L"Picture preset"), box(side, 197, sideWidth, 22), 14, ui.ink);
    auto presets = box(side, 222, sideWidth, 34);
    c.fill(presets, ui.raised, 8);
    if (ui.highContrast) c.outline(presets, ui.border, 8);
    auto segment = [&](Id id, float x, float w, const wchar_t* name, Profile value) {
        const bool selected = profile == value;
        auto r = box(x, presets.top + 3, w, 28);
        if (selected) {
            c.fill(r, ui.highContrast ? ui.primary : ui.selected, 6);
            if (!ui.highContrast) c.outline(r, ui.accent, 6);
        } else if (hover == id) c.fill(r, pressed == id ? ui.pressed : ui.hover, 6);
        c.center(name, r, 13, !selected ? ui.ink : ui.highContrast ? ui.primaryInk : ui.accent, selected);
        homeButton(id, box(x, presets.top, w, 34), 6, name);
    };
    const float first = chinese ? 112.f : 102.f, last = chinese ? 112.f : 92.f;
    segment(Balanced, side + 3, first, tr(L"均衡", L"Balanced"), Profile::Balanced);
    segment(Bandwidth, side + 3 + first, sideWidth - 6 - first - last,
            tr(L"省流量", L"Low bandwidth"), Profile::Bandwidth);
    segment(Local, side + sideWidth - 3 - last, last, tr(L"局域网", L"LAN"), Profile::Local);
    auto detail = profile == Profile::Bandwidth ? tr(L"自动调整分辨率，上传最高约 4 Mb/s。", L"Adaptive resolution. Up to ~4 Mb/s upload.") :
                  profile == Profile::Local ? tr(L"优先无损画质，适合高速网络。", L"Prefer lossless on a fast network.") :
                  tr(L"自动调整画质，适合日常办公。", L"Adaptive quality for everyday work.");
    std::wstring description = detail;
    if (highPerformance) {
        auto resolution = profile == Profile::Bandwidth ? L"1280 × 720" :
                          profile == Profile::Local ? L"1920 × 1080" : L"1600 × 900";
        description = tr(L"虚拟显示器  ", L"Virtual display  ") + std::wstring(resolution) + L"   ·   30 Hz";
    }
    c.label(description, box(side, 256, sideWidth, 24), 13, ui.muted);
}

void Window::drawPreferences() {
    drawConnectionModes();
    drawPicturePresets();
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
    option(ViewOnly, 350, tr(L"只读模式", L"View only"), readOnly);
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
