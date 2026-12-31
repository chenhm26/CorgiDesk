#pragma once

#include "frames.hpp"
#include "viewport.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fit {

using Microsoft::WRL::ComPtr;
using Color = uint32_t;
using Rect = D2D1_RECT_F;

inline Color blend(Color start, Color end, float fraction) {
    auto channel = [&](unsigned shift) {
        int a = (start >> shift) & 255, b = (end >> shift) & 255;
        return Color(std::lround(a + (b - a) * fraction)) << shift;
    };
    return channel(16) | channel(8) | channel(0);
}

inline Rect box(float x, float y, float w, float h) {
    return D2D1::RectF(x, y, x + w, y + h);
}

class Canvas {
public:
    Canvas();
    void prepare(HWND window, unsigned width, unsigned height);
    void preparePrint(HDC dc, const RECT& area);
    bool upload(Frames& frames, Viewport& view, uint32_t& generation, Canvas* preview = nullptr);
    void reset();
    void forgetDesktop();
    void begin(Color bg);
    void drawDesktop(const Viewport& view, int top);
    void drawAppIcon(Rect bounds);
    enum class HomeImage { Mini, Laptop, Setup };
    void drawHomeImage(HomeImage image, Rect bounds);
    void ui(float scale, int offset = 0);
    void pushClip(Rect r) { target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); }
    void popClip() { target->PopAxisAlignedClip(); }
    HRESULT finish();

    void fill(Rect r, Color color, float radius = 0);
    void dim(Rect r, Color color);
    // Transform just the painted icon. Text, hit targets and desktop coordinates stay fixed.
    template<class Draw>
    void icon(Rect bounds, float amount, float degrees, Draw draw) {
        if (!amount) return draw();
        D2D1::Matrix3x2F saved;
        target->GetTransform(&saved);
        auto center = D2D1::Point2F((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
        float factor = 1 + amount * 0.11f;
        target->SetTransform(D2D1::Matrix3x2F::Scale(factor, factor, center) *
                             D2D1::Matrix3x2F::Rotation(degrees * amount, center) *
                             D2D1::Matrix3x2F::Translation(0, -1.6f * amount) * saved);
        draw();
        target->SetTransform(saved);
    }
    void symbol(wchar_t glyph, Rect r, int size, Color color, float amount = 0, float degrees = 0);
    void outline(Rect r, Color color, float radius, float stroke = 1);
    void line(float x, float y, float x2, float y2, Color color, float stroke = 1);
    void dot(float x, float y, float radius, Color color);
    float textWidth(std::wstring_view text, int size, bool bold = false);
    void label(std::wstring_view text, Rect r, int size, Color color,
               bool bold = false, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void paragraph(std::wstring_view text, Rect r, int size, Color color, bool bold = false,
                   DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void center(std::wstring_view text, Rect r, int size, Color color, bool bold = false) {
        label(text, r, size, color, bold, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    Point desktopSize() const { return dimensions; }
    bool hardware() const { return accelerated; }

private:
    ID2D1SolidColorBrush* ink(Color color);
    IDWriteTextFormat* textFormat(std::wstring_view text, int size, bool bold);
    struct TextLayout {
        std::wstring text;
        IDWriteTextFormat* format;
        float width, height;
        DWRITE_TEXT_ALIGNMENT alignment;
        ComPtr<IDWriteTextLayout> layout;
    };
    ComPtr<IDWriteTextLayout> layout(std::wstring_view text, IDWriteTextFormat* format,
                                    float width, float height, DWRITE_TEXT_ALIGNMENT alignment);
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> fonts;
    ComPtr<ID2D1HwndRenderTarget> screen;
    ComPtr<ID2D1DCRenderTarget> print;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> bitmap;
    ComPtr<ID2D1Bitmap> appIcon;
    ComPtr<ID2D1Bitmap> homeImages[3];
    std::map<int, ComPtr<IDWriteTextFormat>> formats;
    std::map<int, ComPtr<IDWriteTextFormat>> symbols;
    std::vector<TextLayout> labels;
    // Screen paints can consume updates between two redirected paints.
    Patches missed;
    Point dimensions;
    bool accelerated{};
};

} // namespace fit
