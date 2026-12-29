#include "transfer_tree.hpp"
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <nettle/sha2.h>
#include <nettle/version.h>

namespace fit {
std::string diskPath(std::wstring_view text) {
    static_assert(sizeof(wchar_t) == sizeof(gunichar));
    if (text.find(L'\0') != text.npos) throw ClipCode::InvalidFile;
    g_autofree char* raw = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(text.data()), text.size(),
                                         nullptr, nullptr, nullptr);
    if (!raw) throw ClipCode::InvalidFile;
    return raw;
}

std::wstring localPath(std::string_view text) {
    if (text.empty()) return {};
    if (!g_utf8_validate(text.data(), text.size(), nullptr)) throw ClipCode::InvalidFile;
    g_autofree auto raw = g_utf8_to_ucs4_fast(text.data(), text.size(), nullptr);
    return std::wstring(raw, raw + g_utf8_strlen(text.data(), text.size()));
}

std::wstring nameKey(std::wstring_view name) {
    if (!validLocalName(name)) throw ClipCode::InvalidFile;
    auto bytes = diskPath(name);
    if (bytes.size() > 255) throw ClipCode::InvalidFile;
    g_autofree char* key = g_utf8_casefold(bytes.c_str(), -1);
    g_autofree char* normalized = g_utf8_normalize(key, -1, G_NORMALIZE_NFC);
    return localPath(normalized);
}

namespace {
// Refuse links on every component, including ancestors replaced after review.
DiskHandle openDisk(const std::wstring& path, int flags) {
    open_how how{};
    how.flags = flags | O_CLOEXEC;
    if (!(flags & O_PATH)) how.flags |= O_NONBLOCK;
    how.resolve = RESOLVE_NO_SYMLINKS;
    if (flags & O_CREAT) how.mode = 0600;
    return DiskHandle(syscall(SYS_openat2, AT_FDCWD, diskPath(path).c_str(), &how, sizeof(how)));
}

struct Location {
    DiskHandle parent;
    std::string name;
    explicit Location(const std::wstring& path) {
        auto split = path.rfind(L'/');
        if (split == path.npos || !path.starts_with(L'/') || path.find(L"//") != path.npos ||
            path.find(L"/../") != path.npos || path.find(L"/./") != path.npos ||
            !validLocalName(std::wstring_view(path).substr(split + 1))) throw ClipCode::Invalid;
        parent = openDisk(path.substr(0, split ? split : 1), O_PATH | O_DIRECTORY);
        if (!parent) throw ClipCode::Invalid;
        name = diskPath(path.substr(split + 1));
    }
    bool matches(FileIdentity id, struct stat& info) const {
        return !fstatat(parent.get(), name.c_str(), &info, AT_SYMLINK_NOFOLLOW) &&
               info.st_dev == id.device && info.st_ino == id.inode;
    }
};

struct stat inspect(int fd) {
    struct stat info{};
    if (fd < 0 || fstat(fd, &info)) throw ClipCode::Invalid;
    if (!S_ISDIR(info.st_mode) && !S_ISREG(info.st_mode)) throw ClipCode::Unsupported;
    return info;
}

FileIdentity identity(const struct stat& info) { return {info.st_dev, info.st_ino}; }

void discard(const std::wstring& path, FileIdentity expected) noexcept {
    try {
        Location entry(path);
        struct stat info{};
        if (entry.matches(expected, info))
            unlinkat(entry.parent.get(), entry.name.c_str(), S_ISDIR(info.st_mode) ? AT_REMOVEDIR : 0);
    } catch (ClipCode) {
        // An ancestor changed. Leave it alone and let the receipt report residue.
    }
}

UploadItem::BlockHash readBlock(int file, uint64_t remaining, std::vector<uint8_t>& bytes) {
    bytes.resize(std::min<uint64_t>(remaining, UploadItem::blockSize));
    size_t pos = 0;
    while (pos < bytes.size()) {
        auto n = read(file, bytes.data() + pos, bytes.size() - pos);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) throw ClipCode::SourceChanged;
        pos += n;
    }
    UploadItem::BlockHash hash;
    sha256_ctx state;
    sha256_init(&state);
    sha256_update(&state, bytes.size(), bytes.data());
#if NETTLE_VERSION_MAJOR >= 4
    sha256_digest(&state, hash.data());
#else
    sha256_digest(&state, hash.size(), hash.data());
#endif
    return hash;
}

void scan(UploadPlan& plan, const std::wstring& path, unsigned depth, std::stop_token stop,
          std::atomic<uint64_t>* checkedBytes) {
    if (stop.stop_requested()) throw ClipCode::Changed;
    if (depth > depthLimit || plan.items.size() == treeLimit || path.size() > pathBudget - plan.pathUnits)
        throw ClipCode::TreeLimit;
    auto file = openDisk(path, O_RDONLY);
    auto info = inspect(file.get());
    bool directory = S_ISDIR(info.st_mode);
    uint64_t size = directory ? 0 : info.st_size;
    if (size > fileLimit) throw ClipCode::TooLarge;
    plan.items.push_back({path, identity(info), info.st_mtim, info.st_mtim, size, depth, directory, {}});
    plan.bytes += size;
    plan.pathUnits += path.size();
    if (path[path.rfind(L'/') + 1] == L'.') ++plan.hidden;
    if (!directory) {
        auto& hashes = plan.items.back().hashes;
        std::vector<uint8_t> bytes;
        for (uint64_t i = 0; i < size; i += UploadItem::blockSize) {
            if (stop.stop_requested()) throw ClipCode::Changed;
            hashes.push_back(readBlock(file.get(), size - i, bytes));
            if (checkedBytes) *checkedBytes += bytes.size();
        }
        return;
    }
    ++plan.directories;
    struct CloseDir { void operator()(DIR* d) const { closedir(d); } };
    auto dir = fdopendir(file.get());
    if (!dir) throw ClipCode::Failed;
    file.release();
    std::unique_ptr<DIR, CloseDir> list(dir);
    std::set<std::wstring> names;
    for (;;) {
        errno = 0;
        auto item = readdir(list.get());
        if (!item) {
            if (errno) throw ClipCode::Failed;
            break;
        }
        auto name = localPath(item->d_name);
        if (name == L"." || name == L"..") continue;
        if (!names.insert(nameKey(name)).second) throw ClipCode::Exists;
        scan(plan, path + L"/" + name, depth + 1, stop, checkedBytes);
    }
}
} // namespace

bool localTransferPath(const std::wstring& path) {
    try {
        Location checked(path);
        return true;
    } catch (ClipCode) { return false; }
}

bool existsOnDisk(const std::wstring& path) {
    try {
        Location entry(path);
        struct stat info{};
        return !fstatat(entry.parent.get(), entry.name.c_str(), &info, AT_SYMLINK_NOFOLLOW) || errno != ENOENT;
    } catch (ClipCode) { return true; }
}

void checkSpace(const std::wstring& path, uint64_t bytes) {
    Location entry(path);
    struct statvfs info{};
    if (fstatvfs(entry.parent.get(), &info)) throw ClipCode::Failed;
    if (info.f_bavail * info.f_frsize < bytes) throw ClipCode::DiskSpace;
}

std::shared_ptr<UploadPlan> scanUpload(const std::wstring& source, std::stop_token stop,
                                      std::atomic<uint64_t>* checkedBytes) {
    if (!localTransferPath(source)) throw ClipCode::Invalid;
    nameKey(source.substr(source.rfind(L'/') + 1));
    auto plan = std::make_shared<UploadPlan>();
    scan(*plan, source, 0, stop, checkedBytes);
    return plan;
}

DiskHandle UploadItem::reopen() const {
    auto file = openDisk(path, O_RDONLY);
    auto info = inspect(file.get());
    if (identity != fit::identity(info) || directory != S_ISDIR(info.st_mode) ||
        (!directory && size != uint64_t(info.st_size)) || modified.tv_sec != info.st_mtim.tv_sec ||
        modified.tv_nsec != info.st_mtim.tv_nsec) throw ClipCode::SourceChanged;
    return file;
}

void UploadItem::readVerifiedBlock(int file, uint64_t offset, std::vector<uint8_t>& bytes) const {
    auto index = offset / blockSize;
    if (offset >= size || offset % blockSize || index >= hashes.size() ||
        readBlock(file, size - offset, bytes) != hashes[index]) throw ClipCode::SourceChanged;
}

std::wstring temporaryName(const std::wstring& destination) {
    g_autofree char* uuid = g_uuid_string_random();
    return destination.substr(0, destination.rfind(L'/') + 1) + L".corgidesk-" + localPath(uuid) + L".part";
}

DiskHandle newFile(const std::wstring& path) {
    auto file = openDisk(path, O_WRONLY | O_CREAT | O_EXCL);
    if (!file) throw errno == EEXIST ? ClipCode::Exists : ClipCode::Failed;
    return file;
}

void discardFile(int fd, const std::wstring& path) noexcept {
    struct stat info{};
    if (!fstat(fd, &info)) discard(path, identity(info));
}

void renameNew(int fd, const std::wstring& path, const std::wstring& destination) {
    Location from(path), to(destination);
    struct stat info{};
    if (!from.matches(identity(inspect(fd)), info)) throw ClipCode::Changed;
    if (renameat2(from.parent.get(), from.name.c_str(), to.parent.get(), to.name.c_str(), RENAME_NOREPLACE))
        throw errno == EEXIST ? ClipCode::Exists : ClipCode::Failed;
}

static DiskHandle newDirectory(const std::wstring& path) {
    Location dir(path);
    if (mkdirat(dir.parent.get(), dir.name.c_str(), 0700))
        throw errno == EEXIST ? ClipCode::Exists : ClipCode::Failed;
    DiskHandle file(openat(dir.parent.get(), dir.name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!file) throw ClipCode::Failed;
    return file;
}

StagedTree::StagedTree(const std::wstring& destination) : root(temporaryName(destination)), handle(newDirectory(root)) {
    record(root, handle.get());
}

DiskHandle StagedTree::directory(const std::wstring& path) {
    auto file = newDirectory(path);
    record(path, file.get());
    return file;
}

void StagedTree::record(const std::wstring& path, int file) {
    entries.push_back({path.substr(root.size()), identity(inspect(file))});
    units += path.size();
    if (units > pathBudget) throw ClipCode::TreeLimit;
}

void StagedTree::publish(const std::wstring& destination, bool temporary) {
    renameNew(handle.get(), root, destination);
    handle.reset();
    root = destination;
    if (!temporary) entries.clear();
}

StagedTree::~StagedTree() {
    for (auto i = entries.rbegin(); i != entries.rend(); ++i)
        discard(root + i->suffix, i->identity);
}
} // namespace fit
