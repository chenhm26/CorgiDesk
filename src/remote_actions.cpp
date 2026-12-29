#include "window.hpp"
#include "dialog.hpp"
#include <commctrl.h>
#include <algorithm>

namespace fit {

void Window::disconnectMenu() {
    if (!viewing || readOnly || inputPaused() || !session->encrypted) return;
    auto menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, 1, tr(L"仅断开", L"Disconnect only"));
    AppendMenuW(menu, MF_STRING, 2, tr(L"请求锁屏后断开…", L"Request lock, then disconnect…"));
    AppendMenuW(menu, MF_STRING | (lockOnLeave ? MF_CHECKED : 0), 3,
                tr(L"本次断开前询问锁屏", L"Ask to lock before disconnecting"));
    switch (trackMenu(menu, DisconnectOptions)) {
    case 1: requestDisconnect(false); break;
    case 2: requestDisconnect(true); break;
    case 3: toggleLockOnLeave(); break;
    }
}

void Window::toggleLockOnLeave() {
    if (!current() || !viewing || readOnly || inputPaused()) return;
    lockOnLeave = !lockOnLeave;
    clipNotice(lockOnLeave ? tr(L"本次会话主动断开前将询问锁屏。意外断线无法锁屏",
                                L"Will ask to lock before leaving this session. A lost connection cannot lock it.") :
                             tr(L"已恢复仅断开", L"Disconnect only restored"));
}

void Window::requestDisconnect(bool lock) {
    if (!confirmClose(false) || !viewing) return;
    if (!lock || lockBeforeLeaving()) disconnect();
}

bool Window::remoteAction(bool restart) {
    if (!viewing || !current() || readOnly || inputPaused() || !session->encrypted) return false;
    resetInput();
    auto before = interruptions;
    auto live = session.get();
    const auto network = workspace.network.current();
    auto target = sessionAlias.empty() ? L"" : sessionAlias + L"\r\n";
    target += fullAddress(host) + L"\r\n" + sessionUser;
    target += std::wstring(L" · ") + modeName();
    target += tr(L"\r\n此会话的传输：", L"\r\nTransfers in this session: ");
    target += !fileQueue.empty() || pendingCopy || transferDeadline || scan ?
        tr(L"正在进行。请先等传输结束。", L"In progress. Wait for completion.") : tr(L"无", L"None");
    if (restart) target += tr(L"\r\n\r\n请先保存工作并确认有重启权限。其他会话和传输会中断，可能需要现场解锁。"
                              L"这台 Mac 上的 VPN 或中转可能要登录后才恢复，请准备备用连接。",
                              L"\r\n\r\nSave your work and check restart permission. Other sessions and transfers will stop. "
                              L"An on-site unlock may be needed. If a VPN or relay on this Mac requires sign-in, have another way to connect.");
    Dialog panel{Dialog::Sessions, chinese, restart ? tr(L"重新启动 Mac", L"Restart Mac") :
                                                    tr(L"锁定屏幕", L"Lock screen")};
    panel.cancelOnDeactivate = true;
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 401, restart ?
            tr(L"仅尝试展开苹果菜单。请在 Mac 上选择「重新启动…」并确认。", L"Open the Apple menu, then choose Restart and confirm on the Mac.") :
            tr(L"锁屏会影响正在使用这台 Mac 的人。请核对设备和账号。", L"Locking affects anyone at this Mac. Check the device and account."));
        SetDlgItemTextW(d, 402, target.c_str());
        SetDlgItemTextW(d, 405, restart ?
            tr(L"客户端无法核验重启权限或结果。若菜单未展开，请手动点苹果标志。断线后不会重发。",
               L"Permission and restart cannot be verified here. Click the Apple logo if needed. No retry on disconnect.") :
            tr(L"将发送 Control + Command + Q。断开后请在 Mac 上确认解锁需要认证。",
               L"Sends Control + Command + Q. Check locally that unlocking requires authentication after disconnecting."));
        SetDlgItemTextW(d, IDCANCEL, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(d, IDOK, restart ? tr(L"打开苹果菜单", L"Open Apple menu") : tr(L"请求锁屏", L"Request lock"));
    };
    if (panel.show(hwnd) != IDOK || !viewing || !current() || session.get() != live ||
        readOnly || inputPaused() || before != interruptions || network != workspace.network.current()) return false;
    if (restart) {
        session->openAppleMenu();
        clipNotice(tr(L"请在苹果菜单中选择「重新启动…」。断线不代表已重启",
                      L"Choose Restart in the Apple menu. A disconnect does not confirm restart."));
    } else {
        session->lockScreen();
        lockRequested = true;
        clipNotice(tr(L"已请求锁屏，请核对远程画面", L"Lock requested. Check the remote screen."));
    }
    return true;
}

bool Window::lockBeforeLeaving() {
    if (!viewing || !current() || readOnly) return false;
    const bool paused = inputPaused();
    const auto before = interruptions;
    const auto sent = session->locksSent.load();
    if (!paused && !remoteAction(false)) return false;
    const auto start = GetTickCount64();
    Dialog check{Dialog::Sessions, chinese, tr(L"尚未确认锁屏", L"Lock not confirmed")};
    check.cancelOnDeactivate = true;
    check.primaryButton = IDCANCEL;
    bool dispatched = false;
    check.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 401, paused ?
            tr(L"连接已暂停，无法请求锁屏。", L"Connection paused. Cannot request a lock.") :
            tr(L"正在发送锁屏快捷键…", L"Sending lock shortcut…"));
        auto target = fullAddress(host) + L"\r\n" + sessionUser;
        target += tr(L"\r\n\r\n请在 Mac「系统设置 → 锁屏」核对屏保启动或显示器关闭后需要密码的时间。断开后请在现场确认解锁需要认证。",
                     L"\r\n\r\nOn the Mac, check the password delay in System Settings → Lock Screen. After disconnecting, verify locally that unlocking requires authentication.");
        SetDlgItemTextW(d, 402, target.c_str());
        SetDlgItemTextW(d, 405, tr(L"Mac 未提供锁屏回执。返回查看会保留连接，仍然断开可能留下未锁定的桌面。",
                                     L"No lock receipt is available. Go back to inspect the screen. Disconnecting may leave the Mac unlocked."));
        SetDlgItemTextW(d, IDCANCEL, tr(L"返回查看", L"Go back to check"));
        SetDlgItemTextW(d, IDOK, tr(L"仍然断开", L"Disconnect anyway"));
        EnableWindow(GetDlgItem(d, IDOK), paused);
    };
    check.tick = [&](HWND d) {
        if (!viewing || paused || dispatched) return;
        dispatched = session->locksSent != sent;
        if (!dispatched && GetTickCount64() - start < 3000) return;
        SetDlgItemTextW(d, 401, dispatched ?
            tr(L"快捷键已发出，锁屏结果未确认。", L"Shortcut sent. Screen lock unconfirmed.") :
            tr(L"未确认快捷键已发出，Mac 可能未锁定。", L"Shortcut delivery unconfirmed. The Mac may be unlocked."));
        EnableWindow(GetDlgItem(d, IDOK), TRUE);
    };
    return check.show(hwnd) == IDOK && viewing && current() && !readOnly &&
           before == interruptions && !session->done();
}

void Window::wakeDevice(const Device& item) {
    if (devicePage != Nearby) cancelLookup();
    const auto network = workspace.network.current();
    auto candidates = workspace.wakeAddresses.get(network, item.address);
    auto target = fullAddress(item.address);
    if (!item.alias.empty()) target = item.alias + L"\r\n" + target;
    Device selectedDevice = item;
    Dialog panel{Dialog::Wake, chinese, tr(L"唤醒 Mac", L"Wake Mac")};
    std::unique_ptr<Lookup> probe;
    uint64_t deadline{}, next{};
    bool sent = false, ready = false, active = true, editing = false;
    auto warning = tr(L"局域网内的其他设备可见此网卡地址。需要开启「唤醒以供网络访问」并允许 IPv4 广播。跨网可能无法送达，不能保证开机。",
                      L"Devices on this LAN can see the MAC address. Requires Wake for network access and IPv4 broadcast. May not cross networks or power on a Mac.");
    auto label = [&](HWND d, const wchar_t* source) {
        std::wstring text = tr(L"网卡地址 · ", L"MAC address · ");
        SetDlgItemTextW(d, 404, (text + source).c_str());
    };
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 403, target.c_str());
        label(d, hardwareSource(candidates));
        if (candidates.size() == 1) SetDlgItemTextW(d, 402, candidates.front().value.c_str());
        SendDlgItemMessageW(d, 402, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"02:12:34:56:78:9A"));
        SetDlgItemTextW(d, 406, tr(L"选择网卡地址…", L"Choose MAC…"));
        ShowWindow(GetDlgItem(d, 406), candidates.size() > 1 ? SW_SHOWNA : SW_HIDE);
        SetDlgItemTextW(d, 407, tr(L"连接时仅查看", L"Connect in view only"));
        CheckDlgButton(d, 407, item.viewOnly ? BST_CHECKED : BST_UNCHECKED);
        ShowWindow(GetDlgItem(d, 407), SW_HIDE);
        SetDlgItemTextW(d, 401, tr(L"请核对目标。确认后仅在当前局域网广播一次。\r\n这里的修改只用于本次唤醒。",
                                   L"Check the target. Confirm to broadcast once on this LAN.\r\nEdits apply only to this request."));
        SetDlgItemTextW(d, 405, warning);
        SetDlgItemTextW(d, IDCANCEL, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(d, IDOK, tr(L"确认唤醒", L"Confirm wake"));
        editing = true;
    };
    panel.activate = [&](HWND d, bool focused) {
        active = focused;
        if (sent) return;
        // Switching to another app can help find the address. Keep the text, never a pending click.
        if (!active) SendDlgItemMessageW(d, IDOK, WM_CANCELMODE, 0, 0);
        EnableWindow(GetDlgItem(d, IDOK), active);
        if (active) SetFocus(GetDlgItem(d, IDCANCEL));
    };
    auto changed = [&](HWND d) {
        if (network && network == workspace.network.current()) return false;
        workspace.wakeAddresses.changed(workspace.network.current());
        error = tr(L"无法确认原网络，请重新检查。", L"Network changed or unavailable. Check again.");
        EndDialog(d, IDCANCEL);
        return true;
    };
    auto start = [&](HWND d) {
        deadline = GetTickCount64() + 30000;
        next = 0;
        SetDlgItemTextW(d, 401, tr(L"已发送一次唤醒请求，正在检查共享端口（最多 30 秒）…",
                                   L"Wake request sent once. Checking the port for up to 30 seconds…"));
        SetDlgItemTextW(d, 405, tr(L"端口可达不代表设备身份已核验。关闭后停止检查，不会自动登录。",
                                   L"An open port does not verify identity. Closing stops checks. No automatic login."));
        SetDlgItemTextW(d, IDCANCEL, tr(L"关闭", L"Close"));
        SetDlgItemTextW(d, IDOK, tr(L"重新检查", L"Check again"));
        SetFocus(GetDlgItem(d, IDCANCEL));
        EnableWindow(GetDlgItem(d, IDOK), FALSE);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (id == 402 && event == EN_CHANGE && editing && !sent) {
            label(d, tr(L"仅本次修改", L"This request only"));
            panel.invalidPath = false;
            SetDlgItemTextW(d, 405, warning);
            return true;
        }
        if (id == 406 && !sent) {
            auto value = chooseHardware(d, 406, candidates);
            if (changed(d) || value.empty()) return true;
            SetDlgItemTextW(d, 402, value.c_str());
            return true;
        }
        if (id != IDOK || event != BN_CLICKED) return false;
        if (!active || GetActiveWindow() != d || !selected || !IsWindowVisible(d) || deadline || changed(d)) return true;
        if (ready) {
            selectedDevice.viewOnly = IsDlgButtonChecked(d, 407) == BST_CHECKED;
            return false;
        }
        if (!sent) {
            auto hardware = normalizeHardware(getText(GetDlgItem(d, 402)));
            auto packet = wakePacket(hardware);
            if (!packet) {
                panel.invalidPath = true;
                SetDlgItemTextW(d, 405, tr(L"请输入有效的单播网卡地址，例如 02:12:34:56:78:9A 或 02123456789A。",
                                           L"Enter a unicast MAC such as 02:12:34:56:78:9A or 02123456789A."));
                SetFocus(GetDlgItem(d, 402));
                return true;
            }
            if (!sendWakePacket(*packet)) {
                panel.invalidPath = true;
                SetDlgItemTextW(d, 405, tr(L"未能发送，请检查当前网络。", L"Could not broadcast. Check the network."));
                return true;
            }
            sent = true;
            SetDlgItemTextW(d, 402, hardware.c_str());
            SendDlgItemMessageW(d, 402, EM_SETREADONLY, TRUE, 0);
            ShowWindow(GetDlgItem(d, 406), SW_HIDE);
            label(d, tr(L"已发送", L"Sent"));
            panel.invalidPath = false;
        }
        start(d);
        return true;
    };
    panel.tick = [&](HWND d) {
        if (changed(d) || !deadline) return;
        auto now = GetTickCount64();
        if (probe) {
            auto state = probe->results;
            std::lock_guard lock(state->mutex);
            if (state->done) {
                ready = !state->checks.empty() && state->checks.front().reachable;
                probe.reset();
                next = now + 2000;
            }
        }
        if (ready || now >= deadline) {
            probe.reset();
            deadline = 0;
            checkNetwork = network;
            std::erase_if(checks, [&](auto& check) { return History::same(check.address, item.address); });
            checks.push_back({item.address, ready, std::time(nullptr)});
            SetDlgItemTextW(d, 401, ready ? tr(L"端口可达，Mac 可能再次睡眠。请核对后尽快连接。",
                L"Reachable. Connect soon. The Mac may sleep again.") :
                tr(L"30 秒内未确认可达。重新检查只会检查端口，不会再次广播。",
                   L"No response in 30 seconds. Check again tests the port without another broadcast."));
            if (ready) {
                SetDlgItemTextW(d, IDOK, tr(L"连接…", L"Connect…"));
                ShowWindow(GetDlgItem(d, 407), SW_SHOWNA);
            }
            EnableWindow(GetDlgItem(d, IDOK), TRUE);
        } else if (!probe && now >= next) {
            probe = std::make_unique<Lookup>();
            probe->check({item.address});
        }
    };
    auto result = panel.show(hwnd);
    if (result == IDOK && ready && network == workspace.network.current()) selectDevice(selectedDevice);
    if (result == -1) error = tr(L"无法打开唤醒窗口。", L"Cannot open wake dialog.");
    redraw();
}

} // namespace fit
