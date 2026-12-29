#pragma once
#include "transfer_tree.hpp"

namespace fit {

// A suggestion only. Publication must still refuse any intervening name collision.
inline std::wstring availableName(const std::wstring& name, const std::set<std::wstring>& used,
                                  const std::wstring& folder = {}) {
    if (!folder.empty() && !localTransferPath(folder + L"/" + name)) throw ClipCode::Invalid;
    auto dot = name.rfind(L'.');
    if (dot == 0 || dot == name.npos) dot = name.size();
    auto next = name;
    for (int n = 2; n <= 10000; ++n) {
        if (!used.contains(nameKey(next)) && (folder.empty() || !existsOnDisk(folder + L"/" + next))) return next;
        auto suffix = L" (" + std::to_wstring(n) + L")" + name.substr(dot);
        auto stem = name.substr(0, dot);
        while (!stem.empty() && diskPath(stem + suffix).size() > 255) stem.pop_back();
        if (stem.empty()) throw ClipCode::Exists;
        next = stem + suffix;
    }
    throw ClipCode::Exists;
}

} // namespace fit
