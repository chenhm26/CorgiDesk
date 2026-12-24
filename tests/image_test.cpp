#include "native_image.hpp"
#include "session.hpp"
#include <iostream>

static void testCursor() {
    fit::CursorImage image{{16, 24}, {3, 4}, std::vector<uint8_t>(16 * 24 * 4, 255)};
    struct Expected { float scale; int width, height; DWORD x, y; };
    for (auto item : {Expected{1.f, 16, 24, 3, 4}, Expected{1.25f, 20, 30, 4, 5},
                      Expected{1.5f, 24, 36, 5, 6}, Expected{2.f, 32, 48, 6, 8}}) {
        auto cursor = fit::makeCursor(image, item.scale);
        if (!cursor) throw fit::ClipCode::Failed;
        ICONINFO icon{};
        BITMAP bitmap{};
        bool valid = GetIconInfo(cursor, &icon) && !icon.fIcon &&
                     icon.xHotspot == item.x && icon.yHotspot == item.y &&
                     GetObjectW(icon.hbmColor, sizeof(bitmap), &bitmap) &&
                     bitmap.bmWidth == item.width && bitmap.bmHeight == item.height;
        if (icon.hbmColor) DeleteObject(icon.hbmColor);
        if (icon.hbmMask) DeleteObject(icon.hbmMask);
        DestroyIcon(cursor);
        if (!valid) throw fit::ClipCode::Invalid;
    }
    image.rgba.pop_back();
    if (fit::makeCursor(image, 2.f) || fit::makeCursor({}, 1.f)) throw fit::ClipCode::Invalid;
}

// Exercise the Windows codecs with memory-only data. Leave the system clipboard alone.
int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int result = 1;
    try {
        testCursor();
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), 4, -4, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* data{};
        auto bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!bitmap) throw fit::ClipCode::Failed;
        auto pixels = static_cast<uint32_t*>(data);
        pixels[0] = 0x1133aa;
        pixels[15] = 0xab5713;
        auto png = fit::encodeBitmap(bitmap);
        DeleteObject(bitmap);
        if (!png.starts_with("\x89PNG")) throw fit::ClipCode::Invalid;
        auto mem = fit::decodeBitmap(png);
        auto header = static_cast<BITMAPINFOHEADER*>(GlobalLock(mem));
        pixels = reinterpret_cast<uint32_t*>(header + 1);
        if (header->biWidth != 4 || header->biHeight != -4 || (pixels[0] & 0xffffff) != 0x1133aa ||
            (pixels[15] & 0xffffff) != 0xab5713) throw fit::ClipCode::Invalid;
        GlobalUnlock(mem);
        GlobalFree(mem);
        png.resize(18);
        try {
            GlobalFree(fit::decodeBitmap(png));
        } catch (fit::ClipCode error) {
            if (error == fit::ClipCode::Invalid) result = 0;
        }
    } catch (fit::ClipCode error) {
        std::cerr << "Image conversion failed " << int(error) << '\n';
    }
    CoUninitialize();
    return result;
}
