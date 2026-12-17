#include "native_image.hpp"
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
