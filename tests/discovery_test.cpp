#include "discovery.hpp"

#include <iostream>

static int wakeAddresses() {
    fit::WakeAddresses cache;
    constexpr auto a = L"02:1A:22:33:44:FF", b = L"02:1A:22:33:44:00";
    if (fit::normalizeHardware(L"021a223344ff") != a || !fit::normalizeHardware(L"010000000001").empty()) return 11;
    cache.observe(0, L"desk", a);
    cache.observe(1, L"desk", L"FF:FF:FF:FF:FF:FF");
    if (!cache.get(1, L"desk").empty()) return 12;
    cache.observe(1, L"Desk:5900", L"02-1A-22-33-44-ff");
    cache.observe(1, L"desk", a);
    auto matches = cache.get(1, L"DESK");
    if (matches.size() != 1 || matches.front().manual || matches.front().value != a ||
        !cache.get(1, L"desk:5901").empty() || !cache.get(1, L"other").empty()) return 13;
    cache.observe(1, L"desk", b);
    if (cache.get(1, L"desk").size() != 2) return 14;
    cache.assign(1, L"desk", b);
    cache.observe(1, L"desk", b);
    matches = cache.get(1, L"desk");
    if (matches.size() != 1 || !matches.front().manual || matches.front().value != b) return 15;
    cache.observe(1, L"desk", a);
    matches = cache.get(1, L"desk");
    if (matches.size() != 2 || !matches.front().manual || matches.back().manual) return 16;
    cache.observe(1, L"other", b);
    cache.assign(1, L"desk", L"");
    cache.observe(1, L"desk", a);
    if (!cache.get(1, L"desk").empty() || cache.get(1, L"other").size() != 1) return 17;
    if (!cache.get(2, L"other").empty() || !cache.get(1, L"other").empty()) return 18;
    cache.observe(2, L"desk", a);
    if (!cache.get(2, L"desk").empty()) return 19;
    cache.assign(2, L"desk", a);
    if (cache.get(2, L"desk").size() != 1) return 20;
    cache.forget(L"desk:5900");
    if (!cache.get(2, L"desk").empty()) return 21;
    return 0;
}

int main() {
    if (int code = wakeAddresses()) return code;
    using fit::nearbyDevice;
    auto found = nearbyDevice(L"书房._rfb._tcp.local.", L"work.local.", 5901);
    if (!found || found->address != L"work.local:5901" || found->alias != L"书房" ||
        !found->username.empty() || found->favorite || !found->viewOnly) return 1;
    if (!nearbyDevice(L"Desk._RFB._TCP.LOCAL", L"home.local", 5900) ||
        nearbyDevice(L"Desk._http._tcp.local", L"home.local", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.local:5901", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.invalid", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.local", 0) ||
        nearbyDevice(L"Desk\n._rfb._tcp.local", L"home.local", 5900)) return 2;
    auto packet = fit::wakePacket(L"02:1A:22:33:44:ff");
    if (!packet || packet->size() != 102 || packet != fit::wakePacket(L"02-1a-22-33-44-FF")) return 3;
    if (packet != fit::wakePacket(L"021a223344ff")) return 6;
    const unsigned char mac[]{2, 26, 34, 51, 68, 255};
    for (size_t i = 0; i < packet->size(); ++i)
        if ((*packet)[i] != (i < 6 ? 255 : mac[i % 6])) return 4;
    for (auto bad : {L"", L"00:00:00:00:00:00", L"01:00:00:01:02:03", L"FF:FF:FF:FF:FF:FF",
                     L"000000000000", L"ffFFFFFFFFff", L"021a223344fff", L"021a223344fg",
                     L"02:01-02:03:04:05", L"02:01:02:03:04:0z", L"02:01:02:03:04:05!"})
        if (fit::wakePacket(bad)) return 5;
    std::cout << "Discovery validates service, local address, port, label and wake packet\n";
}
