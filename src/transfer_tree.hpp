#pragma once
#include "transfer_paths.hpp"
#include <memory>
#include <set>
#include <stop_token>

namespace fit {

inline constexpr size_t treeLimit = 100000;
inline constexpr unsigned depthLimit = 128;
inline constexpr size_t pathBudget = 32 * 1024 * 1024; // UTF-16 units in a manifest

struct CloseDiskHandle {
    void operator()(HANDLE file) const { CloseHandle(file); }
};
using DiskHandle = std::unique_ptr<void, CloseDiskHandle>;

struct FileIdentity {
    DWORD volume{}, high{}, low{};
    bool operator==(const FileIdentity&) const = default;
};

struct UploadItem {
    std::wstring path;
    FileIdentity identity;
    FILETIME modified;
    uint64_t size;
    unsigned depth;
    bool directory;

    DiskHandle reopen() const;
};

struct UploadPlan {
    std::vector<UploadItem> items;
    uint64_t bytes{};
    size_t directories{}, hidden{}, pathUnits{};
};

std::shared_ptr<const UploadPlan> scanUpload(const std::wstring& source, std::stop_token stop = {});
bool localTransferPath(const std::wstring& path);
std::wstring nameKey(std::wstring_view name);
void renameNew(HANDLE file, const std::wstring& destination);

// Only objects created by this transfer may be discarded. Never walk the
// live filesystem during cleanup: a user may have added other files.
class StagedTree {
public:
    explicit StagedTree(const std::wstring& destination);
    ~StagedTree();
    const std::wstring& path() const { return root; }
    void directory(const std::wstring& path);
    void record(const std::wstring& path, HANDLE file);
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
