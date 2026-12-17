#pragma once

#include <windows.h>
#include <string>

namespace fit {

inline std::wstring localFile(const wchar_t* name, bool create) {
    wchar_t dir[MAX_PATH]{};
    auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    std::wstring folder = std::wstring(dir) + L"\\CorgiDesk";
    // Keep existing installations on one profile. Never merge or copy saved accounts.
    if (GetFileAttributesW(folder.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) {
        for (auto previous : {L"\\KoalaDesk", L"\\FrameFit"}) {
            auto legacy = std::wstring(dir) + previous;
            auto attributes = GetFileAttributesW(legacy.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                folder = legacy;
                break;
            }
        }
    }
    if (create && !CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return {};
    return folder + L"\\" + name;
}

} // namespace fit
