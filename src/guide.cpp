#include "window.hpp"
#include "dialog.hpp"

namespace fit {

void Window::showGuide() {
    struct Step { const wchar_t* title; const wchar_t* directions; };
    const Step steps[] = {
        {tr(L"在 Mac 上找到屏幕共享", L"Find Screen Sharing on your Mac"),
         tr(L"打开 Mac 左上角苹果菜单，选择「系统设置」→「通用」→「共享」。\r\n"
            L"找到「屏幕共享」，点这一行右侧的圆形信息按钮。",
            L"From the Apple menu, open System Settings → General → Sharing.\r\n"
            L"Click the round info button next to Screen Sharing.")},
        {tr(L"开启共享并授权自己的账号", L"Turn on sharing for your account"),
         tr(L"打开「屏幕共享」，将「允许访问」设为「仅这些用户」。\r\n"
            L"点 ＋，选中你要登录的 Mac 用户，点「选择」，再点「完成」。",
            L"Turn on Screen Sharing. Set Allow access for to Only these users.\r\n"
            L"Click +, select your Mac user, click Select, then Done.")},
        {tr(L"查找 Mac 地址和短用户名", L"Find the Mac address and short name"),
         tr(L"同一局域网内，在 Windows 点「查找附近的 Mac」。\r\n"
            L"找不到时，在 Mac 的「网络 → 详细信息 → TCP/IP」查看地址。\r\n"
            L"用获授权的账号打开 Mac 终端，运行 whoami 查看短用户名。",
            L"On the same LAN, click Find nearby Macs in Windows.\r\n"
            L"For the IP address, see Network → Details → TCP/IP on the Mac.\r\n"
            L"Run whoami in Terminal as the allowed user to find the Mac short name.")},
        {tr(L"回到 Windows 连接 Mac", L"Connect from Windows"),
         tr(L"在可信网络核对地址，填入 Mac 短用户名和登录密码。\r\n"
            L"需要操作键鼠时，取消「仅查看屏幕」。\r\n"
            L"保留「共享原屏」和自动画质，点「连接到 Mac」。",
            L"Check the address on a trusted LAN. Enter your Mac short name and password. "
            L"Clear View only for keyboard and mouse control. Keep Share Mac screen and Auto, then click Connect to Mac.")},
    };
    Dialog guide{Dialog::Guide, chinese, steps[0].title};
    auto show = [&](HWND dialog) {
        const auto& step = steps[guide.guidePage];
        guide.title = step.title;
        guide.footer = std::to_wstring(guide.guidePage + 1) + L" / " + std::to_wstring(std::size(steps))
                     + tr(L"    ·    设置示意图", L"    ·    Setup example");
        SetWindowTextW(dialog, step.title);
        SetDlgItemTextW(dialog, 601, step.directions);
        SetDlgItemTextW(dialog, 602, tr(L"上一步", L"Back"));
        EnableWindow(GetDlgItem(dialog, 602), guide.guidePage > 0);
        SetDlgItemTextW(dialog, IDOK, guide.guidePage + 1 == int(std::size(steps))
            ? tr(L"完成", L"Done") : tr(L"下一步", L"Next"));
        SetFocus(GetDlgItem(dialog, IDOK));
        InvalidateRect(dialog, nullptr, FALSE);
    };
    guide.initialize = show;
    guide.command = [&](HWND dialog, int id, int event) {
        if (event != BN_CLICKED) return false;
        if (id == IDOK && guide.guidePage + 1 < int(std::size(steps))) ++guide.guidePage;
        else if (id == 602 && guide.guidePage > 0) --guide.guidePage;
        else return false;
        show(dialog);
        return true;
    };
    if (guide.show(hwnd) == -1)
        error = tr(L"无法打开教程，请查阅 MAC_SETUP.md。", L"Cannot open the guide. See MAC_SETUP.en.md.");
}

// Draw the examples from fixed labels. No screen capture, login fields or network access.
void Dialog::drawGuide(Canvas& c, const Palette& ui) const {
    auto text = [&](const wchar_t* zh, const wchar_t* en) { return chinese ? zh : en; };
    auto panel = [&](float x, float width) {
        auto bounds = box(x, 160, width, 208);
        c.fill(bounds, ui.panel, 12);
        c.outline(bounds, ui.separator, 12);
    };
    auto selected = [&](Rect r, const wchar_t* label) {
        c.fill(r, ui.selected, 7);
        c.outline(r, ui.accent, 7, 1.5f);
        c.center(label, r, 14, ui.accent, true);
    };
    auto hint = [&](const wchar_t* zh, const wchar_t* en) {
        c.symbol(L'\uE946', box(28, 376, 18, 52), 16, ui.accent);
        c.label(text(zh, en), box(54, 376, 565, 52), 13, ui.muted);
    };
    auto toggle = [&](float x, float y, bool on) {
        c.fill(box(x, y, 38, 22), on ? ui.primary : ui.track, 11);
        c.dot(x + (on ? 27 : 11), y + 11, 8, ui.highContrast && !on ? ui.surface : ui.primaryInk);
    };
    const auto sharing = text(L"屏幕共享", L"Screen Sharing");
    if (guidePage == 0) {
        panel(28, 590);
        c.dot(51, 185, 5, 0xF56D67);
        c.dot(69, 185, 5, 0xF3BB49);
        c.dot(87, 185, 5, 0x39C16A);
        c.line(211, 176, 211, 352, ui.separator);
        c.label(L"Wi-Fi", box(60, 211, 130, 35), 14, ui.muted);
        c.label(text(L"网络", L"Network"), box(60, 252, 130, 35), 14, ui.muted);
        selected(box(46, 297, 146, 38), text(L"通用", L"General"));
        c.label(text(L"通用   ›   共享", L"General   ›   Sharing"), box(234, 170, 360, 40), 16, ui.ink, true);
        auto row = [&](int n, const wchar_t* label) {
            float y = 214 + 45 * n;
            c.label(label, box(248, y, 225, 40), 14, n == 1 ? ui.accent : ui.muted, n == 1);
            toggle(494, y + 9, false);
            c.symbol(L'\uE946', box(548, y, 32, 40), 18, n == 1 ? ui.accent : ui.muted);
        };
        c.fill(box(232, 259, 366, 40), ui.wash, 7);
        row(0, text(L"文件共享", L"File Sharing"));
        row(1, sharing);
        row(2, text(L"远程管理", L"Remote Management"));
        c.outline(box(547, 262, 34, 34), ui.accent, 17, 2);
        hint(L"屏幕共享与远程管理不能同时开启。单位管理的 Mac 请先咨询管理员。",
             L"Remote Management blocks Screen Sharing. On managed Macs, check with IT first.");
    } else if (guidePage == 1) {
        panel(28, 590);
        c.label(sharing, box(52, 170, 385, 40), 16, ui.ink, true);
        toggle(556, 179, true);
        c.line(52, 215, 594, 215, ui.separator);
        c.label(text(L"允许访问", L"Allow access for"), box(52, 226, 220, 34), 14, ui.ink);
        selected(box(402, 226, 192, 34), text(L"仅这些用户   ▾", L"Only these users   ▾"));
        c.fill(box(52, 270, 542, 38), ui.surface, 6);
        c.symbol(L'\uE77B', box(62, 270, 26, 38), 16, ui.accent);
        c.label(text(L"alex   ·   示例用户", L"alex   ·   Example user"), box(96, 270, 325, 38), 14, ui.ink);
        selected(box(52, 318, 37, 34), L"＋");
        c.fill(box(501, 318, 93, 34), ui.primary, 7);
        c.center(text(L"完成", L"Done"), box(501, 318, 93, 34), 14, ui.primaryInk, true);
        hint(L"使用 Mac 登录密码即可。无需开启单独的 VNC 密码或允许任何人请求控制。",
             L"Use the Mac login password. Leave the separate VNC password option off.");
    } else if (guidePage == 2) {
        panel(28, 286);
        panel(332, 286);
        c.symbol(L'\uE701', box(46, 178, 24, 28), 18, ui.accent);
        c.label(text(L"网络   ›   TCP/IP", L"Network   ›   TCP/IP"), box(78, 178, 218, 28), 15, ui.ink, true);
        c.label(text(L"IP 地址", L"IP address"), box(49, 221, 247, 28), 14, ui.muted);
        selected(box(49, 256, 244, 42), L"192.168.1.20");
        c.label(text(L"填入「Mac 地址」", L"Use for Mac address"), box(50, 310, 246, 32), 14, ui.ink);
        c.fill(box(351, 181, 23, 21), ui.primary, 4);
        c.center(L">_", box(351, 180, 23, 21), 13, ui.primaryInk, true);
        c.label(text(L"终端", L"Terminal"), box(382, 178, 210, 28), 15, ui.ink, true);
        c.label(L"whoami", box(353, 221, 247, 28), 15, ui.muted);
        selected(box(353, 256, 244, 42), L"alex");
        c.label(text(L"填入「Mac 短用户名」", L"Use for Mac short name"), box(354, 310, 246, 32), 14, ui.ink);
        hint(L"图中地址和用户名仅为示例。请用自己的 IP 地址，别填成路由器地址。",
             L"Use your own IP address and username. The router address is a different field.");
    } else {
        panel(28, 590);
        auto field = [&](int n, const wchar_t* name, const wchar_t* value) {
            float y = 171 + n * 62;
            c.label(name, box(50, y, 260, 23), 13, ui.muted);
            c.fill(box(50, y + 24, 256, 33), ui.surface, 6);
            c.outline(box(50, y + 24, 256, 33), ui.border, 6);
            c.label(value, box(62, y + 24, 228, 33), 14, ui.ink);
        };
        field(0, text(L"Mac 地址", L"Mac address"), L"192.168.1.20");
        field(1, text(L"Mac 短用户名", L"Mac short name"), L"alex");
        field(2, text(L"密码", L"Password"), L"• • • • • • • •");
        c.label(text(L"显示方式", L"Display"), box(344, 171, 248, 23), 13, ui.muted);
        selected(box(342, 194, 252, 36), text(L"共享原屏", L"Share Mac screen"));
        c.label(text(L"画质", L"Picture"), box(344, 234, 248, 23), 13, ui.muted);
        selected(box(342, 257, 252, 36), text(L"自动选择", L"Auto"));
        c.fill(box(342, 308, 252, 42), ui.primary, 8);
        c.center(text(L"连接到 Mac   →", L"Connect to Mac   →"), box(342, 308, 252, 42), 15, ui.primaryInk, true);
        hint(L"左 Ctrl+C / V 默认在 Mac 内复制粘贴。跨设备时点顶栏「开启文字互传」。",
             L"Left Ctrl+C / V works on the Mac. Click Share text to copy across devices.");
    }
}

} // namespace fit
