#include "transfer_tasks.hpp"
#include "apple_files.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace fit;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void parallelSaves(const std::filesystem::path& root, const std::string& expected) {
    namespace fs = std::filesystem;
    // Each tab allocates its own transaction numbers. Interleave three saves
    // with the same number, including two that compete for the final path.
    apple::Files sender, cancelled, first, second;
    apple::Buffer header, data, responses;
    sender.upload(header, 7, (root / "report").wstring(), "~/Downloads", {}, {});
    header.skip(6 + header.peekU32(2)); // Omit the upload destination request.
    sender.sendChunk(header);
    while (sender.sending()) sender.sendChunk(data);

    auto deliver = [&](apple::Files& target, apple::Buffer packets) {
        std::optional<ClipResult> result;
        while (packets.size()) {
            CHECK(!result);
            CHECK(target.read(packets, responses, result));
        }
        return result;
    };
    auto start = [&](apple::Files& target, const fs::path& name) {
        target.download(responses, 7, "/Users/test/report", name.wstring(), {}, {});
        CHECK(!deliver(target, header));
    };
    auto dest = root / "received";
    start(cancelled, root / "cancelled");
    start(first, dest);
    start(second, dest);
    cancelled.cancel(responses);
    CHECK(!fs::exists(root / "cancelled"));
    auto saved = deliver(first, data);
    CHECK(saved && saved->code == ClipCode::File);
    auto conflict = deliver(second, data);
    CHECK(conflict && conflict->code == ClipCode::Exists);
    std::ifstream input(dest, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(input), {}) == expected);
    input.close();
    CHECK(fs::remove(dest));
    for (auto& entry : fs::directory_iterator(root)) CHECK(entry.path() == root / "report");
}

int main() {
    TransferTarget home{L"mini:5900", L"王", L"家里"};
    auto batch = std::make_shared<TransferBatch>();
    batch->target = home;
    batch->directory = "~/Documents";
    auto note = std::make_shared<TransferItem>(L"说明.txt");
    auto folder = std::make_shared<TransferItem>(L"十二月报表");
    auto last = std::make_shared<TransferItem>(L"empty.txt");
    batch->items = {note, folder, last};
    note->start();
    note->finish({ClipCode::FileSent, "说明 2.txt"});
    folder->start();
    folder->stop(ClipCode::Timeout);
    CHECK(note->state() == TaskState::Complete && note->savedName() == L"说明 2.txt");
    CHECK(folder->state() == TaskState::Incomplete);
    CHECK(last->state() == TaskState::Waiting);
    CHECK(batch->remaining() == 2);
    CHECK(!batch->canRetry(home, {note, folder}, true));
    CHECK(!batch->canRetry(home, {folder, folder}, true));
    CHECK(!batch->canRetry(home, {std::make_shared<TransferItem>(L"unrelated")}, true));
    CHECK(!batch->canRetry({L"mini:5901", L"王", L"家里"}, {folder}, true));
    CHECK(!batch->canRetry({L"other:5900", L"王", L"家里"}, {folder}, true));
    CHECK(!batch->canRetry({L"mini:5900", L"李", L"家里"}, {folder}, true));
    CHECK(!batch->canRetry({L"mini:5900", L"王", L"公司"}, {folder}, true));
    CHECK(batch->canRetry(home, {folder, last}, false));
    batch->busy = true;
    CHECK(!batch->canRetry(home, {folder}, true));
    batch->busy = false;
    folder->start();
    folder->receipt->stage = FileReceipt::Sent;
    folder->stop(ClipCode::Timeout);
    CHECK(folder->state() == TaskState::CheckMac);
    CHECK(batch->remaining() == 2);
    CHECK(!batch->canRetry(home, {folder}, false));
    CHECK(batch->canRetry(home, {folder}, true));
    // The worker may commit before the viewer processes a disconnect.
    folder->receipt->stage = FileReceipt::Complete;
    CHECK(folder->state() == TaskState::Complete);
    CHECK(batch->remaining() == 1);
    CHECK(!batch->canRetry(home, {folder}, true));
    last->skip();
    CHECK(!batch->canRetry(home, {last}, true));
    CHECK(batch->count(TaskState::Complete) == 2 && batch->count(TaskState::Skipped) == 1);
    CHECK(batch->remaining() == 0);

    TransferItem save(L"file", "/Users/test/file");
    save.start();
    save.stop(ClipCode::Failed);
    CHECK(save.state() == TaskState::Incomplete);
    save.receipt->stage = FileReceipt::Complete;
    CHECK(save.state() == TaskState::Complete);
    CHECK(save.residuePaths().empty());

    TransferItem interrupted(L"folder", "/Users/test/folder");
    interrupted.start();
    auto previous = interrupted.receipt;
    interrupted.stop(ClipCode::Changed);
    interrupted.start();
    // Cleanup may complete on the worker after the next attempt has started.
    previous->name = L"old.part";
    previous->stage = FileReceipt::Residue;
    interrupted.stop(ClipCode::Changed);
    interrupted.skip();
    CHECK(interrupted.state() == TaskState::Skipped);
    CHECK(interrupted.residuePaths() == std::vector<std::wstring>{L"old.part"});

    namespace fs = std::filesystem;
#ifdef _WIN32
    auto pid = GetCurrentProcessId();
#else
    auto pid = getpid();
#endif
    auto root = fs::temp_directory_path() / (L"corgidesk-tasks-" + std::to_wstring(pid));
    CHECK(fs::create_directory(root));
    auto report = root / L"report";
    std::string original(600000, 'a');
    std::ofstream(report, std::ios::binary) << original;
    parallelSaves(root, original);
    std::atomic<uint64_t> checkedBytes{};
    auto plan = scanUpload(root.wstring(), {}, &checkedBytes);
    CHECK(checkedBytes == original.size());
    CHECK(sameSource(*plan, *scanUpload(root.wstring())));
    // A write in the middle of a file can preserve all the recorded metadata.
    std::fstream(report, std::ios::binary | std::ios::in | std::ios::out).seekp(300000).put('b');
    for (auto& entry : plan->items) {
#ifdef _WIN32
        DiskHandle handle(CreateFileW(entry.path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ,
                                     nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        CHECK(handle.get() != INVALID_HANDLE_VALUE && SetFileTime(handle.get(), nullptr, nullptr, &entry.modified));
#else
        auto time = std::chrono::system_clock::time_point{std::chrono::seconds(entry.modified.tv_sec) +
                                                         std::chrono::nanoseconds(entry.modified.tv_nsec)};
        fs::last_write_time(entry.path, fs::file_time_type::clock::from_sys(time));
#endif
    }
    CHECK(!sameSource(*plan, *scanUpload(root.wstring())));
    std::ofstream(report) << "changed";
    CHECK(!sameSource(*plan, *scanUpload(root.wstring())));
    fs::remove(report);
    CHECK(!sameSource(*plan, *scanUpload(root.wstring())));
    fs::remove(root);
}
