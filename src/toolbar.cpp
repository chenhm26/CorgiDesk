#include "window.hpp"

#include <cwchar>

namespace fit {

void Window::drawBar() {
    auto& c = canvas;
    const float w = width / scale;
    const bool compact = w < mediumBar, wide = w >= wideBar;
    const float highlight = easeOut(GetTickCount64(), hoverEnd, 120);
    c.fill(box(0, 0, w, barHeight), ui.surface);
    float right = w - 3 * captionWidth();
    auto divider = [&](float gap) {
        float x = right - gap / 2;
        c.line(x, 15, x, 39, ui.separator);
        right -= gap;
    };
    auto button = [&](Id id, float span, wchar_t glyph, const wchar_t* label, float labelWidth) {
        right -= span;
        auto bounds = box(right, 10, span, 34);
        bool hot = hover == id || pressed == id;
        bool menu = id == PictureMenu || id == TransferMenu;
        bool iconOnly = id == Theme || (!wide && id != PictureMenu &&
                                        (compact || (id != Disconnect && id != TransferMenu)));
        bool unavailable = id == TransferMenu && transferRestriction();
        Color color = unavailable ? ui.disabled : ui.ink;
        if (id == Disconnect) {
            c.fill(bounds, hot ? blend(ui.dangerFill, ui.dangerBorder, highlight) : ui.dangerFill, 7);
            c.outline(bounds, hot ? ui.danger : ui.dangerBorder, 7);
            color = ui.danger;
        } else if (id == ViewOnly && readOnly) {
            c.fill(bounds, blend(ui.warningFill, ui.warning, hot ? 0.15f * highlight : 0), 7);
            color = ui.warning;
        } else if (id == Clipboard && clip.enabled && !readOnly) {
            c.fill(bounds, hot ? blend(ui.wash, ui.pressed, highlight) : ui.wash, 7);
            color = ui.accent;
        } else if (hot) c.fill(bounds, pressed == id ? ui.pressed : blend(ui.surface, ui.raised, highlight), 7);

        float amount = iconAmount(id);
        if (iconOnly) {
            c.symbol(glyph, bounds, 16, color, amount, id == Theme ? 26 : 0);
        } else {
            const bool withIcon = wide || (menu && !compact);
            const int iconSpan = withIcon ? (chinese ? 24 : 20) : 0;
            float total = labelWidth + iconSpan + (menu ? 16 : 0);
            float x = right + (span - total) / 2;
            if (withIcon) {
                c.symbol(glyph, box(x, 10, 18, 34), 16, color, amount);
                x += iconSpan;
            }
            c.center(label, box(x - 4, 10, labelWidth + 8, 34), 13, color);
            if (menu) c.symbol(L'\uE70D', box(x + labelWidth + 4, 10 + 2 * amount, 12, 34), 10, color);
        }
        buttons.push_back({id, bounds});
    };

    divider(compact ? 10 : wide ? 20 : 14);
    button(Disconnect, compact ? 34 : wide ? 96 : 88, L'\uE7E8',
           tr(L"断开", L"Disconnect"), chinese ? 26 : 66);
    right -= compact ? 6 : wide ? 12 : 10;
    button(Theme, compact ? 34 : 40, ui.dark ? L'\uE708' : L'\uE706', nullptr, 0);
    right -= compact ? 2 : 4;
    button(Full, compact ? 34 : wide ? 84 : 40, L'\uE740',
           tr(L"全屏", L"Full screen"), chinese ? 26 : 64);
    const float gap = compact ? 2 : 4;
    right -= gap;
    button(ViewOnly, compact ? 34 : wide ? 86 : 40, L'\uE890',
           tr(L"只读", L"View only"), chinese ? 26 : 56);
    right -= gap;
    button(Clipboard, compact ? 34 : wide ? 90 : 42, L'\uE77F',
           tr(L"剪贴板", L"Clipboard"), chinese ? 39 : 58);
    right -= gap;
    button(TransferMenu, compact ? 34 : wide ? 90 : 84, L'\uE8AB',
           tr(L"传输", L"Transfer"), chinese ? 26 : 48);
    right -= gap;
    const float macWidth = compact ? 44 : wide ? 78 : 72;
    if (session->mediaActive || session->picture().available)
        button(PictureMenu, macWidth, L'\uE7F4', L"Mac", 26);
    else button(Refresh, macWidth, L'\uE72C', tr(L"刷新", L"Refresh"), chinese ? 26 : 46);
    divider(compact ? 10 : wide ? 18 : 14);

    // Manual zoom and fit are local. Keep their controls together at every width.
    const bool tight = w < 720;
    const float zoomWidth = tight ? 136 : compact ? 178 : wide ? 222 : 214;
    float x = right - zoomWidth;
    const float statusWidth = x - 12;
    c.fill(box(x, 10, zoomWidth, 34), ui.raised, 8);
    auto zoom = [&](Id id, float span, wchar_t glyph, const wchar_t* label, bool active = false) {
        auto bounds = box(x, 10, span, 34);
        if (active || hover == id || pressed == id)
            c.fill(box(x + 2, 12, span - 4, 30), active ? ui.primary : ui.pressed, 6);
        auto color = active ? white : ui.ink;
        c.icon(bounds, iconAmount(id), 0, [&] {
            if (glyph) c.symbol(glyph, bounds, 13, color);
            else c.center(label, bounds, 13, color, active);
        });
        buttons.push_back({id, bounds});
        x += span;
    };
    const float step = compact ? 28 : 30, value = compact ? 42 : wide ? 48 : 46;
    zoom(Smaller, step, L'\uE738', nullptr);
    if (!tight) {
        c.center(std::to_wstring(std::lround(view.scale() * 100)) + L"%", box(x, 10, value, 34), 13, ui.ink, true);
        x += value;
    }
    zoom(Bigger, step, L'\uE710', nullptr);
    x += compact ? 2 : 4;
    zoom(Fit, compact ? 46 : wide ? 64 : 60, 0, tr(L"自适应", L"Fit"), view.fit());
    zoom(Original, compact ? 32 : wide ? 46 : 44, 0, L"1:1", !view.fit() && view.scale() == 1.0);

    // Keep the endpoint and security level visible even in the smallest window.
    const bool icon = statusWidth >= 148;
    const float left = !icon ? 10 : statusWidth < 168 ? 46 : 54;
    if (icon) drawBrand(box(statusWidth < 168 ? 8 : 12, 11, 32, 32));
    const float available = statusWidth - left;
    if (hostWidth > available && available > suffixWidth + 24) {
        c.label(host, box(left, 4, available - suffixWidth, 24), 14, ui.ink, true);
        c.label(hostSuffix, box(statusWidth - suffixWidth, 4, suffixWidth + 1, 24), 14, ui.ink, true);
    } else c.label(host, box(left, 4, available, 24), 14, ui.ink, true);
    titleEnd = statusWidth;
    if (available >= hostWidth + 86) {
        c.label(L"·  CorgiDesk", box(left + hostWidth + 8, 5, 78, 23), 12, ui.muted);
        if (!codec.empty() && available >= hostWidth + 86 + codecWidth)
            c.label(codec, box(left + hostWidth + 86, 5, codecWidth, 23), 12, ui.muted);
    }
    const bool secure = session->encrypted;
    const Color security = inputPaused() ? ui.warning : secure ? ui.secure : ui.warning;
    auto details = box(left - 4, 29, chinese ? 68 : 88, 20);
    if (hover == Details) c.fill(details, ui.wash, 5);
    buttons.push_back({Details, details});
    c.symbol(secure ? L'\uE72E' : L'\uE785', box(left, 27, 14, 21), 12, security, iconAmount(Status));
    c.label(inputPaused() ? tr(L"已暂停", L"Paused") :
            secure ? tr(L"已加密", L"Encrypted") : tr(L"未加密", L"Unencrypted"),
            box(left + 18, 27, 82, 21), 12, security, true);
    c.symbol(L'\uE76C', box(details.right - 12, 28, 12, 20), 9, security);
    auto d = canvas.desktopSize();
    auto resolution = std::to_wstring(d.x) + L" × " + std::to_wstring(d.y);
    const float start = left + (chinese ? 74 : secure ? 95 : 111);
    if (start + 75 <= statusWidth) {
        c.line(start - 10, 32, start - 10, 43, ui.border);
        c.label(resolution, box(start, 27, 84, 21), 12, ui.muted);
        float rest = statusWidth - start - 86;
        if (rest >= rateWidth)
            c.label(rate, box(start + 86, 27, rest, 21), 12, ui.muted);
        else if (rest >= 44)
            c.label(std::wstring_view(rate).substr(0, rate.find(L"   ")), box(start + 86, 27, rest, 21), 12, ui.muted);
    }
    if (showDetails) {
        const auto info = resolution + L"    " + stats;
        float span = std::min(w - 24, std::max(hostWidth, c.textWidth(info, 12)) + 28);
        auto r = box(12, barHeight + 5, span, 60);
        c.fill(r, ui.surface, 8);
        c.outline(r, ui.border, 8);
        c.label(host, box(26, r.top + 6, span - 28, 24), 14, ui.ink, true);
        c.label(info, box(26, r.top + 30, span - 28, 22), 12, ui.muted);
    }
    if (showTip) drawTip(hover);
}

void Window::drawTip(Id id) {
    if (!viewing && id != Theme && id != Chimes && id != Motion && id != About && id != Privacy && id != Language) return;
    std::wstring text;
    switch (id) {
    case Details: text = tr(L"查看连接详情与诊断摘要", L"Connection details and diagnostics"); break;
    case Motion: text = motion ? tr(L"动效已开", L"Motion on") : tr(L"动效已关", L"Motion off"); break;
    case Chimes: text = chimes ? tr(L"提示音已开", L"Chimes on") : tr(L"提示音已关", L"Chimes off"); break;
    case About: text = tr(L"关于 CorgiDesk", L"About CorgiDesk"); break;
    case Privacy: text = tr(L"隐私说明", L"Privacy notice"); break;
    case Language: text = tr(L"切换到英语（English）", L"Switch to Chinese · 简体中文"); break;
    case Theme: text = ui.dark ? tr(L"深色主题", L"Dark theme") : tr(L"浅色主题", L"Light theme"); break;
    case Fit: text = tr(L"自适应窗口  F8", L"Fit to window  F8"); break;
    case Original: text = tr(L"原始尺寸  F9", L"Actual size  F9"); break;
    case Smaller: text = tr(L"缩小", L"Zoom out"); break;
    case Bigger: text = tr(L"放大", L"Zoom in"); break;
    case PictureMenu:
        text = session->mediaActive ? tr(L"音频与刷新", L"Audio and refresh")
                                    : tr(L"画质与显示器", L"Quality and displays");
        break;
    case Refresh: text = tr(L"刷新画面", L"Refresh"); break;
    case ViewOnly: text = readOnly ? tr(L"恢复控制  F10", L"Resume control  F10")
                                  : tr(L"只读模式  F10", L"View only  F10"); break;
    case Full: text = tr(L"全屏  F11", L"Full screen  F11"); break;
    case Disconnect: text = tr(L"断开连接", L"Disconnect"); break;
    case Clipboard: text = tr(L"剪贴板设置", L"Clipboard settings"); break;
    case TransferMenu:
        if (auto restriction = transferRestriction()) text = restriction;
        else text = tr(L"传输文件和图片", L"Files and images");
        break;
    default: return;
    }
    if (id == Theme || id == Motion) {
        bool automatic = (id == Theme ? themeMode : motionMode) == 0;
        text += automatic ? tr(L" · 跟随系统", L" · System") : tr(L" · 右键可选跟随系统", L" · Right-click for system settings");
    }
    if ((id == Smaller || id == Bigger) && width / scale < 720)
        text += L" · " + std::to_wstring(std::lround(view.scale() * 100)) + L"%";
    for (const auto& button : buttons) {
        if (button.id != id) continue;
        float span = canvas.textWidth(text, 12) + 24;
        float x = (button.rect.left + button.rect.right - span) / 2;
        auto bounds = box(std::clamp(x, 6.f, width / scale - span - 6), viewing ? barHeight + 5 : 58, span, 30);
        canvas.fill(bounds, ui.surface, 6);
        canvas.outline(bounds, ui.border, 6);
        canvas.center(text, bounds, 12, ui.ink);
        break;
    }
}

void Window::statistics() {
    auto now = GetTickCount64();
    auto bytes = session->bytes.load();
    auto elapsed = double(std::max<uint64_t>(1, now - lastTime));
    int code = session->encoding.load();
    std::string encoding = code == 100 ? "Apple HEVC" : code == 123 ? "Apple H.264" :
                           code == 1011 ? "Apple DCT" : code == 6 ? "Apple Zlib" :
                           code == 0 ? "Raw" : "";
    if (session->mediaActive && !session->muted && !session->soundError && session->audioFrames)
        encoding += " + AAC";
    wchar_t buffer[96]{};
    std::swprintf(buffer, 96, L"%.0f fps   %.1f Mb/s", presented * 1000 / elapsed,
                  (bytes - lastBytes) * 0.008 / elapsed);
    rate = buffer;
    codec = std::wstring(encoding.begin(), encoding.end()) + (canvas.hardware() ? L"   GPU" : L"   CPU");
    stats = rate + L"    " + codec;
    rateWidth = canvas.textWidth(rate, 12);
    codecWidth = canvas.textWidth(codec, 12);
    lastTime = now;
    presented = 0;
    lastBytes = bytes;
}

} // namespace fit
