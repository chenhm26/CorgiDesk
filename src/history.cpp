#include "history.hpp"
#include "endpoint.hpp"

#include "private_file.hpp"
#include <algorithm>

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
constexpr std::wstring_view version = L"FrameFit/1\n";
constexpr std::time_t lifetime = 90 * 24 * 60 * 60;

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

std::wstring serialize(const Entries& hosts) {
    if (hosts.empty()) return {};
    std::wstring data(version);
    for (const auto& entry : hosts) {
        data += std::to_wstring(entry.lastUsed) + L"\t" + entry.address;
        if (!entry.username.empty()) data += L"\t" + entry.username;
        data += L"\n";
    }
    return data;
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
    PrivateFile file(path);
    Entries current;
    auto timestamp = now();
    std::wstring text;
    bool ok = file.read(text, true);
    if (!ok && action != Action::Clear) return false;
    bool old = text.size() > 1 && text.front() == L'\ufeff';
    if (action != Action::Clear && !text.empty()) {
        auto lines = std::wstring_view(text);
        if (text.front() == L'\ufeff') {
            if (old && action == Action::Upgrade &&
                (!parseHosts(lines.substr(1), current, true, timestamp) || current.empty())) return false;
        } else if (!lines.starts_with(version) ||
                   !parseHosts(lines.substr(version.size()), current, false, timestamp)) return false;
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
    // Never let a stale login undo a deletion or overwrite a newly saved account.
    if (action == Action::Remember) {
        const auto* previous = find(value);
        if (previous ? found == current.end() || found->username != previous->username
                     : found != current.end() && found->username != username)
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
    if (changed && !file.write(serialize(current))) return false;
    legacy = false;
    hosts = std::move(current);
    return true;
}

} // namespace fit
