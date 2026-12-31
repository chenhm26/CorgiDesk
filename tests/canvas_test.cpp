#include "canvas.hpp"

#include <iostream>
#include <stdexcept>

using namespace fit;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

namespace {

// Never use the desktop DC or the user's clipboard.
struct Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateBitmap(320, 120, 1, 32, nullptr);
    HGDIOBJ previous = SelectObject(dc, bitmap);

    ~Surface() {
        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }

    COLORREF pixel(int x, int y) const { return GetPixel(dc, x, y); }

    std::vector<uint32_t> pixels() const {
        std::vector<uint32_t> data(320 * 120);
        const LONG bytes = LONG(data.size() * sizeof(uint32_t));
        CHECK(GetBitmapBits(bitmap, bytes, data.data()) == bytes);
        return data;
    }
};

void draw(Canvas& canvas, const Viewport& view) {
    canvas.begin(0x000000);
    canvas.drawDesktop(view, 0);
    CHECK(SUCCEEDED(canvas.finish()));
}

void unchangedDesktopSurvivesRebinding() {
    Surface first, second;
    Canvas canvas;
    Viewport view;
    view.resize(32, 16);
    Frames frames;
    std::vector<uint32_t> pixels(32 * 16, 0x00ff00);
    CHECK(frames.publish(32, 16, pixels.data(), 32, {{0, 0, 32, 16}}, {1, 2}, 7));

    uint32_t generation{};
    canvas.preparePrint(first.dc, {0, 0, 32, 16});
    CHECK(canvas.upload(frames, view, generation));
    CHECK(generation == 7);
    draw(canvas, view);
    CHECK(first.pixel(8, 4) == RGB(0, 255, 0));

    // A different destination DC does not invalidate the desktop texture.
    canvas.preparePrint(second.dc, {0, 0, 32, 16});
    draw(canvas, view);
    CHECK(second.pixel(8, 4) == RGB(0, 255, 0));
    canvas.forgetDesktop();
    draw(canvas, view);
    CHECK(second.pixel(8, 4) == RGB(0, 0, 0));
}

void alternatingPaintsKeepBothDestinationsCurrent() {
    Surface output;
    HWND hwnd = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 32, 16, nullptr, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    CHECK(hwnd);
    Canvas screen, preview;
    screen.prepare(hwnd, 32, 16);
    Viewport view;
    view.resize(32, 16);
    Frames frames;
    std::vector<uint32_t> source(32 * 16);
    uint32_t generation{};
    auto present = [&] { CHECK(screen.upload(frames, view, generation, &preview)); };
    auto capture = [&] {
        preview.preparePrint(output.dc, {0, 0, 32, 16});
        preview.upload(frames, view, generation);
        draw(preview, view);
    };
    CHECK(frames.publish(32, 16, source.data(), 32, {}, {1, 1}, 1));
    capture();
    present(); // A capture must not acknowledge the first frame.
    source[3] = 0xff0000;
    CHECK(frames.publish(32, 16, source.data(), 32, {{3, 0, 1, 1}}, {1, 1}, 1));
    present();
    source[31] = 0x00ff00;
    CHECK(frames.publish(32, 16, source.data(), 32, {{31, 0, 1, 1}}, {1, 1}, 1));
    present();
    source.back() = 0x0000ff;
    CHECK(frames.publish(32, 16, source.data(), 32, {{31, 15, 1, 1}}, {1, 1}, 1));
    capture(); // Include both consumed changes and the one still pending.
    CHECK(output.pixel(3, 0) == RGB(255, 0, 0));
    CHECK(output.pixel(31, 0) == RGB(0, 255, 0));
    CHECK(output.pixel(31, 15) == RGB(0, 0, 255));
    present();

    std::fill(source.begin(), source.end(), 0xffff00);
    CHECK(frames.publish(32, 16, source.data(), 32, {}, {1, 2}, 2));
    present();
    capture();
    CHECK(generation == 2 && output.pixel(3, 0) == RGB(255, 255, 0));
    CHECK(frames.publish(16, 8, source.data(), 32, {}, {2, 1}, 3));
    present();
    std::fill(source.begin(), source.end(), 0x00ffff);
    CHECK(frames.publish(32, 16, source.data(), 32, {}, {3, 1}, 4));
    present();
    capture();
    CHECK(output.pixel(31, 15) == RGB(0, 255, 255));
    preview.reset();
    capture();
    CHECK(output.pixel(3, 0) == RGB(0, 255, 255));
    screen.reset();
    DestroyWindow(hwnd);
}

void reusedLabelsMatchFreshText() {
    Canvas reference, cached;
    Surface first, second;
    reference.preparePrint(first.dc, {0, 0, 320, 120});
    cached.preparePrint(second.dc, {0, 0, 320, 120});
    Frames frames;
    Viewport view;
    uint32_t generation{}, pixel{};
    CHECK(frames.publish(1, 1, &pixel, 1, {}));
    CHECK(cached.upload(frames, view, generation));
    for (int i = 0; i < 6; ++i) {
        auto paint = [&](Canvas& canvas) {
            canvas.begin(0xffffff);
            canvas.ui(i < 3 ? 1.f : 1.25f);
            canvas.label(L"Mac mini", box(5, 4, 140, 28), 14, i % 2 ? 0x202020 : 0x106090, false,
                         i % 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
            canvas.center(L"切换显示器", box(12, 35, i % 2 ? 160 : 52, 28), 15, 0x333333, true);
            canvas.symbol(0xe713, box(180 + i, 35, 30, 30), 16, 0x106090);
            CHECK(SUCCEEDED(canvas.finish()));
        };
        paint(reference);
        paint(cached);
        CHECK(first.pixels() == second.pixels());
        CHECK(reference.textWidth(L"Mac mini", 14) == cached.textWidth(L"Mac mini", 14));
    }
}

} // namespace

int main() {
    try {
        unchangedDesktopSurvivesRebinding();
        alternatingPaintsKeepBothDestinationsCurrent();
        reusedLabelsMatchFreshText();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (HRESULT hr) {
        std::cerr << "Direct2D failed: " << std::hex << hr << '\n';
        return 1;
    }
}
