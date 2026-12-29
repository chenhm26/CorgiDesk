#include "clipboard_files.hpp"
#include "linux/filenames.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>

using namespace fit;
namespace fs = std::filesystem;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void checkFiles(const fs::path& root) {
    auto sample = root / "日报";
    std::ofstream(sample) << "test";
    auto path = localPath(sample.string());
    auto plan = scanUpload(path);
    CHECK(plan->bytes == 4);
    auto file = plan->items[0].reopen();
    auto stamp = fs::last_write_time(sample);
    std::ofstream(sample) << "edit";
    fs::last_write_time(sample, stamp);
    std::vector<uint8_t> data;
    try {
        plan->items[0].readVerifiedBlock(file.get(), 0, data);
        CHECK(false);
    } catch (ClipCode e) { CHECK(e == ClipCode::SourceChanged); }
    fs::create_symlink(sample, root / "other");
    try {
        scanUpload(localPath(root.string()));
        CHECK(false);
    } catch (ClipCode e) { CHECK(e == ClipCode::Invalid || e == ClipCode::Unsupported); }
    fs::create_directory_symlink(root, root / "link");
    CHECK(!localTransferPath(localPath((root / "link/report").string())));
    CHECK(!localTransferPath(localPath((root / "../report").string())));
    CHECK(nameKey(L"É") == nameKey(L"e\u0301"));
    std::set<std::wstring> names{nameKey(L"É.txt"), nameKey(L"É (2).txt")};
    CHECK(availableName(L"e\u0301.txt", names) == L"e\u0301 (3).txt");
    CHECK(availableName(L"日报", {}, localPath(root.string())) == L"日报 (2)");
    CHECK(availableName(L".env", {nameKey(L".env")}) == L".env (2)");
    fs::path kept;
    {
        ClipboardFiles cache({L"文稿"});
        kept = diskPath(cache.files()[0]);
        auto handle = newFile(cache.files()[0]);
        cache.recordFile(cache.files()[0], handle.get());
        fs::rename(kept, kept.parent_path() / "original");
        std::ofstream(kept) << "keep";
    }
    CHECK(fs::file_size(kept) == 4);
    fs::remove(kept);
    fs::remove(kept.parent_path() / "original");
    fs::remove(kept.parent_path());
}

int main() {
    g_autofree char* dir = g_dir_make_tmp("corgidesk-XXXXXX", nullptr);
    if (!dir) return 1;
    try {
        checkFiles(dir);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    fs::remove_all(dir);
}
