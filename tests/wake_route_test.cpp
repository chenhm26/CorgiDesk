#include "wake_route.hpp"
#include <algorithm>
#include <iostream>

using namespace fit;

static int exercise(ADDRESS_FAMILY family) {
    SocketAddresses socket{};
    socket.local.si_family = socket.peer.si_family = family;
    if (family == AF_INET) {
        socket.local.Ipv4.sin_addr.S_un.S_addr = htonl(0xc000020a);
        socket.peer.Ipv4.sin_addr.S_un.S_addr = htonl(0xc0000214);
    } else {
        socket.local.Ipv6.sin6_addr.u.Byte[0] = socket.peer.Ipv6.sin6_addr.u.Byte[0] = 0xfd;
        socket.local.Ipv6.sin6_addr.u.Byte[15] = 10;
        socket.peer.Ipv6.sin6_addr.u.Byte[15] = 20;
    }
    MIB_IPFORWARD_ROW2 route{};
    MIB_IF_ROW2 nic{};
    MIB_IPNET_ROW2 peer{};
    auto bits = BYTE(family == AF_INET ? 24 : 64);
    route.DestinationPrefix.PrefixLength = bits;
    route.NextHop.si_family = family;
    nic.InterfaceIndex = route.InterfaceIndex = peer.InterfaceIndex = 8;
    nic.Type = IF_TYPE_ETHERNET_CSMACD;
    nic.TunnelType = TUNNEL_TYPE_NONE;
    nic.OperStatus = IfOperStatusUp;
    nic.InterfaceAndOperStatusFlags.HardwareInterface = true;
    nic.InterfaceAndOperStatusFlags.ConnectorPresent = true;
    nic.PhysicalAddressLength = peer.PhysicalAddressLength = 6;
    nic.PhysicalAddress[0] = 4;
    peer.PhysicalAddress[0] = 2;
    peer.PhysicalAddress[5] = 0xab;
    peer.Address = socket.peer;
    peer.State = NlnsReachable;
    auto allowed = [&] { return directLink(socket, bits, nic, route); };
    auto hardware = [&] { return neighborAddress(socket, nic, peer); };
    if (!allowed() || hardware() != L"02:00:00:00:00:AB") return 1;
    nic.Type = IF_TYPE_IEEE80211;
    if (!allowed()) return 2;
    nic.InterfaceAndOperStatusFlags.HardwareInterface = false;
    if (allowed()) return 3;
    nic.InterfaceAndOperStatusFlags.HardwareInterface = true;
    nic.Type = IF_TYPE_TUNNEL;
    if (allowed()) return 4;
    nic.Type = IF_TYPE_ETHERNET_CSMACD;
    route.NextHop = socket.local;
    if (allowed()) return 5;
    route.NextHop = {};
    route.NextHop.si_family = family;
    if (directLink(socket, 0, nic, route) ||
        directLink(socket, family == AF_INET ? 32 : 128, nic, route)) return 6;
    route.Loopback = true;
    if (allowed()) return 7;
    route.Loopback = false;
    ++route.InterfaceIndex;
    if (allowed()) return 8;
    --route.InterfaceIndex;
    auto other = socket;
    if (family == AF_INET) other.peer.Ipv4.sin_addr.S_un.S_addr = htonl(0xc0000321);
    else other.peer.Ipv6.sin6_addr.u.Byte[4] = 1;
    if (directLink(other, bits, nic, route) || !neighborAddress(other, nic, peer).empty()) return 9;
    peer.State = NlnsStale;
    if (!hardware().empty()) return 10;
    peer.State = NlnsReachable;
    peer.IsRouter = 1;
    if (!hardware().empty()) return 11;
    peer.IsRouter = 0;
    peer.IsUnreachable = 1;
    if (!hardware().empty()) return 12;
    peer.IsUnreachable = 0;
    peer.PhysicalAddressLength = 8;
    if (!hardware().empty()) return 13;
    peer.PhysicalAddressLength = 6;
    peer.PhysicalAddress[0] = 1;
    if (!hardware().empty()) return 14;
    std::copy_n(nic.PhysicalAddress, 6, peer.PhysicalAddress);
    if (!hardware().empty()) return 15;
    peer.PhysicalAddress[0] = 0;
    if (!hardware().empty()) return 16;
    peer.PhysicalAddress[0] = 2;
    ++peer.InterfaceIndex;
    if (!hardware().empty()) return 17;
    return 0;
}

int main() {
    if (int code = exercise(AF_INET)) return code;
    if (int code = exercise(AF_INET6)) return 20 + code;
    std::cout << "Only reachable neighbors of directly connected IPv4 and IPv6 peers qualify\n";
}
