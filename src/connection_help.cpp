#include "window.hpp"
#include "dialog.hpp"

#include <algorithm>
#include <thread>

namespace fit {
namespace {

std::wstring dimensions(Point size) {
    return std::to_wstring(size.x) + L" × " + std::to_wstring(size.y);
}

} // namespace

void Window::departureCheck() {
    if (viewing) resetInput();
    const auto target = fullAddress(viewing ? host : devicePage ? L"" : getText(address));
    const auto endpoint = parseEndpoint(target);
    const auto network = workspace.network.current();
    auto* initial = session.get();
    const bool live = viewing;
    if (target.empty() || !History::same(departure.target, target) || departure.network != network)
        departure = {target, network};
    auto changed = [&] {
        if (network != workspace.network.current() || session.get() != initial || viewing != live) return true;
        return !live && !devicePage && !target.empty() && !History::same(target, fullAddress(getText(address)));
    };
    std::atomic<ScreenCheck> result{ScreenCheck::Pending};
    std::jthread worker;
    Dialog panel{Dialog::Departure, chinese, tr(L"出门前检查", L"Before leaving")};
    auto updateCount = [&](HWND d) {
        auto count = std::ranges::count(departure.confirmed, true);
        auto label = tr(L"我已实际确认   ", L"Manually confirmed   ") + std::to_wstring(count) + L" / 4";
        SetDlgItemTextW(d, 404, label.c_str());
        EnableWindow(GetDlgItem(d, 1205), count != 0);
    };
    panel.initialize = [&](HWND d) {
        const wchar_t* items[]{
            tr(L"换到外部网络后，我能通过可信网络或 VPN 连回这台 Mac", L"I reconnected from another network using a trusted route or VPN."),
            tr(L"我已在现场确认断开后解锁需要认证，并从 Windows 重新登录", L"I verified that unlocking after disconnect needs authentication and reconnected."),
            tr(L"睡眠后能唤醒并重连，或已确认 Mac 不会自动睡眠", L"I tested wake and reconnect, or verified the Mac stays awake."),
            tr(L"我已核对重启后的网络、磁盘解锁和备用入口", L"I checked startup networking, disk unlock and backup access.")
        };
        SetDlgItemTextW(d, 401, target.empty() ? tr(L"请先选择设备或填写 Mac 地址", L"Choose a Mac or enter its address first") : target.c_str());
        std::wstring state;
        if (live) {
            state = inputPaused() ? tr(L"连接暂停。请等画面恢复后重新检查。", L"Connection paused. Check again after video resumes.") :
                tr(L"本次已收到桌面画面   ", L"Desktop received this session   ") + dimensions(canvas.desktopSize());
            state += tr(L"\r\n当前连接无法证明外网、唤醒或重启后仍能连接。",
                        L"\r\nThis connection does not verify access from outside, after sleep or after restart.");
        } else {
            state = tr(L"服务尚未测试。只检查屏幕共享响应，不发送账号和密码。响应成功也不能核验 Mac 身份或登录权限。",
                       L"Service not tested. This checks Screen Sharing without sending credentials. A response cannot verify identity or login access.");
        }
        state += tcpVirtual ?
            tr(L"\r\n虚拟屏幕使用兼容 TCP 时无声音，实体屏可能暂时黑屏。", L"\r\nCompatible TCP has no audio and may blank the Mac screen.") :
            highPerformance ?
            tr(L"\r\n高性能需要双向 UDP，默认静音，实体屏可能暂时黑屏。",
               L"\r\nHigh Performance requires two-way UDP, starts muted and may blank the Mac display.") :
            tr(L"\r\n共享原屏无声音。可使用 Windows 输入法。",
               L"\r\nScreen sharing has no audio. Windows IME is available.");
        SetDlgItemTextW(d, 402, state.c_str());
        for (int i = 0; i < 4; ++i) {
            SetDlgItemTextW(d, 1201 + i, items[i]);
            CheckDlgButton(d, 1201 + i, departure.confirmed[i] ? BST_CHECKED : BST_UNCHECKED);
            EnableWindow(GetDlgItem(d, 1201 + i), endpoint.has_value());
        }
        SetDlgItemTextW(d, 405, tr(L"勾选仅本次运行的当前标签有效。换目标或网络后需重查。\r\n若 FileVault 需要先解锁，请安排现场协助或备用入口。检查不会锁屏、唤醒或重启。",
            L"Checks stay in this tab until exit, a new target or a network change.\r\nPlan backup access if FileVault needs unlocking. This panel never locks, wakes or restarts the Mac."));
        SetDlgItemTextW(d, 1205, tr(L"清空勾选", L"Clear checks"));
        SetDlgItemTextW(d, 1206, live ? tr(L"连接详情", L"Connection details") : tr(L"测试屏幕共享", L"Test Screen Sharing"));
        EnableWindow(GetDlgItem(d, 1206), live || (endpoint && !session));
        SetDlgItemTextW(d, IDOK, tr(L"关闭", L"Close"));
        updateCount(d);
    };
    panel.tick = [&](HWND d) {
        if (changed()) {
            EndDialog(d, IDCANCEL);
            return;
        }
        auto status = result.load();
        if (!worker.joinable() || status == ScreenCheck::Pending) return;
        worker.join();
        if (status == ScreenCheck::Ready)
            SetDlgItemTextW(d, 402, tr(L"收到 Mac 屏幕共享响应。\r\n没有发送账号或密码，也未验证 Mac 身份、登录权限或高性能的 UDP 连接。请从出门后要用的网络实际重连一次。",
                L"Mac Screen Sharing responded.\r\nNo credentials sent. Identity, login access and High Performance UDP were not checked. Try reconnecting from the network you plan to use."));
        else showCheck(d, {}, status);
        SetDlgItemTextW(d, 1206, tr(L"重新测试", L"Test again"));
        EnableWindow(GetDlgItem(d, 1206), TRUE);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED || id < 1201 || id > 1206) return false;
        if (changed() || !endpoint) return true;
        if (id == 1206) {
            if (live) EndDialog(d, 1206);
            else if (!session && !worker.joinable()) {
                result = ScreenCheck::Pending;
                showCheck(d, {}, ScreenCheck::Pending);
                EnableWindow(GetDlgItem(d, 1206), FALSE);
                try {
                    worker = std::jthread([&result, peer = *endpoint](std::stop_token stop) {
                        result = checkScreenSharing(peer, stop);
                    });
                } catch (const std::system_error&) {
                    showCheck(d, {}, ScreenCheck::Error);
                    EnableWindow(GetDlgItem(d, 1206), TRUE);
                }
            }
            return true;
        }
        for (int i = 0; i < 4; ++i) {
            if (id == 1205) CheckDlgButton(d, 1201 + i, BST_UNCHECKED);
            departure.confirmed[i] = IsDlgButtonChecked(d, 1201 + i) == BST_CHECKED;
        }
        updateCount(d);
        return true;
    };
    auto choice = panel.show(hwnd);
    if (changed()) departure = {};
    else if (choice == 1206 && viewing) showDiagnostics();
    else if (choice == -1) {
        auto problem = tr(L"无法打开出门前检查。", L"Could not open the checklist.");
        if (live) clipNotice(problem);
        else { error = problem; redraw(); }
    }
}

void Window::troubleshoot() {
    if (viewing) resetInput();
    const bool live = viewing;
    auto* initial = session.get();
    const auto target = !live && !devicePage ? History::normalize(getText(address)) : L"";
    bool input = false, released = false;
    uint64_t requested{}, received{}, drawn{};
    auto valid = [&] { return viewing == live && initial == session.get() && selected; };
    Dialog panel{Dialog::Troubleshoot, chinese, tr(L"黑屏或无法操作", L"Blank screen or no control")};
    auto update = [&](HWND d) {
        if (!valid()) {
            EndDialog(d, IDCANCEL);
            return;
        }
        const wchar_t* heading;
        const wchar_t* action;
        const wchar_t* tip;
        std::wstring details;
        bool enabled = true;
        if (!live) {
            heading = lastReport ? tr(L"上次连接已结束", L"Last connection ended") :
                                   tr(L"当前未连接 Mac", L"Not connected to a Mac");
            if (lastReport)
                details = std::wstring(explain(lastReport->failure, lastReport->progress.phase)) + L"\r\n\r\n";
            details += input ?
                tr(L"连接前检查「只读」。只读时无法发送按键、移动鼠标或使用共享。\r\n\r\n连接后在会话设置里检查控制权限。需要 Command 时用映射后的左 Ctrl，终端中断用右 Ctrl+C。",
                   L"Check View only before connecting. It blocks remote input and sharing.\r\n\r\nIn Session settings, check control access. Use mapped Left Ctrl for Command and Right Ctrl+C to interrupt a terminal.") :
                tr(L"先测试 Mac 屏幕共享。如果服务无响应，核对地址、网络和睡眠状态。服务正常仍可能缺少登录权限。\r\n\r\n高性能还需要双向 UDP。若只转发 TCP，请选共享原屏或虚拟屏幕的兼容 TCP。",
                   L"Test Mac Screen Sharing first. If it does not respond, check the address, network and sleep state. A response does not confirm login access.\r\n\r\nHigh Performance also needs two-way UDP. For TCP-only links, choose Share Mac screen or Compatible TCP.");
            action = tr(L"测试屏幕共享", L"Test Screen Sharing");
            enabled = !session && !target.empty();
            tip = enabled ? tr(L"只检查服务响应，不发送账号或密码。", L"The service test sends no credentials.") :
                            tr(L"请先进入连接页，填写要检查的 Mac 地址。", L"Enter the Mac address on the connection form first.");
        } else if (input) {
            heading = readOnly ? tr(L"此会话为只读", L"View only is on") :
                inputPaused() ? tr(L"等待连接恢复，键鼠已暂停", L"Input paused until the connection recovers") :
                                tr(L"允许控制，请检查焦点和按键", L"Control enabled. Check focus and stuck keys.");
            details = readOnly ?
                tr(L"只读会阻止键盘、鼠标和剪贴板共享。确认有操作权限后，再到「会话设置」手动关闭只读。恢复控制不会自动开启共享。",
                   L"View only blocks the keyboard, mouse and clipboard sharing. If authorized, turn it off in Session settings. Restoring control leaves sharing off.") :
                tr(L"关闭此窗口，把焦点切回 Mac 桌面，再试一次。若点一下就多选，先释放按键和鼠标。\r\n\r\n左 Ctrl  ",
                   L"Close this window and return focus to the Mac desktop. If one click selects several items, release keys and mouse buttons first.\r\n\r\nLeft Ctrl  ");
            if (!readOnly) {
                details += macKeys ? L"→ Command" : L"→ Control";
                details += tr(L"    右 Ctrl → Control\r\n输入法   ", L"    Right Ctrl → Control\r\nInput method   ");
                details += windowsIme ? L"Windows" : L"Mac";
                details += tr(L"\r\n可在「快捷键 → 试按预览」检查按键。", L"\r\nCheck combinations in Shortcuts → Preview.");
            }
            action = readOnly ? tr(L"查看会话设置", L"View session settings") :
                                tr(L"释放按键和鼠标", L"Release keys and mouse");
            enabled = !inputPaused() && session->encrypted;
            tip = released ? tr(L"已请求释放。请松开本机按键，再回桌面操作。", L"Release requested. Let go of the local keys before resuming.") :
                tr(L"检查窗口打开期间，不会把你的键盘和鼠标操作发送给 Mac。", L"Your keyboard and mouse stay local while this window is open.");
        } else {
            auto codec = currentCodec();
            auto now = GetTickCount64();
            bool arrived = requested && session->updates.load() > received;
            bool painted = arrived && renderedFrames > drawn;
            bool waiting = requested && now - requested < 5000 && !painted;
            heading = inputPaused() ? tr(L"连接暂停，等待新画面", L"Connection paused. Waiting for a new picture.") :
                !requested ? tr(L"先暂停操作，刷新一次画面", L"Pause input and request a fresh picture") :
                painted ? tr(L"已收到新画面，Windows 已重绘", L"New picture received and redrawn") :
                arrived ? tr(L"收到新画面，等待 Windows 重绘", L"Picture received. Waiting for Windows to redraw.") :
                waiting ? tr(L"已请求刷新，正在等待新画面", L"Waiting for a fresh picture") :
                          tr(L"刷新后尚未收到新画面", L"No new picture since refresh");
            details = std::wstring(modeName()) + L"   ";
            details += dimensions(canvas.desktopSize()) + L"    " + codec.label(chinese) + L"\r\n";
            if (!highPerformance) details += tr(L"此模式不传输声音。", L"This mode has no audio.");
            else switch (codec.audioState()) {
            case AudioState::Muted:
                details += tr(L"已静音，可在会话设置中播放声音。", L"Audio muted. Enable it in Session settings.");
                break;
            case AudioState::OutputError:
                details += tr(L"已收到 Mac 声音。请在 Windows 中选择扬声器或耳机，软件会自动重试播放。",
                              L"Mac audio received. Select a speaker or headphones in Windows. Playback will retry automatically.");
                break;
            case AudioState::Unavailable:
                details += tr(L"暂时收不到声音，请检查连接和 WebView2。", L"Audio unavailable. Check the connection and WebView2.");
                break;
            case AudioState::Waiting:
                details += tr(L"正在等待 Mac 音频。", L"Waiting for Mac audio.");
                break;
            case AudioState::Playing:
                details += tr(L"已收到音频。请回到桌面核对实际声音。", L"Audio received. Return to the desktop to check playback.");
                break;
            }
            details += L"\r\n\r\n";
            if (painted)
                details += tr(L"若仍黑屏，请检查 Mac 锁屏状态。共享原屏时可尝试切换显示器。收到画面不能证明画面内容正常。",
                              L"If still blank, check the Mac lock screen. When sharing the Mac screen, try another display. A redraw does not verify the content.");
            else if (arrived)
                details += tr(L"画面已到达客户端。关闭检查并调整窗口大小，若仍无变化，请查看连接详情与 Windows 显示设置。",
                              L"The client received a picture. Close this check and resize the window. If unchanged, review Connection details and Windows display settings.");
            else if (requested && !waiting)
                details += highPerformance ?
                    tr(L"检查双向 UDP 路径。必要时断开，手动选择兼容 TCP 或共享原屏再连接。",
                       L"Check UDP in both directions. If needed, reconnect with Compatible TCP or Share Mac screen.") :
                    tr(L"检查网络和 Mac 睡眠状态。静止桌面也可能长时间没有更新，请先核对现场状态。",
                       L"Check the network and Mac sleep state. A static desktop can also go without updates. Verify the Mac locally if possible.");
            else
                details += tr(L"点击「刷新画面」后会检查两件事。客户端有没有收到新的画面，以及 Windows 有没有重新绘制它。不会自动重连。",
                              L"Refresh checks whether a new picture reaches the client and whether Windows redraws it. No automatic reconnect.");
            action = tr(L"刷新画面", L"Refresh screen");
            enabled = !inputPaused() && !waiting;
            tip = tr(L"画面恢复前请勿盲点。此检查不会读取屏幕内容或更改控制权限。",
                     L"Avoid clicking blindly. This check does not inspect pixels or change control access.");
        }
        auto put = [&](int id, const std::wstring& value) {
            if (getText(GetDlgItem(d, id)) != value) SetDlgItemTextW(d, id, value.c_str());
        };
        put(401, heading);
        put(402, details);
        put(405, tip);
        put(1213, action);
        EnableWindow(GetDlgItem(d, 1213), enabled);
        EnableWindow(GetDlgItem(d, 1214), live || lastReport.has_value());
    };
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 1211, tr(L"黑屏或画面卡住", L"Blank or frozen screen"));
        SetDlgItemTextW(d, 1212, tr(L"能看到但无法操作", L"Can see but cannot control"));
        SetDlgItemTextW(d, 1214, tr(L"连接详情", L"Connection details"));
        SetDlgItemTextW(d, IDOK, tr(L"关闭", L"Close"));
        panel.selectedButton = 1211;
        update(d);
    };
    panel.tick = update;
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED || id < 1211 || id > 1214) return false;
        if (!valid() || !IsWindowEnabled(GetDlgItem(d, id))) return true;
        if (id == 1211 || id == 1212) {
            input = id == 1212;
            panel.selectedButton = id;
            InvalidateRect(GetDlgItem(d, 1211), nullptr, TRUE);
            InvalidateRect(GetDlgItem(d, 1212), nullptr, TRUE);
        } else if (id == 1214 || !live || (input && readOnly)) {
            EndDialog(d, id);
            return true;
        } else if (!inputPaused() && GetActiveWindow() == d) {
            if (input && session->encrypted) {
                session->release(true);
                released = true;
            } else if (!input) {
                received = session->updates.load();
                drawn = renderedFrames;
                requested = GetTickCount64();
                session->refresh();
            }
        }
        update(d);
        return true;
    };
    auto choice = panel.show(hwnd);
    if (!valid()) return;
    if (choice == 1214) showDiagnostics();
    else if (choice == 1213 && live && readOnly) {
        setSidebar(true);
        sideFocus = ViewOnly;
        redraw();
    } else if (choice == 1213 && !live && !session && !target.empty() &&
               History::same(target, History::normalize(getText(address)))) testConnection();
    else if (choice == -1) {
        auto problem = tr(L"无法打开排查窗口。", L"Could not open troubleshooting.");
        if (live) clipNotice(problem);
        else { error = problem; redraw(); }
    }
}

} // namespace fit
