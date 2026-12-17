#include "native_image.hpp"
#include <iostream>

// Exercise the Windows codecs with memory-only data. Leave the system clipboard alone.
int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int result = 1;
    try {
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
