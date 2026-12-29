#pragma once

#include "cliptext.hpp"
#ifdef _WIN32
#include <shellapi.h>
#endif

namespace fit {

inline bool validMacPath(std::string_view path) {
    if (path.empty() || path.size() > 4096 ||
        !(path.starts_with('/') || path.starts_with("~/")) || path.ends_with('/') ||
        path.ends_with("/..") || path.ends_with("/.") || path.find("//") != path.npos ||
        path.find("/../") != path.npos || path.find("/./") != path.npos ||
        path.find_first_of("\r\n") != path.npos) return false;
    return checkedText(std::string(path)).code == ClipCode::Text;
}

// Only a basename may be appended to a user-selected directory.
inline bool validLocalName(std::wstring_view name) {
    if (name.empty() || name.size() > 255 || name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"<>:\"/\\|?*") != name.npos) return false;
    for (auto c : name)
        if (c < 32 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) return false;
    auto stem = name.substr(0, name.find(L'.'));
    while (stem.ends_with(L' ')) stem.remove_suffix(1);
    if (stem.size() < 3 || stem.size() > 7) return true;
    std::wstring upper(stem);
#ifdef _WIN32
    CharUpperBuffW(upper.data(), DWORD(upper.size()));
#else
    for (auto& c : upper) if (c >= L'a' && c <= L'z') c -= 32;
#endif
    if (upper == L"CON" || upper == L"NUL" || upper == L"PRN" || upper == L"AUX" ||
        upper == L"CONIN$" || upper == L"CONOUT$") return false;
    if (upper.size() == 4 && (upper.starts_with(L"COM") || upper.starts_with(L"LPT")))
        return std::wstring_view(L"0123456789¹²³").find(upper.back()) == name.npos;
    return true;
}

#ifdef _WIN32
// CF_HDROP and WM_DROPFILES use the same shell file list.
inline std::vector<std::wstring> droppedPaths(HDROP drop) {
    UINT count = drop ? DragQueryFileW(drop, UINT_MAX, nullptr, 0) : 0;
    if (!count) throw ClipCode::Empty;
    if (count > fileCountLimit) throw ClipCode::TooMany;
    std::vector<std::wstring> result;
    result.reserve(count);
    for (UINT i = 0; i < count; ++i) {
        UINT n = DragQueryFileW(drop, i, nullptr, 0);
        if (!n || n >= 32768) throw ClipCode::InvalidFile;
        std::wstring path(n, L'\0');
        if (DragQueryFileW(drop, i, path.data(), n + 1) != n) throw ClipCode::InvalidFile;
        result.push_back(std::move(path));
    }
    return result;
}

#endif

} // namespace fit
