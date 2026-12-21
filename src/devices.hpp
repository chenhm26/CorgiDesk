#pragma once

#include "session.hpp"

#include <ctime>
#include <string>
#include <vector>

namespace fit {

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

class Devices {
public:
    explicit Devices(std::wstring file) : path(std::move(file)) {}
    const std::vector<Device>& entries() const { return items; }
    const Device* find(std::wstring_view address) const;
    bool load();
    bool save(Device value, std::wstring_view previous = {});
    bool setFavorite(std::wstring_view address, bool favorite);
    bool connected(std::wstring_view address, std::time_t now);
    bool forget(std::wstring_view address);
    bool removeGroup(std::wstring_view name);

private:
    using Entries = std::vector<Device>;
    bool update(const std::function<bool(Entries&)>& change);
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
};

enum class Difference { Address, Port, Account, Mode, Control, Sharing, Network, Unavailable };
std::vector<Difference> differences(const SessionTarget& live, const SessionTarget& request, bool ready);

} // namespace fit
