#include "window.hpp"
#include "dialog.hpp"

#include <algorithm>

namespace fit {
using update::Center;

namespace {

// The release template starts with a row of archive links. These are inert
// text in the viewer. Keep link labels in prose and drop only the download row.
std::wstring releaseLine(std::wstring_view line) {
    std::wstring result;
    bool download = false, prose = false;
    while (!line.empty()) {
        if (line.starts_with(L"**")) {
            line.remove_prefix(2);
            continue;
        }
        if (line.front() == L'[') {
            const auto link = line.find(L"](");
            const auto end = link == line.npos ? line.npos : line.find(L')', link + 2);
            if (end != line.npos) {
                auto target = line.substr(link + 2, end - link - 2);
                download |= target.starts_with(L"https://github.com/chenhm26/CorgiDesk/releases/download/");
                result += line.substr(1, link - 1);
                if (target.ends_with(L".md") && target.find(L'/') == target.npos)
                    result += L" (" + std::wstring(target) + L")";
                line.remove_prefix(end + 1);
                continue;
            }
        }
        const auto ch = line.front();
        line.remove_prefix(1);
        if (ch == L'`') continue;
        if (ch != L' ' && ch != L'·' && ch != L'|') prose = true;
        result += ch;
    }
    return download && !prose ? std::wstring{} : result;
}

} // namespace

std::wstring update::releaseText(std::wstring_view markdown, bool englishFirst) {
    std::wstring result;
    size_t english = std::wstring::npos;
    bool chineseHeading = false;
    while (!markdown.empty()) {
        auto newline = markdown.find(L'\n');
        auto line = markdown.substr(0, newline);
        markdown.remove_prefix(line.size() + (newline != markdown.npos));
        if (line.ends_with(L'\r')) line.remove_suffix(1);
        if (line.empty() || line.starts_with(L"```")) continue;
        // Keep both sections of bilingual GitHub notes, with the UI language first.
        if (englishFirst && line.starts_with(L"## ")) {
            if (std::ranges::any_of(line, [](wchar_t ch) { return ch >= 0x4e00 && ch <= 0x9fff; }))
                chineseHeading = true;
            else if (chineseHeading && english == std::wstring::npos) english = result.size();
        }
        if (line.starts_with(L'#')) {
            while (line.starts_with(L'#')) line.remove_prefix(1);
            if (line.starts_with(L' ')) line.remove_prefix(1);
        }
        auto text = releaseLine(line);
        if (!text.empty()) result += text + L"\r\n";
    }
    if (english != std::wstring::npos) result = result.substr(english) + L"\r\n" + result.substr(0, english);
    return result;
}

const wchar_t* update::problem(update::Error reason, bool chinese) {
    auto tr = [chinese](const wchar_t* zh, const wchar_t* en) { return chinese ? zh : en; };
    switch (reason) {
    case update::Error::Network:
        return tr(L"未能完成下载。请检查网络或稍后重试。局域网连接仍可使用。",
                  L"Download interrupted. Check the network or try later. LAN connections still work.");
    case update::Error::Signature:
        return tr(L"无法核验发布者签名。已停止更新，原版保留。请核对系统日期和下载验证说明。",
                  L"Publisher signature could not be verified. Original kept. Check the clock and verification guide.");
    case update::Error::Checksum:
        return tr(L"下载不完整或文件校验失败。原版保留，请重新检查更新。",
                  L"Incomplete download or checksum mismatch. Original kept. Check again.");
    case update::Error::Invalid: case update::Error::Version:
        return tr(L"发行信息、版本或文件格式异常，已停止更新。原版保留。",
                  L"Invalid release, version or file format. Update stopped. Original kept.");
    case update::Error::Busy:
        return tr(L"原版仍在使用，已保留。请关闭其他 CorgiDesk 实例后重试。",
                  L"The original is still in use. Close other instances of CorgiDesk and retry.");
    default:
        return tr(L"未能写入更新。原版保留。请检查目录写入权限、同名备份和 NTFS 支持，或手动下载。",
                  L"Update not written. Original kept. Check folder access, existing backup and NTFS support, or download manually.");
    }
}

void Window::watchUpdates() {
    for (auto& w : workspace.windows) {
        if (!w->hwnd) continue;
        if (workspace.updates.busy()) SetTimer(w->hwnd, updateTimer, 500, nullptr);
        else if (workspace.updates.snoozed()) SetTimer(w->hwnd, updateTimer, 60000, nullptr);
        else KillTimer(w->hwnd, updateTimer);
        w->redraw();
    }
}

bool Window::canUpdateNow() const {
    for (auto& w : workspace.windows) {
        if (!w->hwnd) continue;
        if (w.get() != this || w->session || w->activeBatch || !w->fileQueue.empty() ||
            w->pendingCopy || w->transferDeadline || w->scan || w->pendingReview) return false;
    }
    return std::ranges::none_of(workspace.transfers, [](auto& batch) { return batch->busy; });
}

void Window::showUpdates() {
    auto& u = workspace.updates;
    if (u.open) {
        auto text = tr(L"请先关闭其他窗口中的更新面板。", L"Close the update panel in the other window first.");
        if (viewing) clipNotice(text);
        else error = text;
        return redraw();
    }
    if (viewing) resetInput();
    u.open = true;
    bool now = false, preferenceError = false;
    int previous = -1;
    Dialog panel{Dialog::Updates, chinese, tr(L"版本更新", L"Software updates")};
    auto render = [&](HWND d) {
        bool safe = canUpdateNow();
        int state = int(u.step) * 2 + int(safe);
        if (state == previous) return;
        previous = state;
        const bool offer = u.step == Center::Offer, ready = u.step == Center::Ready;
        auto put = [&](int id, const auto& text) { SetDlgItemTextW(d, id, std::wstring(text).c_str()); };
        std::wstring title = tr(L"当前版本  v", L"Current version  v");
        title += CORGIDESK_VERSION;
        title += std::wstring_view(CORGIDESK_VERSION).find(L"-beta.") != std::wstring_view::npos ?
            tr(L"  ·  预览版", L"  ·  Preview") : tr(L"  ·  稳定版", L"  ·  Stable");
        std::wstring body = tr(
            L"检查时会访问 GitHub 的 CorgiDesk 公开发行列表。GitHub 可见你的网络地址。请求不含 Mac 地址、账号、历史或使用记录。\r\n\r\n"
            L"默认手动检查。自动检查在下次启动时生效。自动安装仅在全部退出后执行。稳定版只推荐稳定更新。",
            L"A check contacts GitHub for CorgiDesk releases. GitHub sees your IP. No Mac addresses, accounts, history or usage records are sent.\r\n\r\n"
            L"Checks are manual by default. Automatic checks start on the next launch. Installation waits for exit. Stable builds only offer stable releases.");
        auto hint = tr(L"更新仅替换 EXE，保留上版备份、设备和偏好。旧版可能无法识别新设置。",
                       L"Updates replace only the EXE. The old app, devices and preferences are kept. Older apps may not read new settings.");
        if (offer || ready || u.step == Center::Downloading) {
            title = (ready ? tr(L"已验证，退出后更新至 v", L"Verified. Update on exit to v") :
                     offer ? tr(L"发现新版本 v", L"Available version v") :
                             tr(L"正在下载并核验 v", L"Downloading and verifying v")) + u.release.version;
            body = tr(L"当前版本  v", L"Current version  v");
            body += CORGIDESK_VERSION;
            body += tr(L"  ·  仅适用于 Windows x64。仅替换 EXE，保留备份。旧版可能无法读取新增设置。\r\n\r\n发行说明（GitHub）\r\n",
                       L"  ·  Windows x64 only. Replaces the EXE and keeps a backup. Older versions may not read new settings.\r\n\r\nRelease notes (GitHub)\r\n");
            auto notes = update::releaseText(u.release.notes, !chinese);
            body += notes.empty() ? tr(L"未提供更新记录。", L"No notes provided.") : notes;
            hint = tr(L"现在更新会退出程序。选择退出后更新，可先下载并继续工作。",
                      L"Update now closes the app. Update on exit downloads in the background so you can keep working.");
            if (!safe) hint = tr(L"还有会话、任务或其他窗口。请先完成工作，再自行退出全部窗口。更新不会断开连接。",
                                 L"Finish work and close all windows when ready. The updater will not end sessions or cancel transfers.");
            else if (ready) hint = tr(L"下次启动使用新版。回退时请关闭程序，改回同目录的 .previous-v…exe 备份。",
                                      L"The next launch uses the update. To roll back, close the app and restore the .previous-v…exe backup.");
        } else if (u.step == Center::Checking) hint = tr(L"正在检查 GitHub 公开发行版…", L"Checking GitHub releases…");
        else if (u.step == Center::Current) hint = tr(L"当前渠道没有更新版本。", L"No newer release on this channel.");
        else if (u.step == Center::Failed) hint = update::problem(u.error, chinese);
        else if (u.step == Center::Cancelling) hint = tr(L"正在取消…", L"Cancelling…");
        put(401, title);
        put(402, body);
        put(405, preferenceError ? tr(L"更新偏好未能保存。请检查本机配置目录。", L"Cannot save this preference. Check your profile folder.") : hint);
        put(1101, tr(L"启动时自动检查更新", L"Automatically check at startup"));
        put(1102, tr(L"自动下载，全部退出后安装已核验的更新", L"Automatically download and install verified updates after exit"));
        CheckDlgButton(d, 1101, u.mode != Center::Manual ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(d, 1102, u.mode == Center::Automatic ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(d, 1102), u.mode != Center::Manual);
        put(1104, offer ? tr(L"稍后提醒", L"Remind me later") :
                  ready ? tr(L"取消更新", L"Cancel update") : tr(L"取消", L"Cancel"));
        put(IDCANCEL, tr(L"关闭", L"Close"));
        put(1103, tr(L"退出后更新", L"Update on exit"));
        put(IDOK, offer || ready ? tr(L"现在更新", L"Update now") : tr(L"检查更新", L"Check now"));
        EnableWindow(GetDlgItem(d, IDOK), !u.busy() && (!(offer || ready) || safe));
        ShowWindow(GetDlgItem(d, 1103), offer ? SW_SHOW : SW_HIDE);
        ShowWindow(GetDlgItem(d, 1104), offer || ready || u.busy() ? SW_SHOW : SW_HIDE);
    };
    panel.initialize = render;
    panel.tick = [&](HWND d) {
        if (u.poll()) watchUpdates();
        if (now && u.step == Center::Ready && canUpdateNow()) {
            EndDialog(d, IDOK);
            return;
        }
        if (u.step != Center::Downloading) now = false;
        render(d);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED) return false;
        if (id == 1101 || id == 1102) {
            auto mode = !IsDlgButtonChecked(d, 1101) ? Center::Manual :
                (id == 1102 && IsDlgButtonChecked(d, 1102)) ? Center::Automatic : Center::OnStartup;
            preferenceError = preferences.empty() || !WritePrivateProfileStringW(L"Interface", L"Updates",
                                    std::to_wstring(int(mode)).c_str(), preferences.c_str());
            if (!preferenceError) {
                u.mode = mode;
                if (u.automaticCheck && (mode == Center::Manual ||
                    (mode != Center::Automatic && (u.step == Center::Downloading || u.step == Center::Ready)))) u.cancel();
            }
        } else if (id == 1104) {
            if (u.step == Center::Offer) u.remindAt = std::chrono::steady_clock::now() + std::chrono::hours(1);
            else u.cancel();
            EndDialog(d, IDCANCEL);
            return true;
        } else if (id == IDOK || id == 1103) {
            if (u.busy() || !IsWindowEnabled(GetDlgItem(d, id))) return true;
            now = id == IDOK && canUpdateNow() && (u.step == Center::Offer || u.step == Center::Ready);
            if (u.step == Center::Ready) {
                if (now) EndDialog(d, IDOK);
                return true;
            }
            if (id == 1103 && u.step != Center::Offer) return true;
            preferenceError = false;
            u.start(u.step == Center::Offer);
        } else return false;
        watchUpdates();
        previous = -1;
        render(d);
        return true;
    };
    auto result = panel.show(hwnd);
    u.open = false;
    watchUpdates();
    if (result == IDOK && now && u.step == Center::Ready && canUpdateNow()) closeTab(true);
}

bool Window::confirmCleanup(bool all) {
    const auto closing = [&](const Window& w) { return all ? w.group == group : &w == this; };
    bool last = true, clipboard = false;
    for (auto& w : workspace.windows) {
        if (!w->hwnd) continue;
        if (!closing(*w)) last = false;
        else clipboard |= bool(w->publishedFiles);
    }
    auto& u = workspace.updates;
    if (u.poll()) watchUpdates();
    const bool pending = last && std::ranges::any_of(workspace.transfers, [](auto& b) { return b->remaining(); });
    const bool downloading = last && u.step == Center::Downloading;
    if (clipboard || pending || downloading) {
        std::wstring details;
        if (clipboard) details += tr(L"尚在剪贴板中的文件将失效。请先粘贴到本机目录。\r\n",
                                     L"Clipboard files will expire. Paste them into a local folder first.\r\n");
        if (pending) details += tr(L"尚未完成或待核对的传输记录将清空，不能再从清单重试。\r\n",
                                   L"The unfinished transfer list will be cleared. You will lose pending retries.\r\n");
        if (downloading) details += tr(L"更新未下载完成。现在退出将取消本次更新。", L"Exiting now cancels the unfinished update.");
        Dialog panel{Dialog::Sessions, chinese, tr(L"退出前请检查", L"Before you leave")};
        panel.initialize = [&](HWND d) {
            SetDlgItemTextW(d, 401, tr(L"关闭后会清除以下临时内容。", L"Closing clears the following temporary items."));
            SetDlgItemTextW(d, 402, details.c_str());
            SetDlgItemTextW(d, 405, tr(L"已经另存或粘贴的文件会保留。", L"Saved and pasted files are kept."));
            SetDlgItemTextW(d, IDCANCEL, tr(L"返回处理", L"Go back"));
            SetDlgItemTextW(d, IDOK, tr(L"仍然关闭", L"Close anyway"));
        };
        if (panel.show(hwnd) != IDOK || !hwnd) return false;
        if (downloading) u.cancel();
    }
    if (last) {
        workspace.normalExit = true;
        workspace.exitChinese = chinese;
    }
    return true;
}

} // namespace fit
