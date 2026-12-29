#include "devices.hpp"
#include "history.hpp"
#include "private_file.hpp"

#include <objbase.h>
#include <wincred.h>
#include <algorithm>

namespace fit {
namespace {
constexpr std::wstring_view header = L"CorgiDesk/Logins/1\n";

std::wstring newId() {
    GUID guid{};
    wchar_t text[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, 40)) return {};
    return text;
}

bool validId(const std::wstring& text) {
    GUID guid{};
    return text.size() == 38 && text.front() == L'{' && SUCCEEDED(CLSIDFromString(text.c_str(), &guid));
}

std::wstring target(const DeviceLogin& row) {
    return L"CorgiDesk/Desktop/" + row.id;
}

// Always take the device book lock before this lock, including across
// CredRead/Write/Delete. The v1 device book stays readable by older releases.
struct Logins {
    PrivateFile file;
    std::vector<DeviceLogin> rows;
    explicit Logins(const std::wstring& path) : file(path + L".logins") {}

    auto find(std::wstring_view address) {
        return std::find_if(rows.begin(), rows.end(), [&](const DeviceLogin& row) {
            return History::same(row.address, address);
        });
    }

    bool load() {
        std::wstring data;
        if (!file.read(data)) return false;
        if (data.empty()) return true;
        std::wstring_view text(data);
        if (!text.starts_with(header)) return false;
        text.remove_prefix(header.size());
        while (!text.empty()) {
            DeviceLogin row;
            for (auto field : {&row.address, &row.username, &row.id, &row.revision, &row.route}) {
                auto end = text.find_first_of(L"\t\n");
                if (end == text.npos || text[end] != (field == &row.route ? L'\n' : L'\t')) return false;
                *field = text.substr(0, end);
                text.remove_prefix(end + 1);
            }
            if (row.address.empty() || History::normalize(row.address) != row.address ||
                row.username.empty() || !validUsername(row.username) || !validId(row.id) ||
                (!row.revision.empty() && !validId(row.revision)) || find(row.address) != rows.end()) return false;
            rows.push_back(std::move(row));
        }
        return true;
    }

    bool save() {
        std::wstring data;
        if (!rows.empty()) data = header;
        for (const auto& row : rows)
            data += row.address + L"\t" + row.username + L"\t" + row.id + L"\t" + row.revision + L"\t" + row.route + L"\n";
        return file.write(std::move(data));
    }
};

struct Credential {
    PCREDENTIALW entry{};
    ~Credential() {
        if (entry) {
            if (entry->CredentialBlob) SecureZeroMemory(entry->CredentialBlob, entry->CredentialBlobSize);
            CredFree(entry);
        }
    }
};
} // namespace

std::optional<DeviceLogin> Devices::login(std::wstring_view address, std::wstring_view username, bool prepare) const {
    if (username.empty()) return {};
    Devices latest(path);
    std::optional<DeviceLogin> result;
    if (!latest.update([&](Entries& current) {
        auto device = std::find_if(current.begin(), current.end(), [&](const Device& d) {
            return History::same(d.address, History::normalize(address)) && d.username == username;
        });
        if (device == current.end()) return false;
        Logins list(path);
        if (!list.load()) return false;
        auto it = list.find(device->address);
        if (it == list.rows.end()) {
            if (!prepare) return false;
            list.rows.push_back({device->address, device->username, newId(), {}, {}});
            if (list.rows.back().id.empty() || !list.save()) return false;
            it = list.rows.end() - 1;
        }
        if (it->username != username || (!prepare && it->revision.empty())) return false;
        result = *it;
        return true;
    })) return {};
    return result;
}

bool Devices::readPassword(const DeviceLogin& key, std::wstring_view route, std::string& result) const {
    SecureZeroMemory(result.data(), result.size());
    result.clear();
    if (!key.saved() || route != key.route) return false;
    Devices latest(path);
    return latest.update([&](Entries& current) {
        if (std::none_of(current.begin(), current.end(), [&](const Device& d) {
            return History::same(d.address, key.address) && d.username == key.username;
        })) return false;
        Logins list(path);
        if (!list.load()) return false;
        auto it = list.find(key.address);
        if (it == list.rows.end() || *it != key) return false;
        Credential credential;
        if (!CredReadW(target(key).c_str(), CRED_TYPE_GENERIC, 0, &credential.entry)) return false;
        auto entry = credential.entry;
        if (!entry->UserName || entry->UserName != key.username || !entry->Comment || entry->Comment != key.revision ||
            !entry->CredentialBlob || !entry->CredentialBlobSize || entry->CredentialBlobSize > 63 ||
            entry->Persist != CRED_PERSIST_LOCAL_MACHINE) return false;
        result.assign(reinterpret_cast<const char*>(entry->CredentialBlob), entry->CredentialBlobSize);
        return true;
    });
}

bool Devices::savePassword(const DeviceLogin& key, std::wstring_view route, std::string_view secret) const {
    if (route.empty() || route.find_first_of(L"\t\n") != route.npos || secret.empty() || secret.size() > 63) return false;
    Devices latest(path);
    return latest.update([&](Entries& current) {
        if (std::none_of(current.begin(), current.end(), [&](const Device& d) {
            return History::same(d.address, key.address) && d.username == key.username;
        })) return false;
        Logins list(path);
        if (!list.load()) return false;
        auto it = list.find(key.address);
        if (it == list.rows.end() || *it != key) return false;
        it->revision = newId();
        it->route = route;
        if (it->revision.empty() || !list.save()) return false;
        // A crash between the two stores leaves mismatched revisions. Never
        // send an earlier password under a newly approved network binding.
        auto name = target(key);
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        entry.TargetName = name.data();
        entry.UserName = it->username.data();
        entry.Comment = it->revision.data();
        entry.CredentialBlob = reinterpret_cast<BYTE*>(const_cast<char*>(secret.data()));
        entry.CredentialBlobSize = DWORD(secret.size());
        if (CredWriteW(&entry, 0)) return true;
        *it = key;
        if (!list.save()) OutputDebugStringW(L"CorgiDesk could not restore password metadata.\n");
        return false;
    });
}

bool Devices::removeLogin(std::wstring_view address, const DeviceLogin* expected) const {
    Logins list(path);
    if (!list.load()) return false;
    auto it = list.find(address);
    if (it == list.rows.end()) return !expected;
    if (expected && *it != *expected) return false;
    if (!it->revision.empty() && !CredDeleteW(target(*it).c_str(), CRED_TYPE_GENERIC, 0) &&
        GetLastError() != ERROR_NOT_FOUND) {
        // Keep a retryable reference but invalidate all existing selections.
        it->route.clear();
        if (!list.save()) OutputDebugStringW(L"CorgiDesk could not disable the saved password.\n");
        return false;
    }
    list.rows.erase(it);
    return list.save();
}

bool Devices::forgetPassword(const DeviceLogin& key) const {
    Devices latest(path);
    return latest.update([&](Entries&) { return removeLogin(key.address, &key); });
}
} // namespace fit
