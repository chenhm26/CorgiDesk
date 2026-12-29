#include "transfer_tree.hpp"
#include <objbase.h>
#include <cstring>
#include <nettle/sha2.h>

namespace fit {
namespace {
FileIdentity identity(const BY_HANDLE_FILE_INFORMATION& info) {
    return {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow};
}

uint64_t sizeOf(const BY_HANDLE_FILE_INFORMATION& info) {
    return (uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
}

bool directoryOf(const BY_HANDLE_FILE_INFORMATION& info) {
    return info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
}

DiskHandle openDisk(const std::wstring& path, DWORD access, DWORD share) {
    auto file = CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    return DiskHandle(file == INVALID_HANDLE_VALUE ? nullptr : file);
}

BY_HANDLE_FILE_INFORMATION inspect(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || GetFileType(file) != FILE_TYPE_DISK || !GetFileInformationByHandle(file, &info))
        throw ClipCode::Invalid;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) throw ClipCode::Unsupported;
    return info;
}

struct FindCloser {
    void operator()(HANDLE search) const { FindClose(search); }
};

UploadItem::BlockHash readBlock(HANDLE file, uint64_t remaining, std::vector<uint8_t>& bytes) {
    bytes.resize(std::min<uint64_t>(remaining, UploadItem::blockSize));
    DWORD read{};
    if (!ReadFile(file, bytes.data(), DWORD(bytes.size()), &read, nullptr)) throw ClipCode::Failed;
    if (read != bytes.size()) throw ClipCode::SourceChanged;
    UploadItem::BlockHash hash;
    static_assert(hash.size() == SHA256_DIGEST_SIZE);
    sha256_ctx context;
    sha256_init(&context);
    sha256_update(&context, bytes.size(), bytes.data());
    sha256_digest(&context, hash.data());
    return hash;
}

void scan(UploadPlan& plan, const std::wstring& path, unsigned depth, std::stop_token stop,
          std::atomic<uint64_t>* checkedBytes, std::vector<uint8_t>& bytes) {
    if (stop.stop_requested()) throw ClipCode::Changed;
    if (depth > depthLimit || plan.items.size() == treeLimit || path.size() > pathBudget - plan.pathUnits)
        throw ClipCode::TreeLimit;
    if (path.size() >= 32768) throw ClipCode::Invalid;
    auto file = openDisk(path, GENERIC_READ, FILE_SHARE_READ);
    auto info = inspect(file.get());
    bool directory = directoryOf(info);
    uint64_t size = directory ? 0 : sizeOf(info);
    if (size > fileLimit) throw ClipCode::TooLarge;
    plan.items.push_back({path, identity(info), info.ftCreationTime, info.ftLastWriteTime, size, depth, directory, {}});
    plan.bytes += size;
    plan.pathUnits += path.size();
    if (info.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) ++plan.hidden;
    if (!directory) {
        auto& hashes = plan.items.back().hashes;
        hashes.reserve((size + UploadItem::blockSize - 1) / UploadItem::blockSize);
        for (uint64_t offset = 0; offset < size; offset += UploadItem::blockSize) {
            if (stop.stop_requested()) throw ClipCode::Changed;
            hashes.push_back(readBlock(file.get(), size - offset, bytes));
            if (checkedBytes) *checkedBytes += bytes.size();
        }
        return;
    }
    ++plan.directories;
    WIN32_FIND_DATAW item{};
    HANDLE raw = FindFirstFileW((path + L"\\*").c_str(), &item);
    if (raw == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return;
        throw ClipCode::Failed;
    }
    std::unique_ptr<void, FindCloser> search(raw);
    std::set<std::wstring> names;
    do {
        std::wstring_view name = item.cFileName;
        if (name == L"." || name == L"..") continue;
        if (!names.insert(nameKey(name)).second) throw ClipCode::Exists;
        scan(plan, path + L"\\" + item.cFileName, depth + 1, stop, checkedBytes, bytes);
    } while (FindNextFileW(search.get(), &item));
    if (GetLastError() != ERROR_NO_MORE_FILES) throw ClipCode::Failed;
}

void discard(const std::wstring& path, FileIdentity expected) {
    if (!localTransferPath(path)) return;
    auto file = openDisk(path, DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || !GetFileInformationByHandle(file.get(), &info) || identity(info) != expected ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    FILE_DISPOSITION_INFO remove{TRUE};
    SetFileInformationByHandle(file.get(), FileDispositionInfo, &remove, sizeof(remove));
}
} // namespace

bool localTransferPath(const std::wstring& path) {
    if (path.size() < 4 || path.size() >= 32768 || path[1] != L':' || path[2] != L'\\' ||
        path.find(L'\0') != path.npos) return false;
    auto drive = GetDriveTypeW(path.substr(0, 3).c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK) return false;
    for (size_t start = 3;;) {
        auto end = path.find(L'\\', start);
        if (!validLocalName(std::wstring_view(path).substr(start, end - start))) return false;
        if (end == path.npos) return true;
        DWORD attr = GetFileAttributesW(path.substr(0, end).c_str());
        if (!(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        start = end + 1;
    }
}

std::wstring nameKey(std::wstring_view name) {
    if (!validLocalName(name)) throw ClipCode::InvalidFile;
    int n = NormalizeString(NormalizationC, name.data(), int(name.size()), nullptr, 0);
    if (n <= 0) throw ClipCode::InvalidFile;
    std::wstring key(n, L'\0');
    n = NormalizeString(NormalizationC, name.data(), int(name.size()), key.data(), n);
    if (n <= 0 || !CharUpperBuffW(key.data(), n)) throw ClipCode::InvalidFile;
    key.resize(n);
    return key;
}

std::shared_ptr<UploadPlan> scanUpload(const std::wstring& source, std::stop_token stop,
                                      std::atomic<uint64_t>* checkedBytes) {
    if (!localTransferPath(source)) throw ClipCode::Invalid;
    auto plan = std::make_shared<UploadPlan>();
    std::vector<uint8_t> bytes;
    scan(*plan, source, 0, stop, checkedBytes, bytes);
    return plan;
}

void UploadItem::readVerifiedBlock(HANDLE file, uint64_t offset, std::vector<uint8_t>& bytes) const {
    auto index = offset / blockSize;
    if (offset >= size || offset % blockSize || index >= hashes.size() ||
        readBlock(file, size - offset, bytes) != hashes[index])
        throw ClipCode::SourceChanged;
}

DiskHandle UploadItem::reopen() const {
    if (!localTransferPath(path)) throw ClipCode::Invalid;
    auto file = openDisk(path, GENERIC_READ, FILE_SHARE_READ);
    auto info = inspect(file.get());
    if (identity != fit::identity(info) || directory != directoryOf(info) ||
        (!directory && size != sizeOf(info)) || CompareFileTime(&created, &info.ftCreationTime) ||
        CompareFileTime(&modified, &info.ftLastWriteTime))
        throw ClipCode::SourceChanged;
    return file;
}

void renameNew(HANDLE file, const std::wstring& destination) {
    if (!localTransferPath(destination)) throw ClipCode::Invalid;
    DWORD bytes = DWORD(destination.size() * sizeof(wchar_t));
    std::vector<uint8_t> storage(sizeof(FILE_RENAME_INFO) + bytes);
    auto rename = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    rename->ReplaceIfExists = FALSE;
    rename->FileNameLength = bytes;
    std::memcpy(rename->FileName, destination.data(), bytes);
    if (!SetFileInformationByHandle(file, FileRenameInfo, rename, DWORD(storage.size()))) {
        auto error = GetLastError();
        if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ||
            GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) throw ClipCode::Exists;
        throw ClipCode::Failed;
    }
}

std::wstring temporaryName(const std::wstring& destination) {
    GUID id{};
    wchar_t suffix[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, suffix, std::size(suffix))) throw ClipCode::Failed;
    return destination.substr(0, destination.rfind(L'\\') + 1) + L".corgidesk-" + suffix + L".part";
}

StagedTree::StagedTree(const std::wstring& destination) : root(temporaryName(destination)) {
    if (!localTransferPath(root) || !CreateDirectoryW(root.c_str(), nullptr)) throw ClipCode::Failed;
    handle = openDisk(root, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
    try {
        record(root, handle.get());
    } catch (...) {
        handle.reset();
        RemoveDirectoryW(root.c_str());
        throw;
    }
}

void StagedTree::record(const std::wstring& path, HANDLE file) {
    entries.push_back({path.substr(root.size()), identity(inspect(file))});
    units += path.size();
    if (units > pathBudget) throw ClipCode::TreeLimit;
}

DiskHandle StagedTree::directory(const std::wstring& path) {
    if (!localTransferPath(path)) throw ClipCode::Invalid;
    if (!CreateDirectoryW(path.c_str(), nullptr))
        throw GetLastError() == ERROR_ALREADY_EXISTS ? ClipCode::Exists : ClipCode::Failed;
    auto child = openDisk(path, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
    record(path, child.get());
    return child;
}

void StagedTree::publish(const std::wstring& destination, bool temporary) {
    renameNew(handle.get(), destination);
    handle.reset();
    root = destination;
    if (!temporary) entries.clear();
}

StagedTree::~StagedTree() {
    handle.reset();
    for (auto i = entries.rbegin(); i != entries.rend(); ++i)
        discard(root + i->suffix, i->identity);
}
} // namespace fit
