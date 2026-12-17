#include "history.hpp"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace fit;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static std::string contents(const std::wstring& file) {
    std::ifstream input(std::filesystem::path(file), std::ios::binary);
    CHECK(input);
    return {std::istreambuf_iterator<char>(input), {}};
}

static void protectedHistory(const std::wstring& file) {
    History writer(file), reader(file);
    CHECK(writer.remember(L"private-mac.local", L"private-name"));
    auto bytes = contents(file);
    for (std::wstring_view field : {L"private-mac.local", L"private-name"}) {
        std::string plain(reinterpret_cast<const char*>(field.data()), field.size() * sizeof(wchar_t));
        CHECK(bytes.find(plain) == std::string::npos);
    }
    CHECK(reader.load() && reader.entries() == writer.entries());
    bytes.resize(bytes.size() / 2);
    std::ofstream(std::filesystem::path(file), std::ios::binary).write(bytes.data(), bytes.size());
    CHECK(!reader.load());
    CHECK(reader.entries().empty());
    CHECK(!writer.remember(L"new-mac.local"));
    CHECK(contents(file) == bytes);
    CHECK(reader.clear() && reader.load() && reader.entries().empty());
}

static void retention(const std::wstring& file) {
    constexpr auto day = 86400;
    std::time_t now = 1700000000;
    auto clock = [&] { return now; };
    History history(file, clock), reader(file, clock);
    CHECK(history.remember(L"old", L"alice"));
    CHECK(history.remember(L"active", L"bob"));
    now += 45 * day;
    CHECK(history.remember(L"active", L"bob"));
    CHECK(history.remember(L"new"));
    now += 45 * day - 1;
    CHECK(reader.load() && reader.entries().size() == 3);
    CHECK(reader.forgetUsername(L"active"));
    CHECK(reader.entries()[0].address == L"new");
    CHECK(reader.entries()[1].username.empty());
    ++now;
    CHECK(reader.load() && reader.entries().size() == 2);
    --now; // An earlier clock must not bring back a record pruned on disk.
    CHECK(history.load() && history.entries().size() == 2);
    now += 45 * day + 1;
    CHECK(history.load() && history.entries().empty());
    CHECK(!std::filesystem::exists(file));
}

static void accounts(const std::wstring& file) {
    History first(file), second(file);
    CHECK(first.remember(L"mac.local", L"alice"));
    CHECK(first.remember(L"MAC.local:5901", L"bob"));
    CHECK(first.remember(L"::1", L"测试"));
    CHECK(second.load());
    CHECK(second.usernameFor(L"  MAC.local:5900  ") == L"alice");
    CHECK(second.usernameFor(L"mac.local:5901") == L"bob");
    CHECK(second.usernameFor(L"mac.local:5902").empty());
    CHECK(second.usernameFor(L"[::1]:5900") == L"测试");
    CHECK(!second.remember(L"mac.local", L"test\tother"));
    CHECK(!second.remember(L"mac.local", L"test\r\nhost"));
    CHECK(!second.remember(L"mac.local", std::wstring(64, L'a')));
    CHECK(!second.remember(L"mac.local", std::wstring(22, L'中')));
    CHECK(first.load() && first.usernameFor(L"mac.local") == L"alice");
    CHECK(first.remember(L"mac.local:5900", L"carol"));
    CHECK(second.forget(L"mac.local:5901"));
    CHECK(second.usernameFor(L"mac.local") == L"carol");
    CHECK(first.load() && first.usernameFor(L"mac.local:5901").empty());
    CHECK(first.remember(L"mac.local"));
    CHECK(second.load() && second.usernameFor(L"mac.local").empty());
    CHECK(second.entries().front().address == L"mac.local");
    CHECK(first.clear() && second.load() && second.usernameFor(L"::1").empty());
}

static void simultaneousWindows(const std::wstring& file) {
    History first(file), second(file);
    CHECK(second.load());
    CHECK(first.remember(L"mac", L"alice"));
    CHECK(second.remember(L"mac"));
    CHECK(first.load() && first.usernameFor(L"mac") == L"alice");
    CHECK(second.load());
    CHECK(first.forgetUsername(L"mac"));
    CHECK(second.remember(L"mac", L"alice"));
    CHECK(first.load() && first.entries().size() == 1 && first.usernameFor(L"mac").empty());
    CHECK(first.forget(L"mac"));
    CHECK(second.remember(L"mac"));
    CHECK(first.load() && first.entries().empty());
}

static void roundTrip(const std::wstring& file) {
    History a(file);
    CHECK(a.load() && a.entries().empty());
    CHECK(!a.remember(L"user:pass@server"));
    CHECK(!a.remember(L"server:70000"));
    CHECK(!a.remember(L"server\nbad"));
    CHECK(a.remember(L"  Mac.local:5900  "));
    CHECK(a.remember(L"Mac.local:5901"));
    CHECK(a.remember(L"mac.LOCAL"));
    CHECK(a.entries().size() == 2);
    CHECK(a.entries()[0].address == L"mac.LOCAL" && a.entries()[1].address == L"Mac.local:5901");
    CHECK(a.remember(L"::1"));
    CHECK(a.remember(L"[::1]:5900"));
    CHECK(a.remember(L"[::1]:5901"));
    CHECK(a.remember(L"办公室.local"));
    History b(file);
    CHECK(b.load() && b.entries() == a.entries());
    CHECK(b.entries().size() == 5);
    CHECK(b.entries()[0].address == L"办公室.local");
    CHECK(b.entries()[1].address == L"[::1]:5901");
    CHECK(b.entries()[2].address == L"[::1]");

    // Two viewers may be open. A stale list must not restore deleted hosts.
    CHECK(b.forget(b.entries().front().address));
    CHECK(a.remember(L"other.local"));
    CHECK(a.entries().size() == 5 && a.entries()[1].address == L"[::1]:5901");
    CHECK(b.clear() && a.load() && a.entries().empty());

    CHECK(a.remember(L"host1", L"old"));
    for (int i = 2; i <= 12; ++i) CHECK(a.remember(L"host" + std::to_wstring(i)));
    CHECK(b.load() && b.entries().size() == 10);
    CHECK(b.usernameFor(L"host1").empty());
    CHECK(b.entries().front().address == L"host12" && b.entries().back().address == L"host3");
    CHECK(b.remember(L"host3"));
    CHECK(a.load() && a.entries().front().address == L"host3" && a.entries().back().address == L"host4");
    CHECK(a.clear() && b.load() && b.entries().empty());

    CHECK(a.remember(L"mac"));
    auto lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(lock != INVALID_HANDLE_VALUE);
    bool saved = a.remember(L"not-written");
    CloseHandle(lock);
    CHECK(!saved && a.entries().front().address == L"mac");
    CHECK(b.load() && b.entries() == a.entries());

    auto f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CHECK(f != INVALID_HANDLE_VALUE);
    constexpr wchar_t bad[] = L"\ufeffinvalid:99000\r\nname@host\r\nok:5901\r\nOK:5901\r\n"
                              L"extra\tname\tbad\r\n";
    DWORD n;
    bool wrote = WriteFile(f, bad, sizeof(bad) - sizeof(wchar_t), &n, nullptr);
    CloseHandle(f);
    CHECK(wrote && b.load() && b.needsUpgrade());
    CHECK(a.load() && a.needsUpgrade());
    CHECK(b.entries().empty());
    const auto original = contents(file);
    CHECK(!b.remember(L"silent-import"));
    CHECK(contents(file) == original);
    CHECK(b.upgrade() && !b.needsUpgrade());
    CHECK(contents(file) != original);
    // A stale upgrade prompt must never clear a different window's new encrypted data.
    CHECK(a.discardLegacy() && !a.needsUpgrade());
    CHECK(a.load() && a.entries() == b.entries());
    CHECK(b.entries().size() == 2 && b.entries().front().address == L"ok:5901");
    CHECK(b.usernameFor(L"ok:5901").empty());
    CHECK(b.entries().back().address == L"extra" && b.usernameFor(L"extra").empty());
}

int main() {
    wchar_t temp[MAX_PATH]{}, path[MAX_PATH]{};
    try {
        CHECK(GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"ffh", 0, path));
        protectedHistory(path);
        retention(path);
        accounts(path);
        simultaneousWindows(path);
        roundTrip(path);
        CHECK(DeleteFileW(path));
        std::cout << "History round trip passed\n";
    } catch (const std::exception& ex) {
        if (*path) DeleteFileW(path);
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
