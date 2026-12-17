#include "windows_clip.hpp"
#include "transfer_paths.hpp"
#include "clipboard_files.hpp"
#include <fstream>
#include <filesystem>

#include <shlobj.h>
#include <cstring>

#include <iostream>
#include <stdexcept>

using namespace fit;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void files(HWND owner) {
    CHECK(!hasWindowsFiles(owner));
    const wchar_t names[] = L"C:\\one two.txt\0D:\\中文\\三.bin\0";
    auto memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + sizeof(names));
    CHECK(memory);
    auto drop = static_cast<DROPFILES*>(GlobalLock(memory));
    CHECK(drop);
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::memcpy(drop + 1, names, sizeof(names));
    GlobalUnlock(memory);
    CHECK(OpenClipboard(owner) && EmptyClipboard());
    CHECK(SetClipboardData(CF_HDROP, memory));
    CHECK(CloseClipboard());
    CHECK(hasWindowsFiles(owner));
    auto paths = readWindowsFiles(owner);
    CHECK((paths == std::vector<std::wstring>{L"C:\\one two.txt", L"D:\\中文\\三.bin"}));
    CHECK(readWindowsFiles(owner) == paths);
    CHECK(validLocalName(L"正常.txt"));
    for (auto name : {L".", L"..", L"e.", L"foo ", L"../foo", L"a\\b", L"bad:x", L"Nul.txt",
                      L"com1", L"COM¹.exe", L"CON .exe", L"bad\nname", L"x\u202Egpj.exe"})
        CHECK(!validLocalName(name));
}

static void publishFiles(HWND owner) {
    namespace fs = std::filesystem;
    auto old = GetClipboardSequenceNumber();
    CHECK(writeWindowsText(owner, old, "new selection") == ClipCode::Text);
    std::vector<std::wstring> copied;
    {
        ClipboardFiles cache({L"测试 1.txt", L"second.bin"});
        copied = cache.files();
        CHECK(copied.size() == 2);
        for (const auto& path : copied) {
            std::ofstream output(fs::path(path), std::ios::binary);
            output << "local data";
            CHECK(output.good());
        }
        CHECK(writeWindowsFiles(owner, old, copied) == ClipCode::Changed);
        CHECK(readWindowsText(owner).text == "new selection");
        CHECK(writeWindowsFiles(owner, GetClipboardSequenceNumber(), copied) == ClipCode::File);
        CHECK(!IsClipboardFormatAvailable(CF_UNICODETEXT));
        CHECK(hasWindowsFiles(owner));
        CHECK(readWindowsFiles(owner) == copied);
        CHECK(OpenClipboard(owner));
        auto effect = GetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"));
        CHECK(effect && GlobalSize(effect) >= sizeof(DWORD));
        auto value = static_cast<const DWORD*>(GlobalLock(effect));
        CHECK(value && *value == DROPEFFECT_COPY);
        GlobalUnlock(effect);
        CHECK(CloseClipboard());
        for (auto& path : readWindowsFiles(owner)) {
            auto destination = path + L".copy";
            CHECK(CopyFileW(path.c_str(), destination.c_str(), TRUE));
            CHECK(fs::file_size(destination) == 10);
            CHECK(DeleteFileW(destination.c_str()));
        }
        auto other = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1, HWND_MESSAGE,
                                     nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(other);
        releaseWindowsFiles(other);
        CHECK(readWindowsFiles(owner) == copied);
        DestroyWindow(other);
        releaseWindowsFiles(owner);
        CHECK(!hasWindowsFiles(owner));
        CHECK(writeWindowsText(owner, GetClipboardSequenceNumber(), "keep me") == ClipCode::Text);
        releaseWindowsFiles(owner);
        CHECK(readWindowsText(owner).text == "keep me");
    }
    CHECK(!fs::exists(fs::path(copied.front()).parent_path()));
    try {
        ClipboardFiles duplicate({L"Name.txt", L"name.TXT"});
        CHECK(false);
    } catch (ClipCode error) {
        CHECK(error == ClipCode::Exists);
    }
    for (auto name : {L"..", L"sub\\foo", L"file:stream", L"nul.txt"}) {
        try {
            ClipboardFiles bad({name});
            CHECK(false);
        } catch (ClipCode error) {
            CHECK(error == ClipCode::InvalidFile);
        }
    }
}

static void folderCopy(HWND owner) {
    namespace fs = std::filesystem;
    std::wstring cachePath;
    {
        ClipboardFiles cache({L"项目", L"说明.txt"});
        auto& roots = cache.files();
        cachePath = fs::path(roots.front()).parent_path().wstring();
        auto tree = std::make_unique<StagedTree>(roots.front());
        tree->directory(tree->path() + L"\\empty");
        auto path = tree->path() + L"\\data.bin";
        auto raw = CreateFileW(path.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(raw != INVALID_HANDLE_VALUE);
        DiskHandle handle(raw);
        tree->record(path, handle.get());
        handle.reset();
        tree->publish(roots.front(), true);
        cache.retain(std::move(tree));
        std::ofstream(fs::path(roots.back())) << "abc";
        CHECK(writeWindowsFiles(owner, GetClipboardSequenceNumber(), roots) == ClipCode::File);
        CHECK(readWindowsFiles(owner) == roots);
        auto scanned = scanUpload(roots.front());
        CHECK(scanned->directories == 2 && scanned->items.size() == 3);
        CHECK(!scanned->bytes && fs::is_directory(roots.front() + L"\\empty"));
        auto before = scanUpload(roots.back());
        CHECK(before->bytes == 3);
        std::ofstream(fs::path(roots.back())) << "changed";
        try {
            before->items.front().reopen();
            CHECK(false);
        } catch (ClipCode error) {
            CHECK(error == ClipCode::SourceChanged);
        }
        std::stop_source cancelled;
        cancelled.request_stop();
        try {
            scanUpload(roots.front(), cancelled.get_token());
            CHECK(false);
        } catch (ClipCode error) {
            CHECK(error == ClipCode::Changed);
        }
        releaseWindowsFiles(owner);
    }
    CHECK(!fs::exists(cachePath));
    try {
        ClipboardFiles normalized({L"\u00e9", L"e\u0301"});
        CHECK(false);
    } catch (ClipCode error) {
        CHECK(error == ClipCode::Exists);
    }
}

int main() {
    try {
        // Each window station has a separate clipboard. Never touch the interactive one.
        auto original = GetProcessWindowStation();
        auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
        CHECK(station && station != original && SetProcessWindowStation(station));
        auto desktop = CreateDesktopW(L"CorgiDeskClipboardTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        CHECK(desktop && SetThreadDesktop(desktop));
        CHECK(GetProcessWindowStation() == station);
        HWND owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1, HWND_MESSAGE,
                                     nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(owner);
        auto id = GetClipboardSequenceNumber();
        CHECK(writeWindowsText(owner, id, "Windows 中文🙂\nLine 2") == ClipCode::Text);
        CHECK(readWindowsText(owner).text == "Windows 中文🙂\nLine 2");
        CHECK(GetClipboardSequenceNumber() != id);
        CHECK(writeWindowsText(owner, id, "stale") == ClipCode::Changed);
        CHECK(readWindowsText(owner).text == "Windows 中文🙂\nLine 2");
        id = GetClipboardSequenceNumber();
        CHECK(writeWindowsText(owner, id, "") == ClipCode::Empty);
        CHECK(readWindowsText(owner).text == "Windows 中文🙂\nLine 2");
        files(owner);
        publishFiles(owner);
        folderCopy(owner);
        DestroyWindow(owner);
        std::cout << "Windows text and file round trips passed on an isolated window station\n";
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << " Win32: " << GetLastError() << '\n';
        return 1;
    }
}
