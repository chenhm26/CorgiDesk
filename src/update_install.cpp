#include "update.hpp"

#include <windows.h>
#include <winver.h>
#include <objbase.h>
#include <algorithm>
#include <vector>

namespace fit::update {
namespace {

struct Handle {
    HANDLE value;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

bool matchesVersion(const std::wstring& path, const std::wstring& expected) {
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), nullptr);
    if (!size || size > 65536) return false;
    std::vector<BYTE> bytes(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, bytes.data())) return false;
    auto matches = [&](const wchar_t* field, std::wstring_view value) {
        auto key = std::wstring(L"\\StringFileInfo\\040904B0\\") + field;
        void* data{};
        UINT count{};
        return VerQueryValueW(bytes.data(), key.c_str(), &data, &count) && count == value.size() + 1 &&
               std::wstring_view(static_cast<const wchar_t*>(data), count - 1) == value;
    };
    return matches(L"ProductName", L"CorgiDesk") && matches(L"FileVersion", expected) &&
           matches(L"ProductVersion", expected);
}

struct Staging {
    std::wstring path;
    bool created{};
    ~Staging() {
        if (created && !DeleteFileW(path.c_str())) OutputDebugStringW(L"CorgiDesk update staging cleanup failed.\n");
    }
    void write(const std::string& image) {
        Handle file{CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
        if (file.value == INVALID_HANDLE_VALUE) throw Error::Write;
        created = true;
        DWORD written{};
        if (!WriteFile(file.value, image.data(), DWORD(image.size()), &written, nullptr) ||
            written != image.size() || !FlushFileBuffers(file.value)) throw Error::Write;
    }
};

void compareImage(HANDLE file, std::string_view image) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart != LONGLONG(image.size())) throw Error::Checksum;
    char buffer[32768];
    while (!image.empty()) {
        DWORD n{};
        if (!ReadFile(file, buffer, sizeof(buffer), &n, nullptr) || !n || !image.starts_with({buffer, n}))
            throw Error::Checksum;
        image.remove_prefix(n);
    }
}
} // namespace

std::wstring executablePath() {
    std::wstring path(32768, 0);
    DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (!length || length >= path.size()) throw Error::Write;
    path.resize(length);
    return path;
}

std::wstring install(const Payload& package, std::wstring_view current) {
    verify(package, current);
    const auto original = executablePath();
    auto backup = original + L".previous-v" + std::wstring(current) + L".exe";
    auto attributes = GetFileAttributesW(original.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY)))
        throw Error::Write;
    // Running viewers keep their module open without delete sharing until their last window closes.
    Handle guard{CreateFileW(original.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (guard.value == INVALID_HANDLE_VALUE)
        throw GetLastError() == ERROR_SHARING_VIOLATION ? Error::Busy : Error::Write;
    GUID id{};
    wchar_t suffix[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, suffix, 40)) throw Error::Write;
    Staging stage{original + L"." + suffix + L".tmp"};
    stage.write(package.image);
    if (!matchesVersion(stage.path, package.version)) throw Error::Version;

    // Keep the exact bytes we compared locked through the rename. The original
    // always has a name, even across a crash. Never overwrite a previous backup.
    Handle candidate{CreateFileW(stage.path.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (candidate.value == INVALID_HANDLE_VALUE) throw Error::Write;
    compareImage(candidate.value, package.image);
    const auto bytes = DWORD(original.size() * sizeof(wchar_t));
    std::vector<BYTE> space(sizeof(FILE_RENAME_INFO) + bytes);
    auto rename = reinterpret_cast<FILE_RENAME_INFO*>(space.data());
    rename->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    rename->FileNameLength = bytes;
    std::copy(original.begin(), original.end(), rename->FileName);
    if (!CreateHardLinkW(backup.c_str(), original.c_str(), nullptr)) throw Error::Write;
    if (!SetFileInformationByHandle(candidate.value, FileRenameInfoEx, rename, DWORD(space.size()))) {
        if (!DeleteFileW(backup.c_str())) OutputDebugStringW(L"CorgiDesk left the backup in place.\n");
        throw Error::Write;
    }
    stage.created = false;
    return backup;
}

} // namespace fit::update
