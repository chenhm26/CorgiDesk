#pragma once
#include "cliptext.hpp"
#include <unistd.h>
#include <utility>
#include <ctime>

namespace fit {
using DiskFile = int;
using DiskTime = timespec;
inline constexpr wchar_t pathSeparator = L'/';

class DiskHandle {
    int fd;
public:
    explicit DiskHandle(int value = -1) : fd(value) {}
    ~DiskHandle() { reset(); }
    DiskHandle(DiskHandle&& other) noexcept : fd(std::exchange(other.fd, -1)) {}
    DiskHandle& operator=(DiskHandle&& other) noexcept {
        reset(std::exchange(other.fd, -1));
        return *this;
    }
    void reset(int value = -1) {
        if (fd >= 0) close(fd);
        fd = value;
    }
    int release() { return std::exchange(fd, -1); }
    int get() const { return fd; }
    explicit operator bool() const { return fd >= 0; }
};

struct FileIdentity {
    dev_t device;
    ino_t inode;
    bool operator==(const FileIdentity&) const = default;
};

std::string diskPath(std::wstring_view);
std::wstring localPath(std::string_view);
std::wstring temporaryName(const std::wstring& destination);
DiskHandle newFile(const std::wstring& path);
bool existsOnDisk(const std::wstring& path);
void checkSpace(const std::wstring& path, uint64_t bytes);
void discardFile(int fd, const std::wstring& path) noexcept;
void renameNew(int fd, const std::wstring& path, const std::wstring& destination);
} // namespace fit
