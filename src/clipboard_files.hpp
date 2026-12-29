#pragma once
#include "local_files.hpp"
#include "transfer_tree.hpp"
#include <objbase.h>

namespace fit {

// One private directory per copy. The worker retains it while writing so that
// cancellation cannot race the removal of the last partial file.
class ClipboardFiles {
public:
    explicit ClipboardFiles(const std::vector<std::wstring>& names) {
        if (names.empty() || names.size() > fileCountLimit) throw ClipCode::InvalidFile;
        GUID id{};
        wchar_t suffix[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, suffix, std::size(suffix)))
            throw ClipCode::Failed;
        auto folder = localFile((std::wstring(L"Clip-") + suffix).c_str(), true);
        if (folder.empty()) throw ClipCode::Failed;
        std::set<std::wstring> keys;
        for (auto& name : names) {
            if (!keys.insert(nameKey(name)).second) throw ClipCode::Exists;
            auto path = folder + L"\\" + name;
            paths.push_back(std::move(path));
        }
        root = std::make_unique<StagedTree>(folder);
        root->publish(folder, true);
    }
    ClipboardFiles(const ClipboardFiles&) = delete;
    ClipboardFiles& operator=(const ClipboardFiles&) = delete;

    // Expected names alone do not prove ownership. Record only published files
    // while their original handles are still open, just like directory entries.
    void recordFile(const std::wstring& path, HANDLE file) { root->record(path, file); }
    void retain(std::unique_ptr<StagedTree> tree) { trees.push_back(std::move(tree)); }

    const std::vector<std::wstring>& files() const { return paths; }

private:
    // Destroy the retained subtrees before trying to remove the cache root.
    std::unique_ptr<StagedTree> root;
    std::vector<std::unique_ptr<StagedTree>> trees;
    std::vector<std::wstring> paths;
};

} // namespace fit
