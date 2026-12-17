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

std::string pngClipboard(HWND hwnd) {
    Clipboard lock(hwnd);
    if (!lock.open) throw ClipCode::Busy;
    auto source = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
    if (!source) throw ClipCode::Empty;
    return encodeBitmap(source);
}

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

    void useFinderSelection(std::string path) {
        directory = std::move(path);
        hint = chinese ? L"路径来自访达选中项，请确认它是目标文件夹。"
                       : L"Check that the path from your Finder selection is the intended folder.";
    }
};

enum class ReviewChoice { Cancel, Confirm, Finder };

ReviewChoice confirmFiles(HWND hwnd, TransferReview& review) {
    const bool send = review.directory.has_value(), zh = review.chinese;
    Dialog box{send ? Dialog::Send : Dialog::Receive, zh, review.title};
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
        box.selectedFolder = 0;
        for (int i = 0; i < int(std::size(folders)); ++i) {
            if (std::wstring_view(path) == folders[i].path) box.selectedFolder = 407 + i;
            InvalidateRect(GetDlgItem(dialog, 407 + i), nullptr, FALSE);
        }
        box.invalidPath = false;
        auto hint = review.hint.empty() ? review.details : review.hint + L"\r\n" + review.details;
        SetDlgItemTextW(dialog, 405, hint.c_str());
        InvalidateRect(dialog, nullptr, FALSE);
    };
    bool ready = false;
    box.initialize = [&](HWND dialog) {
        SetDlgItemTextW(dialog, 401, review.summary.c_str());
        if (review.paths.ends_with(L"\r\n")) review.paths.resize(review.paths.size() - 2);
        SetDlgItemTextW(dialog, 402, review.paths.c_str());
        SetDlgItemTextW(dialog, IDCANCEL, zh ? L"取消" : L"Cancel");
        if (send) {
            SetDlgItemTextW(dialog, IDOK, zh ? L"发送" : L"Send");
            SetDlgItemTextW(dialog, 404, zh ? L"Mac 目标文件夹" : L"Destination folder on Mac");
            SendDlgItemMessageW(dialog, 403, EM_SETLIMITTEXT, 4096, 0);
            SetDlgItemTextW(dialog, 403, toWindows(*review.directory).c_str());
            SetDlgItemTextW(dialog, 406, zh ? L"在访达中选择…" : L"Choose in Finder…");
            for (int i = 0; i < int(std::size(folders)); ++i)
                SetDlgItemTextW(dialog, 407 + i, zh ? folders[i].zh : folders[i].en);
            updatePath(dialog);
            ready = true;
        } else {
            ShowWindow(GetDlgItem(dialog, 403), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 404), SW_HIDE);
            ShowWindow(GetDlgItem(dialog, 406), SW_HIDE);
            for (int i = 0; i < int(std::size(folders)); ++i)
                ShowWindow(GetDlgItem(dialog, 407 + i), SW_HIDE);
            SetDlgItemTextW(dialog, 405, zh ? L"请核对访达返回的路径。文件夹包含子目录和隐藏文件。"
                : L"Check the paths from Finder. Folders include subfolders and hidden files.");
            SetDlgItemTextW(dialog, IDOK, zh ? L"接收" : L"Receive");
        }
    };
    box.command = [&](HWND dialog, int id, int event) {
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
    std::vector<std::shared_ptr<const UploadPlan>> plans;
    size_t count{}, folders{}, hidden{};
    uint64_t bytes{};
    std::optional<ClipCode> error;
};

bool Window::canTransferFiles() const {
    return viewing && session && !inputPaused() && !readOnly && clip.enabled &&
           session->encrypted && session->appleFiles;
}

void Window::sendFiles(std::vector<std::wstring> paths, bool fromClipboard, std::string finderSelection) {
    if (paths.empty() || !canTransferFiles() || transferDeadline) return;
    if (paths.size() > fileCountLimit) throw ClipCode::TooMany;
    resetInput();
    clipboardUpload = fromClipboard;
    uploadDirectory = std::move(finderSelection);
    for (const auto& path : paths) fileQueue.push_back({path, {}});
    fileTitle = tr(L"正在检查文件和文件夹…", L"Checking files and folders…");
    fileDetails = tr(L"核对后再发送，可随时取消", L"Review before sending. You can cancel at any time.");
    fileMeter = FileMeter(GetTickCount64());
    transferDeadline = fileMeter.deadline();
    scan = std::make_shared<UploadScan>();
    redraw();
    try {
        scanWorker = std::jthread([result = scan, paths = std::move(paths), target = hwnd,
                                    generation = ++scanGeneration](std::stop_token stop) {
            try {
                std::set<std::wstring> names;
                size_t units = 0;
                for (auto& path : paths) {
                    auto plan = scanUpload(path, stop);
                    auto name = path.substr(path.rfind(L'\\') + 1);
                    if (!names.insert(nameKey(name)).second) throw ClipCode::Exists;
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
        if (scan->error) throw *scan->error;
        if (clipboardUpload && clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
        // The file channel needs a path. Neither the default nor a selected item
        // identifies Finder's frontmost folder, so both require explicit review.
        auto& review = scan->review;
        review = {chinese, tr(L"发送到 Mac", L"Send to Mac"), {}, {}, {}};
        if (tabbed) review.title += L" · " + displayName;
        if (uploadDirectory.empty()) {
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
        for (const auto& entry : fileQueue) review.paths += entry.local + L"\r\n";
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
        auto choice = confirmFiles(hwnd, batch->review);
        if (batch != scan) return;
        if (choice == ReviewChoice::Cancel || !canTransferFiles()) return clearFileQueue();
        if (clipboardUpload && clipboardSequence(hwnd) != clipSequence) throw ClipCode::Changed;
        if (choice == ReviewChoice::Finder) {
            choosingFolder = true;
            fileTitle = tr(L"在访达中单击选中一个文件夹", L"Select one folder in Finder");
            return redraw();
        }
        uploadDirectory = std::move(*batch->review.directory);
        for (size_t i = 0; i < fileQueue.size(); ++i) fileQueue[i].upload = std::move(scan->plans[i]);
        scan.reset();
        nextFile();
    } catch (ClipCode code) {
        nativeResult({code});
    }
}

void Window::chooseFolder(bool useSelection) {
    if (!choosingFolder) return;
    if (!canTransferFiles()) return cancelTransfer();
    if (clipboardUpload && clipboardSequence(hwnd) != clipSequence) {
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
    if (!clipboardUpload) clipSequence = clipboardSequence(hwnd);
    allowFinderKey = true;
    requestFinderPath(FinderRequest::Pick);
}

void Window::finishFinderRequest(ClipResult result) {
    auto request = finderRequest;
    finderRequest = FinderRequest::None;
    auto expected = std::move(finderNames);
    finderNames.clear();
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
            return sendFiles(readWindowsFiles(hwnd), true, std::move(result.paths.front()));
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
        std::set<std::wstring> keys;
        for (auto& name : names)
            if (!keys.insert(nameKey(name)).second) throw ClipCode::Exists;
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
    for (size_t i = 0; i < paths.size(); ++i)
        fileQueue.push_back({std::move(names[i]), std::move(paths[i])});
    nextFile();
}

void Window::clearFileQueue() {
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
    clipboardUpload = false;
    pendingFiles.reset();
    fileQueue.clear();
    fileIndex = 0;
    fileTitle.clear();
    fileDetails.clear();
    redraw();
}

void Window::nextFile() {
    if (!canTransferFiles()) return cancelTransfer();
    const auto& item = fileQueue.at(fileIndex);
    richTransfer = true;
    auto now = GetTickCount64();
    fileMeter = FileMeter(now);
    if (pendingFiles) fileTitle = tr(L"正在复制到 Windows ", L"Copying to Windows ");
    else fileTitle = item.remote.empty() ? tr(L"发送 ", L"Sending ") : tr(L"接收 ", L"Receiving ");
    fileTitle += std::to_wstring(fileIndex + 1) + L"/" + std::to_wstring(fileQueue.size()) +
                 L"   ·   " + item.local.substr(item.local.rfind(L'\\') + 1);
    if (item.remote.empty()) session->uploadFile(item.local, uploadDirectory, item.upload);
    else session->downloadFile(item.remote, item.local, pendingFiles);
    updateFileMeter(now);
}

void Window::updateFileMeter(uint64_t now) {
    fileMeter.update(session->fileProgress(), now);
    transferDeadline = fileMeter.deadline();
    auto p = fileMeter.progress;
    fileDetails = tr(L"正在准备…", L"Preparing…");
    if (p.ready) {
        if (p.itemCount > 1) fileTitle = tr(L"项目 ", L"Selection ") +
            std::to_wstring(fileIndex + 1) + L"/" + std::to_wstring(fileQueue.size()) +
            L"   ·   " + std::to_wstring(p.items) + L"/" + std::to_wstring(p.itemCount) +
            tr(L" 项   ·   ", L" entries   ·   ") +
            fileQueue[fileIndex].local.substr(fileQueue[fileIndex].local.rfind(L'\\') + 1);
        auto percent = p.total ? 100 * p.bytes / p.total : 100 * p.items / std::max<size_t>(1, p.itemCount);
        fileDetails = !percent && p.bytes ? L"<1%" : std::to_wstring(percent) + L"%";
        fileDetails += L"    " + fileSize(p.bytes) + L" / " + fileSize(p.total);
        if (p.bytes == p.total && p.items == p.itemCount)
            fileDetails += tr(L"    等待 Mac 确认…", L"    Waiting for Mac…");
        else if (auto speed = fileMeter.rate(now)) {
            auto seconds = fileMeter.remaining(now);
            fileDetails += L"    " + fileSize(speed) + L"/s" + tr(L"    约剩 ", L"    ETA ");
            if (seconds >= 60) fileDetails += std::to_wstring(seconds / 60) + tr(L" 分 ", L"m ");
            fileDetails += std::to_wstring(seconds % 60) + tr(L" 秒", L"s");
        } else fileDetails += tr(L"    等待数据…", L"    Waiting for data…");
    }
    redraw();
}

void Window::drawFolderPicker() {
    float w = std::min(616.f, width / scale - 20.f);
    float x = (width / scale - w) / 2, y = height / scale - 98;
    auto panel = box(x, y, w, 76);
    canvas.fill(panel, ui.surface, 10);
    canvas.outline(panel, ui.border, 10);
    buttons.push_back({FilePanel, panel});
    bool reading = finderRequest == FinderRequest::Pick;
    auto title = reading ? tr(L"正在读取访达选中项…", L"Reading the Finder selection…") : fileTitle.c_str();
    canvas.label(title, box(x + 16, y + 12, w - 268, 24), 14, ui.ink, true);
    canvas.label(tr(L"使用所选项会将路径复制到 Mac 剪贴板", L"This replaces the Mac clipboard with the path."),
                 box(x + 16, y + 39, w - 268, 22), 13, ui.muted);
    auto back = box(x + w - 238, y + 20, 76, 36);
    auto use = box(x + w - 152, y + 20, 136, 36);
    canvas.fill(back, pressed == BackToReview || hover == BackToReview ? ui.hover : ui.raised, 7);
    canvas.center(tr(L"返回", L"Back"), back, 13, ui.ink, true);
    buttons.push_back({BackToReview, back});
    bool hot = pressed == UseFolder || hover == UseFolder;
    canvas.fill(use, reading ? ui.raised : hot ? ui.primaryHot : ui.primary, 7);
    canvas.center(tr(L"使用所选文件夹", L"Use selection"), use, 13, reading ? ui.disabled : white, true);
    if (!reading) buttons.push_back({UseFolder, use});
}

void Window::drawFileMeter() {
    if (choosingFolder) return drawFolderPicker();
    if (transferDeadline == UINT64_MAX) return; // The review dialog owns cancellation now.
    float w = std::min(560.f, width / scale - 20.f);
    float x = (width / scale - w) / 2, y = height / scale - 106;
    auto panel = box(x, y, w, 84);
    canvas.fill(panel, ui.surface, 10);
    canvas.outline(panel, ui.border, 10);
    buttons.push_back({FilePanel, panel});
    canvas.label(fileTitle, box(x + 16, y + 8, w - 120, 24), 14, ui.ink, true);
    canvas.label(fileDetails, box(x + 16, y + 33, w - 120, 22), 13, ui.muted);
    auto button = box(x + w - 96, y + 20, 80, 32);
    canvas.fill(button, pressed == CancelFiles || hover == CancelFiles ? ui.dangerBorder : ui.dangerFill, 7);
    canvas.outline(button, ui.dangerBorder, 7);
    canvas.center(tr(L"取消", L"Cancel"), button, 13, ui.danger, true);
    buttons.push_back({CancelFiles, button});
    auto p = fileMeter.progress;
    canvas.fill(box(x + 16, y + 65, w - 32, 5), ui.raised, 2.5f);
    if (p.ready && (p.bytes || (!p.total && p.itemCount))) {
        float fraction = p.total ? float(p.bytes) / p.total : float(p.items) / p.itemCount;
        canvas.fill(box(x + 16, y + 65, (w - 32) * fraction, 5), ui.accent, 2.5f);
    }
}

void Window::nativeTransfer(int choice, HDROP drop) {
    if (choice == 64) {
        cancelTransfer();
        return clipNotice(tr(L"已取消传输", L"Transfer cancelled"));
    }
    if (transferDeadline || pendingCopy)
        return clipNotice(tr(L"传输中，请稍候", L"Transfer in progress"));
    if (!viewing || !session || inputPaused() || readOnly || !session->encrypted || !clip.enabled ||
        (choice >= 62 && !canTransferFiles()))
        return clipStatus(ClipCode::Unsupported);
    pasteOnSuccess = false;
    clipSequence = clipboardSequence(hwnd);
    try {
        if (choice == 65) return sendFiles(drop ? droppedPaths(drop) : readWindowsFiles(hwnd), !drop);
        if (choice == 63)
            return sendFiles(choosePaths(hwnd, false, tr(L"选择要发送的文件", L"Choose files to send")), false);
        if (choice == 67)
            return sendFiles(choosePaths(hwnd, true, tr(L"选择要发送的文件夹", L"Choose folders to send"), true), false);
        if (choice == 66 || choice == 68) {
            if (choice == 68 && !hasWindowsFiles(hwnd))
                return clipNotice(tr(L"请先在 Windows 复制文件或文件夹", L"First copy files or folders in Windows."));
            allowFinderKey = true;
            return requestFinderPath(choice == 66 ? FinderRequest::Copy : FinderRequest::Destination);
        }
        if (choice == 60) session->image();
        if (choice == 61) session->image(pngClipboard(hwnd));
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
            if (result.code == ClipCode::FileSent && !result.text.empty()) {
                auto& path = fileQueue.at(fileIndex).local;
                auto actual = toWindows(result.text);
                if (actual != path.substr(path.rfind(L'\\') + 1))
                    savedNames += (savedNames.empty() ? L"" : L", ") + actual;
            }
            if (++fileIndex < fileQueue.size()) return nextFile();
            if (pendingFiles) {
                auto code = writeWindowsFiles(hwnd, clipSequence, pendingFiles->files());
                if (code != ClipCode::File) throw code;
                publishedFiles = std::move(pendingFiles);
                clearFileQueue();
                return clipNotice(tr(L"文件已就绪，请在 Windows 文件夹按 Ctrl+V 粘贴",
                                     L"Files ready. Press Ctrl+V in a Windows folder."));
            }
            if (result.code == ClipCode::FileSent) {
                auto message = savedNames.empty() ? tr(L"已发送到 ", L"Sent to ") + toWindows(uploadDirectory)
                                                 : tr(L"Mac 已改名为 ", L"Renamed by Mac to ") + savedNames;
                clearFileQueue();
                return clipNotice(message.c_str());
            }
            clearFileQueue();
            return clipNotice(tr(L"已保存所选项目", L"Items saved"));
        case ClipCode::Image:
            copyImage(hwnd, clipSequence, result.text);
            return clipNotice(tr(L"图片已复制到 Windows", L"Image copied to Windows"));
        case ClipCode::ImageSent:
            return clipNotice(tr(L"图片已复制到 Mac", L"Image copied to Mac"));
        default: throw result.code;
        }
    } catch (ClipCode error) {
        bool file = !fileQueue.empty();
        clearFileQueue();
        if (toClipboard && error == ClipCode::Exists)
            return clipNotice(tr(L"有同名文件，请分批复制", L"Copy files with matching names separately."));
        if (error == ClipCode::TooMany)
            return clipNotice(tr(L"每次最多选择 256 个项目", L"Select up to 256 items at once."));
        if (error == ClipCode::TreeLimit)
            return clipNotice(tr(L"目录过深或项目过多，请分批传输", L"Tree too deep or large. Transfer smaller groups."));
        if (error == ClipCode::SourceChanged)
            return clipNotice(tr(L"源文件已变化，请重新复制", L"Source changed. Copy the items again."));
        if (error == ClipCode::DiskSpace)
            return clipNotice(tr(L"本机磁盘空间不足", L"Not enough local disk space."));
        if (error == ClipCode::Unsupported)
            return clipNotice(tr(L"已停止，暂不支持链接、重解析点或资源分支", L"Stopped. Links, reparse points or resource forks are unsupported."));
        if (error == ClipCode::InvalidFile || (file && error == ClipCode::Invalid))
            return clipNotice(tr(L"已停止，请检查本地路径、名称和读取权限", L"Stopped. Check names, paths and read access."));
        if (error == ClipCode::Changed || error == ClipCode::Busy || error == ClipCode::Mismatch)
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
