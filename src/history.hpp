#pragma once

#include <ctime>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fit {

struct RecentConnection {
    std::wstring address;
    std::wstring username;
    std::time_t lastUsed{};
    bool operator==(const RecentConnection&) const = default;
};

class History {
public:
    static constexpr int limit = 10;
    using Clock = std::function<std::time_t()>;
    explicit History(std::wstring file, Clock clock = [] { return std::time(nullptr); })
        : path(std::move(file)), now(std::move(clock)) {}

    const std::vector<RecentConnection>& entries() const { return hosts; }
    const RecentConnection* find(std::wstring_view address) const;
    std::wstring usernameFor(std::wstring_view address) const;
    bool load() { return update(Action::Load); }
    bool needsUpgrade() const { return legacy; }
    bool upgrade() { return update(Action::Upgrade); }
    bool discardLegacy() { return update(Action::DiscardLegacy); }
    bool remember(std::wstring_view address, std::wstring_view username = {}) {
        return update(Action::Remember, address, username);
    }
    bool forget(std::wstring_view address) { return update(Action::Forget, address); }
    bool forgetUsername(std::wstring_view address) { return update(Action::ForgetUsername, address); }
    bool clear() { return update(Action::Clear); }
    static std::wstring normalize(std::wstring_view address);
    static bool same(std::wstring_view a, std::wstring_view b);

private:
    enum class Action { Load, Upgrade, DiscardLegacy, Remember, Forget, ForgetUsername, Clear };
    bool update(Action action, std::wstring_view address = {}, std::wstring_view username = {});

    std::wstring path;
    Clock now;
    bool legacy{};
    std::vector<RecentConnection> hosts;
};

} // namespace fit
