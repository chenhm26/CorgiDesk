#include "transport.hpp"
#include "discovery.hpp"
#include "history.hpp"

#include <iphlpapi.h>
#include <windns.h>
#include <algorithm>

namespace fit {

std::optional<WakePacket> wakePacket(std::wstring_view hardware) {
    const int stride = hardware.size() == 12 ? 2 : 3;
    if (stride == 3 && (hardware.size() != 17 || (hardware[2] != L':' && hardware[2] != L'-'))) return {};
    auto hex = [](wchar_t c) {
        if (c >= L'0' && c <= L'9') return int(c - L'0');
        if (c >= L'A' && c <= L'F') return int(c - L'A') + 10;
        if (c >= L'a' && c <= L'f') return int(c - L'a') + 10;
        return -1;
    };
    WakePacket packet{};
    std::fill_n(packet.begin(), 6, 0xff);
    bool nonzero = false;
    for (int i = 0; i < 6; ++i) {
        if (stride == 3 && i && hardware[stride * i - 1] != hardware[2]) return {};
        int a = hex(hardware[stride * i]), b = hex(hardware[stride * i + 1]);
        if (a < 0 || b < 0) return {};
        nonzero |= a || b;
        for (int j = 1; j <= 16; ++j) packet[j * 6 + i] = uint8_t(a * 16 + b);
    }
    if (!nonzero || (packet[6] & 1)) return {}; // Refuse multicast and broadcast addresses.
    return packet;
}

std::wstring normalizeHardware(std::wstring_view hardware) {
    auto packet = wakePacket(hardware);
    if (!packet) return {};
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring value;
    for (size_t i = 6; i < 12; ++i) {
        if (i > 6) value += L':';
        value += digits[(*packet)[i] >> 4];
        value += digits[(*packet)[i] & 15];
    }
    return value;
}

void WakeAddresses::changed(uint64_t network) {
    if (network == generation) return;
    generation = network;
    // Keep an explicit opt-out for this run, never the old network's addresses.
    std::erase_if(entries, [](const Entry& item) { return !item.suppressed; });
}

void WakeAddresses::forget(std::wstring_view endpoint) {
    auto key = History::normalize(endpoint);
    std::erase_if(entries, [&](const Entry& item) { return History::same(key, item.endpoint); });
}

WakeAddresses::Entry& WakeAddresses::entry(const std::wstring& key) {
    for (auto& item : entries)
        if (History::same(key, item.endpoint)) return item;
    return entries.emplace_back(Entry{key, {}});
}

void WakeAddresses::observe(uint64_t network, std::wstring_view endpoint, std::wstring_view hardware) {
    changed(network);
    auto key = History::normalize(endpoint);
    auto value = normalizeHardware(hardware);
    if (!network || key.empty() || value.empty()) return;
    auto& item = entry(key);
    if (item.suppressed) return;
    for (const auto& known : item.addresses)
        if (known.value == value) return;
    item.addresses.push_back({std::move(value), false});
}

void WakeAddresses::assign(uint64_t network, std::wstring_view endpoint, std::wstring_view hardware) {
    changed(network);
    auto key = History::normalize(endpoint);
    auto value = normalizeHardware(hardware);
    if (!network || key.empty() || (value.empty() && !hardware.empty())) return;
    auto& item = entry(key);
    item.addresses.clear();
    item.suppressed = value.empty();
    if (!item.suppressed) item.addresses.push_back({std::move(value), true});
}

std::vector<WakeAddress> WakeAddresses::get(uint64_t network, std::wstring_view endpoint) {
    changed(network);
    auto key = History::normalize(endpoint);
    for (const auto& item : entries)
        if (History::same(key, item.endpoint)) return item.addresses;
    return {};
}

static void WINAPI addressChanged(void* context, PMIB_UNICASTIPADDRESS_ROW, MIB_NOTIFICATION_TYPE) {
    ++*static_cast<std::atomic<uint64_t>*>(context);
}

static void WINAPI routeChanged(void* context, PMIB_IPFORWARD_ROW2 row, MIB_NOTIFICATION_TYPE) {
    if (!row || !row->DestinationPrefix.PrefixLength) ++*static_cast<std::atomic<uint64_t>*>(context);
}

NetworkWatch::NetworkWatch() {
    if (NotifyUnicastIpAddressChange(AF_UNSPEC, addressChanged, &generation, FALSE, &addresses)) addresses = nullptr;
    if (NotifyRouteChange2(AF_UNSPEC, routeChanged, &generation, FALSE, &routes)) routes = nullptr;
}

NetworkWatch::~NetworkWatch() {
    if (addresses) CancelMibChangeNotify2(addresses);
    if (routes) CancelMibChangeNotify2(routes);
}

std::optional<Device> nearbyDevice(std::wstring service, std::wstring host, uint16_t port) {
    constexpr std::wstring_view suffix = L"._rfb._tcp.local";
    if (service.ends_with(L'.')) service.pop_back();
    if (host.ends_with(L'.')) host.pop_back();
    if (!port || service.size() <= suffix.size() ||
        !History::same(service.substr(service.size() - suffix.size()), suffix) ||
        host.size() <= 6 || !History::same(host.substr(host.size() - 6), L".local") ||
        host.find(L':') != host.npos) return {};
    service.resize(service.size() - suffix.size());
    auto unsafe = [](wchar_t c) {
        return c < 32 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
    };
    if (service.size() > 64 || std::ranges::any_of(service, unsafe) || std::ranges::any_of(host, unsafe))
        return {};
    Device item;
    item.address = History::normalize(host + L":" + std::to_wstring(port));
    if (item.address.empty()) return {};
    item.alias = std::move(service);
    item.viewOnly = true;
    return item;
}

// Only the explicitly selected endpoint is tested. Do not echo the greeting or
// select an authentication method. Saved-device checks remain TCP-only.
ScreenCheck checkScreenSharing(const Endpoint& target, std::stop_token stop, uint64_t* responseMs) {
    try {
        Event cancel;
        std::stop_callback onStop(stop, [&] { SetEvent(cancel.handle); });
        if (stop.stop_requested()) return ScreenCheck::Pending;
        Transport transport;
        uint64_t started{};
        transport.open(target, cancel.handle, [&] { started = GetTickCount64(); });
        apple::Buffer input;
        const auto deadline = GetTickCount64() + 3500;
        while (!stop.stop_requested()) {
            const auto now = GetTickCount64();
            if (now >= deadline) return ScreenCheck::TimedOut;
            if (!transport.receive(input)) {
                transport.wait(cancel.handle, DWORD(deadline - now));
                continue;
            }
            const auto n = std::min(input.size(), apple::greeting.size());
            if (std::memcmp(input.peek(n), apple::greeting.data(), n)) return ScreenCheck::Incompatible;
            if (n == apple::greeting.size()) {
                if (responseMs) *responseMs = GetTickCount64() - started;
                return ScreenCheck::Ready;
            }
        }
        return ScreenCheck::Pending;
    } catch (Failure reason) {
        switch (reason) {
        case Failure::Dns: return ScreenCheck::UnknownHost;
        case Failure::Connect: return ScreenCheck::Unreachable;
        case Failure::Timeout: return ScreenCheck::TimedOut;
        case Failure::Closed: return ScreenCheck::Closed;
        default: return ScreenCheck::Error;
        }
    } catch (const std::exception&) {
        return ScreenCheck::Error;
    }
}

struct Lookup::Browse {
    DNS_SERVICE_CANCEL cancel{};
    DNS_SERVICE_BROWSE_REQUEST request{};

    static void WINAPI receive(DWORD status, void* context, PDNS_RECORD records) {
        // DNS-SD delivers a final ERROR_CANCELLED callback even after the UI has gone.
        auto weak = static_cast<std::weak_ptr<Results>*>(context);
        if (status == ERROR_CANCELLED) delete weak;
        else if (auto state = weak->lock()) {
            std::lock_guard lock(state->mutex);
            if (status != ERROR_SUCCESS) state->failed = true;
            for (auto rr = records; rr; rr = rr->pNext) {
                if (rr->wType != DNS_TYPE_SRV || !rr->pName || !rr->Data.SRV.pNameTarget) continue;
                auto value = nearbyDevice(rr->pName, rr->Data.SRV.pNameTarget, rr->Data.SRV.wPort);
                if (!value) continue;
                auto& rows = state->nearby;
                auto it = std::find_if(rows.begin(), rows.end(), [&](const Device& item) {
                    return History::same(item.address, value->address) && item.alias == value->alias;
                });
                if (!rr->dwTtl) {
                    if (it != rows.end()) rows.erase(it);
                } else if (it == rows.end() && rows.size() < 128) rows.push_back(std::move(*value));
            }
        }
        if (records) DnsRecordListFree(records, DnsFreeRecordList);
    }
};

Lookup::Lookup() = default;

Lookup::~Lookup() {
    if (query && DnsServiceBrowseCancel(&query->cancel) != ERROR_SUCCESS)
        OutputDebugStringW(L"CorgiDesk could not cancel DNS-SD discovery.\n");
}

bool Lookup::browse() {
    auto data = std::make_unique<Browse>();
    auto context = std::make_unique<std::weak_ptr<Results>>(results);
    auto& request = data->request;
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.QueryName = L"_rfb._tcp.local";
    request.pBrowseCallback = Browse::receive;
    request.pQueryContext = context.get();
    if (DnsServiceBrowse(&request, &data->cancel) != DNS_REQUEST_PENDING) return false;
    context.release();
    query = std::move(data);
    return true;
}

void Lookup::check(std::vector<std::wstring> targets) {
    worker = std::jthread([state = results, targets = std::move(targets)](std::stop_token stop) {
        for (const auto& address : targets) {
            auto endpoint = parseEndpoint(address);
            if (stop.stop_requested() || !endpoint) break;
            bool ok = false;
            try {
                Event cancel;
                std::stop_callback onStop(stop, [&] { SetEvent(cancel.handle); });
                Transport transport;
                transport.open(*endpoint, cancel.handle, [] {});
                ok = true;
            } catch (Failure) {
                if (stop.stop_requested()) return;
            } catch (const std::exception&) {
                std::lock_guard lock(state->mutex);
                state->failed = true;
                break;
            }
            std::lock_guard lock(state->mutex);
            state->checks.push_back({address, ok, std::time(nullptr)});
        }
        std::lock_guard lock(state->mutex);
        state->done = true;
    });
}

} // namespace fit
