#include "canvas.hpp"

#include <wincodec.h>

namespace fit {

static void require(HRESULT result) {
    if (FAILED(result)) throw result;
}

Canvas::Canvas() {
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
    require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                reinterpret_cast<IUnknown**>(fonts.GetAddressOf())));
}

void Canvas::forgetDesktop() {
    bitmap.Reset();
    dimensions = {};
}

void Canvas::reset() {
    bitmap.Reset();
    appIcon.Reset();
    for (auto& image : homeImages) image.Reset();
    brush.Reset();
    target.Reset();
    screen.Reset();
}

void Canvas::preparePrint(HDC dc, const RECT& area) {
    // RDP may omit a window's GPU surface from PrintWindow. Render the same
    // scene to the supplied device context without reading the desktop.
    reset();
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    ComPtr<ID2D1DCRenderTarget> print;
    require(factory->CreateDCRenderTarget(&props, print.GetAddressOf()));
    require(print->BindDC(dc, &area));
    target = print;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    require(target->CreateSolidColorBrush(D2D1::ColorF(0u), brush.GetAddressOf()));
}

void Canvas::prepare(HWND window, unsigned w, unsigned h) {
    auto size = D2D1::SizeU(w, h);
    if (screen) {
        auto old = target->GetPixelSize();
        if (size.width != old.width || size.height != old.height)
            require(screen->Resize(size));
        return;
    }
    auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_HARDWARE);
    properties.dpiX = properties.dpiY = 96;
    auto windowProperties = D2D1::HwndRenderTargetProperties(window, size,
                                                             D2D1_PRESENT_OPTIONS_IMMEDIATELY);
    accelerated = SUCCEEDED(factory->CreateHwndRenderTarget(properties, windowProperties,
                                                           screen.GetAddressOf()));
    if (!accelerated) {
        properties.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        require(factory->CreateHwndRenderTarget(properties, windowProperties, screen.GetAddressOf()));
    }
    target = screen;
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    require(target->CreateSolidColorBrush(D2D1::ColorF(0u), brush.GetAddressOf()));
}

bool Canvas::upload(Frames& frames, Viewport& view, uint32_t& generation) {
    bool updated = false;
    generation = frames.readDisplay([&](int w, int h, const uint32_t* pixels, const auto& dirty, DisplayKey display) {
        updated = !dirty.empty();
        view.present(w, h, display);
        if (dimensions != Point{w, h}) {
            dimensions = {w, h};
            bitmap.Reset();
        }
        if (!bitmap) {
            auto props = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
            require(target->CreateBitmap(D2D1::SizeU(w, h), pixels, w * 4, props, bitmap.GetAddressOf()));
            return;
        }
        for (auto& r : dirty) {
            auto area = D2D1::RectU(r.x, r.y, r.x + r.width, r.y + r.height);
            require(bitmap->CopyFromMemory(&area, pixels + r.y * w + r.x, w * 4));
        }
    }, screen ? Frames::Present : Frames::Snapshot);
    return updated;
}

void Canvas::begin(Color bg) {
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(D2D1::ColorF(bg));
}

void Canvas::drawDesktop(const Viewport& view, int top) {
    if (!bitmap) return;
    auto image = view.bounds();
    auto size = target->GetSize();
    target->PushAxisAlignedClip(D2D1::RectF(0, float(top), size.width, size.height),
                                D2D1_ANTIALIAS_MODE_ALIASED);
    auto filter = view.scale() == 1.0 ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                                      : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
    target->DrawBitmap(bitmap.Get(), box(float(image.x), float(top + image.y),
                                        float(image.width), float(image.height)), 1, filter);
    target->PopAxisAlignedClip();
}

void Canvas::drawAppIcon(Rect bounds) {
    if (!appIcon) {
        // Reuse the high-resolution icon embedded in the executable, once per render target.
        ComPtr<IWICImagingFactory> wic;
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
        auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                                  IMAGE_ICON, 128, 128, 0));
        if (!icon) throw E_FAIL;
        ComPtr<IWICBitmap> source;
        auto status = wic->CreateBitmapFromHICON(icon, &source);
        DestroyIcon(icon);
        require(status);
        ComPtr<IWICBitmapSource> pixels;
        require(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, source.Get(), &pixels));
        require(target->CreateBitmapFromWicBitmap(pixels.Get(), appIcon.GetAddressOf()));
    }
    target->DrawBitmap(appIcon.Get(), bounds);
}

void Canvas::drawHomeImage(HomeImage image, Rect bounds) {
    auto& bitmap = homeImages[int(image)];
    if (!bitmap) {
        auto module = GetModuleHandleW(nullptr);
        auto resource = FindResourceW(module, MAKEINTRESOURCEW(61 + int(image)), RT_RCDATA);
        auto data = resource ? LockResource(LoadResource(module, resource)) : nullptr;
        if (!data) return;
        ComPtr<IWICImagingFactory> wic;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapSource> pixels;
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
        require(wic->CreateStream(&stream));
        require(stream->InitializeFromMemory(static_cast<BYTE*>(data), SizeofResource(module, resource)));
        require(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder));
        require(decoder->GetFrame(0, &frame));
        require(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, frame.Get(), &pixels));
        require(target->CreateBitmapFromWicBitmap(pixels.Get(), bitmap.GetAddressOf()));
    }
    target->DrawBitmap(bitmap.Get(), bounds);
}

void Canvas::ui(float scale, int offset) {
    target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(0, offset));
}

HRESULT Canvas::finish() { return target->EndDraw(); }

ID2D1SolidColorBrush* Canvas::ink(Color c) {
    brush->SetColor(D2D1::ColorF(c));
    return brush.Get();
}

void Canvas::fill(Rect r, Color c, float radius) {
    if (radius) target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(c));
    else target->FillRectangle(r, ink(c));
}

void Canvas::dim(Rect r, Color color) {
    auto* paint = ink(color);
    paint->SetOpacity(0.45f);
    target->FillRectangle(r, paint);
    paint->SetOpacity(1);
}

void Canvas::symbol(wchar_t glyph, Rect r, int size, Color color, float amount, float degrees) {
    auto& fmt = symbols[size];
    if (!fmt) {
        require(fonts->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, float(size), L"en-US",
                 fmt.GetAddressOf()));
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    icon(r, amount, degrees, [&] {
        target->DrawText(&glyph, 1, fmt.Get(), r, ink(color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    });
}

void Canvas::outline(Rect r, Color c, float radius, float stroke) {
    target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(c), stroke);
}

void Canvas::line(float x, float y, float x2, float y2, Color c, float stroke) {
    target->DrawLine({x, y}, {x2, y2}, ink(c), stroke);
}

void Canvas::dot(float x, float y, float radius, Color c) {
    target->FillEllipse(D2D1::Ellipse({x, y}, radius, radius), ink(c));
}

IDWriteTextFormat* Canvas::textFormat(std::wstring_view text, int size, bool bold) {
    bool cjk = std::any_of(text.begin(), text.end(), [](wchar_t ch) { return ch >= 0x3000; });
    auto& fmt = formats[(bold ? -size : size) + (cjk ? 100 : 0)];
    if (!fmt) {
        require(fonts->CreateTextFormat(cjk ? L"Microsoft YaHei UI" : L"Segoe UI", nullptr,
                 bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, float(size), L"zh-CN",
                 fmt.GetAddressOf()));
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        ComPtr<IDWriteInlineObject> ellipsis;
        require(fonts->CreateEllipsisTrimmingSign(fmt.Get(), ellipsis.GetAddressOf()));
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        require(fmt->SetTrimming(&trimming, ellipsis.Get()));
    }
    return fmt.Get();
}

float Canvas::textWidth(std::wstring_view text, int size, bool bold) {
    ComPtr<IDWriteTextLayout> layout;
    require(fonts->CreateTextLayout(text.data(), UINT32(text.size()), textFormat(text, size, bold),
                                    4096, 80, layout.GetAddressOf()));
    DWRITE_TEXT_METRICS metrics{};
    require(layout->GetMetrics(&metrics));
    return std::ceil(metrics.width);
}

void Canvas::paragraph(std::wstring_view text, Rect r, int size, Color color, bool bold, DWRITE_TEXT_ALIGNMENT align) {
    ComPtr<IDWriteTextLayout> layout;
    require(fonts->CreateTextLayout(text.data(), UINT32(text.size()), textFormat(text, size, bold),
                                    r.right - r.left, r.bottom - r.top, layout.GetAddressOf()));
    require(layout->SetTextAlignment(align));
    require(layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP));
    target->DrawTextLayout({r.left, r.top}, layout.Get(), ink(color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Canvas::label(std::wstring_view text, Rect r, int size, Color c, bool bold,
                   DWRITE_TEXT_ALIGNMENT align) {
    auto fmt = textFormat(text, size, bold);
    fmt->SetTextAlignment(align);
    target->DrawText(text.data(), UINT32(text.size()), fmt, r, ink(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

} // namespace fit
