#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"
#include "keyboard.hpp"
#include <algorithm>
#include <functional>

namespace fit {
namespace {
constexpr int share = 211, shortcuts = 205, viewTasks = 213;

// Keep only a short-lived comparison of the content that could be published.
// Compare normalized text or all Finder items, not changing icons or rich formats.
std::vector<size_t> copySignature(const ClipResult& result) {
    std::hash<std::string> hash;
    std::vector<size_t> signature;
    for (const auto& path : result.paths) signature.push_back(hash(path));
    // A different enumeration order doesn't change the Finder selection.
    std::ranges::sort(signature);
    signature.push_back(size_t(result.code));
    signature.push_back(hash(result.text));
    return signature;
}
} // namespace

void Window::applyClipboard() {
    if (!clip.enabled() || readOnly) pasteSpecial = false;
    session->setClipboardScope(readOnly ? ClipboardScope::Off : clip.scope);
    DragAcceptFiles(hwnd, canTransferFiles());
}

void Window::startClipboard() {
    clip = {};
    clip.available = session->encrypted && session->appleClipboard;
    clip.shortcuts = copyKeys;
    if (!readOnly && clip.available && shareClipboard) clip.scope = ClipboardScope::All;
    applyClipboard();
    if (shareClipboard && !clip.available)
        clipNotice(tr(L"此 Mac 未提供原生剪贴板，共享已关闭", L"Mac clipboard unavailable. Sharing is off."));
}

bool Window::canToggleText() const {
    return viewing && session && !readOnly && !inputPaused() && clip.available && !clip.full();
}

void Window::toggleTextSharing() {
    if (!current() || !canToggleText()) return;
    resetInput();
    if (clip.textOnly()) {
        cancelClipboardRequest();
        clip.scope = ClipboardScope::Off;
    } else {
        // This is a grant, not a request to transfer the last clipboard contents.
        clip.scope = ClipboardScope::Text;
    }
    applyClipboard();
    describeSharing();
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
        if (clip.textOnly()) {
            if (session->appleFiles) label(share, L"本次也允许图片和文件", L"Also allow images and files this session");
            else label(share, L"本次也允许图片", L"Also allow images this session");
        } else label(share, L"本次共享剪贴板与文件", L"Share clipboard and files for this session");
        std::wstring info = displayName;
        if (session->encrypted) info += tr(L" · 已加密", L" is encrypted");
        info += L"\r\n";
        const bool busy = pendingCopy || transferDeadline || !fileQueue.empty();
        if (readOnly) info += tr(L"只读时无法共享。", L"Sharing is unavailable in view only.");
        else if (!clip.available) info += tr(L"此 Mac 不支持原生剪贴板。", L"This Mac does not support clipboard sharing.");
        else if (clip.textOnly())
            info += tr(L"当前仅文字互传。可在顶栏点「文字互传已开」关闭。", L"Text only. Turn it off with Text on in the toolbar.");
        else if (busy)
            info += tr(L"正在传输。关闭共享会停止本批任务。", L"Transfer in progress. Turning off sharing stops this batch.");
        else if (!session->appleFiles)
            info += tr(L"「传输」仅可收发图片。文字可用剪贴板。", L"Transfer supports images only. Use the clipboard for text.");
        else info += tr(L"请在「传输」中收发图片和文件。", L"Use Transfer for images and files.");
        SetDlgItemTextW(dialog, 212, info.c_str());
        label(shortcuts, L"使用左 Ctrl+C / V 跨设备复制粘贴", L"Use Left Ctrl+C / V across devices");
        label(208, L"跨设备复制前后会读取 Mac 剪贴板。关闭后仅在 Mac 内复制粘贴。\r\n需开启共享并将左 Ctrl 映射为 Command。只读会关闭共享。",
                   L"CorgiDesk reads the Mac clipboard before and after you copy.\r\nRequires sharing and Left Ctrl → Command. View only stops sharing.");
        label(viewTasks, L"查看任务…", L"View tasks…");
        ShowWindow(GetDlgItem(dialog, viewTasks), busy && activeBatch ? SW_SHOWNA : SW_HIDE);
        label(IDOK, L"应用", L"Apply");
        label(IDCANCEL, L"取消", L"Cancel");
        CheckDlgButton(dialog, share, settings.full() ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, shortcuts, settings.shortcuts && settings.macKeys ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(dialog, share), settings.available);
        EnableWindow(GetDlgItem(dialog, shortcuts), settings.enabled() && settings.macKeys);
    };
    options.command = [&](HWND dialog, int id, int) {
        if (id == viewTasks) {
            EndDialog(dialog, viewTasks);
            return true;
        }
        if (id == share) {
            EnableWindow(GetDlgItem(dialog, shortcuts), settings.macKeys && (clip.textOnly() || IsDlgButtonChecked(dialog, share)));
            return true;
        }
        if (id == IDOK) {
            settings.scope = IsDlgButtonChecked(dialog, share) ? ClipboardScope::All :
                             clip.textOnly() ? ClipboardScope::Text : ClipboardScope::Off;
            if (settings.macKeys) settings.shortcuts = IsDlgButtonChecked(dialog, shortcuts) == BST_CHECKED;
        }
        return false;
    };
    auto before = interruptions;
    auto status = options.show(hwnd);
    if (!viewing || !session || inputPaused() || before != interruptions) return;
    if (status == -1) return clipNotice(tr(L"无法打开剪贴板设置", L"Cannot open clipboard settings"));
    if (status == viewTasks) return showTasks();
    if (status != IDOK || !settings.available || readOnly) return;
    if (clip.textOnly() && settings.full()) {
        cancelClipboardRequest();
    } else if (clip.enabled() && !settings.enabled()) {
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
    describeSharing();
}

void Window::describeSharing() {
    if (!clip.enabled()) clipNotice(tr(L"共享已关闭", L"Sharing off"));
    else if (clip.textOnly()) {
        const bool keys = clip.shortcuts && macKeys;
        auto hint = [&](shortcut::Action id, const wchar_t* label) {
            auto binding = activeShortcuts()[id];
            if (!binding.key) return std::wstring(label) + tr(L"（未设快捷键）", L" (unassigned)");
            auto name = shortcutName(binding);
            if (keys && binding == defaultShortcuts[id]) name = tr(L"左 ", L"Left ") + name;
            return name + L" " + label;
        };
        auto message = hint(keys ? shortcut::Copy : shortcut::FetchText, tr(L"取回文字", L"to Windows")) +
                       L"  ·  " + hint(keys ? shortcut::Paste : shortcut::SendText,
                                       keys ? tr(L"从 Windows 粘贴", L"paste from Windows") :
                                              tr(L"发送到 Mac", L"to Mac"));
        clipNotice(message.c_str());
    } else if (clip.shortcuts && macKeys)
        clipNotice(tr(L"已开启跨设备复制粘贴，可粘贴文字和截图", L"Cross-device copy and paste on for text and screenshots."));
    else clipNotice(tr(L"共享已开启，复制粘贴键仅用于 Mac", L"Sharing on. Copy and paste keys stay on the Mac."));
}

void Window::clipNotice(const wchar_t* text, NoticeKind kind) {
    if (kind != NoticeKind::DownloadSaved) savedDownload.reset();
    noticeKind = kind;
    notice = text;
    noticeWidth = canvas.textWidth(notice, 14, true) + (kind == NoticeKind::Success ? 64 : 40);
    showNotice();
}

void Window::showNotice() {
    const auto now = GetTickCount64();
    const UINT interval = noticeKind == NoticeKind::DownloadSaved ? 8000 : 3500;
    noticeUntil = now + interval;
    noticeEnd = motion ? now + 160 : 0;
    if (noticeEnd) animateUntil(noticeEnd);
    SetTimer(hwnd, clipExpiry, interval, nullptr);
    redraw();
}

void Window::drawSuccessMark(Rect bounds) {
    const float shown = easeOut(frameTime, noticeEnd, 160);
    const float x = bounds.left + 9, y = (bounds.top + bounds.bottom) / 2;
    const float first = std::min(1.f, shown * 3);
    canvas.line(x - 7, y, x - 7 + 5 * first, y + 5 * first, ui.secure, 2);
    if (shown > 1.f / 3) {
        const float second = (shown * 3 - 1) / 2;
        canvas.line(x - 2, y + 5, x - 2 + 10 * second, y + 5 - 10 * second, ui.secure, 2);
    }
}

void Window::clipStatus(ClipCode code) {
    switch (code) {
    case ClipCode::Text:
        return clipNotice(tr(L"文字已复制到 Windows", L"Text copied to Windows"), NoticeKind::Success);
    case ClipCode::Sent:
        return clipNotice(tr(L"文字已发送到 Mac", L"Text sent to Mac"), NoticeKind::Success);
    case ClipCode::Empty:
        return clipNotice(tr(L"没有可用的纯文本，请重新复制", L"No plain text available. Copy again."));
    case ClipCode::Invalid:
        return clipNotice(tr(L"无法传输此文本格式", L"Unsupported text format"));
    case ClipCode::Busy:
        return clipNotice(tr(L"Windows 剪贴板正忙，请重试", L"Windows clipboard is busy. Try again."));
    case ClipCode::Changed:
        return clipNotice(tr(L"本机已复制新内容，已保留新内容", L"Newer Windows clipboard contents kept."));
    case ClipCode::Mismatch:
        return clipNotice(tr(L"内容不一致，未自动粘贴。请核对 Mac 剪贴板", L"Mismatch. Paste skipped. Check the Mac clipboard."));
    case ClipCode::ScreenChanged:
        return clipNotice(tr(L"屏幕已切换，操作已停止。请核对剪贴板", L"Display changed. Operation stopped. Check the clipboard."));
    case ClipCode::NeedsTransfer:
        return clipNotice(tr(L"仅文字互传。请先查看「传输 → 共享设置」",
                             L"Text only. Check Transfer → Sharing settings first."));
    case ClipCode::Timeout:
        return clipNotice(tr(L"传输超时，请检查网络并重试", L"Transfer timed out. Check the connection and retry."));
    case ClipCode::TooLarge:
        return clipNotice(tr(L"内容过大。请分段复制纯文本，每段不超过 64 KiB",
                             L"Clipboard too large. Copy plain text in sections of up to 64 KiB."));
    case ClipCode::Unsupported:
        return clipNotice(tr(L"当前会话不支持此传输", L"Unavailable in this session"));
    default: return clipNotice(tr(L"传输失败，请重试", L"Transfer failed. Please retry."));
    }
}

void Window::suggestFinderCopy(ClipCode reason) {
    if (!canTransferFiles())
        return clipStatus(reason == ClipCode::TooLarge ? reason : ClipCode::Unsupported);
    std::wstring hint;
    if (reason == ClipCode::TooLarge)
        hint = tr(L"内容过大。文字请分段复制，文件请选择", L"Copy less text. For files, use ");
    else if (reason == ClipCode::InvalidFile)
        hint = tr(L"未取得路径。请选择", L"Missing path. Use ");
    else
        hint = tr(L"访达选区未变。请选择", L"Same selection. Use ");
    hint += tr(L"「传输 → 接收到 Windows → 从访达复制到剪贴板」",
               L"Transfer → Receive on Windows → Copy from Finder to clipboard");
    clipNotice(hint.c_str());
}

void Window::cancelTransfer() {
    richTransfer = false;
    cancelClipboardRequest();
    clearFileQueue();
}

void Window::cancelClipboardRequest() {
    imePasting = false;
    afterPaste.clear();
    KillTimer(hwnd, clipDelay);
    pendingCopy = pasteOnSuccess = textPasteRequested = allowFinderKey = false;
    if (noticeKind == NoticeKind::Drop) notice.clear();
    pendingDropPaths.clear();
    finderNames.clear();
    copyCheck.reset();
    if (session && transferDeadline && clip.enabled() && (!scan || finderRequest == FinderRequest::Pick)) {
        session->setClipboardScope(ClipboardScope::Off);
        if (!readOnly) session->setClipboardScope(clip.scope);
    }
    finderRequest = FinderRequest::None;
    transferDeadline = 0;
}

bool Window::acceptCopyRead(const ClipResult& result, bool inTime) {
    auto check = std::move(*copyCheck);
    copyCheck.reset();
    if (result.code == ClipCode::ScreenChanged || copyTarget != session->clipboardTarget()) {
        clipStatus(ClipCode::ScreenChanged);
        return false;
    }
    if (clipboardSequence(hwnd) != clipSequence) {
        clipStatus(ClipCode::Changed);
        return false;
    }
    if (!inTime || !allowFinderKey || !clipboardFocus(hwnd)) {
        clipNotice(tr(L"已停止取回，本机剪贴板未更改", L"Copy stopped. Windows clipboard unchanged."));
        return false;
    }
    if (result.code == ClipCode::Timeout || result.code == ClipCode::Failed || result.code == ClipCode::Unsupported) {
        clipStatus(result.code);
        return false;
    }

    UINT delay = 500;
    if (check.before.empty()) {
        if (result.code == ClipCode::Invalid) {
            auto tip = shortcutHint(tr(L"无法核对原内容。请手动取回文字",
                                       L"Couldn't verify the previous clipboard. Fetch text manually."), shortcut::FetchText);
            clipNotice(tip.c_str());
            return false;
        }
        check.before = copySignature(result);
        const auto now = GetTickCount64();
        delay = now < check.readAfter ? UINT(check.readAfter - now) : 1;
    } else if (result.code != ClipCode::Empty && check.before != copySignature(result)) {
        return true;
    } else if (!check.retried) {
        // Give slow editors one more opportunity without sending Command+C again.
        check.retried = true;
    } else {
        if (result.code == ClipCode::Text) {
            auto tip = shortcutHint(tr(L"Mac 文字未变。如需覆盖，请手动取回文字",
                                       L"Same Mac text. Fetch text manually to replace."), shortcut::FetchText);
            clipNotice(tip.c_str());
        } else if (result.code == ClipCode::FinderName || result.code == ClipCode::Path) {
            suggestFinderCopy(result.code);
        } else clipStatus(result.code);
        return false;
    }
    if (!SetTimer(hwnd, clipDelay, delay, nullptr)) {
        clipStatus(ClipCode::Failed);
        return false;
    }
    pendingCopy = true;
    copyCheck = std::move(check);
    return false;
}

// A delayed Windows clipboard provider can dispatch messages while rendering.
// Returning to the same window after a focus change must not revive a paste.
bool Window::clipboardReadCurrent(uint64_t revision, DWORD sequence) {
    if (inputRevision != revision || !viewing || !session || transferDeadline || pendingCopy ||
        !current() || !clipboardFocus(hwnd) || transferRestriction()) return false;
    if (sequence == clipboardSequence(hwnd)) return true;
    clipStatus(ClipCode::Changed);
    return false;
}

void Window::transferText(bool upload, bool paste) {
    if (!viewing || !session || readOnly || !clip.enabled()) return;
    if (transferDeadline || pendingCopy)
        return clipNotice(tr(L"剪贴板正在传输，请稍候", L"Clipboard transfer in progress"));
    if (upload && !clipboardFocus(hwnd)) return;
    auto sequence = clipboardSequence(hwnd);
    std::string text;
    if (upload) {
        auto revision = inputRevision;
        auto value = readWindowsText(hwnd, clip.textOnly());
        if (!clipboardReadCurrent(revision, sequence)) return;
        if (value.code != ClipCode::Text) return clipStatus(value.code);
        text = std::move(value.text);
    }
    clipSequence = sequence;
    pasteOnSuccess = textPasteRequested = paste;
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
    copyTarget = session->clipboardTarget();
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

void Window::pasteIntoMac() {
    // Ctrl may still be held during a manual transfer, but not an IME paste.
    if (!leftCtrlDown) session->key(-1, commandKey, true);
    session->key(-2, 'v', true);
    session->key(-2, 'v', false);
    if (!leftCtrlDown) session->key(-1, commandKey, false);
}

void Window::sendClipboardImage(DWORD sequence, bool paste) {
    if (transferDeadline || pendingCopy)
        return clipNotice(tr(L"剪贴板正在传输，请稍候", L"Clipboard transfer in progress"));
    if (!viewing || !session || transferRestriction(true) || !current() || !clipboardFocus(hwnd)) return;
    auto revision = inputRevision;
    try {
        auto png = readWindowsImage(hwnd, sequence);
        if (!clipboardReadCurrent(revision, sequence) || !clip.full() || (paste && (!clip.shortcuts || !macKeys))) return;
        clipSequence = sequence;
        richTransfer = true;
        pasteOnSuccess = paste;
        transferDeadline = GetTickCount64() + (paste ? 10000 : 180000);
        session->image(std::move(png));
        clipNotice(paste ? tr(L"正在发送截图到 Mac，核对后粘贴", L"Sending screenshot to Mac. Verifying before paste.") :
                           tr(L"传输中，可在传输菜单取消", L"Transferring. Cancel in the Transfer menu."));
    } catch (ClipCode error) {
        if (inputRevision == revision && viewing && !transferDeadline) nativeResult({error});
    }
}

void Window::finishTransfer(ClipResult result) {
    if (!transferDeadline || readOnly || !clip.enabled() || inputPaused()) return;
    bool inTime = GetTickCount64() < transferDeadline;
    // Only an active file queue can finish in the background. Clipboard
    // files still have to match the Windows sequence at publication.
    if (!current() && (fileQueue.empty() || !richTransfer)) return cancelTransfer();
    if (!pendingDropPaths.empty()) return finishDrop(std::move(result));
    transferDeadline = 0;
    if (copyCheck && !acceptCopyRead(result, inTime)) return;
    if (imePasting) {
        bool focused = clipboardFocus(hwnd);
        if (result.code != ClipCode::Sent || !focused || !inTime) {
            cancelImePaste();
            if (!focused) return clipNotice(tr(L"窗口已切换，未粘贴文字", L"Focus changed. Text not pasted."));
            if (result.code == ClipCode::ScreenChanged) return clipStatus(result.code);
            return clipStatus(!inTime || result.code == ClipCode::Timeout ? ClipCode::Timeout : ClipCode::Mismatch);
        }
        pasteIntoMac();
        return finishImePaste();
    }
    if (richTransfer) {
        const bool paste = pasteOnSuccess;
        pasteOnSuccess = false;
        if (paste && result.code == ClipCode::ImageSent) {
            richTransfer = false;
            if (!inTime || !clip.shortcuts || !macKeys || !clipboardFocus(hwnd) ||
                clipboardSequence(hwnd) != clipSequence || transferRestriction(true))
                return clipNotice(tr(L"截图已复制到 Mac，未执行粘贴", L"Screenshot copied to Mac. Paste skipped."));
            pasteIntoMac();
            return clipNotice(tr(L"截图已核对，已向 Mac 发送粘贴操作", L"Screenshot verified. Paste sent to Mac."));
        }
        return nativeResult(std::move(result));
    }
    if (finderRequest != FinderRequest::None) return finishFinderRequest(std::move(result));
    if (result.code == ClipCode::FinderName) {
        if (result.paths.empty()) result.paths.push_back(std::move(result.text));
        return requestFinderPath(FinderRequest::Match, std::move(result.paths));
    }
    if (result.code == ClipCode::Path || result.code == ClipCode::TooMany)
        return nativeResult(std::move(result), true);
    if (result.code == ClipCode::InvalidFile || (result.code == ClipCode::TooLarge && allowFinderKey))
        return suggestFinderCopy(result.code);
    const bool requested = textPasteRequested;
    bool paste = pasteOnSuccess && clipboardFocus(hwnd) && inTime && clipboardSequence(hwnd) == clipSequence;
    pasteOnSuccess = textPasteRequested = false;
    if (result.code == ClipCode::Text)
        result.code = writeWindowsText(hwnd, clipSequence, result.text);
    if (result.code == ClipCode::Sent && paste) pasteIntoMac();
    else if (result.code == ClipCode::Sent && requested)
        return clipNotice(tr(L"未自动粘贴，请核对 Mac 剪贴板", L"Paste skipped. Check the Mac clipboard."));
    clipStatus(result.code);
}

bool Window::clipboardShortcut(shortcut::Action id) {
    if (!clip.enabled()) return false;
    if (id == shortcut::FetchText || id == shortcut::SendText) {
        if (readOnly) clipNotice(tr(L"只读模式已关闭共享", L"View only turns off sharing"));
        else transferText(id == shortcut::SendText);
        return true;
    }
    if (readOnly || !macKeys || !clip.shortcuts) return false;
    if (activeShortcuts()[id] == defaultShortcuts[id]) {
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
        if (copyCheck) cancelClipboardRequest();
        if (!transferDeadline && finderRequest == FinderRequest::None && clipboardFocus(hwnd)) {
            // On this explicit gesture only, queue the read before C on the
            // same ordered channel. Never wait for its reply to send the key.
            const auto now = GetTickCount64();
            clipSequence = clipboardSequence(hwnd);
            allowFinderKey = true;
            copyTarget = session->clipboardTarget();
            copyCheck.emplace().readAfter = now + 250;
            transferDeadline = now + 10000;
            session->copyFromMac();
        }
        session->key(-2, 'c', true);
        session->key(-2, 'c', false);
        if (!leftCtrlDown) session->key(-1, commandKey, false);
    } else if (clipboardFocus(hwnd)) {
        auto sequence = clipboardSequence(hwnd);
        if (clip.textOnly()) transferText(true, true);
        else if (hasWindowsFiles(hwnd)) nativeTransfer(65);
        else if (hasWindowsScreenshot(hwnd)) sendClipboardImage(sequence, true);
        else transferText(true, true);
    }
    return true;
}

} // namespace fit
