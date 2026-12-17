#pragma once
#include "cliptext.hpp"
#include <cstdint>
namespace fit {
std::string encodeBitmap(HBITMAP source);
// The caller owns the movable CF_DIB until SetClipboardData succeeds.
HGLOBAL decodeBitmap(std::string& data);
} // namespace fit
