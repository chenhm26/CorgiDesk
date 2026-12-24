#include "devices.hpp"
#include "history.hpp"
#include "shortcut_profiles.hpp"
#include "private_file.hpp"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace fit;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void profiles(const std::wstring& path) {
    Devices devices(path), other(path);
    Device home{L" Mac.local:5900 ", L"家里", L"书房", L"alice", Profile::Local, false, true, true};
    CHECK(devices.save(home));
    home.address = L"Mac.local";
    CHECK(other.load() && *other.find(L"mac.LOCAL:5900") == home);
    CHECK(!devices.save(home)); // A second save cannot replace an existing target.
    auto work = home;
    work.address = L"mac.local:5901";
    work.username.clear();
    work.favorite = false;
    CHECK(devices.save(work));
    CHECK(devices.entries().size() == 2);
    CHECK(home.matches(L"书房") && home.matches(L"家") && home.matches(L"MAC") && home.matches(L"5900"));
    CHECK(!home.matches(L"alice") && !home.matches(L"5901"));
    CHECK(devices.connected(home.address, 123));
    CHECK(other.removeGroup(L"书房"));
    CHECK(other.find(home.address)->lastUsed == 123 && other.find(work.address)->group.empty());
    CHECK(other.find(home.address)->favorite);
    auto edited = *other.find(home.address);
    edited.address = work.address;
    CHECK(!other.save(edited, home.address));
    edited.address = L"[::1]:5901";
    CHECK(other.save(edited, home.address));
    CHECK(!other.find(home.address) && !other.find(edited.address)->lastUsed);
    CHECK(devices.connected(home.address, 456) && !devices.find(home.address));
    CHECK(!devices.save(home, home.address));
    CHECK(!devices.setFavorite(home.address, true));
    CHECK(other.forget(work.address));
    CHECK(devices.connected(work.address, 456) && !devices.find(work.address));
    CHECK(devices.entries().size() == 1);
    CHECK(devices.find(edited.address)->username == L"alice");
    CHECK(other.connected(edited.address, 999));
    edited = *other.find(edited.address);
    edited.username.clear();
    edited.alias = L"已更新";
    edited.viewOnly = false;
    CHECK(other.save(edited, edited.address));
    CHECK(devices.setFavorite(edited.address, false));
    edited.favorite = false;
    CHECK(other.load() && other.find(edited.address) && *other.find(edited.address) == edited);
    CHECK(devices.forget(edited.address) && !std::filesystem::exists(path));
}

static void protection(const std::wstring& path) {
    Devices book(path);
    Device item{L"private.local", L"家里", L"office", L"alice"};
    CHECK(book.save(item));
    for (auto field : {&item.alias, &item.group, &item.username, &item.address}) {
        auto saved = *field;
        *field += L"\nnew";
        CHECK(!book.save(item, L"private.local"));
        *field = saved;
    }
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}};
    file.close();
    CHECK(!bytes.empty());
    for (auto field : {item.alias, item.group, item.username, item.address}) {
        std::string plain(reinterpret_cast<const char*>(field.data()), field.size() * sizeof(wchar_t));
        CHECK(bytes.find(plain) == bytes.npos);
    }
    std::filesystem::resize_file(path, bytes.size() / 2);
    CHECK(!book.load() && book.entries().empty());
    CHECK(!book.save(item) && !book.forget(item.address));
    CHECK(std::filesystem::file_size(path) == bytes.size() / 2);
}

static void shortcutProfiles(const std::wstring& path) {
    ShortcutProfiles a(path), b(path);
    CHECK(a.load() && a.common() == defaultShortcuts);
    auto general = defaultShortcuts;
    general[shortcut::ZoomIn] = {VK_F2, MOD_SHIFT};
    CHECK(a.apply({}, false, general));
    auto work = defaultShortcuts;
    work[shortcut::Spotlight] = {'K', MOD_CONTROL};
    CHECK(!b.apply({}, true, work));
    CHECK(b.apply(L"mac.local:5900", true, work));
    CHECK(a.load() && a.common() == general);
    CHECK(a.device(L"MAC.local") && *a.device(L"MAC.local") == work);
    CHECK(!a.device(L"mac.local:5901"));
    auto invalid = work;
    invalid[shortcut::Paste] = work[shortcut::Spotlight];
    CHECK(!a.apply(L"mac.local", true, invalid));
    invalid[shortcut::Paste] = {0, MOD_CONTROL};
    CHECK(!a.apply({}, false, invalid));
    CHECK(!a.apply(L"bad\nname", true, general));
    CHECK(b.apply(L"mac.local:5901", true, general));
    CHECK(a.forget(L"MAC.LOCAL"));
    CHECK(b.load() && !b.device(L"mac.local"));
    CHECK(b.device(L"mac.local:5901") && *b.device(L"mac.local:5901") == general);
    CHECK(a.apply(L"mac.local:5901", false, defaultShortcuts));
    CHECK(!std::filesystem::exists(path));
    CHECK(b.load() && !b.device(L"mac.local:5901") && b.common() == defaultShortcuts);
    CHECK(a.apply(L"mac.local", true, work));
    std::wstring original;
    {
        PrivateFile file(path);
        CHECK(file.read(original));
        CHECK(!b.apply({}, false, general)); // Locked by another writer.
        CHECK(file.write(original + original));
    }
    CHECK(!b.load() && !b.device(L"mac.local"));
    CHECK(!b.apply({}, false, general)); // A broken file must not be overwritten.
    {
        PrivateFile file(path);
        std::wstring text;
        CHECK(file.read(text) && text == original + original);
        CHECK(file.write({}));
    }
}

static void permissions() {
    SessionTarget live{{L"mac.LOCAL", 5900}, L"alice", false, false, true, 5};
    auto request = live;
    request.endpoint.host = L"Mac.local";
    CHECK(differences(live, request, true).empty());
    request.copyKeys = false;
    CHECK(differences(live, request, true) == std::vector{Difference::Sharing});
    request.copyKeys = true;
    CHECK(!differences(live, request, false).empty());
    request.endpoint.port++;
    request.username = L"Alice";
    request.highPerformance = request.viewOnly = true;
    request.sharing = false;
    request.network++;
    CHECK(differences(live, request, true).size() == 6);
    live.network = 0;
    CHECK(!differences(live, live, true).empty());
    live.network = 1;
    live.username.clear();
    CHECK(!differences(live, live, true).empty());
}

int main() {
    wchar_t temp[MAX_PATH]{}, file[MAX_PATH]{};
    try {
        CHECK(GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"dev", 0, file));
        CHECK(DeleteFileW(file));
        profiles(file);
        shortcutProfiles(file);
        protection(file);
        permissions();
        CHECK(DeleteFileW(file));
    } catch (const std::exception& ex) {
        if (*file) DeleteFileW(file);
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
