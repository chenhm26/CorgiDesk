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

static void passwords(const std::wstring& path) {
    Devices book(path), another(path);
    Device mac{L"studio.local", L"Studio", {}, L"alice"};
    CHECK(!book.login(mac.address, mac.username, true));
    CHECK(book.save(Device{mac.address, mac.alias, {}, {}}));
    CHECK(book.setLoginAccount(mac.address, mac.username));
    CHECK(!another.setLoginAccount(mac.address, L"bob"));
    CHECK(!book.login(mac.address, mac.username));
    CHECK(!book.login(mac.address, L"bob", true));
    auto pending = book.login(mac.address, mac.username, true);
    CHECK(pending && !pending->saved());
    CHECK(!another.login(mac.address, mac.username));
    const auto sample = std::to_string(GetTickCount64()) + "-mock-" + std::to_string(GetCurrentProcessId());
    const auto route = L"test-interface/127.0.0.1/127.0.0.1";
    CHECK(!book.savePassword(*pending, {}, sample));
    CHECK(!book.savePassword(*pending, route, std::string(64, 'x')));
    CHECK(book.savePassword(*pending, route, sample));
    auto current = another.login(L"STUDIO.local:5900", L"alice");
    CHECK(current && current->saved());
    std::string value;
    CHECK(!book.readPassword(*pending, route, value));
    CHECK(!book.readPassword(*current, L"another-peer", value) && value.empty());
    CHECK(!book.login(L"studio.local:5901", L"alice"));
    CHECK(!book.login(mac.address, L"Alice"));
    CHECK(another.readPassword(*current, route, value) && value == sample);
    CHECK(another.savePassword(*current, route, sample + "2"));
    CHECK(!book.readPassword(*current, route, value));
    CHECK(!book.forgetPassword(*current));
    current = book.login(mac.address, mac.username);
    CHECK(current && book.readPassword(*current, route, value) && value == sample + "2");
    CHECK(another.forgetPassword(*current));
    CHECK(!book.readPassword(*current, route, value));
    CHECK(!book.savePassword(*current, route, sample));
    CHECK(book.load() && book.find(mac.address)->username == mac.username);
    for (int edit = 0; edit < 3; ++edit) {
        pending = book.login(mac.address, mac.username, true);
        CHECK(pending && book.savePassword(*pending, route, sample));
        current = another.login(mac.address, mac.username);
        CHECK(current);
        const auto old = mac.address;
        if (edit == 2) CHECK(book.forget(mac.address) && book.save(mac));
        else {
            if (edit == 0) mac.username = L"bob";
            else mac.address = L"studio.local:5901";
            CHECK(book.save(mac, old));
        }
        CHECK(!another.readPassword(*current, route, value));
        CHECK(!another.savePassword(*current, route, sample));
        CHECK(!book.login(mac.address, mac.username));
    }
    CHECK(book.forget(mac.address));
    CHECK(!std::filesystem::exists(path + L".logins"));
}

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

static void myMacs(const std::wstring& path) {
    Devices book(path);
    std::time_t time = 500;
    History history(path + L".tmp", [&] { return ++time; });
    CHECK(book.homeRows(history).empty());
    Device first{L"studio.local", L"Mac", L"", L"me", Profile::Local, false, true};
    Device second{L"studio.local:5901", L"Mac", L"", L""};
    CHECK(book.save(first) && book.save(second));
    CHECK(book.homeRows(history).front() == first);
    CHECK(book.connected(second.address, 200));
    CHECK(book.homeRows(history).front().address == second.address);
    CHECK(history.remember(L"STUDIO.local:5900", L"recent"));
    auto rows = book.homeRows(history);
    CHECK(rows.size() == 2 && rows.front().alias == L"Mac");
    CHECK(rows.front().username == L"recent");
    CHECK(rows.front().viewOnly && !rows.front().macKeys && rows.front().profile == Profile::Local);
    CHECK(history.remember(L"other.local"));
    rows = book.homeRows(history);
    CHECK(rows.size() == 3 && rows.front().address == L"other.local");
    CHECK(book.connected(first.address, 1000));
    CHECK(book.homeRows(history).front().username == L"me");
    CHECK(book.forget(first.address) && book.forget(second.address));
    CHECK(book.homeRows(history).size() == 2);
    CHECK(history.clear() && book.homeRows(history).empty());
}

static void inputPreferences(const std::wstring& path) {
    Devices book(path), tab(path);
    Device item{L"Mac.local", L"书房", L"", L"alice"};
    const auto settings = path + L".ime";
    CHECK(!book.setWindowsIme(item.address, item.username, true));
    CHECK(!std::filesystem::exists(path) && !std::filesystem::exists(settings));
    CHECK(book.save(item));
    CHECK(!book.windowsIme(item.address, item.username));
    CHECK(!book.setWindowsIme(item.address, L"bob", true));
    CHECK(book.setWindowsIme(L"MAC.local:5900", L"alice", true));
    CHECK(tab.windowsIme(item.address, L"alice"));
    CHECK(!tab.windowsIme(item.address, L"bob"));
    CHECK(!tab.windowsIme(L"mac.local:5901", L"alice"));
    CHECK(!tab.windowsIme(item.address, L""));
    CHECK(tab.connected(item.address, 9876));
    item.alias = L"客厅";
    CHECK(book.save(item, item.address));
    CHECK(tab.windowsIme(item.address, L"alice"));
    CHECK(tab.setWindowsIme(item.address, L"alice", false));
    CHECK(!book.windowsIme(item.address, L"alice"));
    CHECK(!std::filesystem::exists(settings));
    CHECK(tab.setWindowsIme(item.address, L"alice", true));
    item.username.clear();
    CHECK(book.save(item, item.address));
    CHECK(!std::filesystem::exists(settings));
    CHECK(!tab.setWindowsIme(item.address, L"", true));
    CHECK(!tab.setWindowsIme(item.address, L"alice", true));
    item.username = L"alice";
    CHECK(book.save(item, item.address));
    CHECK(!tab.windowsIme(item.address, L"alice"));
    CHECK(tab.setWindowsIme(item.address, item.username, true));
    Device second{L"work.local", L"", L"", L"alice"};
    CHECK(book.save(second) && book.setWindowsIme(second.address, second.username, true));
    CHECK(book.forget(item.address));
    CHECK(!tab.setWindowsIme(item.address, item.username, true));
    CHECK(book.save(item) && !book.windowsIme(item.address, item.username));
    CHECK(tab.windowsIme(second.address, second.username));
    second.address = L"new.local";
    CHECK(tab.save(second, L"work.local") && !tab.windowsIme(second.address, second.username));
    CHECK(!std::filesystem::exists(settings));
    CHECK(tab.forget(item.address) && tab.forget(second.address));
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
    request.tcpVirtual = true;
    CHECK(differences(live, request, true) == std::vector{Difference::Mode});
    request.tcpVirtual = false;
    request.copyKeys = false;
    CHECK(differences(live, request, true) == std::vector{Difference::Sharing});
    request.copyKeys = true;
    request.textOnly = true;
    CHECK(differences(live, request, true) == std::vector{Difference::Sharing});
    request.textOnly = false;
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
        passwords(file);
        profiles(file);
        myMacs(file);
        inputPreferences(file);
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
