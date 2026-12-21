#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"

namespace fit {
namespace {

const wchar_t* taskLabel(TaskState state, bool zh) {
    switch (state) {
    case TaskState::Waiting: return zh ? L"未开始" : L"Waiting";
    case TaskState::Running: return zh ? L"传输中" : L"Active";
    case TaskState::Complete: return zh ? L"已完成" : L"Complete";
    case TaskState::Incomplete: return zh ? L"未完成" : L"Incomplete";
    case TaskState::CheckMac: return zh ? L"待核对" : L"Check Mac";
    case TaskState::Skipped: return zh ? L"已跳过" : L"Skipped";
    }
    return L"";
}

const wchar_t* taskError(ClipCode code, bool zh) {
    switch (code) {
    case ClipCode::Changed: return zh ? L"已停止或连接中断" : L"Stopped or disconnected";
    case ClipCode::StoppedForInput: return zh ? L"操作 Mac 时已停止，重试将从头接收" : L"Stopped on input. Retry from the beginning.";
    case ClipCode::Timeout: return zh ? L"传输超时" : L"Timed out";
    case ClipCode::Exists: return zh ? L"名称冲突，请检查目标目录" : L"Name conflict. Check the destination.";
    case ClipCode::SourceChanged: return zh ? L"源已变化，请重新选择" : L"Source changed. Select it again.";
    case ClipCode::DiskSpace: return zh ? L"请先释放磁盘空间" : L"Free up disk space first.";
    case ClipCode::TooLarge: return zh ? L"单个文件须小于 4 GiB" : L"Each file must be smaller than 4 GiB.";
    case ClipCode::TreeLimit: return zh ? L"目录过深或项目过多，请分批选择" : L"Tree too deep or large. Select smaller groups.";
    case ClipCode::Unsupported: return zh ? L"请移除链接或不支持的项目" : L"Remove links or unsupported files.";
    case ClipCode::Invalid: case ClipCode::InvalidFile:
        return zh ? L"请检查文件名和读取权限" : L"Check file names and read permissions.";
    default: return zh ? L"请检查路径与权限后重试" : L"Check paths and permissions before retrying.";
    }
}

std::wstring taskDetail(const TransferBatch& batch, const TransferItem& item, bool zh) {
    auto state = item.state();
    auto mac = item.remote.empty() ? toWindows(batch.directory) + L"/" + item.savedName() : toWindows(item.remote);
    auto text = item.remote.empty() ? item.local + L"\r\n→ " + mac : mac + L"\r\n→ " + item.local;
    if (state == TaskState::Running) text += L"\r\n" + item.progress;
    if (state == TaskState::Incomplete || (state == TaskState::Waiting && item.error == ClipCode::SourceChanged)) {
        text += L"\r\n";
        text += taskError(item.error, zh);
    }
    for (const auto& path : item.residuePaths())
        text += (zh ? L"\r\n暂存清理失败记录  " : L"\r\nStaging path left behind  ") + path;
    if (state == TaskState::CheckMac)
        text += zh ? L"\r\n未收到成功回执，请先在访达检查。" : L"\r\nNo receipt. Check Finder before retrying.";
    return text;
}

TransferItems selectedTasks(HWND dialog, const TransferBatch& batch) {
    TransferItems items;
    for (size_t i = 0; i < batch.items.size(); ++i)
        if (SendDlgItemMessageW(dialog, 901, LB_GETSEL, i, 0) > 0) items.push_back(batch.items[i]);
    return items;
}
} // namespace

void Window::showTasks() {
    if (workspace.transfers.empty())
        return clipNotice(tr(L"暂无任务。剪贴板文件仅供粘贴", L"No tasks. Clipboard files are temporary."));
    if (viewing) resetInput();
    auto batches = workspace.transfers;
    size_t index = batches.size() - 1;
    for (size_t i = 0; i < batches.size(); ++i)
        if (batches[i]->target == transferTarget()) index = i;
    auto batch = activeBatch ? activeBatch : batches[index];
    index = size_t(std::ranges::find(batches, batch) - batches.begin());
    Dialog panel{Dialog::Tasks, chinese, tr(L"传输任务", L"Transfer tasks")};
    auto set = [](HWND d, int id, const std::wstring& value) {
        SetDlgItemTextW(d, id, value.c_str());
    };
    auto enabled = [](HWND d, int id, bool value) { EnableWindow(GetDlgItem(d, id), value); };
    auto currentBatch = [&] { return std::ranges::find(workspace.transfers, batch) != workspace.transfers.end(); };
    auto canRun = [&] {
        return currentBatch() && canTransferFiles() && !transferDeadline && !pendingCopy && !batch->busy &&
               batch->target == transferTarget();
    };
    auto updateSelection = [&](HWND d) {
        auto items = selectedTasks(d, *batch);
        bool own = batch == activeBatch && !scan && richTransfer;
        bool cancellable = own && std::ranges::any_of(items, [&](const auto& item) {
            return std::find(fileQueue.begin() + fileIndex, fileQueue.end(), item) != fileQueue.end() &&
                   item->state() != TaskState::Skipped;
        });
        bool needsCheck = std::ranges::any_of(items, [](const auto& item) { return item->state() == TaskState::CheckMac; });
        enabled(d, 904, cancellable);
        enabled(d, 905, own);
        bool localAccess = !viewing || transferTarget() == batch->target;
        enabled(d, 906, localAccess && !batch->busy && currentBatch());
        enabled(d, 907, localAccess && items.size() == 1 && !items.front()->remote.empty());
        enabled(d, 908, needsCheck && canRun());
        enabled(d, IDOK, canRun() && batch->canRetry(transferTarget(), items, IsDlgButtonChecked(d, 908) == BST_CHECKED));
        std::wstring details = batch->target.alias + (batch->target.alias.empty() ? L"" : L"   ·   ") +
                               batch->target.account + L"   ·   " + batch->target.address;
        for (const auto& item : items) details += L"\r\n" + taskDetail(*batch, *item, chinese);
        if (getText(GetDlgItem(d, 402)) != details) set(d, 402, details);
        auto hint = tr(L"按住 Ctrl 多选。重试会从头传输，请先检查 Mac 是否已有副本或残留。",
                       L"Ctrl-click to select items. Check Finder for partial copies before restarting from the beginning.");
        if (batch->busy) hint = own ?
            tr(L"取消所选项后，其他项目继续传输。关闭此窗口可返回桌面。",
               L"Cancel selected items to keep the rest running. Close to return to the desktop.") :
            tr(L"任务正在其他窗口执行或等待确认。", L"Active in another window or waiting for confirmation.");
        else if (!canRun()) hint = tr(L"重试前请用原地址、端口和账号登录同一台 Mac，开启控制和共享，等待当前传输结束。",
                                      L"Retry requires the original Mac, address, port and account, control, sharing and an idle connection.");
        else if (batch->directory.empty()) hint = tr(L"在访达重新选中相同项目，按住 Ctrl 多选清单项。重试将替换 Mac 剪贴板，核对后从头接收。",
            L"Reselect the same items in Finder. Retry replaces the Mac clipboard with paths. Verify before restarting.");
        set(d, 405, hint);
    };
    std::vector<std::wstring> rows;
    auto refresh = [&](HWND d) {
        std::wstring summary = std::to_wstring(index + 1) + L" / " + std::to_wstring(batches.size()) +
            (batch->directory.empty() ? L"    Mac → Windows" : L"    Windows → Mac");
        summary += tr(L"    剩余 ", L"    Remaining ") + std::to_wstring(batch->remaining()) + L"\r\n";
        for (auto state : {TaskState::Complete, TaskState::Incomplete, TaskState::Skipped, TaskState::CheckMac}) {
            summary += taskLabel(state, chinese);
            summary += L" " + std::to_wstring(batch->count(state)) + L"      ";
        }
        set(d, 401, summary);
        HWND list = GetDlgItem(d, 901);
        rows.resize(batch->items.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            auto& item = *batch->items[i];
            auto row = std::wstring(taskLabel(item.state(), chinese)) + L"     " + item.savedName();
            if (item.state() == TaskState::Running) row += L"     " + item.progress;
            if (rows[i] == row) continue;
            bool replacing = !rows[i].empty();
            bool selected = replacing && SendMessageW(list, LB_GETSEL, i, 0) > 0;
            if (replacing) SendMessageW(list, LB_DELETESTRING, i, 0);
            SendMessageW(list, LB_INSERTSTRING, i, reinterpret_cast<LPARAM>(row.c_str()));
            if (selected) SendMessageW(list, LB_SETSEL, TRUE, i);
            rows[i] = std::move(row);
        }
        updateSelection(d);
    };
    auto display = [&](HWND d) {
        rows.clear();
        SendDlgItemMessageW(d, 901, LB_RESETCONTENT, 0, 0);
        CheckDlgButton(d, 908, BST_UNCHECKED);
        enabled(d, 902, index > 0);
        enabled(d, 903, index + 1 < batches.size());
        refresh(d);
        SendDlgItemMessageW(d, 901, LB_SETSEL, TRUE, 0);
        updateSelection(d);
    };
    panel.initialize = [&](HWND d) {
        set(d, 902, tr(L"上一批", L"Previous"));
        set(d, 903, tr(L"下一批", L"Next"));
        set(d, 904, tr(L"取消所选", L"Cancel items"));
        set(d, 905, tr(L"停止整批", L"Stop batch"));
        set(d, 906, tr(L"清除记录", L"Clear batch"));
        set(d, 907, tr(L"打开目录", L"Open folder"));
        set(d, 908, tr(L"已在访达检查，确认所选待核对项目尚未完成", L"I checked Finder. The selected items without receipts are incomplete."));
        set(d, IDOK, tr(L"重试所选…", L"Retry items…"));
        set(d, IDCANCEL, tr(L"关闭", L"Close"));
        display(d);
    };
    panel.tick = refresh;
    TransferItems chosen;
    panel.command = [&](HWND d, int id, int event) {
        if (id == 901 && event == LBN_SELCHANGE) {
            CheckDlgButton(d, 908, BST_UNCHECKED);
            updateSelection(d);
            return true;
        }
        if (event != BN_CLICKED) return false;
        if (id == 902 || id == 903) {
            if (id == 902 && index > 0) --index;
            if (id == 903 && index + 1 < batches.size()) ++index;
            batch = batches[index];
            display(d);
            return true;
        }
        if (id == 908) { updateSelection(d); return true; }
        if ((id >= 904 && id <= 907) || id == IDOK) {
            if (!IsWindowEnabled(GetDlgItem(d, id))) return true;
            chosen = selectedTasks(d, *batch);
            if (id == IDOK && (!canRun() || !batch->canRetry(transferTarget(), chosen,
                                 IsDlgButtonChecked(d, 908) == BST_CHECKED))) return true;
            EndDialog(d, id);
            return true;
        }
        return false;
    };
    auto result = panel.show(hwnd);
    if (!currentBatch()) return;
    if (result == 906 && !batch->busy) {
        std::erase(workspace.transfers, batch);
        redraw();
    }
    if (result == 907 && chosen.size() == 1 && !chosen.front()->remote.empty()) {
        const auto& path = chosen.front()->local;
        auto parent = path.substr(0, path.rfind(L'\\') + 1);
        if (!localTransferPath(path) || reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd, L"open", parent.c_str(),
            nullptr, nullptr, SW_SHOWNORMAL)) <= 32) clipNotice(tr(L"无法打开目录", L"Cannot open folder."));
    }
    if (result == 905 && activeBatch == batch) cancelTransfer();
    if (result == 904 && activeBatch == batch) cancelItems(chosen);
    if (result == IDOK && canRun() && current()) retryFiles(batch, std::move(chosen));
}

void Window::cancelItems(const TransferItems& items) {
    if (!activeBatch || !richTransfer || fileIndex >= fileQueue.size()) return;
    auto currentItem = fileQueue[fileIndex];
    for (size_t i = fileIndex + 1; i < fileQueue.size(); ++i) {
        auto& item = fileQueue[i];
        if (std::ranges::find(items, item) != items.end()) item->skip();
    }
    if (std::ranges::find(items, currentItem) == items.end()) return;
    cancelClipboardRequest();
    richTransfer = false;
    currentItem->stop(ClipCode::Changed);
    advanceQueue();
}

void Window::retryFiles(std::shared_ptr<TransferBatch> batch, TransferItems items) {
    if (!canTransferFiles() || !current() || transferDeadline || pendingCopy || batch->busy ||
        batch->target != transferTarget() || items.empty()) return;
    resetInput();
    activeBatch = batch;
    batch->busy = true;
    fileQueue = std::move(items);
    uploadDirectory = batch->directory;
    try {
        if (!uploadDirectory.empty()) return scanFiles();
        if (!clipboardFocus(hwnd)) {
            clearFileQueue();
            return clipNotice(tr(L"请将远程窗口切回前台，再重试接收", L"Bring the remote window to the front and retry."));
        }
        clipSequence = clipboardSequence(hwnd);
        allowFinderKey = true;
        requestFinderPath(FinderRequest::Retry);
        if (!pendingCopy) clearFileQueue();
    } catch (ClipCode code) {
        nativeResult({code});
    }
}
} // namespace fit
