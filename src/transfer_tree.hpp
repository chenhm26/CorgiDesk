#pragma once
#include "transfer_paths.hpp"
#include <array>
#include <atomic>
#include <memory>
#include <set>
#include <stop_token>
#include <vector>
#ifndef _WIN32
#include "linux/disk.hpp"
#endif

namespace fit {

inline constexpr size_t treeLimit = 100000;
inline constexpr unsigned depthLimit = 128;
inline constexpr size_t pathBudget = 32 * 1024 * 1024; // UTF-16 units in a manifest

#ifdef _WIN32
using DiskFile = HANDLE;
using DiskTime = FILETIME;
inline constexpr wchar_t pathSeparator = L'\\';
struct CloseDiskHandle {
    void operator()(DiskFile file) const { CloseHandle(file); }
};
using DiskHandle = std::unique_ptr<void, CloseDiskHandle>;

struct FileIdentity {
    DWORD volume{}, high{}, low{};
    bool operator==(const FileIdentity&) const = default;
};

#endif

struct UploadItem {
    static constexpr size_t blockSize = 256 * 1024;
    using BlockHash = std::array<uint8_t, 32>;

    std::wstring path;
    FileIdentity identity;
    DiskTime created, modified;
    uint64_t size;
    unsigned depth;
    bool directory;
    std::vector<BlockHash> hashes;

    DiskHandle reopen() const;
    void readVerifiedBlock(DiskFile file, uint64_t offset, std::vector<uint8_t>& bytes) const;
};

struct UploadPlan {
    std::wstring alternateName;
    std::vector<UploadItem> items;
    uint64_t bytes{};
    size_t directories{}, hidden{}, pathUnits{};
};

std::shared_ptr<UploadPlan> scanUpload(const std::wstring& source, std::stop_token stop = {},
                                      std::atomic<uint64_t>* checkedBytes = nullptr);
bool localTransferPath(const std::wstring& path);
std::wstring nameKey(std::wstring_view name);
#ifdef _WIN32
std::wstring temporaryName(const std::wstring& destination);
void renameNew(DiskFile file, const std::wstring& destination);
#endif

// Only objects created by this transfer may be discarded. Never walk the
// live filesystem during cleanup: a user may have added other files.
class StagedTree {
public:
    explicit StagedTree(const std::wstring& destination);
    ~StagedTree();
    const std::wstring& path() const { return root; }
    DiskFile rootHandle() const { return handle.get(); }
    DiskHandle directory(const std::wstring& path);
    void record(const std::wstring& path, DiskFile file);
    void publish(const std::wstring& destination, bool temporary);

private:
    struct Entry {
        std::wstring suffix;
        FileIdentity identity;
    };
    std::wstring root;
    DiskHandle handle;
    std::vector<Entry> entries;
    size_t units{};
};

} // namespace fit
