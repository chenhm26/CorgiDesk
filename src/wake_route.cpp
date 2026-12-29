#include "wake_route.hpp"
#include "discovery.hpp"

#include <objbase.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstring>

namespace fit {

static const BYTE* bytes(const SOCKADDR_INET& ip) {
    if (ip.si_family == AF_INET) return reinterpret_cast<const BYTE*>(&ip.Ipv4.sin_addr);
    return ip.Ipv6.sin6_addr.u.Byte;
}

static bool sameIp(const SOCKADDR_INET& a, const SOCKADDR_INET& b) {
    if (a.si_family != b.si_family) return false;
    if (a.si_family == AF_INET) return a.Ipv4.sin_addr.s_addr == b.Ipv4.sin_addr.s_addr;
    return a.si_family == AF_INET6 && a.Ipv6.sin6_scope_id == b.Ipv6.sin6_scope_id &&
           !std::memcmp(bytes(a), bytes(b), 16);
}

bool directLink(const SocketAddresses& socket, BYTE prefix, const MIB_IF_ROW2& nic, const MIB_IPFORWARD_ROW2& route) {
    auto family = socket.peer.si_family;
    if ((family != AF_INET && family != AF_INET6) || socket.local.si_family != family ||
        route.NextHop.si_family != family || route.Loopback || !route.DestinationPrefix.PrefixLength ||
        !nic.InterfaceIndex || nic.InterfaceIndex != route.InterfaceIndex ||
        (nic.Type != IF_TYPE_ETHERNET_CSMACD && nic.Type != IF_TYPE_IEEE80211) ||
        nic.TunnelType != TUNNEL_TYPE_NONE || nic.OperStatus != IfOperStatusUp || nic.PhysicalAddressLength != 6)
        return false;
    auto flags = nic.InterfaceAndOperStatusFlags;
    if (!flags.HardwareInterface || !flags.ConnectorPresent || flags.FilterInterface) return false;
    SOCKADDR_INET zero{};
    zero.si_family = family;
    if (!sameIp(route.NextHop, zero) || sameIp(socket.peer, zero) || sameIp(socket.local, socket.peer)) return false;
    auto a = bytes(socket.local), b = bytes(socket.peer);
    if (family == AF_INET ? (!b[0] || b[0] == 127 || b[0] >= 224) :
        (b[0] == 255 || IN6_IS_ADDR_LOOPBACK(&socket.peer.Ipv6.sin6_addr) ||
         IN6_IS_ADDR_V4MAPPED(&socket.peer.Ipv6.sin6_addr))) return false;
    if (!prefix || prefix >= (family == AF_INET ? 32 : 128)) return false;
    if (std::memcmp(a, b, prefix / 8)) return false;
    return !(prefix % 8) || !((a[prefix / 8] ^ b[prefix / 8]) >> (8 - prefix % 8));
}

std::wstring neighborAddress(const SocketAddresses& socket, const MIB_IF_ROW2& nic, const MIB_IPNET_ROW2& peer) {
    if (peer.InterfaceIndex != nic.InterfaceIndex || !sameIp(peer.Address, socket.peer) ||
        peer.State != NlnsReachable || peer.IsRouter || peer.IsUnreachable || peer.PhysicalAddressLength != 6 ||
        !std::memcmp(peer.PhysicalAddress, nic.PhysicalAddress, 6)) return {};
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring value;
    for (int i = 0; i < 6; ++i) {
        value += digits[peer.PhysicalAddress[i] >> 4];
        value += digits[peer.PhysicalAddress[i] & 15];
    }
    return normalizeHardware(value);
}

// Inspect the local interface list only. Reject another local address or any configured gateway.
static BYTE localPrefix(const SocketAddresses& socket, NET_LUID luid) {
    ULONG size = 15000;
    constexpr ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                            GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
    std::vector<BYTE> buffer(size);
    auto head = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    ULONG status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, head, &size);
    if (status == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        head = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        status = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, head, &size);
    }
    if (status != NO_ERROR) return 0;
    auto ip = [](const SOCKET_ADDRESS& item) {
        SOCKADDR_INET result{};
        if (item.lpSockaddr && item.iSockaddrLength > 0 && size_t(item.iSockaddrLength) <= sizeof(result))
            std::memcpy(&result, item.lpSockaddr, item.iSockaddrLength);
        return result;
    };
    BYTE prefix{};
    for (auto adapter = head; adapter; adapter = adapter->Next) {
        for (auto gateway = adapter->FirstGatewayAddress; gateway; gateway = gateway->Next)
            if (sameIp(socket.peer, ip(gateway->Address))) return 0;
        for (auto address = adapter->FirstUnicastAddress; address; address = address->Next) {
            auto local = ip(address->Address);
            if (sameIp(socket.peer, local)) return 0;
            if (!sameIp(socket.local, local)) continue;
            if (prefix || adapter->Luid.Value != luid.Value || address->DadState != IpDadStatePreferred) return 0;
            prefix = address->OnLinkPrefixLength;
        }
    }
    return prefix;
}

std::wstring directHardware(const SocketAddresses& socket) {
    auto destination = socket.peer;
    MIB_IF_ROW2 nic{};
    if (GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination), &nic.InterfaceIndex) ||
        GetIfEntry2(&nic)) return {};
    MIB_IPFORWARD_ROW2 route{};
    SOCKADDR_INET source{};
    if (GetBestRoute2(&nic.InterfaceLuid, 0, &socket.local, &socket.peer, 0, &route, &source) ||
        !sameIp(source, socket.local) || !directLink(socket, localPrefix(socket, nic.InterfaceLuid), nic, route)) return {};
    // Never resolve neighbors or walk their table. Read only the connected peer's existing entry.
    MIB_IPNET_ROW2 peer{};
    peer.Address = socket.peer;
    peer.InterfaceLuid = nic.InterfaceLuid;
    if (GetIpNetEntry2(&peer)) return {};
    return neighborAddress(socket, nic, peer);
}

// Use the actual TCP endpoints. This detects changes, not an authenticated
// remote identity. A name, a discovery result or a wake address is insufficient.
std::wstring passwordRoute(const SocketAddresses& socket) {
    auto destination = socket.peer;
    MIB_IF_ROW2 nic{};
    MIB_IPFORWARD_ROW2 route{};
    SOCKADDR_INET source{};
    if (GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination), &nic.InterfaceIndex) ||
        GetIfEntry2(&nic) ||
        GetBestRoute2(&nic.InterfaceLuid, 0, &socket.local, &socket.peer, 0, &route, &source) ||
        !sameIp(socket.local, source)) return {};
    wchar_t adapter[40]{}, network[40]{}, local[80]{}, peer[80]{};
    auto numeric = [](const SOCKADDR_INET& ip, wchar_t (&out)[80]) {
        int len = ip.si_family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
        return !GetNameInfoW(reinterpret_cast<const sockaddr*>(&ip), len, out, 80, nullptr, 0, NI_NUMERICHOST);
    };
    if (!StringFromGUID2(nic.InterfaceGuid, adapter, 40) || !StringFromGUID2(nic.NetworkGuid, network, 40) ||
        !numeric(socket.local, local) || !numeric(socket.peer, peer)) return {};
    auto path = std::wstring(adapter) + network + L"/" + local + L"/" + peer;
    if (!route.Loopback && (nic.Type == IF_TYPE_ETHERNET_CSMACD || nic.Type == IF_TYPE_IEEE80211) &&
        directLink(socket, localPrefix(socket, nic.InterfaceLuid), nic, route)) {
        auto hardware = directHardware(socket);
        if (hardware.empty()) return {};
        path += L"/" + hardware;
    }
    // Do not persist the observed hardware address or interface identifiers.
    BYTE digest[32]{};
    DWORD bytes = sizeof(digest);
    if (!CryptHashCertificate2(L"SHA256", 0, nullptr, reinterpret_cast<const BYTE*>(path.data()),
                               DWORD(path.size() * sizeof(wchar_t)), digest, &bytes)) return {};
    std::wstring fingerprint;
    constexpr wchar_t hex[] = L"0123456789abcdef";
    for (auto byte : digest) {
        fingerprint += hex[byte >> 4];
        fingerprint += hex[byte & 15];
    }
    return fingerprint;
}

} // namespace fit
