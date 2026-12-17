#include "history.hpp"
#include "endpoint.hpp"

#include <windows.h>
#include <dpapi.h>
#include <algorithm>
#include <memory>

namespace fit {

std::wstring History::normalize(std::wstring_view address) {
    if (address.size() > 270 || address.find(L'\0') != address.npos) return {};
    auto ep = parseEndpoint(address);
    if (!ep || std::any_of(ep->host.begin(), ep->host.end(), [](wchar_t ch) { return ch < 32; }))
        return {};
    std::wstring value = ep->host;
    if (value.find(L':') != value.npos) value = L"[" + value + L"]";
    if (ep->port != 5900) value += L":" + std::to_wstring(ep->port);
    return value;
}

bool History::same(std::wstring_view a, std::wstring_view b) {
    return !a.empty() && !b.empty() &&
           CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL;
}

const RecentConnection* History::find(std::wstring_view address) const {
    auto value = normalize(address);
    for (const auto& entry : hosts)
        if (same(entry.address, value)) return &entry;
    return nullptr;
}

std::wstring History::usernameFor(std::wstring_view address) const {
    const auto* entry = find(address);
    return entry ? entry->username : std::wstring{};
}

namespace {
using Entries = std::vector<RecentConnection>;
using File = std::unique_ptr<void, decltype(&CloseHandle)>;
constexpr std::wstring_view version = L"FrameFit/1\n";
constexpr std::time_t lifetime = 90 * 24 * 60 * 60;

struct Blob {
    DATA_BLOB data{};
    ~Blob() {
        if (data.pbData) {
            SecureZeroMemory(data.pbData, data.cbData);
            LocalFree(data.pbData);
        }
    }
};

bool validUsername(std::wstring_view name) {
    if (name.empty()) return true;
    if (name.size() > 63 || std::any_of(name.begin(), name.end(), [](wchar_t ch) { return ch < 32; }))
        return false;
    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), int(name.size()),
                                    nullptr, 0, nullptr, nullptr);
    return bytes > 0 && bytes <= 63;
}

// Old lists did not record dates. Their retention period starts on explicit import.
bool parseHosts(std::wstring_view lines, Entries& hosts, bool legacy, std::time_t now) {
    while (!lines.empty() && hosts.size() < History::limit) {
        auto end = lines.find_first_of(L"\r\n");
        auto line = lines.substr(0, end);
        if (end == lines.npos) lines = {};
        else lines.remove_prefix(end + 1);
        if (line.empty()) continue;
        std::time_t lastUsed = now;
        if (!legacy) {
            auto split = line.find(L'\t');
            if (!split || split > 11) return false;
            lastUsed = 0;
            for (auto ch : line.substr(0, split)) {
                if (ch < L'0' || ch > L'9') return false;
                lastUsed = lastUsed * 10 + (ch - L'0');
            }
            line.remove_prefix(split + 1);
        }
        auto tab = line.find(L'\t');
        auto value = History::normalize(line.substr(0, tab));
        auto match = [&](const auto& other) { return History::same(value, other.address); };
        if (!value.empty() && std::none_of(hosts.begin(), hosts.end(), match)) {
            std::wstring_view name;
            if (tab != line.npos) name = line.substr(tab + 1);
            if (!validUsername(name)) name = {};
            hosts.push_back({std::move(value), std::wstring(name), lastUsed});
        }
    }
    return true;
}

bool readHosts(HANDLE file, Entries& hosts, std::time_t now, bool import, bool& legacy) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > 65536) return false;
    if (!size.QuadPart) return true;
    std::vector<BYTE> bytes(size.LowPart);
    DWORD read{};
    if (!ReadFile(file, bytes.data(), size.LowPart, &read, nullptr) || read != size.LowPart)
        return false;
    if (bytes.size() >= 2 && bytes[0] == 0xff && bytes[1] == 0xfe) {
        if (bytes.size() % sizeof(wchar_t)) return false;
        legacy = bytes.size() > 2;
        if (!import) return true;
        std::wstring_view lines(reinterpret_cast<const wchar_t*>(bytes.data()), bytes.size() / sizeof(wchar_t));
        return parseHosts(lines.substr(1), hosts, true, now) && (!legacy || !hosts.empty());
    }
    DATA_BLOB input{read, bytes.data()};
    Blob plain;
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain.data) ||
        plain.data.cbData % sizeof(wchar_t)) return false;
    std::wstring_view data(reinterpret_cast<const wchar_t*>(plain.data.pbData), plain.data.cbData / sizeof(wchar_t));
    return data.starts_with(version) && parseHosts(data.substr(version.size()), hosts, false, now);
}

bool writeHosts(const std::wstring& path, const Entries& hosts) {
    if (hosts.empty()) return DeleteFileW(path.c_str());
    std::wstring data(version);
    for (const auto& entry : hosts) {
        data += std::to_wstring(entry.lastUsed) + L"\t" + entry.address;
        if (!entry.username.empty()) data += L"\t" + entry.username;
        data += L"\n";
    }
    DATA_BLOB input{DWORD(data.size() * sizeof(wchar_t)), reinterpret_cast<BYTE*>(data.data())};
    Blob encrypted;
    bool protectedData = CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr,
                                          CRYPTPROTECT_UI_FORBIDDEN, &encrypted.data);
    SecureZeroMemory(input.pbData, input.cbData);
    if (!protectedData) return false;

    // Keep the original intact until the encrypted replacement has been written.
    auto directory = path.substr(0, path.find_last_of(L"\\/"));
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(directory.c_str(), L"ffh", 0, temp)) return false;
    HANDLE raw = CreateFileW(temp, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    File output(raw == INVALID_HANDLE_VALUE ? nullptr : raw, CloseHandle);
    DWORD written{};
    bool ready = output && WriteFile(raw, encrypted.data.pbData, encrypted.data.cbData, &written, nullptr) &&
                 written == encrypted.data.cbData && FlushFileBuffers(raw);
    output.reset();
    if (ready && MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp);
    return false;
}
} // namespace

bool History::update(Action action, std::wstring_view address, std::wstring_view username) {
    auto value = normalize(address);
    if (action == Action::Load) hosts.clear();
    if ((action == Action::Remember || action == Action::Forget || action == Action::ForgetUsername)
        && value.empty()) return false;
    if (path.empty() || !validUsername(username)) return false;

    if (action == Action::Load && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetLastError() == ERROR_FILE_NOT_FOUND) {
        legacy = false;
        return true;
    }
    // Windows requires the destination to be closed during replacement. Keep a
    // separate, short-lived lock across the whole read-modify-replace operation.
    auto lock = CreateFileW((path + L".lock").c_str(), DELETE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (lock == INVALID_HANDLE_VALUE) return false;
    File guard(lock, CloseHandle);
    Entries current;
    auto timestamp = now();
    bool old = false;
    auto raw = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        if (action != Action::Remember) {
            hosts.clear();
            legacy = false;
            return true;
        }
    } else {
        File file(raw, CloseHandle);
        if (action != Action::Clear &&
            !readHosts(raw, current, timestamp, action == Action::Upgrade, old)) return false;
    }
    if (old && action != Action::Upgrade && action != Action::DiscardLegacy) {
        legacy = true;
        return action == Action::Load;
    }
    auto expired = std::erase_if(current, [&](const auto& item) {
        return item.lastUsed <= timestamp - lifetime;
    });
    bool changed = old || action == Action::Clear || expired;
    auto found = std::find_if(current.begin(), current.end(), [&](const auto& item) {
        return same(item.address, value);
    });
    // Autofill in another open window is not permission to undo a deletion.
    if (action == Action::Remember) {
        const auto* previous = find(value);
        if (previous && (found == current.end() || found->username != previous->username))
            action = Action::Load;
    }
    if (action == Action::ForgetUsername && found != current.end()) {
        found->username.clear();
        changed = true;
    }
    if (action == Action::Remember || action == Action::Forget) {
        if (found != current.end()) {
            current.erase(found);
            changed = true;
        }
        if (action == Action::Remember) {
            current.insert(current.begin(), {std::move(value), std::wstring(username), timestamp});
            if (current.size() > limit) current.resize(limit);
            changed = true;
        }
    }
    if (changed && !writeHosts(path, current)) return false;
    legacy = false;
    hosts = std::move(current);
    return true;
}

} // namespace fit
