#include "window.hpp"
#include "dialog.hpp"
#include "private_file.hpp"

#include <dpapi.h>
#include <algorithm>

namespace fit {

void Window::PendingPassword::clear() {
    SecureZeroMemory(bytes.data(), bytes.size());
    size = 0;
}

// Keep the opt-in copy protected until the first encrypted desktop frame.
// Never put it back in an EDIT control, including after a canceled login.
bool Window::PendingPassword::protect(std::string_view pass) {
    clear();
    if (pass.empty() || pass.size() >= bytes.size()) return false;
    std::copy(pass.begin(), pass.end(), bytes.begin());
    if (!CryptProtectMemory(bytes.data(), DWORD(bytes.size()), CRYPTPROTECTMEMORY_SAME_PROCESS)) {
        clear();
        return false;
    }
    size = pass.size();
    return true;
}

void Window::resetLogin() {
    loginChoice.reset();
    rememberPassword = false;
    if (useSaved) {
        useSaved = false;
        layoutFields();
    }
}

void Window::selectLogin() {
    resetLogin();
    loginChoice = devices.login(getText(address), getText(username));
    useSaved = loginChoice && loginChoice->saved() && !GetWindowTextLengthW(password);
    if (useSaved) {
        showPassword(false);
        layoutFields();
    }
}

bool Window::confirmPassword(const Device& item) {
    Dialog panel{Dialog::Target, chinese, tr(L"在这台电脑上记住密码？", L"Remember password on this PC?")};
    panel.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 401, tr(L"请核对 Mac 和账号。屏幕共享无法验证 Mac 身份，只在可信网络使用。",
            L"Check the Mac and account. Screen Sharing cannot verify the Mac. Use only on a trusted network."));
        auto details = fullAddress(item.address) + L"\r\n" + item.username + L"\r\n\r\n" +
            tr(L"现在保存设备和用户名。进入加密桌面后，密码会存入 Windows 凭据管理器。\r\n\r\n"
               L"下次选中这台 Mac，点「连接」即可登录。\r\n共用此 Windows 账号的人也能使用这个密码。",
               L"The device and username will be saved now. The password goes to Windows Credential Manager only after the encrypted desktop opens.\r\n\r\n"
               L"Select this Mac and click Connect to use it again.\r\nAnyone sharing this Windows account can use this password.");
        SetDlgItemTextW(dialog, 402, details.c_str());
        SetDlgItemTextW(dialog, 405, tr(L"更换网络或目标时请重新核对。可随时在密码下方选择「移除密码」。",
            L"Recheck after network or device changes. Choose Remove password at any time."));
        SetDlgItemTextW(dialog, IDCANCEL, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(dialog, IDOK, tr(L"同意并记住", L"Remember"));
    };
    auto result = panel.show(hwnd);
    if (result == -1) error = tr(L"无法打开确认窗口。", L"Could not open confirmation.");
    return result == IDOK;
}

void Window::passwordAction(Id id) {
    if (session || historyOpen || devicePage || history.needsUpgrade()) return;
    if (id == ChangePassword) {
        useSaved = rememberPassword = false;
        clearPassword();
        layoutFields();
        SetFocus(password);
    } else if (id == RemovePassword && loginChoice) {
        auto key = *loginChoice;
        if (!confirmDelete(tr(L"移除密码", L"Remove password"),
            fullAddress(key.address) + L"\r\n" + key.username + L"\r\n" +
            tr(L"设备和用户名会保留。", L"The device and username will remain."),
            tr(L"移除密码", L"Remove"))) return;
        bool removed = devices.forgetPassword(key);
        for (auto& w : workspace.windows) {
            if (!w->hwnd || w->session || w->loginChoice != key) continue;
            w->resetLogin();
            w->redraw();
        }
        if (!removed) {
            loginChoice = devices.login(key.address, key.username);
            error = tr(L"密码移除未确认。请重新选择设备再试，或检查 Windows 凭据管理器。",
                       L"Removal unconfirmed. Reselect the device or check Windows Credential Manager.");
        }
        SetFocus(password);
    } else if (id == RememberPassword && !useSaved) {
        if (rememberPassword) {
            rememberPassword = false;
            if (loginChoice && loginChoice->revision.empty()) loginChoice.reset();
            return redraw();
        }
        auto item = formDevice();
        if (item.address.empty() || item.username.empty() || !validUsername(item.username)) {
            error = tr(L"请先填好 Mac 地址和短用户名。", L"Enter the Mac address and short name first.");
            SetFocus(item.address.empty() ? address : username);
            return redraw();
        }
        auto network = workspace.network.current();
        if (!network || !devices.load()) {
            error = tr(L"无法读取网络或设备资料，请稍后再试。", L"Network or device data unavailable. Try again.");
            return redraw();
        }
        auto saved = devices.find(item.address);
        if (saved && !saved->username.empty() && saved->username != item.username) {
            error = tr(L"此设备已保存其他账号。请在「编辑设备」中更改用户名。",
                       L"A different account is saved. Change it in Edit device.");
            return redraw();
        }
        bool exists = saved != nullptr, addAccount = saved && saved->username.empty();
        if (saved) {
            auto account = item.username;
            item = *saved;
            item.username = account;
        }
        auto previous = devices.login(item.address, item.username);
        if (previous && previous != loginChoice) {
            error = tr(L"已有保存的密码。请在「我的 Mac」重新选择此设备后更新。",
                       L"Password already saved. Reselect this device in My Macs to update it.");
            return redraw();
        }
        if (!confirmPassword(item)) return redraw();
        if (network != workspace.network.current() || !History::same(History::normalize(getText(address)), item.address) ||
            getText(username) != item.username) {
            error = tr(L"目标或网络已变化，请重新核对。", L"Target or network changed. Check again.");
            return redraw();
        }
        if ((!exists && !devices.save(item)) || (addAccount && !devices.setLoginAccount(item.address, item.username))) {
            error = tr(L"未能保存设备和账号，请重新选择设备。", L"Could not save the account. Reselect the device.");
            return redraw();
        }
        auto prepared = devices.login(item.address, item.username, true);
        if (!prepared || ((previous || !prepared->revision.empty()) && prepared != previous)) {
            error = tr(L"未能准备密码保存，请重新选择设备。", L"Could not prepare storage. Reselect the device.");
            return redraw();
        }
        loginChoice = prepared;
        loginNetwork = network;
        rememberPassword = true;
        refreshSavedData();
        if (!GetWindowTextLengthW(password)) SetFocus(password);
    }
    redraw();
}

void Window::finishPassword() {
    if (!rememberPassword) return;
    rememberPassword = false;
    auto peer = session->addresses();
    bool ok = false;
    if (loginChoice && session->encrypted && peer && pendingPassword.size && loginNetwork &&
        loginNetwork == workspace.network.current()) {
        auto route = passwordRoute(*peer);
        auto& bytes = pendingPassword.bytes;
        if (!route.empty() && loginNetwork == workspace.network.current() &&
            CryptUnprotectMemory(bytes.data(), DWORD(bytes.size()), CRYPTPROTECTMEMORY_SAME_PROCESS)) {
            ok = devices.savePassword(*loginChoice, route, std::string_view(bytes.data(), pendingPassword.size));
        }
    }
    pendingPassword.clear();
    if (ok) {
        loginChoice = devices.login(host, sessionUser);
        useSaved = loginChoice && loginChoice->saved();
        clipNotice(tr(L"密码已保存到本机", L"Password saved on this PC"));
    } else {
        clipNotice(tr(L"已连接，密码未保存。请检查网络和 Windows 凭据管理器。",
                      L"Connected. Password not saved. Check the network and Credential Manager."));
    }
}

} // namespace fit
