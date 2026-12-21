#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"
#include "keyboard.hpp"

namespace fit {
namespace {
constexpr int share = 211, shortcuts = 205, viewTasks = 213;
} // namespace

void Window::applyClipboard() {
    session->setClipboardEnabled(clip.enabled && !readOnly);
    DragAcceptFiles(hwnd, canTransferFiles());
}

void Window::startClipboard() {
    clip = {};
    clip.available = session->encrypted && session->appleClipboard;
    clip.shortcuts = copyKeys;
    clip.enabled = !readOnly && clip.available && shareClipboard;
    applyClipboard();
    if (shareClipboard && !clip.available)
        clipNotice(tr(L"此 Mac 未提供原生剪贴板，共享已关闭", L"Mac clipboard unavailable. Sharing is off."));
}

void Window::configureClipboard() {
    resetInput();
    // Opening a dialog must leave confirmed file transfers and their receipts intact.
    auto settings = clip;
    settings.available = clip.available && !readOnly;
    settings.macKeys = macKeys;
    Dialog options{Dialog::Clipboard, chinese, tr(L"剪贴板与文件", L"Clipboard and files")};
    options.initialize = [&](HWND dialog) {
        auto label = [&](int id, const wchar_t* zh, const wchar_t* en) {
            SetDlgItemTextW(dialog, id, chinese ? zh : en);
        };
        label(share, L"本次共享剪贴板与文件", L"Share clipboard and files for this session");
        std::wstring info = displayName;
        if (session->encrypted) info += tr(L" · 已加密", L" is encrypted");
        info += L"\r\n";
        const bool busy = pendingCopy || transferDeadline || !fileQueue.empty();
        if (readOnly) info += tr(L"只读时无法共享。", L"Sharing is unavailable in view only.");
        else if (!clip.available) info += tr(L"此 Mac 不支持原生剪贴板。", L"This Mac does not support clipboard sharing.");
        else if (busy)
            info += tr(L"正在传输。关闭共享会停止本批任务。", L"Transfer in progress. Turning off sharing stops this batch.");
        else if (!session->appleFiles)
            info += tr(L"「传输」仅可收发图片。文字可用剪贴板。", L"Transfer supports images only. Use the clipboard for text.");
        else info += tr(L"请在「传输」中收发图片和文件。", L"Use Transfer for images and files.");
        SetDlgItemTextW(dialog, 212, info.c_str());
        label(shortcuts, L"使用左 Ctrl+C / V 跨设备复制粘贴", L"Use Left Ctrl+C / V across devices");
        label(208, L"需开启共享并将左 Ctrl 映射为 Command。\r\n文字每次最多 64 KiB。切换只读会关闭共享。",
                   L"Requires sharing and Left Ctrl mapped to Command.\r\nText up to 64 KiB. View only turns sharing off.");
        label(viewTasks, L"查看任务…", L"View tasks…");
        ShowWindow(GetDlgItem(dialog, viewTasks), busy && activeBatch ? SW_SHOWNA : SW_HIDE);
        label(IDOK, L"应用", L"Apply");
        label(IDCANCEL, L"取消", L"Cancel");
        CheckDlgButton(dialog, share, settings.enabled ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, shortcuts, settings.shortcuts && settings.macKeys ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(dialog, share), settings.available);
        EnableWindow(GetDlgItem(dialog, shortcuts), settings.enabled && settings.macKeys);
    };
    options.command = [&](HWND dialog, int id, int) {
        if (id == viewTasks) {
            EndDialog(dialog, viewTasks);
            return true;
        }
        if (id == share) {
            EnableWindow(GetDlgItem(dialog, shortcuts), settings.macKeys && IsDlgButtonChecked(dialog, share));
            return true;
        }
        if (id == IDOK) {
            settings.enabled = settings.available && IsDlgButtonChecked(dialog, share);
            settings.shortcuts = IsDlgButtonChecked(dialog, shortcuts) == BST_CHECKED;
        }
        return false;
    };
    auto before = interruptions;
    auto status = options.show(hwnd);
    if (!viewing || !session || inputPaused() || before != interruptions) return;
    if (status == -1) return clipNotice(tr(L"无法打开剪贴板设置", L"Cannot open clipboard settings"));
    if (status == viewTasks) return showTasks();
    if (status != IDOK || !settings.available || readOnly) return;
    if (clip.enabled && !settings.enabled) {
        if (transferDeadline || pendingCopy || !fileQueue.empty()) {
            Dialog stop{Dialog::Sessions, chinese, tr(L"关闭共享并停止传输？", L"Turn off sharing and stop transfers?")};
            stop.initialize = [&](HWND d) {
                SetDlgItemTextW(d, 401, tr(L"本次连接正在传输，关闭共享将停止本批任务。",
                    L"Turning off sharing will stop transfers in this session."));
                SetDlgItemTextW(d, 402, (tabTitle() + L"\r\n" + fileTitle).c_str());
                SetDlgItemTextW(d, 405, tr(L"已完成项保留。未完成的文件需要从头重试。",
                    L"Finished items stay saved. Retry unfinished files from the beginning."));
                SetDlgItemTextW(d, IDOK, tr(L"停止并关闭共享", L"Stop and turn off"));
                SetDlgItemTextW(d, IDCANCEL, tr(L"继续传输", L"Keep transferring"));
            };
            if (stop.show(hwnd) != IDOK || !viewing || !session || inputPaused() || before != interruptions) return;
        }
        cancelTransfer();
    }
    clip = settings;
    applyClipboard();
    clipNotice(clip.enabled ? tr(L"本次共享已开启", L"Sharing on for this session")
                            : tr(L"共享已关闭", L"Sharing off"));
}

void Window::clipNotice(const wchar_t* text) {
    notice = text;
    noticeWidth = canvas.textWidth(notice, 14, true) + 40;
    const auto now = GetTickCount64();
    noticeUntil = now + 3500;
    noticeEnd = motion ? now + 160 : 0;
    if (noticeEnd) animateUntil(noticeEnd);
    SetTimer(hwnd, clipExpiry, 3500, nullptr);
    redraw();
}

void Window::clipStatus(ClipCode code) {
    switch (code) {
    case ClipCode::Text:
        return clipNotice(tr(L"文字已复制到 Windows", L"Text copied to Windows"));
    case ClipCode::Sent:
        return clipNotice(tr(L"文字已发送到 Mac", L"Text sent to Mac"));
    case ClipCode::Empty:
        return clipNotice(tr(L"没有可用的纯文本，请重新复制", L"No plain text available. Copy again."));
    case ClipCode::Invalid:
        return clipNotice(tr(L"无法传输此文本格式", L"Unsupported text format"));
    case ClipCode::Busy:
        return clipNotice(tr(L"Windows 剪贴板正忙，请重试", L"Windows clipboard is busy. Try again."));
    case ClipCode::Changed:
        return clipNotice(tr(L"本机已复制新内容，已保留新内容", L"Kept newer Windows clipboard text"));
    case ClipCode::Mismatch:
        return clipNotice(tr(L"Mac 剪贴板内容不一致，已停止粘贴", L"Mac clipboard did not match. Paste cancelled."));
    case ClipCode::Timeout:
        return clipNotice(tr(L"传输超时，请检查网络并重试", L"Transfer timed out. Check the connection and retry."));
    case ClipCode::TooLarge:
        return clipNotice(tr(L"文本超过 64 KiB，请分段复制", L"Text exceeds 64 KiB. Copy a smaller section."));
    case ClipCode::Unsupported:
        return clipNotice(tr(L"当前会话不支持此传输", L"Unavailable in this session"));
    default: return clipNotice(tr(L"传输失败，请重试", L"Transfer failed. Please retry."));
    }
}

void Window::cancelTransfer() {
    richTransfer = false;
    cancelClipboardRequest();
    clearFileQueue();
}

void Window::cancelClipboardRequest() {
    KillTimer(hwnd, clipDelay);
    pendingCopy = pasteOnSuccess = allowFinderKey = false;
    finderNames.clear();
    if (session && transferDeadline && clip.enabled && (!scan || finderRequest == FinderRequest::Pick)) {
        session->setClipboardEnabled(false);
        if (!readOnly) session->setClipboardEnabled(true);
    }
    finderRequest = FinderRequest::None;
    transferDeadline = 0;
}

void Window::transferText(bool upload, bool paste) {
    if (!viewing || !session || readOnly || !clip.enabled) return;
    if (transferDeadline || pendingCopy)
        return clipNotice(tr(L"剪贴板正在传输，请稍候", L"Clipboard transfer in progress"));
    if (upload && !clipboardFocus(hwnd)) return;
    std::string text;
    if (upload) {
        auto value = readWindowsText(hwnd);
        if (value.code != ClipCode::Text) return clipStatus(value.code);
        text = std::move(value.text);
    }
    clipSequence = clipboardSequence(hwnd);
    pasteOnSuccess = paste;
    transferDeadline = GetTickCount64() + 10000;
    if (upload) session->pushClipboard(std::move(text));
    else session->pullClipboard();
}

void Window::requestFinderPath(FinderRequest request, std::vector<std::string> names) {
    if (!canTransferFiles()) return clipStatus(ClipCode::Unsupported);
    if (clipboardSequence(hwnd) != clipSequence) return clipStatus(ClipCode::Changed);
    if (!allowFinderKey || !clipboardFocus(hwnd))
        return clipNotice(tr(L"请在访达重新复制，等待文件传输开始",
                             L"Copy again in Finder and wait for the transfer to start."));

    // Ask Finder for the pathname (Command+Option+C) without triggering
    // Windows shortcuts or releasing a Command key still held by the user.
    if (!leftCtrlDown) session->key(-1, commandKey, true);
    session->key(-2, 0xffe9, true);
    session->key(-3, 'c', true);
    session->key(-3, 'c', false);
    session->key(-2, 0xffe9, false);
    if (!leftCtrlDown) session->key(-1, commandKey, false);
    finderRequest = request;
    finderNames = std::move(names);
    pendingCopy = true;
    SetTimer(hwnd, clipDelay, 550, nullptr);
    if (request == FinderRequest::Pick) redraw();
    else clipNotice(tr(L"正在获取访达文件路径…", L"Getting the file path from Finder…"));
}

void Window::finishTransfer(ClipResult result) {
    if (!transferDeadline || readOnly || !clip.enabled || inputPaused()) return;
    if (!current() && (fileQueue.empty() || pendingFiles || !richTransfer)) return cancelTransfer();
    transferDeadline = 0;
    if (richTransfer) return nativeResult(std::move(result));
    if (finderRequest != FinderRequest::None) return finishFinderRequest(std::move(result));
    if (result.code == ClipCode::FinderName) {
        if (result.paths.empty()) result.paths.push_back(std::move(result.text));
        return requestFinderPath(FinderRequest::Match, std::move(result.paths));
    }
    if (result.code == ClipCode::Path || result.code == ClipCode::TooMany)
        return nativeResult(std::move(result), true);
    if (result.code == ClipCode::InvalidFile || (result.code == ClipCode::TooLarge && allowFinderKey))
        return clipNotice(tr(L"请在「传输」中选择「从访达复制文件和文件夹」",
                             L"Use Transfer → Copy files and folders from Finder."));
    bool paste = pasteOnSuccess && clipboardFocus(hwnd);
    pasteOnSuccess = false;
    if (result.code == ClipCode::Text)
        result.code = writeWindowsText(hwnd, clipSequence, result.text);
    if (result.code == ClipCode::Sent && paste) {
        // Synthesize Command only if the user released left Ctrl during transfer.
        if (!leftCtrlDown) session->key(-1, commandKey, true);
        session->key(-2, 'v', true);
        session->key(-2, 'v', false);
        if (!leftCtrlDown) session->key(-1, commandKey, false);
    }
    clipStatus(result.code);
}

bool Window::clipboardShortcut(shortcut::Action id) {
    if (!clip.enabled) return false;
    if (id == shortcut::FetchText || id == shortcut::SendText) {
        if (readOnly) clipNotice(tr(L"只读模式已关闭共享", L"View only turns off sharing"));
        else transferText(id == shortcut::SendText);
        return true;
    }
    if (readOnly || !macKeys || !clip.shortcuts) return false;
    if (workspace.shortcuts[id] == defaultShortcuts[id]) {
        // Only left Ctrl is mapped to Command. Keep right Ctrl available to macOS.
        if (GetKeyState(VK_RCONTROL) < 0) return false;
        forwardModifiers();
        if (!leftCtrlDown) return false;
    } else {
        // A custom chord must not change the modifiers on the Mac copy or paste.
        session->release();
        for (auto& key : heldKeys) key.forwarded = false;
        leftCtrlDown = false;
    }
    if (id == shortcut::Copy) {
        if (!leftCtrlDown) session->key(-1, commandKey, true);
        session->key(-2, 'c', true);
        session->key(-2, 'c', false);
        if (!leftCtrlDown) session->key(-1, commandKey, false);
        if (!transferDeadline && finderRequest == FinderRequest::None) {
            pendingCopy = allowFinderKey = true;
            clipSequence = clipboardSequence(hwnd);
            // Give the Mac application time to process Command+C.
            SetTimer(hwnd, clipDelay, 250, nullptr);
        }
    } else if (clipboardFocus(hwnd)) {
        if (hasWindowsFiles(hwnd)) nativeTransfer(65);
        else transferText(true, true);
    }
    return true;
}

} // namespace fit
