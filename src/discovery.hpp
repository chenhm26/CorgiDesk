#pragma once

#include "devices.hpp"
#include <mutex>
#include <optional>

namespace fit {

std::optional<Device> nearbyDevice(std::wstring service, std::wstring host, uint16_t port);
enum class ScreenCheck { Pending, Ready, UnknownHost, Unreachable, TimedOut, Incompatible, Closed, Error };
ScreenCheck checkScreenSharing(const Endpoint& target, std::stop_token stop, uint64_t* responseMs = nullptr);
using WakePacket = std::array<uint8_t, 102>;
std::optional<WakePacket> wakePacket(std::wstring_view hardware);
bool sendWakePacket(const WakePacket& packet);
std::wstring wakeHardware(const SocketAddresses& socket);
std::wstring passwordRoute(const SocketAddresses& socket);
std::wstring normalizeHardware(std::wstring_view hardware);

struct WakeAddress {
    std::wstring value;
    bool manual{};
};

// Owned by this instance only. No hardware addresses enter the saved Device model.
class WakeAddresses {
public:
    void changed(uint64_t network);
    void forget(std::wstring_view endpoint);
    void observe(uint64_t network, std::wstring_view endpoint, std::wstring_view hardware);
    void assign(uint64_t network, std::wstring_view endpoint, std::wstring_view hardware);
    std::vector<WakeAddress> get(uint64_t network, std::wstring_view endpoint);
private:
    struct Entry {
        std::wstring endpoint;
        std::vector<WakeAddress> addresses;
        bool suppressed{};
    };
    Entry& entry(const std::wstring& key);
    uint64_t generation{};
    std::vector<Entry> entries;
};


class NetworkWatch {
public:
    NetworkWatch();
    ~NetworkWatch();
    NetworkWatch(const NetworkWatch&) = delete;
    NetworkWatch& operator=(const NetworkWatch&) = delete;
    uint64_t current() const { return addresses && routes ? generation.load() : 0; }
private:
    std::atomic<uint64_t> generation{1};
    void* addresses{};
    void* routes{};
};

struct Reachability {
    std::wstring address;
    bool reachable{};
    std::time_t checked{};
};

// Each run owns its results. A canceled callback cannot repopulate a later search.
class Lookup {
public:
    struct Results {
        std::mutex mutex;
        std::vector<Device> nearby;
        std::vector<Reachability> checks;
        bool failed{}, done{};
    };

    Lookup();
    ~Lookup();
    bool browse();
    void check(std::vector<std::wstring> targets);
    std::shared_ptr<Results> results = std::make_shared<Results>();
private:
    struct Browse;
    std::unique_ptr<Browse> query;
    std::jthread worker;
};

} // namespace fit
