#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace fit {

struct Point {
    int x{}, y{};
    bool operator==(const Point&) const = default;
};

struct Box {
    int x{}, y{}, width{}, height{};
    bool operator==(const Box&) const = default;
    bool contains(int px, int py) const {
        return px >= x && py >= y && px < x + width && py < y + height;
    }
};

// Zero revision means there is no reliable display identity. Within a layout
// screen 0 is the combined desktop and has its own independent view.
struct DisplayKey {
    uint64_t revision{};
    uint32_t screen{};
    bool operator==(const DisplayKey&) const = default;
};

// All coordinates are physical pixels in the desktop area, excluding the toolbar.
class Viewport {
public:
    Box bounds() const { return image; }
    bool fit() const { return automatic; }
    double scale() const { return factor; }

    void desktop(int width, int height) {
        remembered.clear();
        current = {};
        source = {width, height};
        adapt();
    }

    void present(int width, int height, DisplayKey next) {
        Point incoming{width, height};
        if (current == next && source == incoming) return;
        if (!next.revision || next.revision != current.revision) {
            remembered.clear();
        } else if (current.screen != next.screen && !automatic && ready()) {
            remembered.push_back({current.screen, source, center(), image, factor});
        }
        current = next;
        source = incoming;
        auto saved = std::ranges::find(remembered, next.screen, &View::screen);
        if (saved == remembered.end()) return adapt();
        auto previous = *saved;
        remembered.erase(saved);
        if (source != previous.source || !ready()) return adapt();
        image = previous.bounds;
        factor = previous.scale;
        automatic = false;
        auto middle = center();
        pan(middle.x - previous.center.x, middle.y - previous.center.y);
    }

    void resize(int width, int height) {
        auto old = center();
        window = {width, height};
        if (automatic) {
            adapt();
        } else {
            auto next = center();
            pan(next.x - old.x, next.y - old.y);
        }
    }

    void adapt() {
        automatic = true;
        image = {};
        factor = 1.0;
        if (!ready()) return;
        factor = std::min(double(window.x) / source.x, double(window.y) / source.y);
        sizeImage();
        align();
    }

    void original() {
        if (!ready()) return;
        automatic = false;
        factor = 1.0;
        sizeImage();
        image.x = (window.x - source.x) / 2;
        image.y = (window.y - source.y) / 2;
    }

    void zoom(double scale, Point anchor) {
        if (!ready()) return;
        automatic = false;
        const auto previous = image;
        factor = std::clamp(scale, 0.05, 4.0);
        sizeImage();
        image.x = anchor.x - int(std::lround(double(anchor.x - previous.x) * image.width / previous.width));
        image.y = anchor.y - int(std::lround(double(anchor.y - previous.y) * image.height / previous.height));
        align();
    }

    void pan(int dx, int dy) {
        if (automatic || !ready()) return;
        image.x += dx;
        image.y += dy;
        align();
    }

    std::optional<Point> remote(int x, int y, bool dragging = false) const {
        if (!ready() || (!dragging && !image.contains(x, y))) return {};
        // Map both endpoints exactly, including the last pixel of a scaled-down screen.
        auto map = [](int p, int displayed, int pixels) {
            if (displayed == 1) return pixels / 2;
            if (p >= displayed - 1) return pixels - 1;
            return int(double(std::max(p, 0)) * pixels / displayed);
        };
        return Point{map(x - image.x, image.width, source.x),
                     map(y - image.y, image.height, source.y)};
    }

    // Screen sharing supplies pixels, not the text caret. Keep the last click
    // anchored to the desktop through a local zoom, resize or pan.
    Point inputAnchor(std::optional<Point> click) const {
        if (!ready() || !click || click->x < 0 || click->x >= source.x ||
            click->y < 0 || click->y >= source.y) return center();
        Point p{image.x + int(double(click->x) * image.width / source.x),
                image.y + int(double(click->y) * image.height / source.y)};
        if (p.x < 0 || p.x >= window.x || p.y < 0 || p.y >= window.y) return center();
        return p;
    }

private:
    struct View {
        uint32_t screen;
        Point source, center;
        Box bounds;
        double scale;
    };
    DisplayKey current;
    std::vector<View> remembered;

    bool ready() const { return source.x > 0 && source.y > 0 && window.x > 0 && window.y > 0; }
    Point center() const { return {window.x / 2, window.y / 2}; }
    void sizeImage() {
        image.width = std::max(1, int(std::lround(source.x * factor)));
        image.height = std::max(1, int(std::lround(source.y * factor)));
    }
    void align() {
        auto constrain = [](int pos, int space) {
            return space >= 0 ? space / 2 : std::clamp(pos, space, 0);
        };
        image.x = constrain(image.x, window.x - image.width);
        image.y = constrain(image.y, window.y - image.height);
    }

    Point source, window;
    Box image;
    double factor = 1.0;
    bool automatic = true;
};

} // namespace fit
