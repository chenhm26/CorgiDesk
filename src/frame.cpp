#include "window.hpp"

#include <windowsx.h>

namespace fit {
namespace {
bool isCaptionButton(int part) {
    return part == HTMINBUTTON || part == HTMAXBUTTON || part == HTCLOSE;
}
} // namespace

int Window::captionWidth() const {
    if (!viewing || width / scale >= wideBar) return 44;
    return width / scale >= mediumBar ? 40 : 34;
}

int Window::frameHit(POINT p) const {
    if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= height) return HTNOWHERE;
    if (p.y >= px(strip() + (viewing ? barHeight : headerHeight))) return HTCLIENT;
    if (viewing && !fullscreen && !IsZoomed(hwnd) && p.y < px(5)) {
        if (p.x < px(8)) return HTTOPLEFT;
        return p.x >= width - px(8) ? HTTOPRIGHT : HTTOP;
    }
    if (!strip() || p.y < px(strip())) {
        const int span = captionWidth();
        if (p.x >= width - px(span)) return HTCLOSE;
        if (viewing && p.x >= width - px(span * 2)) return HTMAXBUTTON;
        if (p.x >= width - px(span * (viewing ? 3 : 2))) return HTMINBUTTON;
    }
    if (hit({int(p.x), int(p.y)}) != Empty) return HTCLIENT;
    return HTCAPTION;
}

void Window::drawCaption() {
    const float span = float(captionWidth());
    const float h = strip() ? strip() : viewing ? barHeight : headerHeight;
    float right = width / scale;
    auto draw = [&](Id id, int part, wchar_t symbol) {
        right -= span;
        Color ink = ui.muted;
        bool hot = captionHot == part && (!captionDown || captionDown == part);
        if (hot) {
            Color bg = ui.hover;
            if (ui.highContrast) {
                bg = ui.primary;
                ink = ui.primaryInk;
            } else if (part == HTCLOSE) {
                bg = captionDown ? 0xAA1F32 : 0xCC2E41;
                ink = 0xFFFFFF;
            }
            canvas.fill(box(right, 0, span, h), bg);
        }
        canvas.symbol(symbol, box(right, 0, span, h), 11, ink,
                      iconAmount(id, hot, hot && captionDown == part), part == HTCLOSE ? 12 : 0);
    };
    draw(CloseIcon, HTCLOSE, L'\uE8BB');
    if (viewing) draw(MaximizeIcon, HTMAXBUTTON, IsZoomed(hwnd) ? L'\uE923' : L'\uE922');
    draw(MinimizeIcon, HTMINBUTTON, L'\uE921');
    if (strip()) canvas.line(right - 8, 12, right - 8, 32, ui.separator);
    else if (!viewing) canvas.line(right - 10, 25, right - 10, 47, ui.separator);
}

void Window::hoverCaption(int part) {
    if (part == captionHot) return;
    captionHot = part;
    showDetails = false;
    redraw();
}

std::optional<LRESULT> Window::frameMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCCALCSIZE: {
        // Keep Windows' native side and bottom sizing borders. At maximized size
        // the outer frame extends past the monitor work area on all four sides.
        auto rect = reinterpret_cast<RECT*>(lp);
        const RECT outer = *rect;
        DefWindowProcW(hwnd, msg, wp, lp);
        rect->top = outer.top + (IsZoomed(hwnd) ? rect->left - outer.left : 0);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        int part = frameHit(p);
        if (part != HTNOWHERE) return part;
        break;
    }
    case WM_NCMOUSEMOVE:
        if (int(wp) != captionHot) {
            hoverCaption(int(wp));
            TRACKMOUSEEVENT track{sizeof(track), TME_NONCLIENT | TME_LEAVE, hwnd, 600};
            if (viewing && wp == HTCAPTION) track.dwFlags |= TME_HOVER;
            TrackMouseEvent(&track);
        }
        break;
    case WM_NCMOUSEHOVER: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        if (viewing && !captionDown && p.y < px(strip() ? strip() : barHeight) && p.x < titleEnd * scale && frameHit(p) == HTCAPTION) {
            hoverCaption(HTCAPTION);
            showDetails = true;
            redraw();
        }
        break;
    }
    case WM_NCMOUSELEAVE:
        hoverCaption(HTNOWHERE);
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        showDetails = false;
        if (isCaptionButton(int(wp))) {
            captionDown = int(wp);
            hoverCaption(captionDown);
            SetCapture(hwnd);
            redraw();
            return 0;
        }
        if (viewing) resetInput();
        break; // Windows handles moving, double-click, snapping and sizing.
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (captionDown) {
            const int part = frameHit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            if (msg == WM_MOUSEMOVE) {
                hoverCaption(part);
            } else {
                const int down = captionDown;
                captionDown = 0;
                ReleaseCapture();
                hoverCaption(HTNOWHERE);
                if (down == part) {
                    const int command = part == HTCLOSE ? SC_CLOSE : part == HTMINBUTTON ? SC_MINIMIZE :
                                        IsZoomed(hwnd) ? SC_RESTORE : SC_MAXIMIZE;
                    SendMessageW(hwnd, WM_SYSCOMMAND, command, 0);
                }
            }
            return 0;
        }
        if (showDetails) hoverCaption(HTNOWHERE);
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        captionDown = 0;
        hoverCaption(HTNOWHERE);
        break;
    }
    return std::nullopt;
}

} // namespace fit
