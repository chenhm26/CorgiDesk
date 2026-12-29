#include "window.hpp"

#include <cwchar>

namespace fit {

void Window::updateSystemMenu() {
    if (fullscreen) return;
    if (auto menu = GetSystemMenu(hwnd, FALSE)) {
        const auto label = tr(L"聚焦工具栏(&T)", L"Focus &Toolbar");
        if (GetMenuState(menu, focusTools, MF_BYCOMMAND) == UINT(-1))
            AppendMenuW(menu, MF_STRING, focusTools, label);
        else ModifyMenuW(menu, focusTools, MF_BYCOMMAND | MF_STRING, focusTools, label);
    }
}

void Window::focusToolbar() {
    if (!viewing || !current()) return;
    resetInput();
    if (fullscreen) revealBar = true;
    sideFocus = Empty;
    focus = Details;
    SetFocus(hwnd);
    redraw();
}

bool Window::toolbarKey(UINT key, bool down, bool repeat) {
    if (!down) return true;
    if (key == VK_ESCAPE) {
        if (!repeat) {
            resetInput();
            focus = Empty;
            if (fullscreen && !sideOpen && !choosingFolder) revealBar = false;
        }
    } else if (key == VK_SPACE || key == VK_RETURN) {
        if (!repeat) {
            if (focus == Sidebar && sideOpen) sideFocus = SideClose;
            else action(focus);
        }
    } else if (key == VK_LEFT || key == VK_RIGHT || key == VK_TAB || key == VK_HOME || key == VK_END ||
               key == VK_UP || key == VK_DOWN) {
        std::vector<Id> order{Details};
        if (canToggleText()) order.push_back(QuickText);
        order.insert(order.end(), {Clipboard, TransferMenu, Full, Sidebar, Disconnect});
        if (!readOnly && !inputPaused() && session->encrypted) order.push_back(DisconnectOptions);
        order.push_back(Brand);
        for (const auto& button : buttons)
            if (button.id >= AddTab && button.id < TabEnd) order.push_back(button.id);
        const auto index = std::ranges::find(order, focus) - order.begin();
        const bool back = key == VK_LEFT || key == VK_UP || (key == VK_TAB && (shortcutModifiers & MOD_SHIFT));
        focus = key == VK_HOME ? order.front() : key == VK_END ? order.back() :
                order[(index + (back ? order.size() - 1 : 1)) % order.size()];
    }
    redraw();
    return true;
}

void Window::drawToolbarFocus() {
    auto hit = std::ranges::find(buttons, focus, &Hit::id);
    if (hit == buttons.end()) {
        focus = Details;
        hit = std::ranges::find(buttons, focus, &Hit::id);
    }
    if (hit == buttons.end() || GetFocus() != hwnd) return;
    canvas.outline(hit->rect, ui.accent, 6, 2);
    drawTip(focus);
}

void Window::drawDeviceButton(float h) {
    auto bounds = box(6, (h - 36) / 2, 38, 36);
    if (hover == Brand || pressed == Brand) canvas.fill(bounds, ui.hover, 7);
    drawBrand(box(10, (h - 30) / 2, 30, 30));
    buttons.push_back({Brand, bounds});
}

void Window::drawSingleTitle(float end, bool separate) {
    float left = separate ? 58.f : 86.f;
    float y = separate ? 6.f : 1.f;
    auto add = box(separate ? 278.f : 46.f, separate ? 6.f : 11.f, 32, 32);
    if (hover == AddTab || pressed == AddTab) canvas.fill(add, ui.hover, 7);
    canvas.symbol(L'\uE710', add, 16, ui.accent, iconAmount(AddTab));
    buttons.push_back({AddTab, add});
    float edge = separate ? add.left - 8 : end;
    auto permission = readOnly ? tr(L"只读", L"View only") : tr(L"控制中", L"Control");
    float tag = canvas.textWidth(permission, 13, true) + 12;
    float space = edge - left - tag - 10;
    auto& name = sessionAlias.empty() ? displayName : sessionAlias;
    float text = std::min(space, sessionAlias.empty() ? hostWidth : canvas.textWidth(name, 14, true));
    if (sessionAlias.empty() && hostWidth > space && space > suffixWidth + 24) {
        canvas.label(name, box(left, y, space - suffixWidth, separate ? 32 : 25), 14, ui.ink, true);
        canvas.label(hostSuffix, box(left + space - suffixWidth, y, suffixWidth + 1, separate ? 32 : 25), 14, ui.ink, true);
    } else canvas.label(name, box(left, y, space, separate ? 32 : 25), 14, ui.ink, true);
    auto status = box(left + text + 8, y + (separate ? 5 : 2), tag, 22);
    if (readOnly) canvas.fill(status, ui.warningFill, 6);
    canvas.center(permission, status, 13, readOnly ? ui.warning : ui.secure, true);
    titleEnd = end;
}

void Window::drawBar() {
    auto& c = canvas;
    const float w = width / scale;
    const bool compact = w < mediumBar, separate = strip() != 0;
    const bool paused = inputPaused();
    c.fill(box(0, 0, w, barHeight), ui.surface);
    c.line(0, barHeight - 1, w, barHeight - 1, ui.separator);
    float right = w - (separate || fullscreen ? compact ? 10.f : 14.f : 3.f * captionWidth() + 12);
    if (!separate && !fullscreen) c.line(right + 6, 15, right + 6, 39, ui.separator);
    auto hot = [&](Id id) { return hover == id || pressed == id; };
    const bool options = !readOnly && !paused && session->encrypted;
    const float span = lockOnLeave ? 142.f : compact ? 112.f : 118.f;
    right -= span;
    auto main = box(right, 9, span - (options ? 34 : 0), 36);
    if (hot(Disconnect)) c.fill(main, ui.dangerFill, 7);
    c.center(lockOnLeave ? tr(L"询问锁屏…", L"Ask to lock…") : tr(L"断开", L"Disconnect"), main, 14, ui.danger, true);
    buttons.push_back({Disconnect, main});
    if (options) {
        auto arrow = box(main.right, 9, 34, 36);
        if (hot(DisconnectOptions)) c.fill(arrow, ui.dangerFill, 7);
        c.line(main.right, 18, main.right, 36, ui.dangerBorder);
        c.symbol(L'\uE70D', arrow, 12, ui.danger);
        buttons.push_back({DisconnectOptions, arrow});
    }
    c.line(right - 8, 15, right - 8, 39, ui.border);
    right -= 16;
    auto command = [&](Id id, float space, wchar_t glyph, const wchar_t* text) {
        right -= space;
        auto r = box(right, 9, space, 36);
        bool active = id == Sidebar && sideOpen;
        if (active || hot(id)) c.fill(r, active ? ui.selected : pressed == id ? ui.pressed : ui.hover, 7);
        Color ink = active ? (ui.dark ? ui.ink : ui.accent) : ui.ink;
        float label = c.textWidth(text, 14, active);
        bool icon = space >= label + 34;
        float x = right + (space - label - (icon ? 24 : 0)) / 2;
        if (icon) {
            c.symbol(glyph, box(x, 9, 16, 36), 16, ink, iconAmount(id));
            x += 24;
        }
        c.center(text, box(x - 2, 9, label + 4, 36), 14, ink, active);
        if (id == Sidebar && workspace.updates.attention()) c.fill(box(r.right - 8, 11, 6, 6), ui.accent, 3);
        buttons.push_back({id, r});
        right -= compact ? 4 : 6;
    };
    command(Sidebar, compact ? 104 : 136, L'\uE9E9', tr(L"会话设置", compact ? L"Session" : L"Session settings"));
    command(Full, compact ? 86 : 112, fullscreen ? L'\uE73F' : L'\uE740',
            fullscreen ? tr(L"退出全屏", L"Exit full") : tr(L"全屏", L"Full screen"));
    command(TransferMenu, compact ? 86 : 106, L'\uE8AB', tr(L"传输", L"Transfer"));
    if (!separate) {
        drawDeviceButton(barHeight);
        drawSingleTitle(right - 2, false);
    } else if (tabbed) titleEnd = 0;

    const bool secure = session->encrypted;
    const Color security = paused || !secure ? ui.warning : ui.secure;
    const float left = separate ? 10.f : 80.f;
    const float center = separate ? 27.f : 38.f;
    const float h = separate ? 36.f : 24.f;
    const float size = separate ? 14.f : 12.f;
    auto details = box(left, center - h / 2, chinese ? 84 : 102, h);
    if (hot(Details)) c.fill(details, ui.wash, 6);
    c.symbol(secure ? L'\uE72E' : L'\uE785', box(left + 6, details.top, 16, h), size + 1, security, iconAmount(Status));
    c.label(paused ? tr(L"已暂停", L"Paused") : secure ? tr(L"已加密", L"Encrypted") : tr(L"未加密", L"Unencrypted"),
            box(left + 28, details.top, details.right - left - 28, h), size, security, true);
    buttons.push_back({Details, details});
    c.line(details.right + 6, center - 9, details.right + 6, center + 9, ui.border);
    const float shareLeft = details.right + 12;
    const float shareRight = std::min(separate ? 256.f : 320.f, right);
    auto share = box(shareLeft, details.top, shareRight - shareLeft, h);
    const bool quick = canToggleText();
    const bool active = clip.enabled() && !readOnly;
    const float arrowWidth = 28;
    auto button = box(shareLeft, share.top, shareRight - shareLeft - arrowWidth, h);
    auto optionsBox = box(button.right, share.top, arrowWidth, h);
    const auto label = readOnly ? tr(L"仅查看屏幕", L"View only") :
        !clip.available ? tr(L"仅 Mac 内可用", L"Mac only") :
        clip.full() ? tr(L"共享已开", L"Sharing on") :
        active ? tr(L"文字互传已开", L"Text on") : tr(L"开启文字互传", L"Share text");
    const auto brief = readOnly ? tr(L"仅查看", L"View") : !clip.available ? tr(L"仅 Mac", L"Mac") :
        clip.full() ? tr(L"已共享", L"Shared") : active ? tr(L"文字已开", L"On") : tr(L"传文字", L"Text");
    if (active || hot(QuickText) || hot(Clipboard)) c.fill(share, active ? ui.selected : ui.wash, 5);
    if (quick) {
        if (hot(QuickText)) c.fill(button, ui.hover, 5);
        if (hot(Clipboard)) c.fill(optionsBox, ui.hover, 5);
        c.line(button.right, center - 7, button.right, center + 7, ui.border);
        buttons.push_back({QuickText, button});
    }
    c.center(c.textWidth(label, size, active) + 4 <= button.right - button.left ? label : brief,
             button, size, quick || active ? ui.accent : ui.muted, active);
    c.symbol(L'\uE70D', optionsBox, 11, ui.ink);
    buttons.push_back({Clipboard, quick ? optionsBox : share});
    if (secure && !paused && share.right + (chinese ? 108 : 138) < right) {
        c.label(tr(L"设备身份未核验", L"Identity unverified"),
                box(share.right + 14, share.top, right - share.right - 14, h), 12, ui.warning);
    }
    if (ui.highContrast) {
        for (const auto& button : buttons)
            if (hot(button.id) || (button.id == Sidebar && sideOpen)) c.outline(button.rect, ui.ink, 6, 2);
    }
    if (showDetails) {
        auto d = canvas.desktopSize();
        auto info = std::to_wstring(d.x) + L" × " + std::to_wstring(d.y) + L"    " + stats;
        float space = std::min(visibleWidth() / scale - 24, std::max(hostWidth, c.textWidth(info, 12)) + 28);
        auto r = box(12, barHeight + 5, space, 60);
        c.fill(r, ui.surface, 8);
        c.outline(r, ui.border, 8);
        c.label(displayName, box(26, r.top + 6, space - 28, 24), 14, ui.ink, true);
        c.label(info, box(26, r.top + 30, space - 28, 22), 12, ui.muted);
    }
}

std::wstring Window::toolName(Id id) const {
    std::wstring text;
    switch (id) {
    case AddTab: text = shortcutHint(tr(L"新建连接", L"New connection"), shortcut::NewTab); break;
    case CloseTab: text = shortcutHint(tr(L"关闭当前标签", L"Close tab"), shortcut::CloseTab); break;
    case TabList: text = tr(L"其他标签", L"Other tabs"); break;
    case MoveTab: text = tabs().size() > 1 ? tr(L"移到新窗口", L"Move to new window")
                                             : tr(L"合并到另一窗口", L"Merge into another window"); break;
    case Brand: text = tr(L"设备中心", L"Devices"); break;
    case Details: text = tr(L"连接详情 · 设备身份未核验", L"Connection details · Identity unverified"); break;
    case Sidebar: text = tr(L"会话设置", L"Session settings"); break;
    case Full: text = shortcutHint(tr(L"全屏", L"Full screen"), shortcut::Full); break;
    case DisconnectOptions: text = tr(L"断开选项", L"Disconnect options"); break;
    case Disconnect: text = lockOnLeave ? tr(L"断开前询问是否请求锁屏", L"Ask to lock before disconnecting") :
        readOnly ? tr(L"仅断开", L"Disconnect only") : tr(L"断开连接 · 右键查看锁屏选项", L"Disconnect · Right-click for lock options"); break;
    case QuickText:
        if (!clip.enabled() && macKeys && clip.shortcuts)
            text = tr(L"仅在 Mac 内复制粘贴 · 互传会替换目标剪贴板，复制前后会读取 Mac 剪贴板",
                      L"Mac only · Sharing replaces the target clipboard and reads Mac text before and after copying");
        else if (!clip.enabled())
            text = tr(L"开启本次文字互传 · 手动传文字会替换目标剪贴板",
                      L"Share text this session · Manual transfers replace the target clipboard");
        else if (!macKeys || !clip.shortcuts)
            text = tr(L"关闭文字互传 · 当前为手动传文字", L"Turn off text sharing · Manual transfers only");
        else text = tr(L"关闭文字互传 · 复制到 Windows，从 Windows 粘贴",
                       L"Turn off text sharing · Copy to Windows, paste from Windows");
        break;
    case Clipboard:
        text = readOnly ? tr(L"仅查看屏幕，无法共享", L"View only. Sharing unavailable.") :
            !clip.available ? tr(L"仅在 Mac 内复制粘贴，当前连接不支持共享", L"Mac only. Sharing unavailable.") :
            tr(L"剪贴板与文件设置", L"Clipboard and file settings");
        break;
    case TransferMenu:
        if (auto restriction = transferRestriction(true)) text = restriction;
        else text = tr(L"传输文件和图片", L"Files and images");
        break;
    default: {
        if (id < TabRow || size_t(id - TabRow) >= drawnTabs.size()) return {};
        text = drawnTabs[id - TabRow]->tabDescription();
        break;
    }
    }
    return text;
}

void Window::drawTip(Id id) {
    if (!viewing && id < AddTab && id != Brand) return;
    auto text = toolName(id);
    if (text.empty()) return;
    for (const auto& button : buttons) {
        if (button.id != id) continue;
        float span = std::min(width / scale - 12, canvas.textWidth(text, 12) + 24);
        float x = (button.rect.left + button.rect.right - span) / 2;
        float y = viewing ? toolsBottom() / scale + 5 : strip() + 4.f;
        auto bounds = box(std::clamp(x, 6.f, width / scale - span - 6), y, span, 30);
        canvas.fill(bounds, ui.surface, 6);
        canvas.outline(bounds, ui.border, 6);
        canvas.center(text, bounds, 12, ui.ink);
        break;
    }
}

CodecStatus Window::currentCodec() const {
    return {.encoding = session->encoding.load(), .hardware = canvas.hardware(),
            .mediaActive = session->mediaActive.load(), .hardwareDecode = session->hardwareDecode.load(),
            .muted = session->muted.load(), .soundError = session->soundError.load(),
            .audioFrames = session->audioFrames.load(), .output = session->audioOutput.load()};
}

void Window::statistics() {
    auto now = GetTickCount64();
    auto bytes = session->bytes.load();
    auto elapsed = double(std::max<uint64_t>(1, now - lastTime));
    wchar_t buffer[96]{};
    std::swprintf(buffer, 96, L"%.0f fps   %.1f Mb/s", presented * 1000 / elapsed,
                  (bytes - lastBytes) * 0.008 / elapsed);
    rate = buffer;
    codec = currentCodec().label(chinese);
    stats = rate + L"    " + codec;
    rateWidth = canvas.textWidth(rate, 12);
    codecWidth = canvas.textWidth(codec, 12);
    lastTime = now;
    presented = 0;
    lastBytes = bytes;
}

} // namespace fit
