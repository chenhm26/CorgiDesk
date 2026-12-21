#pragma once
#include "transfer_tree.hpp"
#include "file_progress.hpp"
#include "apple_wire.hpp"
#include <memory>
#include <optional>
#include <zlib.h>

namespace fit { class ClipboardFiles; }

namespace fit::apple {

// One top-level selection per transfer. The viewer chooses its local destination.
class Files {
public:
    ~Files();
    void upload(Buffer&, uint32_t id, const std::wstring& source, const std::string& directory,
                std::shared_ptr<const UploadPlan> plan, std::shared_ptr<FileReceipt> receipt);
    void download(Buffer&, uint32_t id, const std::string& path, std::wstring destination,
                  std::shared_ptr<ClipboardFiles> cache, std::shared_ptr<FileReceipt> receipt);
    void cancel(Buffer&);
    bool sending() const { return state == State::Sending; }
    bool receiving() const { return state == State::Summary || state == State::Item || state == State::Data; }
    void sendChunk(Buffer&);
    FileProgress progress() const {
        return {offset, total, state != State::Idle && state != State::Summary, items, itemCount, currentName};
    }
    bool read(Buffer&, Buffer&, std::optional<ClipResult>&);

private:
    enum class State { Idle, Sending, Ack, Summary, Item, Data };
    State state = State::Idle;
    uint32_t id{};
    uint64_t offset{}, total{};
    uint64_t remaining{};
    size_t items{}, itemCount{}, filesLeft{}, foldersLeft{};
    DiskHandle file;
    std::shared_ptr<const UploadPlan> plan;
    std::vector<uint8_t> verifiedBlock;
    struct Dates {
        FILETIME created{}, modified{};
        void apply(HANDLE target) const;
    };
    Dates fileDates;
    struct Parent {
        std::wstring path;
        std::set<std::wstring> names;
        DiskHandle handle;
        Dates dates;
    };
    std::vector<Parent> parents;
    std::unique_ptr<StagedTree> tree;
    std::wstring rootName, currentName;
    std::wstring destination;
    std::wstring staging;
    std::shared_ptr<FileReceipt> receipt;
    std::shared_ptr<ClipboardFiles> cache;
    void summary(std::string_view);
    void item(std::string_view);
    void writeChunk(bool compressed, std::string_view);
    void beginWrite(std::wstring path);
    void finishItem();
    void finishFolders(size_t depth);
    void publish();
    z_stream stream{};
    void header(Buffer&, int command, size_t size);
    void reset();
    void consume(uint16_t command, std::string_view data, std::optional<ClipResult>& reply);
};

} // namespace fit::apple
