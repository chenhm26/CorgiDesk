#pragma once

#include "devices.hpp"
#include <mutex>
#include <optional>

namespace fit {

std::optional<Device> nearbyDevice(std::wstring service, std::wstring host, uint16_t port);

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
