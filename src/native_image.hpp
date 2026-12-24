#pragma once
#include "cliptext.hpp"
#include <cstdint>
namespace fit {
struct CursorImage;
HCURSOR makeCursor(const CursorImage& image, float dpiScale);
std::string encodeBitmap(HBITMAP source);
// The caller owns the movable CF_DIB until SetClipboardData succeeds.
HGLOBAL decodeBitmap(std::string& data);
} // namespace fit
