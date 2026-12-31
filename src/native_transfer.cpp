#include "window.hpp"
#include "dialog.hpp"
#include "windows_clip.hpp"
#include "native_image.hpp"
#include "transfer_paths.hpp"
#include "clipboard_files.hpp"

#include <commdlg.h>
#include <cwchar>
#include <shobjidl.h>
#include <wrl/client.h>

namespace fit {
namespace {
struct Clipboard {
    explicit Clipboard(HWND window) : open(OpenClipboard(window) != FALSE) {}
    ~Clipboard() { if (open) CloseClipboard(); }
    bool open;
};

void copyImage(HWND hwnd, DWORD sequence, std::string& data) {
    auto mem = decodeBitmap(data);
    Clipboard lock(hwnd);
    if (lock.open && GetClipboardSequenceNumber() == sequence && EmptyClipboard() &&
        SetClipboardData(CF_DIB, mem)) return;
    GlobalFree(mem);
    if (lock.open && GetClipboardSequenceNumber() != sequence) throw ClipCode::Changed;
    throw ClipCode::Busy;
}

std::vector<std::wstring> choosePaths(HWND hwnd, bool folder, const wchar_t* title, bool multiple = false) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IFileOpenDialog> dialog;
    DWORD flags = FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT |
                  FOS_PATHMUSTEXIST | FOS_NODEREFERENCELINKS;
    flags |= folder ? FOS_PICKFOLDERS : (FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST);
    if (multiple) flags |= FOS_ALLOWMULTISELECT;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) ||
        FAILED(dialog->SetOptions(flags)) || FAILED(dialog->SetTitle(title))) throw ClipCode::Failed;
    auto status = dialog->Show(hwnd);
    if (status == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    ComPtr<IShellItemArray> items;
    DWORD count{};
    if (FAILED(status) || FAILED(dialog->GetResults(&items)) || FAILED(items->GetCount(&count)))
        throw ClipCode::Failed;
    if (count > fileCountLimit) throw ClipCode::TooMany;
    std::vector<std::wstring> paths;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        PWSTR text{};
        if (FAILED(items->GetItemAt(i, &item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &text)))
            throw ClipCode::InvalidFile;
        paths.emplace_back(text);
        CoTaskMemFree(text);
    }
    return paths;
}

std::wstring saveAs(HWND hwnd, const std::wstring& title, const std::wstring& name) {
    wchar_t path[32768]{};
    if (validLocalName(name)) std::copy(name.begin(), name.end(), path);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd;
    dialog.lpstrTitle = title.c_str();
    dialog.lpstrFile = path;
    dialog.nMaxFile = std::size(path);
    dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_DONTADDTORECENT | OFN_NODEREFERENCELINKS;
    if (!GetSaveFileNameW(&dialog)) {
        if (CommDlgExtendedError()) throw ClipCode::Failed;
        return {};
    }
    return path;
}

bool waitingForMac(const FileProgress& p) {
    return p.ready && p.bytes == p.total && p.items == p.itemCount;
}

std::wstring fileSize(uint64_t bytes) {
    if (bytes < 1024) return std::to_wstring(bytes) + L" B";
    wchar_t value[48]{};
    if (bytes < 1024 * 1024)
        std::swprintf(value, std::size(value), L"%.1f KiB", bytes / 1024.);
    else if (bytes < 1024 * 1024 * 1024)
        std::swprintf(value, std::size(value), L"%.1f MiB", bytes / (1024. * 1024.));
    else std::swprintf(value, std::size(value), L"%.2f GiB", bytes / (1024. * 1024. * 1024.));
    return value;
}

struct TransferReview {
    bool chinese;
    std::wstring title, summary, paths;
    std::optional<std::string> directory; // Only uploads have an editable destination.
    std::wstring hint{}, details{};
    bool locked{};
    std::vector<std::wstring> morePaths{};
    std::optional<bool> stopOnInput{}; // Only reviewed saves can be retried from Tasks.

    void addUploadLine(std::wstring line) {
        // Keep long manifests out of a single multiline Win32 edit control.
        // Never split a path across pages, even for a very long path.
        auto& page = morePaths.empty() ? paths : morePaths.back();
        if (!page.empty() && page.size() + line.size() + 2 > 16 * 1024) {
            morePaths.push_back(std::move(line));
            return;
        }
        if (!page.empty()) page += L"\r\n";
        page += line;
    }

    size_t addFolderWarnings(const UploadPlan& plan) {
        if (plan.directories < 2) return 0;
        const auto& root = plan.items.front().path;
        auto name = plan.alternateName.empty() ? root.substr(root.rfind(L'\\') + 1) : plan.alternateName;
        size_t affected = 0;
        // In pre-order only a nonempty directory has a deeper next item.
        // On the tested Mac the root is stamped again after the transfer.
        for (size_t i = 1; i + 1 < plan.items.size(); ++i) {
            const auto& dir = plan.items[i];
            if (!dir.directory || plan.items[i + 1].depth <= dir.depth) continue;
            ++affected;
            auto label = chinese ? L"  ·  修改时间可能变化    " : L"  ·  Date may change    ";
            addUploadLine(label + name + dir.path.substr(root.size()));
        }
        return affected;
    }

    void useFinderSelection(std::string path) {
        directory = std::move(path);
        hint = chinese ? L"路径来自访达选中项，请确认它是目标文件夹。"
                       : L"Check that the path from your Finder selection is the intended folder.";
    }
};

enum class ReviewChoice { Cancel, Confirm, Finder };

ReviewChoice confirmFiles(HWND hwnd, TransferReview& review, bool pacedUpload = false) {
    const bool send = review.directory.has_value(), zh = review.chinese;
    auto kind = send ? Dialog::Send : review.stopOnInput.has_value() ? Dialog::SaveFiles : Dialog::Receive;
    Dialog box{kind, zh, review.title};
    struct Folder { const wchar_t *zh, *en, *path; };
    static constexpr Folder folders[] = {
        {L"下载", L"Downloads", L"~/Downloads"},
        {L"桌面", L"Desktop", L"~/Desktop"},
        {L"文稿", L"Documents", L"~/Documents"},
        {L"图片", L"Pictures", L"~/Pictures"},
    };
    auto updatePath = [&](HWND dialog) {
        wchar_t path[4097]{};
        GetDlgItemTextW(dialog, 403, path, std::size(path));
        EnableWindow(GetDlgItem(dialog, IDOK), path[0] != 0);
        box.selectedButton = 0;
        for (int i = 0; i < int(std::size(folders)); ++i) {
            if (std::wstring_view(path) == folders[i].path) box.selectedButton = 407 + i;
            InvalidateRect(GetDlgItem(dialog, 407 + i), nullptr, FALSE);
        }
        box.invalidPath = false;
        auto hint = review.hint.empty() ? review.details : review.hint + L"\r\n" + review.details;
        SetDlgItemTextW(dialog, 405, hint.c_str());
        InvalidateRect(dialog, nullptr, FALSE);
    };
    bool ready = false;
    size_t page = 0;
    auto showPaths = [&](HWND dialog) {
        const auto& paths = page ? review.morePaths[page - 1] : review.paths;
        SetDlgItemTextW(dialog, 402, paths.c_str());
        for (int id : {411, 412})
            ShowWindow(GetDlgItem(dialog, id), send && !review.morePaths.empty() ? SW_SHOW : SW_HIDE);
        if (!send || review.morePaths.empty()) return;
        auto status = std::to_wstring(page + 1) + L"/" + std::to_wstring(review.morePaths.size() + 1);
        SetDlgItemTextW(dialog, 411, zh ? L"上一页" : L"Previous");
        SetDlgItemTextW(dialog, 412, ((zh ? L"下一页  " : L"Next  ") + status).c_str());
        EnableWindow(GetDlgItem(dialog, 411), page > 0);
        EnableWindow(GetDlgItem(dialog, 412), page < review.morePaths.size());
        ShowScrollBar(GetDlgItem(dialog, 402), SB_VERT, TRUE);
    };
    box.initialize = [&](HWND dialog) {
        auto summary = review.summary;
        if (pacedUpload) summary += zh ? L"  ·  上传最高约 4 Mb/s" : L"  ·  Upload up to ~4 Mb/s";
        SetDlgItemTextW(dialog, 401, summary.c_str());
        if (review.paths.ends_with(L"\r\n")) review.paths.resize(review.paths.size() - 2);
        showPaths(dialog);
        SetDlgItemTextW(dialog, IDCANCEL, zh ? L"取消" : L"Cancel");
        if (kind == Dialog::SaveFiles) {
            SetDlgItemTextW(dialog, 413, zh ? L"在 Mac 画面中点击、按键或滚动时停止本批接收"
                                           : L"Stop on input to the Mac (click, keypress or scroll)");
            SetDlgItemTextW(dialog, 414, zh ? L"保留已完成项。未完成项可在「传输 → 查看任务」从头重试。"
                                           : L"Finished items stay saved. Retry the rest from scratch in View tasks.");
        } else {
            ShowWindow(GetDlgItem(dialog, 413), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 414), SW_HIDE);
        }
        if (send) {
            SetDlgItemTextW(dialog, IDOK, zh ? L"发送" : L"Send");
            SetDlgItemTextW(dialog, 404, zh ? L"Mac 目标文件夹" : L"Destination folder on Mac");
            SendDlgItemMessageW(dialog, 403, EM_SETLIMITTEXT, 4096, 0);
            SetDlgItemTextW(dialog, 403, toWindows(*review.directory).c_str());
            SetDlgItemTextW(dialog, 406, zh ? L"在访达中选择…" : L"Choose in Finder…");
            for (int i = 0; i < int(std::size(folders)); ++i)
                SetDlgItemTextW(dialog, 407 + i, zh ? folders[i].zh : folders[i].en);
            updatePath(dialog);
            ready = !review.locked;
            if (review.locked) {
                SendDlgItemMessageW(dialog, 403, EM_SETREADONLY, TRUE, 0);
                for (int id = 406; id <= 410; ++id) EnableWindow(GetDlgItem(dialog, id), FALSE);
            }
        } else {
            ShowWindow(GetDlgItem(dialog, 403), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 404), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 406), SW_HIDE);
            for (int i = 0; i < int(std::size(folders)); ++i)
                ShowWindow(GetDlgItem(dialog, 407 + i), SW_HIDE);
            SetDlgItemTextW(dialog, 405, zh ?
                L"大小和类型未知，文件夹含隐藏项。请核对路径。\r\n每个文件须小于 4 GiB。接收大文件可能拖慢画面。" :
                L"Size and type unknown. Includes hidden items. Check paths.\r\n"
                L"Each file must be under 4 GiB. Large files may delay updates.");
            SetDlgItemTextW(dialog, IDOK, zh ? L"接收" : L"Receive");
        }
    };
    box.command = [&](HWND dialog, int id, int event) {
        if (kind == Dialog::SaveFiles && id == IDOK && event == BN_CLICKED)
            review.stopOnInput = IsDlgButtonChecked(dialog, 413) == BST_CHECKED;
        if (send && (id == 411 || id == 412) && event == BN_CLICKED) {
            if (id == 411 && page) --page;
            if (id == 412 && page < review.morePaths.size()) ++page;
            showPaths(dialog);
            return true;
        }
        if (ready && id >= 407 && id < 407 + int(std::size(folders)) && event == BN_CLICKED) {
            SetDlgItemTextW(dialog, 403, folders[id - 407].path);
            return true;
        }
        if (ready && id == 403 && event == EN_CHANGE) {
            review.hint.clear();
            updatePath(dialog);
            return true;
        }
        if (!send || (id != IDOK && id != 406) || event != BN_CLICKED) return false;
        wchar_t text[4097]{};
        GetDlgItemTextW(dialog, 403, text, std::size(text));
        auto value = fromWindows(text).text;
        if (id == 406) {
            review.directory = std::move(value);
            EndDialog(dialog, id);
            return true;
        }
        if (value.ends_with('/')) value.pop_back();
        if (!validMacPath(value) || value.find_first_of("\\\t") != value.npos) {
            box.invalidPath = true;
            SetDlgItemTextW(dialog, 405, zh ? L"请输入完整路径，例如 ~/Downloads 或 /Users/me/Documents。"
                : L"Enter a path such as ~/Downloads or /Users/me/Documents.");
            SetFocus(GetDlgItem(dialog, 403));
            InvalidateRect(dialog, nullptr, FALSE);
            return true;
        }
        review.directory = std::move(value);
        return false;
    };
    auto status = box.show(hwnd);
    if (status == -1) throw ClipCode::Failed;
    if (status == 406) return ReviewChoice::Finder;
    return status == IDOK ? ReviewChoice::Confirm : ReviewChoice::Cancel;
}
} // namespace

struct Window::UploadScan {
    TransferReview review{};
    std::atomic<uint64_t> checkedBytes{};
    uint64_t displayedBytes{};
    std::vector<std::shared_ptr<const UploadPlan>> plans;
    size_t count{}, folders{}, hidden{};
    uint64_t bytes{};
    std::optional<ClipCode> error;
};

bool Window::canTransferFiles() const {
    return viewing && session && !inputPaused() && !readOnly && clip.full() &&
           session->encrypted && session->appleFiles;
}

void Window::dropFiles(HDROP drop) {
    POINT at{};
    if (!DragQueryPoint(drop, &at) || at.x < 0 || at.y < toolsBottom() ||
        at.x >= visibleWidth() || at.y >= height) return;
    auto position = view.remote(int(at.x), int(at.y) - top());
    if (!position) return;
    auto paths = droppedPaths(drop);
    // The source window may still be active. Only accept a deliberate drop
    // on the visible tab, and never forward input if activation was refused.
    if (!current()) {
        if (GetActiveWindow()) SetActiveWindow(hwnd);
        else SetForegroundWindow(hwnd);
        if (!current() || !canTransferFiles()) return;
    }
    if (!session->appleDrop) return sendFiles(std::move(paths));
    if (session->picture().resizeStatus == ResizeStatus::Pending || (highPerformance && !session->mediaActive))
        return clipNotice(tr(L"请等画面调整完成后再拖放", L"Wait for the display to update before dropping files."),
                          NoticeKind::Display);
    resetInput();
    pendingDropPaths = std::move(paths);
    transferDeadline = GetTickCount64() + 2500;
    session->dropAt(*position, canvas.desktopSize());
    clipNotice(tr(L"正在确认 Mac 拖放位置…", L"Checking the drop location on Mac…"), NoticeKind::Drop);
}

void Window::finishDrop(ClipResult result) {
    auto paths = std::move(pendingDropPaths);
    pendingDropPaths.clear();
    if (result.code == ClipCode::Timeout) cancelClipboardRequest();
    transferDeadline = 0;
    if (noticeKind == NoticeKind::Drop) notice.clear();
    if (!current() || !canTransferFiles()) return;
    try {
        sendFiles(std::move(paths), UploadSource::Drop,
                  result.code == ClipCode::DropTarget ? std::move(result.text) : std::string{});
    } catch (ClipCode error) {
        nativeResult({error});
    }
}

void Window::sendFiles(std::vector<std::wstring> paths, UploadSource source, std::string destination) {
    if (paths.empty() || !canTransferFiles() || transferDeadline) return;
    if (paths.size() > fileCountLimit) throw ClipCode::TooMany;
    resetInput();
    auto before = interruptions;
    TransferItems items;
    std::set<std::wstring> names;
    for (const auto& path : paths) {
        auto name = path.substr(path.rfind(L'\\') + 1);
        auto resolved = resolveName(path, {}, name, names);
        if (!resolved || !canTransferFiles() || before != interruptions || !current()) return;
        auto item = std::make_shared<TransferItem>(path);
        if (resolved->empty()) item->skip();
        else if (*resolved != name) item->alternateName = *resolved;
        items.push_back(std::move(item));
    }
    uploadSource = source;
    uploadDirectory = std::move(destination);
    fileQueue = std::move(items);
    scanFiles();
}

void Window::scanFiles() {
    fileTitle = tr(L"正在检查文件和文件夹…", L"Checking files and folders…");
    fileDetails = tr(L"核对后再发送，可随时取消", L"Review before sending. You can cancel at any time.");
    fileMeter = FileMeter(GetTickCount64());
    transferDeadline = fileMeter.deadline();
    scan = std::make_shared<UploadScan>();
    redraw();
    try {
        scanWorker = std::jthread([result = scan, items = fileQueue, retry = bool(activeBatch), target = hwnd,
                                    generation = ++scanGeneration](std::stop_token stop) {
            try {
                size_t units = 0;
                for (auto& item : items) {
                    if (item->state() == TaskState::Skipped) {
                        result->plans.push_back({});
                        continue;
                    }
                    const auto& path = item->local;
                    auto plan = scanUpload(path, stop, &result->checkedBytes);
                    if (retry && (!item->upload || !sameSource(*item->upload, *plan)))
                        throw ClipCode::SourceChanged;
                    plan->alternateName = item->alternateName;
                    result->count += plan->items.size();
                    units += plan->pathUnits;
                    if (result->count > treeLimit || units > pathBudget) throw ClipCode::TreeLimit;
                    result->bytes += plan->bytes;
                    result->folders += plan->directories;
                    result->hidden += plan->hidden;
                    result->plans.push_back(std::move(plan));
                }
            } catch (ClipCode code) {
                result->error = code;
            } catch (const std::exception&) {
                result->error = ClipCode::Failed;
            }
            if (!stop.stop_requested()) PostMessageW(target, scanEvent, generation, 0);
        });
    } catch (const std::system_error&) {
        throw ClipCode::Failed;
    }
}

void Window::uploadScanned(WPARAM generation) {
    if (!scan || generation != scanGeneration || !scanWorker.joinable()) return;
    scanWorker.join();
    if (!canTransferFiles()) return cancelTransfer();
    try {
        if (scan->error) {
            auto index = scan->plans.size();
            auto code = *scan->error;
            if (index >= fileQueue.size()) throw code;
            auto item = fileQueue[index];
            item->error = code;
            nativeResult({code});
            return clipNotice((item->savedName() + L" · " + notice).c_str());
        }
        if (uploadSource == UploadSource::Clipboard && clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
        // The file channel needs a path. Neither the default nor a selected item
        // identifies Finder's frontmost folder, so both require explicit review.
        auto& review = scan->review;
        review = {chinese, tr(L"发送到 Mac", L"Send to Mac"), {}, {}, {}};
        review.title += L" · " + displayName;
        if (activeBatch) {
            review.locked = true;
            review.directory = uploadDirectory;
            review.hint = tr(L"将从头重传所选项目，请确认设备和目标目录。",
                             L"Restart selected items. Check the Mac and destination.");
        } else if (uploadSource == UploadSource::Drop) {
            review.directory = std::move(uploadDirectory);
            review.hint = review.directory->empty()
                ? tr(L"Mac 未确认拖放位置，请选择目标文件夹。", L"Mac did not confirm the drop. Choose a folder.")
                : tr(L"请核对 Mac 返回的拖放位置。", L"Check the drop location returned by the Mac.");
        } else if (uploadDirectory.empty()) {
            review.directory = "~/Downloads";
            review.hint = tr(L"无法识别访达当前目录，请核对上方路径。",
                             L"Cannot detect the current Finder folder. Check the path above.");
        } else {
            review.useFinderSelection(std::move(uploadDirectory));
        }
        review.details = scan->folders
            ? tr(L"文件夹包含子目录和隐藏项。Mac 可能会为重名项目改名。",
                 L"Includes subfolders and hidden items. The Mac may rename duplicates.")
            : tr(L"Mac 可能会为重名文件改名。", L"The Mac may rename duplicate files.");
        auto files = scan->count - scan->folders;
        if (files) review.summary = std::to_wstring(files) +
            tr(L" 个文件   ·   ", files == 1 ? L" file   ·   " : L" files   ·   ");
        if (scan->folders) review.summary += std::to_wstring(scan->folders) +
            tr(L" 个文件夹   ·   ", scan->folders == 1 ? L" folder   ·   " : L" folders   ·   ");
        review.summary += fileSize(scan->bytes);
        if (scan->hidden) review.summary += tr(L"   ·   含隐藏项 ", L"   ·   Hidden items ") + std::to_wstring(scan->hidden);
        for (const auto& entry : fileQueue) {
            auto line = entry->local;
            if (entry->state() == TaskState::Skipped) line += tr(L"  ·  跳过", L"  ·  Skip");
            else if (!entry->alternateName.empty()) line += L"  →  " + entry->alternateName;
            review.addUploadLine(std::move(line));
        }
        size_t affected = 0;
        for (const auto& plan : scan->plans)
            if (plan) affected += review.addFolderWarnings(*plan);
        if (affected) {
            auto count = std::to_wstring(affected);
            review.details = chinese
                ? L"也会发送隐藏项，重名可能改名。" + count + L" 个子目录的修改时间可能变化。"
                : L"Includes hidden items. Names and modification times of " + count +
                  (affected == 1 ? L" subfolder may change." : L" subfolders may change.");
        }
        if (current()) reviewUpload();
        else {
            pendingReview = true;
            transferDeadline = UINT64_MAX;
            fileTitle = tr(L"等待确认", L"Review required");
        }
    } catch (ClipCode code) {
        nativeResult({code});
    }
}

void Window::reviewUpload() {
    // A disconnect can clear the queue inside the modal message loop. Keep the
    // displayed data alive, and only resume the same batch after the dialog.
    auto batch = scan;
    if (!batch || !canTransferFiles()) return cancelTransfer();
    choosingFolder = false;
    transferDeadline = UINT64_MAX;
    resetInput();
    redraw();
    try {
        bool pacedUpload = !highPerformance && session->picture().profile == Profile::Bandwidth;
        auto choice = confirmFiles(hwnd, batch->review, pacedUpload);
        if (batch != scan) return;
        if (choice == ReviewChoice::Cancel || !canTransferFiles() || !current()) return clearFileQueue();
        if (uploadSource == UploadSource::Clipboard && clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
        if (choice == ReviewChoice::Finder) {
            choosingFolder = true;
            fileTitle = tr(L"在访达中单击选中一个文件夹", L"Select one folder in Finder");
            return redraw();
        }
        if (activeBatch && (transferTarget() != activeBatch->target ||
                            *batch->review.directory != activeBatch->directory)) {
            clearFileQueue();
            return clipNotice(tr(L"目标已变，请重新选择文件", L"Destination changed. Select the files again."));
        }
        uploadDirectory = std::move(*batch->review.directory);
        for (size_t i = 0; i < fileQueue.size(); ++i) fileQueue[i]->upload = std::move(scan->plans[i]);
        scan.reset();
        beginFileQueue();
    } catch (ClipCode code) {
        nativeResult({code});
    }
}

void Window::chooseFolder(bool useSelection) {
    if (!choosingFolder) return;
    if (!canTransferFiles()) return cancelTransfer();
    if (uploadSource == UploadSource::Clipboard && clipboardSequence(hwnd) != clipSequence) {
        cancelTransfer();
        return clipStatus(ClipCode::Changed);
    }
    if (!useSelection) {
        cancelClipboardRequest();
        return reviewUpload();
    }
    if (finderRequest != FinderRequest::None) return;
    if (!clipboardFocus(hwnd)) {
        fileTitle = tr(L"请先点击访达中的目标文件夹", L"Click the destination folder in Finder first.");
        return redraw();
    }
    resetInput();
    if (uploadSource != UploadSource::Clipboard) clipSequence = clipboardSequence(hwnd);
    allowFinderKey = true;
    requestFinderPath(FinderRequest::Pick);
}

void Window::finishFinderRequest(ClipResult result) {
    auto request = finderRequest;
    finderRequest = FinderRequest::None;
    auto expected = std::move(finderNames);
    finderNames.clear();
    if (request == FinderRequest::Retry || request == FinderRequest::Manager) {
        if (!canTransferFiles() || !current() || !allowFinderKey || !clipboardFocus(hwnd) ||
            clipboardSequence(hwnd) != clipSequence || result.code != ClipCode::Path || result.paths.empty()) {
            clearFileQueue();
            return clipNotice(tr(L"未获取有效路径，请在访达重新选择", L"Select the items in Finder again."));
        }
        if (request == FinderRequest::Manager) return showFileManager(std::move(result.paths));
        if (!activeBatch || activeBatch->target != transferTarget() ||
            !std::ranges::is_permutation(fileQueue, result.paths, {}, &TransferItem::remote)) {
            clearFileQueue();
            return clipNotice(tr(L"访达选区与重试清单不符，请重新选择", L"Select exactly the same items in Finder."));
        }
        return reviewDownloads(fileQueue);
    }
    if (request == FinderRequest::Pick) {
        if (!choosingFolder || !scan || !canTransferFiles()) return cancelTransfer();
        transferDeadline = UINT64_MAX;
        if (clipboardSequence(hwnd) != clipSequence) {
            cancelTransfer();
            return clipStatus(ClipCode::Changed);
        }
        if (!allowFinderKey || !clipboardFocus(hwnd)) {
            fileTitle = tr(L"选区可能已变化，请重新选择", L"Selection changed. Select again in Finder.");
            return redraw();
        }
        if (result.code != ClipCode::Path || result.paths.size() != 1 || !result.paths.front().starts_with('/')) {
            fileTitle = tr(L"未取得单个路径，请在访达只选一个文件夹", L"Select just one folder in Finder and retry.");
            return redraw();
        }
        scan->review.useFinderSelection(std::move(result.paths.front()));
        return reviewUpload();
    }
    if (!canTransferFiles() || !allowFinderKey || !clipboardFocus(hwnd))
        return clipNotice(tr(L"选区可能已变化，请在访达重新选择", L"Selection may have changed. Select again in Finder."));
    if (clipboardSequence(hwnd) != clipSequence) return clipStatus(ClipCode::Changed);
    if (result.code == ClipCode::TooMany) return nativeResult(std::move(result));
    bool matches = result.code == ClipCode::Path && !result.paths.empty();
    if (request == FinderRequest::Match) {
        matches = matches && result.paths.size() == expected.size();
        for (size_t i = 0; matches && i < expected.size(); ++i) {
            const auto& path = result.paths[i];
            auto& name = expected[i];
            matches = name.find('/') == name.npos ? path.substr(path.rfind('/') + 1) == name : path == name;
        }
    }
    if (!matches) return clipNotice(tr(L"未取得匹配的路径，请在访达重新选择并复制",
                                       L"Paths did not match. Select the items again in Finder."));
    try {
        if (request == FinderRequest::Destination) {
            if (result.paths.size() != 1 || !result.paths.front().starts_with('/'))
                return clipNotice(tr(L"请在访达只选一个目标文件夹", L"Select one destination folder in Finder."));
            return sendFiles(readWindowsFiles(hwnd), UploadSource::Clipboard, std::move(result.paths.front()));
        }
        if (request == FinderRequest::Copy) {
            TransferReview review{chinese, tr(L"从访达复制", L"Copy from Finder"),
                                  std::to_wstring(result.paths.size()) +
                                  tr(L" 个项目将复制到 Windows 剪贴板", L" items for the Windows clipboard"), {}, {}};
            for (const auto& path : result.paths) review.paths += toWindows(path) + L"\r\n";
            if (confirmFiles(hwnd, review) != ReviewChoice::Confirm || !canTransferFiles()) return;
        }
        nativeResult(std::move(result), true);
    } catch (ClipCode code) {
        nativeResult({code});
    }
}

void Window::receiveFiles(std::vector<std::string> paths, bool toClipboard) {
    if (paths.empty()) throw ClipCode::Empty;
    if (!canTransferFiles())
        return clipNotice(tr(L"复制文件需要加密连接及 Mac 文件传输支持",
                             L"File copy requires encryption and Mac file transfer support."));
    std::vector<std::wstring> names;
    for (const auto& path : paths)
        names.push_back(toWindows(path.substr(path.rfind('/') + 1)));
    if (toClipboard) {
        if (clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
        pendingFiles = std::make_shared<ClipboardFiles>(names);
        names = pendingFiles->files();
    } else if (paths.size() == 1) {
        auto title = tr(L"另存为新文件或文件夹   ", L"Save as a new file or folder   ") + toWindows(paths.front());
        names.front() = saveAs(hwnd, title, names.front());
        if (names.front().empty()) return;
    } else {
        TransferReview review{chinese, tr(L"从 Mac 接收", L"Receive from Mac"),
                              std::to_wstring(paths.size()) + tr(L" 个项目", L" items"), {}, {}};
        if (tabbed) review.title += L" · " + displayName;
        for (const auto& path : paths) review.paths += toWindows(path) + L"\r\n";
        if (confirmFiles(hwnd, review) != ReviewChoice::Confirm || !canTransferFiles()) return;
        auto folders = choosePaths(hwnd, true, tr(L"选择保存目录（不覆盖已有文件）",
                                                  L"Choose a folder (existing files are kept)"));
        if (folders.empty()) return;
        auto& folder = folders.front();
        if (!folder.ends_with(L'\\')) folder += L'\\';
        for (auto& name : names) name = folder + name;
    }
    if (!canTransferFiles() || transferDeadline) return;
    TransferItems items;
    for (size_t i = 0; i < paths.size(); ++i)
        items.push_back(std::make_shared<TransferItem>(std::move(names[i]), std::move(paths[i])));
    if (!toClipboard) return reviewDownloads(std::move(items));
    fileQueue = std::move(items);
    beginFileQueue();
}

void Window::showFileManager(std::vector<std::string> paths) {
    if (!canTransferFiles() || transferDeadline || pendingCopy || !current()) return;
    resetInput();
    auto before = interruptions;
    auto local = std::move(selection);
    selection = {};
    Dialog panel{Dialog::Manager, chinese, tr(L"文件管理器", L"File manager")};
    auto refresh = [&](HWND d) {
        std::wstring list;
        for (auto& path : local.windows) list += (list.empty() ? L"" : L"\r\n") + path;
        SetDlgItemTextW(d, 951, list.c_str());
        EnableWindow(GetDlgItem(d, IDOK), !local.windows.empty());
        EnableWindow(GetDlgItem(d, 957), !local.windows.empty());
    };
    panel.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 961, tr(L"Windows · 要发送的项目", L"Windows · Items to send"));
        SetDlgItemTextW(d, 962, (tr(L"Mac · 访达已选项目 · ", L"Mac · Finder selection · ") + displayName).c_str());
        SetDlgItemTextW(d, 963, tr(L"接收到 Windows 文件夹", L"Save to this Windows folder"));
        SetDlgItemTextW(d, 954, tr(L"浏览…", L"Browse…"));
        SetDlgItemTextW(d, 955, tr(L"添加文件", L"Add files"));
        SetDlgItemTextW(d, 956, tr(L"添加文件夹", L"Add folders"));
        SetDlgItemTextW(d, 957, tr(L"清空", L"Clear"));
        SetDlgItemTextW(d, 958, tr(L"读取访达选区（替换 Mac 剪贴板）", L"Get selection (replaces Mac clipboard)"));
        SetDlgItemTextW(d, 959, tr(L"← 另存到 Windows…", L"← Save to Windows…"));
        SetDlgItemTextW(d, IDOK, tr(L"发送到 Mac →", L"Send to Mac →"));
        SetDlgItemTextW(d, IDCANCEL, tr(L"关闭", L"Close"));
        SetDlgItemTextW(d, 405, tr(L"先在访达选中要接收的项目。发送到 Mac 时，下一步可指定目标文件夹。每批最多 256 项。",
            L"Select items in Finder before opening this panel. Choose the Mac destination on the next screen. Up to 256 items."));
        SendDlgItemMessageW(d, 953, EM_SETLIMITTEXT, 32767, 0);
        SetDlgItemTextW(d, 953, local.folder.c_str());
        std::wstring list;
        for (auto& path : paths) list += (list.empty() ? L"" : L"\r\n") + toWindows(path);
        SetDlgItemTextW(d, 952, list.c_str());
        EnableWindow(GetDlgItem(d, 959), !paths.empty());
        refresh(d);
    };
    panel.command = [&](HWND d, int id, int event) {
        if (event != BN_CLICKED) return false;
        if (id == 957) {
            local.windows.clear();
            refresh(d);
            return true;
        }
        if (id >= 954 && id <= 956) {
            try {
                auto picked = choosePaths(d, id != 955, panel.title.c_str(), id == 956);
                if (picked.empty()) return true;
                if (id == 954) SetDlgItemTextW(d, 953, picked.front().c_str());
                else {
                    if (local.windows.size() + picked.size() > fileCountLimit) throw ClipCode::TooMany;
                    for (auto& path : picked)
                        if (std::ranges::find(local.windows, path) == local.windows.end()) local.windows.push_back(path);
                    refresh(d);
                }
            } catch (ClipCode code) {
                SetDlgItemTextW(d, 405, code == ClipCode::TooMany ? tr(L"每批最多 256 个项目", L"Select up to 256 items.")
                    : tr(L"请重新选择本机路径", L"Select a local path again."));
            }
            return true;
        }
        if (id == 958 || id == 959) {
            local.folder = getText(GetDlgItem(d, 953));
            if (!local.folder.empty() && !local.folder.ends_with(L'\\')) local.folder += L'\\';
            if (id == 959 && (local.folder.empty() || !localTransferPath(local.folder + L"test"))) {
                SetDlgItemTextW(d, 405, tr(L"请选择可用的本机保存目录，不能使用链接。", L"Choose an existing local folder without links."));
                SetFocus(GetDlgItem(d, 953));
                return true;
            }
            EndDialog(d, id);
            return true;
        }
        return false;
    };
    auto choice = panel.show(hwnd);
    if (!canTransferFiles() || !current() || interruptions != before || transferDeadline || pendingCopy) return;
    try {
        if (choice == IDOK) return sendFiles(std::move(local.windows));
        if (choice == 958) {
            clipSequence = clipboardSequence(hwnd);
            allowFinderKey = true;
            requestFinderPath(FinderRequest::Manager);
            if (pendingCopy) selection = std::move(local);
        } else if (choice == 959 && !paths.empty()) {
            TransferItems items;
            for (auto& path : paths) {
                auto name = toWindows(path.substr(path.rfind('/') + 1));
                if (!validLocalName(name)) throw ClipCode::InvalidFile;
                items.push_back(std::make_shared<TransferItem>(local.folder + name, path));
            }
            reviewDownloads(std::move(items));
        }
    } catch (ClipCode code) {
        nativeResult({code});
    }
}

std::optional<std::wstring> Window::resolveName(const std::wstring& source, const std::wstring& parent,
                                                 const std::wstring& name, std::set<std::wstring>& reserved) {
    const bool local = !parent.empty();
    auto available = [&](const std::wstring& candidate) {
        if (reserved.contains(nameKey(candidate))) return false;
        if (!local) return true;
        if (!localTransferPath(parent + candidate)) throw ClipCode::InvalidFile;
        if (GetFileAttributesW((parent + candidate).c_str()) != INVALID_FILE_ATTRIBUTES) return false;
        if (GetLastError() != ERROR_FILE_NOT_FOUND) throw ClipCode::Failed;
        return true;
    };
    auto accept = [&](const std::wstring& candidate) {
        reserved.insert(nameKey(candidate));
        return parent + candidate;
    };
    if (available(name)) return accept(name);
    auto dot = name.rfind(L'.');
    if (dot == 0 || dot == name.npos) dot = name.size();
    std::wstring alternative;
    for (int n = 2; n <= 9999; ++n) {
        auto candidate = name.substr(0, dot) + L" (" + std::to_wstring(n) + L")" + name.substr(dot);
        if (candidate.size() > 255) break;
        if (available(candidate)) { alternative = std::move(candidate); break; }
    }
    Dialog conflict{Dialog::Conflict, chinese, tr(L"已存在同名项目", L"Name already in use")};
    conflict.initialize = [&](HWND d) {
        SetDlgItemTextW(d, 401, tr(L"原文件将保留。可跳过此项或另存为新名称。",
            L"Keep the original. Skip this item or save a second copy."));
        SetDlgItemTextW(d, 402, (source + L"\r\n→ " + parent + name).c_str());
        SetDlgItemTextW(d, 405, alternative.empty() ? tr(L"请缩短文件名后重试", L"Shorten the name first.")
                                                   : (parent + alternative).c_str());
        SetDlgItemTextW(d, 701, tr(L"跳过", L"Skip"));
        SetDlgItemTextW(d, IDCANCEL, tr(L"取消", L"Cancel"));
        SetDlgItemTextW(d, IDOK, tr(L"保留两份", L"Keep both"));
        EnableWindow(GetDlgItem(d, IDOK), !alternative.empty());
    };
    conflict.command = [](HWND d, int id, int) {
        if (id != 701) return false;
        EndDialog(d, id);
        return true;
    };
    auto choice = conflict.show(hwnd);
    if (choice == 701) return std::wstring{};
    if (choice != IDOK || alternative.empty()) return std::nullopt;
    return accept(alternative);
}

void Window::reviewDownloads(TransferItems items) {
    if (!canTransferFiles() || !current() || items.empty() || items.size() > fileCountLimit)
        return clearFileQueue();
    auto before = interruptions;
    auto ready = [&] { return canTransferFiles() && current() && before == interruptions; };
    TransferReview review{chinese, tr(L"另存到 Windows · ", L"Save to Windows · ") + displayName,
        std::to_wstring(items.size()) + tr(L" 个项目 · 不覆盖已有文件", L" items · No overwrites"), {}, {}};
    review.stopOnInput = false;
    std::set<std::wstring> reserved;
    std::vector<std::wstring> destinations;
    transferDeadline = UINT64_MAX;
    try {
        for (auto& item : items) {
            const auto& target = item->local;
            auto split = target.rfind(L'\\') + 1;
            auto resolved = resolveName(toWindows(item->remote), target.substr(0, split), target.substr(split), reserved);
            if (!resolved || !ready()) return cancelTransfer();
            auto& path = *resolved;
            destinations.push_back(path);
            review.paths += toWindows(item->remote) + L"\r\n  → " +
                (path.empty() ? tr(L"跳过", L"Skip") : path) + L"\r\n";
        }
        if (confirmFiles(hwnd, review) != ReviewChoice::Confirm || !ready()) return cancelTransfer();
        for (size_t i = 0; i < items.size(); ++i) {
            if (destinations[i].empty()) items[i]->skip();
            else items[i]->local = std::move(destinations[i]);
        }
        fileQueue = std::move(items);
        if (*review.stopOnInput) stopDownloadOnInput = std::stop_source{};
        transferDeadline = 0;
        beginFileQueue();
    } catch (ClipCode code) {
        transferDeadline = 0;
        nativeResult({code});
    }
}

TransferTarget Window::transferTarget() const {
    return {fullAddress(host), sessionUser, sessionAlias};
}

void Window::beginFileQueue() {
    // Clipboard files are a single temporary selection. Never retain cache
    // paths or count them as files saved to the user's Windows folder.
    if (!pendingFiles && !activeBatch) {
        activeBatch = std::make_shared<TransferBatch>(transferTarget(), uploadDirectory, fileQueue, true);
        workspace.transfers.push_back(activeBatch);
    }
    while (fileIndex < fileQueue.size() && fileQueue[fileIndex]->state() == TaskState::Skipped) ++fileIndex;
    if (fileIndex == fileQueue.size()) {
        clearFileQueue();
        return clipNotice(tr(L"已跳过全部项目", L"All items skipped."));
    }
    nextFile();
}

void Window::clearFileQueue(ClipCode reason) {
    selection = {};
    if (activeBatch) {
        if (fileIndex < fileQueue.size()) fileQueue[fileIndex]->stop(reason);
        activeBatch->busy = false;
        activeBatch.reset();
    }
    pendingReview = false;
    if (scanWorker.joinable()) {
        scanWorker.request_stop();
        scanWorker.join();
    }
    if (scan) transferDeadline = 0;
    scan.reset();
    choosingFolder = false;
    uploadDirectory.clear();
    savedNames.clear();
    uploadSource = UploadSource::Picker;
    stopDownloadOnInput = std::stop_source{std::nostopstate};
    pendingFiles.reset();
    fileQueue.clear();
    fileIndex = 0;
    fileTitle.clear();
    fileDetails.clear();
    redraw();
}

void Window::nextFile() {
    if (!canTransferFiles()) return cancelTransfer();
    auto& item = *fileQueue.at(fileIndex);
    item.start();
    richTransfer = true;
    auto now = GetTickCount64();
    fileMeter = FileMeter(now);
    transferFill.move(0, now, 0);
    if (pendingFiles) fileTitle = tr(L"正在复制到 Windows ", L"Copying to Windows ");
    else fileTitle = item.remote.empty() ? tr(L"发送 ", L"Sending ") : tr(L"接收 ", L"Receiving ");
    fileTitle += std::to_wstring(fileIndex + 1) + L"/" + std::to_wstring(fileQueue.size()) +
                 L"   ·   " + item.local.substr(item.local.rfind(L'\\') + 1);
    if (item.remote.empty()) session->uploadFile(item.local, uploadDirectory, item.upload, item.receipt);
    else session->downloadFile(item.remote, item.local, pendingFiles, item.receipt, stopDownloadOnInput);
    updateFileMeter(now);
}

void Window::advanceQueue() {
    while (++fileIndex < fileQueue.size()) {
        if (fileQueue[fileIndex]->state() != TaskState::Skipped) return nextFile();
    }
    if (pendingFiles) {
        auto code = writeWindowsFiles(hwnd, clipSequence, pendingFiles->files());
        if (code != ClipCode::File) throw code;
        publishedFiles = std::move(pendingFiles);
        clearFileQueue();
        return clipNotice(tr(L"文件已就绪，请按 Ctrl+V 粘贴。粘贴前勿复制其他内容或退出",
                             L"Files ready. Paste with Ctrl+V before copying again or exiting."), NoticeKind::FilesReady);
    }
    std::wstring message;
    const auto skipped = activeBatch ? activeBatch->count(TaskState::Skipped) : 0;
    const auto last = std::find_if(fileQueue.rbegin(), fileQueue.rend(),
        [](const auto& item) { return item->state() == TaskState::Complete; });
    NoticeKind kind = NoticeKind::General;
    if (activeBatch && activeBatch->remaining())
        message = tr(L"部分项目未完成，请查看任务", L"Some items remain. See View tasks.");
    else if (last == fileQueue.rend())
        message = tr(L"没有新完成的项目", L"No new items completed.");
    else if (!savedNames.empty()) {
        message = tr(L"Mac 已改名为 ", L"Renamed by Mac to ") + savedNames;
        if (!skipped) kind = NoticeKind::Success;
    }
    else {
        const auto count = activeBatch ? activeBatch->count(TaskState::Complete) : 1;
        if (count > 1) message = tr(L"已完成 ", L"Completed ") + std::to_wstring(count) + L"   ·   ";
        if (!(*last)->remote.empty()) {
            savedDownload = *last;
            kind = NoticeKind::DownloadSaved;
            message += tr(L"已保存 ", L"Saved ") + (*last)->savedName();
        } else {
            message += tr(L"已发送 ", L"Sent ") + (*last)->savedName() +
                       tr(L" 到 ", L" to ") + toWindows(uploadDirectory);
            if (!skipped) kind = NoticeKind::Success;
        }
    }
    if (skipped) message += tr(L"   ·   已跳过 ", L"   ·   Skipped ") + std::to_wstring(skipped);
    clearFileQueue();
    clipNotice(message.c_str(), kind);
}

void Window::updateFileMeter(uint64_t now) {
    if (scan && scanWorker.joinable()) {
        auto bytes = scan->checkedBytes.load();
        if (bytes > scan->displayedBytes) {
            scan->displayedBytes = bytes;
            transferDeadline = FileMeter(now).deadline();
            fileDetails = tr(L"已检查 ", L"Checked ") + fileSize(bytes) + tr(L"   ·   可随时取消", L"   ·   Cancel at any time");
        }
        return;
    }
    fileMeter.update(session->fileProgress(), now);
    transferDeadline = fileMeter.deadline();
    auto p = fileMeter.progress;
    fileDetails = tr(L"正在准备…", L"Preparing…");
    if (p.ready) {
        if (p.itemCount > 1) fileTitle = tr(L"项目 ", L"Selection ") +
            std::to_wstring(fileIndex + 1) + L"/" + std::to_wstring(fileQueue.size()) +
            L"   ·   " + std::to_wstring(p.items) + L"/" + std::to_wstring(p.itemCount) +
            tr(L" 项   ·   ", L" entries   ·   ") +
            fileQueue[fileIndex]->savedName() + L"  /  " + p.currentName;
        auto percent = p.total ? 100 * p.bytes / p.total : 100 * p.items / std::max<size_t>(1, p.itemCount);
        fileDetails = !percent && p.bytes ? L"<1%" : std::to_wstring(percent) + L"%";
        fileDetails += L"    " + fileSize(p.bytes) + L" / " + fileSize(p.total);
        if (waitingForMac(p))
            fileDetails = tr(L"等待 Mac 确认…    ", L"Waiting for Mac…    ") + fileSize(p.bytes);
        else if (auto speed = fileMeter.rate(now)) {
            auto seconds = fileMeter.remaining(now);
            fileDetails += L"    " + fileSize(speed) + L"/s" + tr(L"    约剩 ", L"    ETA ");
            if (seconds >= 60) fileDetails += std::to_wstring(seconds / 60) + tr(L" 分 ", L"m ");
            fileDetails += std::to_wstring(seconds % 60) + tr(L" 秒", L"s");
        } else fileDetails += tr(L"    等待数据…", L"    Waiting for data…");
    }
    fileQueue[fileIndex]->progress = fileDetails;
    if (p.itemCount > 1) fileQueue[fileIndex]->progress += L"   ·   " + p.currentName;
    redraw();
}

void Window::drawFolderPicker() {
    float w = std::min(616.f, visibleWidth() / scale - 20.f);
    const bool compact = w < 580;
    const float h = compact ? 128.f : 76.f;
    float x = (visibleWidth() / scale - w) / 2, y = height / scale - 22 - h;
    auto panel = box(x, y, w, h);
    canvas.fill(panel, ui.surface, 10);
    canvas.outline(panel, ui.border, 10);
    buttons.push_back({FilePanel, panel});
    bool reading = finderRequest == FinderRequest::Pick;
    auto title = reading ? tr(L"正在读取访达选中项…", L"Reading the Finder selection…") : fileTitle.c_str();
    float textWidth = w - (compact ? 32 : 268);
    canvas.label(title, box(x + 16, y + 12, textWidth, 24), 14, ui.ink, true);
    canvas.paragraph(tr(L"使用所选项会将路径复制到 Mac 剪贴板", L"This replaces the Mac clipboard with the path."),
                     box(x + 16, y + 37, textWidth, compact ? 40 : 24), 13, ui.muted);
    float buttonY = y + (compact ? 80 : 20);
    auto back = box(x + w - 238, buttonY, 76, 36);
    auto use = box(x + w - 152, buttonY, 136, 36);
    canvas.fill(back, pressed == BackToReview || hover == BackToReview ? ui.hover : ui.raised, 7);
    canvas.center(tr(L"返回", L"Back"), back, 13, ui.ink, true);
    buttons.push_back({BackToReview, back});
    bool hot = pressed == UseFolder || hover == UseFolder;
    canvas.fill(use, reading ? ui.raised : hot ? ui.primaryHot : ui.primary, 7);
    canvas.center(tr(L"使用所选文件夹", L"Use selection"), use, 13, reading ? ui.disabled : ui.primaryInk, true);
    if (!reading) buttons.push_back({UseFolder, use});
}

void Window::drawSavedDownload() {
    float w = std::min(560.f, visibleWidth() / scale - 20.f);
    float x = (visibleWidth() / scale - w) / 2, y = height / scale - 80;
    auto panel = box(x, y, w, 54);
    canvas.fill(panel, ui.surface, 9);
    canvas.outline(panel, ui.border, 9);
    buttons.push_back({FilePanel, panel});
    drawSuccessMark(box(x + 14, y, 20, 54));
    canvas.label(notice, box(x + 42, y, w - 204, 54), 14, ui.ink, true);
    auto open = box(x + w - 150, y + 9, 138, 36);
    bool hot = pressed == OpenFolder || hover == OpenFolder;
    canvas.fill(open, hot ? ui.primaryHot : ui.primary, 7);
    canvas.center(tr(L"打开所在文件夹", L"Open folder"), open, 14, ui.primaryInk, true);
    buttons.push_back({OpenFolder, open});
}

void Window::drawFileMeter() {
    if (choosingFolder) return drawFolderPicker();
    if (transferDeadline == UINT64_MAX) return; // The review dialog owns cancellation now.
    float w = std::min(560.f, visibleWidth() / scale - 20.f);
    float x = (visibleWidth() / scale - w) / 2, y = height / scale - 106;
    auto panel = box(x, y, w, 84);
    canvas.fill(panel, ui.surface, 10);
    canvas.outline(panel, ui.border, 10);
    buttons.push_back({FilePanel, panel});
    auto title = stopDownloadOnInput.stop_possible()
        ? tr(L"操作即停 · ", L"Stop on input · ") + fileTitle : fileTitle;
    canvas.label(title, box(x + 16, y + 8, w - 120, 24), 14, ui.ink, true);
    const auto& p = fileMeter.progress;
    const bool waiting = waitingForMac(p);
    canvas.label(fileDetails, box(x + 16, y + 33, w - 120, 22), 13, waiting ? ui.warning : ui.muted, waiting);
    auto button = box(x + w - 96, y + 20, 80, 32);
    canvas.fill(button, pressed == CancelFiles || hover == CancelFiles ? ui.dangerBorder : ui.dangerFill, 7);
    canvas.outline(button, ui.dangerBorder, 7);
    canvas.center(tr(L"取消", L"Cancel"), button, 13, ui.danger, true);
    buttons.push_back({CancelFiles, button});
    canvas.fill(box(x + 16, y + 65, w - 32, 5), ui.raised, 2.5f);
    if (p.ready && (p.bytes || (!p.total && p.itemCount))) {
        float fraction = p.total ? float(p.bytes) / p.total : float(p.items) / p.itemCount;
        const float fill = (w - 32) * follow(transferFill, fraction, 180);
        if (fill > 0) canvas.fill(box(x + 16, y + 65, fill, 5), waiting ? ui.warning : ui.accent, 2.5f);
    }
}

void Window::nativeTransfer(int choice, HDROP drop) {
    if (choice == 64) {
        cancelTransfer();
        return clipNotice(tr(L"已取消传输", L"Transfer cancelled"));
    }
    if (transferDeadline || pendingCopy)
        return clipNotice(tr(L"传输中，请稍候", L"Transfer in progress"));
    if (!viewing || !session || inputPaused() || readOnly || !session->encrypted || !clip.full() ||
        (choice >= 62 && !canTransferFiles()))
        return clipStatus(ClipCode::Unsupported);
    pasteOnSuccess = false;
    clipSequence = clipboardSequence(hwnd);
    try {
        if (drop) return dropFiles(drop);
        if (choice == 65) return sendFiles(readWindowsFiles(hwnd), UploadSource::Clipboard);
        if (choice == 63)
            return sendFiles(choosePaths(hwnd, false, tr(L"选择要发送的文件", L"Choose files to send")));
        if (choice == 67)
            return sendFiles(choosePaths(hwnd, true, tr(L"选择要发送的文件夹", L"Choose folders to send"), true));
        if (choice == 66 || choice == 68) {
            if (choice == 68 && !hasWindowsFiles(hwnd))
                return clipNotice(tr(L"请先在 Windows 复制文件或文件夹", L"First copy files or folders in Windows."));
            allowFinderKey = true;
            return requestFinderPath(choice == 66 ? FinderRequest::Copy : FinderRequest::Destination);
        }
        if (choice == 60) session->image();
        if (choice == 61) return sendClipboardImage(clipSequence, false);
        if (choice == 62) session->macFilePath();
        transferDeadline = GetTickCount64() + 180000;
        richTransfer = true;
        clipNotice(tr(L"传输中，可在传输菜单取消", L"Transferring. Cancel in the Transfer menu."));
    } catch (ClipCode error) {
        nativeResult({error});
    }
}

void Window::nativeResult(ClipResult result, bool toClipboard) {
    richTransfer = false;
    try {
        switch (result.code) {
        case ClipCode::Path:
            return receiveFiles(std::move(result.paths), toClipboard);
        case ClipCode::File:
        case ClipCode::FileSent:
            if (pendingFiles && clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
            fileQueue.at(fileIndex)->finish(result);
            if (result.code == ClipCode::FileSent && !result.text.empty()) {
                auto& path = fileQueue.at(fileIndex)->local;
                auto actual = toWindows(result.text);
                if (actual != path.substr(path.rfind(L'\\') + 1))
                    savedNames += (savedNames.empty() ? L"" : L", ") + actual;
            }
            return advanceQueue();
        case ClipCode::Image:
            copyImage(hwnd, clipSequence, result.text);
            return clipNotice(tr(L"图片已复制到 Windows", L"Image copied to Windows"), NoticeKind::Success);
        case ClipCode::ImageSent:
            return clipNotice(tr(L"图片已复制到 Mac", L"Image copied to Mac"), NoticeKind::Success);
        default: throw result.code;
        }
    } catch (ClipCode error) {
        bool file = !fileQueue.empty();
        clearFileQueue(error);
        if (error == ClipCode::StoppedForInput)
            return clipNotice(tr(L"已停止接收，可在「传输 → 查看任务」从头重试",
                                 L"Stopped on input. Retry from Transfer → View tasks."));
        if (toClipboard && error == ClipCode::Exists)
            return clipNotice(tr(L"有同名文件，请分批复制", L"Copy files with matching names separately."));
        if (error == ClipCode::TooMany)
            return clipNotice(tr(L"每次最多选择 256 个项目", L"Select up to 256 items at once."));
        if (error == ClipCode::TreeLimit)
            return clipNotice(tr(L"目录过深或项目过多，请分批传输", L"Tree too deep or large. Transfer smaller groups."));
        if (error == ClipCode::SourceChanged)
            return clipNotice(tr(L"源文件已变化，请在文件管理器中重新选择", L"Source changed. Select again in File manager."));
        if (error == ClipCode::DiskSpace)
            return clipNotice(tr(L"本机磁盘空间不足", L"Not enough local disk space."));
        if (error == ClipCode::Unsupported)
            return clipNotice(tr(L"已停止，暂不支持链接、重解析点或资源分支", L"Stopped. Links, reparse points or resource forks are unsupported."));
        if (error == ClipCode::InvalidFile || (file && error == ClipCode::Invalid))
            return clipNotice(tr(L"已停止，请检查本地路径、名称和读取权限", L"Stopped. Check names, paths and read access."));
        if (error == ClipCode::Changed || error == ClipCode::Busy || error == ClipCode::Mismatch ||
            error == ClipCode::ScreenChanged)
            return clipStatus(error);
        if (error == ClipCode::Exists)
            return clipNotice(tr(L"文件已存在，请换个名称", L"File already exists. Choose another name."));
        if (error == ClipCode::TooLarge)
            return clipNotice(tr(L"超出限制，图片 12 MiB，文件 < 4 GiB", L"Limit exceeded. Image 12 MiB, file < 4 GiB."));
        if (error == ClipCode::Empty || error == ClipCode::Invalid)
            return clipNotice(tr(L"请先复制图片、文件或文件路径", L"First copy an image, files or a file path."));
        clipNotice(tr(L"传输失败，请检查权限并使用新文件名", L"Transfer failed. Check permissions and use a new name."));
    }
}
} // namespace fit
