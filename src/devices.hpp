#pragma once

#include "session.hpp"

#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace fit {
class History;

// Only explicit device preferences belong here. Sharing is per session.
struct Device {
    std::wstring address, alias, group, username;
    Profile profile = Profile::Balanced;
    bool macKeys = true, viewOnly{}, favorite{}, highPerformance{};
    std::time_t lastUsed{};

    bool matches(std::wstring_view query) const;
    bool operator==(const Device&) const = default;
};

std::wstring fullAddress(std::wstring_view address);

// Metadata only. A stale selection cannot authorize a later password revision.
struct DeviceLogin {
    std::wstring address, username, id, revision, route;
    bool saved() const { return !revision.empty() && !route.empty(); }
    bool operator==(const DeviceLogin&) const = default;
};

class Devices {
public:
    explicit Devices(std::wstring file) : path(std::move(file)) {}
    const std::vector<Device>& entries() const { return items; }
    const Device* find(std::wstring_view address) const;
    std::vector<Device> homeRows(const History& history) const;
    bool load();
    bool save(Device value, std::wstring_view previous = {});
    bool setLoginAccount(std::wstring_view address, std::wstring_view username);
    bool setFavorite(std::wstring_view address, bool favorite);
    bool windowsIme(std::wstring_view address, std::wstring_view username) const;
    bool setWindowsIme(std::wstring_view address, std::wstring_view username, bool enabled);
    bool connected(std::wstring_view address, std::time_t now);
    bool forget(std::wstring_view address);
    std::optional<DeviceLogin> login(std::wstring_view address, std::wstring_view username, bool prepare = false) const;
    bool readPassword(const DeviceLogin& login, std::wstring_view route, std::string& result) const;
    bool savePassword(const DeviceLogin& login, std::wstring_view route, std::string_view secret) const;
    bool forgetPassword(const DeviceLogin& login) const;
    bool removeGroup(std::wstring_view name);

private:
    using Entries = std::vector<Device>;
    bool update(const std::function<bool(Entries&)>& change);
    bool removeLogin(std::wstring_view address, const DeviceLogin* expected = nullptr) const;
    std::wstring path;
    Entries items;
};

// All sessions speak native Apple Screen Sharing. Compare the *live* settings.
struct SessionTarget {
    Endpoint endpoint;
    std::wstring username;
    bool highPerformance{}, viewOnly{}, sharing{};
    uint64_t network{};
    bool copyKeys = true;
    bool tcpVirtual{};
    bool textOnly{};
};

enum class Difference { Address, Port, Account, Mode, Control, Sharing, Network, Unavailable };
std::vector<Difference> differences(const SessionTarget& live, const SessionTarget& request, bool ready);

} // namespace fit
