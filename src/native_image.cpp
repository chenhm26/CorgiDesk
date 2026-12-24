#include "native_image.hpp"
#include "pointer_settings.hpp"
#include "session.hpp"
#include <wrl/client.h>
#include <wincodec.h>

namespace fit {
using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT status) {
    if (FAILED(status)) throw ClipCode::Invalid;
}

void dimensions(UINT w, UINT h) {
    if (!w || !h || w > 16384 || h > 16384 || uint64_t(w) * h > 16000000)
        throw ClipCode::TooLarge;
}

} // namespace

HCURSOR makeCursor(const CursorImage& image, float dpiScale) {
    if (image.size.x <= 0 || image.size.y <= 0 || image.size.x > 256 || image.size.y > 256 ||
        image.rgba.size() != size_t(image.size.x * image.size.y * 4)) return nullptr;
    auto [size, hotspot] = cursorMetrics(image.size, image.hotspot, dpiScale);
    auto [w, h] = size;
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = w;
    header.biHeight = -h;
    header.biPlanes = 1;
    header.biBitCount = 32;
    void* bits{};
    auto color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) return nullptr;
    auto dst = static_cast<uint8_t*>(bits);
    // Interpolate premultiplied colors to avoid dark borders on transparent edges.
    auto sample = [&](int x, int y, int channel) {
        auto src = image.rgba.data() + 4 * (y * image.size.x + x);
        return channel == 3 ? float(src[3]) : src[2 - channel] * src[3] / 255.f;
    };
    for (int y = 0; y < h; ++y) {
        float v = std::max(0.f, (y + .5f) * image.size.y / h - .5f);
        int y0 = int(v), y1 = std::min(y0 + 1, image.size.y - 1);
        for (int x = 0; x < w; ++x) {
            float u = std::max(0.f, (x + .5f) * image.size.x / w - .5f);
            int x0 = int(u), x1 = std::min(x0 + 1, image.size.x - 1);
            for (int c = 0; c < 4; ++c) {
                auto a = std::lerp(sample(x0, y0, c), sample(x1, y0, c), u - x0);
                auto b = std::lerp(sample(x0, y1, c), sample(x1, y1, c), u - x0);
                *dst++ = uint8_t(std::lround(std::lerp(a, b, v - y0)));
            }
        }
    }
    auto mask = CreateBitmap(w, h, 1, 1, nullptr);
    ICONINFO icon{FALSE, DWORD(hotspot.x), DWORD(hotspot.y), mask, color};
    auto result = mask ? CreateIconIndirect(&icon) : nullptr;
    DeleteObject(color);
    if (mask) DeleteObject(mask);
    return result;
}

std::string encodeBitmap(HBITMAP source) {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    ComPtr<IWICBitmap> bitmap;
    BITMAP info{};
    if (!GetObject(source, sizeof(info), &info)) throw ClipCode::Invalid;
    dimensions(info.bmWidth, info.bmHeight);
    check(factory->CreateBitmapFromHBITMAP(source, nullptr, WICBitmapIgnoreAlpha, &bitmap));
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr, TRUE, &stream));
    ComPtr<IWICBitmapEncoder> encoder;
    check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
    check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame, nullptr));
    check(frame->Initialize(nullptr));
    check(frame->WriteSource(bitmap.Get(), nullptr));
    check(frame->Commit());
    check(encoder->Commit());
    STATSTG stat{};
    check(stream->Stat(&stat, STATFLAG_NONAME));
    if (stat.cbSize.QuadPart > imageLimit) throw ClipCode::TooLarge;
    std::string png(stat.cbSize.LowPart, '\0');
    check(stream->Seek({}, STREAM_SEEK_SET, nullptr));
    ULONG n{};
    check(stream->Read(png.data(), ULONG(png.size()), &n));
    if (!n || n != png.size()) throw ClipCode::Invalid;
    return png;
}

HGLOBAL decodeBitmap(std::string& data) {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(data.data()), DWORD(data.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    auto format = data.starts_with("\x89PNG") ? GUID_ContainerFormatPng :
                  data.starts_with("\xff\xd8") ? GUID_ContainerFormatJpeg : GUID_ContainerFormatTiff;
    check(factory->CreateDecoder(format, &GUID_VendorMicrosoft, &decoder));
    check(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, &frame));
    UINT w{}, h{};
    check(frame->GetSize(&w, &h));
    dimensions(w, h);
    ComPtr<IWICBitmapSource> source;
    check(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGR, frame.Get(), &source));
    auto mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + w * h * 4);
    if (!mem) throw ClipCode::Busy;
    auto header = static_cast<BITMAPINFOHEADER*>(GlobalLock(mem));
    if (header) {
        header->biSize = sizeof(*header);
        header->biWidth = LONG(w);
        header->biHeight = -LONG(h);
        header->biPlanes = 1;
        header->biBitCount = 32;
        auto status = source->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(header + 1));
        GlobalUnlock(mem);
        if (SUCCEEDED(status)) return mem;
    }
    GlobalFree(mem);
    throw ClipCode::Failed;
}
} // namespace fit
