#pragma once

#include "transport.hpp"
#include <iphlpapi.h>

namespace fit {

bool directLink(const SocketAddresses& socket, BYTE prefix, const MIB_IF_ROW2& nic, const MIB_IPFORWARD_ROW2& route);
std::wstring neighborAddress(const SocketAddresses& socket, const MIB_IF_ROW2& nic, const MIB_IPNET_ROW2& peer);
std::wstring directHardware(const SocketAddresses& socket);

} // namespace fit
