#pragma once
#include "file_progress.hpp"
#include "transfer_tree.hpp"

namespace fit {

struct TransferTarget {
    std::wstring address, account, alias;
    bool operator==(const TransferTarget&) const = default;
};

enum class TaskState { Waiting, Running, Complete, Incomplete, CheckMac, Skipped };

struct TransferItem {
    explicit TransferItem(std::wstring path, std::string source = {})
        : local(std::move(path)), remote(std::move(source)) {}

    std::wstring local;
    std::wstring alternateName;
    std::string remote; // Empty for uploads.
    std::shared_ptr<const UploadPlan> upload;
    std::shared_ptr<FileReceipt> receipt;
    ClipCode error = ClipCode::Failed;
    std::wstring progress;

    TaskState state() const {
        if (receipt && receipt->stage == FileReceipt::Complete) return TaskState::Complete;
        if (status == TaskState::Incomplete && receipt && receipt->stage == FileReceipt::Sent)
            return TaskState::CheckMac;
        return status;
    }
    std::wstring savedName() const {
        if (receipt && receipt->stage == FileReceipt::Complete && !receipt->name.empty())
            return receipt->name;
        if (!alternateName.empty()) return alternateName;
        return local.substr(local.rfind(pathSeparator) + 1);
    }
    void start() {
        status = TaskState::Running;
        receipt = std::make_shared<FileReceipt>();
        // The worker may publish a leftover path after cancellation and retry.
        if (!remote.empty()) downloadReceipts.push_back(receipt);
        progress.clear();
    }
    std::vector<std::wstring> residuePaths() const {
        std::vector<std::wstring> paths;
        for (const auto& attempt : downloadReceipts)
            if (attempt->stage == FileReceipt::Residue) paths.push_back(attempt->name);
        return paths;
    }
    void finish(const ClipResult& result) {
        if (result.code != ClipCode::File && result.code != ClipCode::FileSent)
            return stop(result.code);
        status = TaskState::Complete;
        if (receipt->stage != FileReceipt::Complete) {
#ifdef _WIN32
            receipt->name = toWindows(result.text);
#else
            receipt->name = localPath(result.text);
#endif
            receipt->stage = FileReceipt::Complete;
        }
        upload.reset();
    }
    void stop(ClipCode reason) {
        if (status != TaskState::Running) return;
        error = reason;
        status = TaskState::Incomplete;
        if (state() == TaskState::Complete) upload.reset();
    }
    void skip() {
        if (state() == TaskState::Waiting || state() == TaskState::Incomplete || state() == TaskState::CheckMac) {
            status = TaskState::Skipped;
            upload.reset();
        }
    }

private:
    TaskState status = TaskState::Waiting;
    std::vector<std::shared_ptr<const FileReceipt>> downloadReceipts;
};

using TransferItems = std::vector<std::shared_ptr<TransferItem>>;

struct TransferBatch {
    TransferTarget target;
    std::string directory; // Only uploads have a Mac destination directory.
    TransferItems items;
    bool busy{};

    size_t count(TaskState state) const {
        return std::ranges::count_if(items, [state](const auto& item) { return item->state() == state; });
    }
    size_t remaining() const {
        return items.size() - count(TaskState::Complete) - count(TaskState::Skipped);
    }
    bool canRetry(const TransferTarget& live, const TransferItems& selected, bool checkedMac) const {
        if (busy || target != live || selected.empty()) return false;
        std::set<const TransferItem*> seen;
        for (auto& item : selected) {
            if (std::ranges::find(items, item) == items.end() || !seen.insert(item.get()).second) return false;
            auto state = item->state();
            if (state != TaskState::Waiting && state != TaskState::Incomplete &&
                !(checkedMac && state == TaskState::CheckMac)) return false;
        }
        return true;
    }
};

inline bool sameSource(const UploadPlan& before, const UploadPlan& now) {
    return before.hidden == now.hidden && std::ranges::equal(before.items, now.items,
        [](const UploadItem& a, const UploadItem& b) {
            return a.path == b.path && a.identity == b.identity && a.directory == b.directory &&
                   a.size == b.size && a.hashes == b.hashes &&
#ifdef _WIN32
                   !CompareFileTime(&a.created, &b.created) && !CompareFileTime(&a.modified, &b.modified);
#else
                   a.modified.tv_sec == b.modified.tv_sec && a.modified.tv_nsec == b.modified.tv_nsec;
#endif
        });
}

} // namespace fit
