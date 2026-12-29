#include "devices.hpp"
#include "history.hpp"
#include "private_file.hpp"

#include <algorithm>
#include <optional>

namespace fit {
namespace {
constexpr std::wstring_view header = L"CorgiDesk/Devices/1\n";

bool valid(const Device& device) {
    auto label = [](const std::wstring& text) {
        return text.size() <= 64 && std::none_of(text.begin(), text.end(), [](wchar_t ch) { return ch < 32; });
    };
    return !device.address.empty() && device.address == History::normalize(device.address) &&
           label(device.alias) && label(device.group) && validUsername(device.username) &&
           device.profile >= Profile::Balanced && device.profile <= Profile::Local &&
           device.lastUsed >= 0 && device.lastUsed <= 99999999999LL;
}

auto lookup(auto& items, std::wstring_view address) {
    return std::find_if(items.begin(), items.end(), [&](const Device& d) {
        return History::same(d.address, address);
    });
}

bool parse(std::wstring_view text, std::vector<Device>& result) {
    if (text.empty()) return true;
    if (!text.starts_with(header)) return false;
    text.remove_prefix(header.size());
    while (!text.empty()) {
        auto end = text.find(L'\n');
        if (end == text.npos) return false;
        auto row = text.substr(0, end);
        text.remove_prefix(end + 1);
        Device item;
        for (auto field : {&item.address, &item.alias, &item.group, &item.username}) {
            auto tab = row.find(L'\t');
            if (tab == row.npos) return false;
            *field = row.substr(0, tab);
            row.remove_prefix(tab + 1);
        }
        if (row.size() < 7 || row.size() > 17 || row[0] < L'0' || row[0] > L'2' ||
            row.substr(1, 4).find_first_not_of(L"01") != row.npos || row[5] != L'\t') return false;
        item.profile = Profile(row[0] - L'0');
        item.macKeys = row[1] == L'1';
        item.viewOnly = row[2] == L'1';
        item.favorite = row[3] == L'1';
        item.highPerformance = row[4] == L'1';
        for (auto ch : row.substr(6)) {
            if (ch < L'0' || ch > L'9') return false;
            item.lastUsed = item.lastUsed * 10 + (ch - L'0');
        }
        if (!valid(item) || lookup(result, item.address) != result.end()) return false;
        result.push_back(std::move(item));
    }
    return true;
}

std::wstring serialize(const std::vector<Device>& items) {
    if (items.empty()) return {};
    std::wstring data(header);
    for (const auto& item : items) {
        data += item.address + L"\t" + item.alias + L"\t" + item.group + L"\t" + item.username + L"\t";
        data += std::to_wstring(int(item.profile));
        for (bool flag : {item.macKeys, item.viewOnly, item.favorite, item.highPerformance})
            data += flag ? L'1' : L'0';
        data += L"\t" + std::to_wstring(item.lastUsed) + L"\n";
    }
    return data;
}

// Keep the v1 book readable by earlier clients. The encrypted companion contains
// only saved address / account pairs that explicitly chose the Windows IME.
bool imePreference(const std::wstring& path, std::wstring_view address, std::wstring_view username,
                   std::optional<bool> enabled = {}) {
    PrivateFile file(path + L".ime");
    std::wstring text;
    std::vector<Device> selected;
    if (!file.read(text) || !parse(text, selected)) return false;
    auto it = lookup(selected, address);
    if (!enabled) return it != selected.end() && it->username == username;
    if (*enabled) {
        if (it != selected.end()) it->username = username;
        else selected.push_back({std::wstring(address), {}, {}, std::wstring(username)});
    } else if (it != selected.end()) {
        selected.erase(it);
    }
    auto data = serialize(selected);
    return text == data || file.write(std::move(data));
}
} // namespace

std::wstring fullAddress(std::wstring_view address) {
    auto ep = parseEndpoint(address);
    if (!ep) return {};
    auto host = ep->host;
    if (host.find(L':') != host.npos) host = L"[" + host + L"]";
    return host + L":" + std::to_wstring(ep->port);
}

bool Device::matches(std::wstring_view query) const {
    if (query.empty()) return true;
    auto contains = [&](const std::wstring& value) {
        return !value.empty() && FindStringOrdinal(FIND_FROMSTART, value.data(), int(value.size()),
                                                  query.data(), int(query.size()), TRUE) >= 0;
    };
    return contains(alias) || contains(group) || contains(fullAddress(address));
}

const Device* Devices::find(std::wstring_view address) const {
    auto it = lookup(items, History::normalize(address));
    return it == items.end() ? nullptr : &*it;
}

std::vector<Device> Devices::homeRows(const History& history) const {
    Entries rows;
    for (const auto& recent : history.entries()) {
        Device row;
        if (auto saved = find(recent.address)) row = *saved;
        else row.address = recent.address;
        if (recent.lastUsed >= row.lastUsed) {
            if (!recent.username.empty()) row.username = recent.username;
            row.lastUsed = recent.lastUsed;
        }
        rows.push_back(std::move(row));
    }
    for (const auto& item : items)
        if (!history.find(item.address)) rows.push_back(item);
    std::stable_sort(rows.begin(), rows.end(), [](const Device& a, const Device& b) {
        return a.lastUsed > b.lastUsed;
    });
    return rows;
}

bool Devices::update(const std::function<bool(Entries&)>& change) {
    PrivateFile file(path);
    std::wstring text;
    Entries current;
    if (!file.read(text) || !parse(text, current)) return false;
    if (change) {
        if (!change(current)) return false;
        auto data = serialize(current);
        if (text != data && !file.write(std::move(data))) return false;
    }
    items = std::move(current);
    return true;
}

bool Devices::load() {
    items.clear();
    return update({});
}

bool Devices::save(Device value, std::wstring_view previous) {
    value.address = History::normalize(value.address);
    if (!valid(value)) return false;
    return update([&](Entries& current) {
        auto target = lookup(current, value.address);
        if (previous.empty()) {
            if (target != current.end()) return false;
            if (!removeLogin(value.address) || !imePreference(path, value.address, {}, false)) return false;
            current.push_back(std::move(value));
        } else {
            auto old = lookup(current, History::normalize(previous));
            if (old == current.end() || (target != current.end() && target != old)) return false;
            if (target != old || old->username != value.username) {
                if (!removeLogin(old->address) || !imePreference(path, old->address, {}, false)) return false;
                if (target != old && !removeLogin(value.address)) return false;
            }
            value.lastUsed = target == old ? old->lastUsed : 0;
            *old = std::move(value);
        }
        return true;
    });
}

bool Devices::setLoginAccount(std::wstring_view address, std::wstring_view username) {
    if (username.empty() || !validUsername(username)) return false;
    return update([&](Entries& current) {
        auto it = lookup(current, History::normalize(address));
        if (it == current.end() || !it->username.empty() || !removeLogin(it->address)) return false;
        it->username = username;
        return true;
    });
}

bool Devices::windowsIme(std::wstring_view address, std::wstring_view username) const {
    if (username.empty()) return false;
    Devices latest(path);
    if (!latest.load()) return false;
    auto item = latest.find(address);
    return item && item->username == username && imePreference(path, item->address, username);
}

bool Devices::setWindowsIme(std::wstring_view address, std::wstring_view username, bool enabled) {
    if (username.empty()) return false;
    // Recheck the saved account under the same lock as an edit or a forget.
    return update([&](Entries& current) {
        auto it = lookup(current, History::normalize(address));
        return it != current.end() && it->username == username &&
               imePreference(path, it->address, it->username, enabled);
    });
}

bool Devices::setFavorite(std::wstring_view address, bool favorite) {
    return update([&](Entries& current) {
        auto it = lookup(current, History::normalize(address));
        if (it == current.end()) return false;
        it->favorite = favorite;
        return true;
    });
}

bool Devices::connected(std::wstring_view address, std::time_t now) {
    return update([&](Entries& current) {
        auto it = lookup(current, History::normalize(address));
        if (it != current.end()) it->lastUsed = now;
        return true;
    });
}

bool Devices::forget(std::wstring_view address) {
    return update([&](Entries& current) {
        auto it = lookup(current, History::normalize(address));
        if (!removeLogin(History::normalize(address)) ||
            !imePreference(path, History::normalize(address), {}, false)) return false;
        if (it != current.end()) current.erase(it);
        return true;
    });
}

bool Devices::removeGroup(std::wstring_view name) {
    return update([&](Entries& current) {
        for (auto& device : current)
            if (History::same(device.group, name)) device.group.clear();
        return true;
    });
}

std::vector<Difference> differences(const SessionTarget& live, const SessionTarget& request, bool ready) {
    std::vector<Difference> result;
    if (!History::same(live.endpoint.host, request.endpoint.host)) result.push_back(Difference::Address);
    if (live.endpoint.port != request.endpoint.port) result.push_back(Difference::Port);
    if (live.username.empty() || live.username != request.username) result.push_back(Difference::Account);
    if (live.highPerformance != request.highPerformance || live.tcpVirtual != request.tcpVirtual)
        result.push_back(Difference::Mode);
    if (live.viewOnly != request.viewOnly) result.push_back(Difference::Control);
    if (live.sharing != request.sharing ||
        (live.sharing && (live.copyKeys != request.copyKeys || live.textOnly != request.textOnly)))
        result.push_back(Difference::Sharing);
    if (!live.network || live.network != request.network) result.push_back(Difference::Network);
    if (!ready) result.push_back(Difference::Unavailable);
    return result;
}

} // namespace fit
