#include "screen.hpp"
#include <QKeyEvent>
#include <QPainter>
#include <QMimeData>
#include "mac_keys.hpp"

namespace fit {
namespace {
uint32_t symbol(const QKeyEvent& event, bool mapCtrl) {
    const auto native = event.nativeVirtualKey();
    int key = event.key();
    if (key == Qt::Key_Control)
        return native == 0xffe4 ? 0xffe4 : (mapCtrl ? 0xffeb : 0xffe3);
    if (key == Qt::Key_Meta || key == Qt::Key_Super_L || key == Qt::Key_Super_R)
        return native == 0xffec ? 0xffec : 0xffeb;
    // Both Qt Linux backends provide XKB keysyms. Also handle synthetic keys.
    if (native && native != 0xffffff) return native;
    if (key >= Qt::Key_F1 && key <= Qt::Key_F35) return 0xffbe + key - Qt::Key_F1;
    switch (key) {
    case Qt::Key_Shift: return 0xffe1;
    case Qt::Key_Alt: return 0xffe9;
    case Qt::Key_Escape: return 0xff1b;
    case Qt::Key_Return: return 0xff0d;
    case Qt::Key_Enter: return 0xff8d;
    case Qt::Key_Backspace: return 0xff08;
    case Qt::Key_Delete: return 0xffff;
    case Qt::Key_Tab: case Qt::Key_Backtab: return 0xff09;
    case Qt::Key_Left: return 0xff51;
    case Qt::Key_Up: return 0xff52;
    case Qt::Key_Right: return 0xff53;
    case Qt::Key_Down: return 0xff54;
    }
    if (key >= Qt::Key_A && key <= Qt::Key_Z && !(event.modifiers() & Qt::ShiftModifier))
        return key + 32;
    if (key >= 32 && key <= 255) return key;
    const auto text = event.text().toUcs4();
    return text.size() == 1 && text[0] >= 32 ? 0x01000000u | text[0] : 0;
}
} // namespace

Screen::Screen(QWidget* parent) : QWidget(parent) {
    setObjectName("screen");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_InputMethodEnabled);
}

void Screen::attach(Session* session, bool mapControl, bool readOnly) {
    release();
    client = session;
    forceQuitViaMenu = false;
    mapCtrl = mapControl;
    locked = readOnly;
    image = {};
    imageGeneration = 0;
    viewport = {};
    resizeViewport();
    unsetCursor();
}

void Screen::receive() {
    if (!client) return;
    if (auto cursor = client->takeCursor()) {
        if (cursor->rgba.empty()) unsetCursor();
        else {
            QImage rgba(cursor->rgba.data(), cursor->size.x, cursor->size.y, QImage::Format_RGBA8888);
            setCursor(QCursor(QPixmap::fromImage(rgba), cursor->hotspot.x, cursor->hotspot.y));
        }
    }
    bool resized = false;
    imageGeneration = client->frames.readDisplay([&](int w, int h, const uint32_t* data, const Patches& patches, DisplayKey display) {
        viewport.present(w, h, display);
        if (image.size() != QSize(w, h)) {
            image = QImage(w, h, QImage::Format_RGB32);
            if (image.isNull()) throw std::bad_alloc();
            resized = true;
        }
        for (auto r : patches) {
            for (int y = r.y; y < r.y + r.height; ++y) {
                auto dest = reinterpret_cast<uint32_t*>(image.scanLine(y)) + r.x;
                auto src = data + y * w + r.x;
                for (int i = 0; i < r.width; ++i) dest[i] = src[i] | 0xff000000u;
            }
        }
    });
    if (resized) Q_EMIT scaleChanged();
    update();
}

void Screen::paintEvent(QPaintEvent*) {
    if (density != devicePixelRatioF()) resizeViewport();
    QPainter painter(this);
    painter.fillRect(rect(), QColor("#101725"));
    if (image.isNull()) return;
    const auto b = viewport.bounds();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, viewport.scale() != 1.0);
    painter.scale(1.0 / density, 1.0 / density);
    painter.drawImage(QRect(b.x, b.y, b.width, b.height), image);
    client->presented(imageGeneration);
}

Point Screen::pixel(QPointF p) const {
    return {int(std::floor(p.x() * density)), int(std::floor(p.y() * density))};
}

void Screen::resizeViewport() {
    density = devicePixelRatioF();
    viewport.resize(qRound(width() * density), qRound(height() * density));
    Q_EMIT scaleChanged();
}

void Screen::resizeEvent(QResizeEvent*) { resizeViewport(); }
void Screen::fit() { viewport.adapt(); update(); Q_EMIT scaleChanged(); }
void Screen::original() { viewport.original(); update(); Q_EMIT scaleChanged(); }
int Screen::percent() const { return qRound(viewport.scale() * 100); }

void Screen::zoom(double ratio) {
    viewport.zoom(viewport.scale() * ratio, pixel(QPointF(width() / 2., height() / 2.)));
    update();
    Q_EMIT scaleChanged();
}

void Screen::release() {
    mask = horizontal = vertical = 0;
    consumed.clear();
    consumedButtons = {};
    copying = pasting = leftCtrl = false;
    Q_EMIT cancelPaste();
    panning = false;
    panTrigger = 0;
    if (client) client->release();
}

void Screen::focusOutEvent(QFocusEvent*) { release(); }

void Screen::viewOnly(bool enabled) {
    if (enabled) release();
    locked = enabled;
    if (client) client->viewOnly(enabled);
}

void Screen::mouseMoveEvent(QMouseEvent* event) {
    const auto p = pixel(event->position());
    if (panning) {
        viewport.pan(p.x - last.x, p.y - last.y);
        last = p;
        update();
    } else if (auto remote = viewport.remote(p.x, p.y, mask != 0); remote && client && !locked)
        client->pointer(*remote, mask, true);
}

void Screen::mouse(QMouseEvent* event, bool down, int count) {
    if (!client) return;
    if (down) Q_EMIT cancelPaste();
    setFocus();
    const auto p = pixel(event->position());
    if (!down && panning && panTrigger == mouseCode(event->button())) {
        panning = false;
        panTrigger = 0;
    }
    if (!down && consumedButtons.testFlag(event->button())) {
        consumedButtons &= ~event->button();
        return;
    }
    if (down && !mask && runKey(pointerKey(event->button(), event->modifiers()), false, p)) {
        consumedButtons |= event->button();
        return;
    }
    auto remote = viewport.remote(p.x, p.y, mask != 0);
    if (locked || !remote || panning) return;
    if (spaces && (event->button() == Qt::BackButton || event->button() == Qt::ForwardButton)) {
        if (down) client->shortcut(event->button() == Qt::BackButton ? previousSpaceChord : nextSpaceChord);
        return;
    }
    int bit = event->button() == Qt::LeftButton ? 1 : event->button() == Qt::MiddleButton ? 2 :
              event->button() == Qt::RightButton ? 4 : 0;
    if (!bit || bool(mask & bit) == down) return;
    if (down) clicks = count;
    mask ^= bit;
    client->pointer(*remote, mask, false, clicks);
}

void Screen::mousePressEvent(QMouseEvent* e) { mouse(e, true, 1); }
void Screen::mouseDoubleClickEvent(QMouseEvent* e) { mouse(e, true, 2); }
void Screen::mouseReleaseEvent(QMouseEvent* e) { mouse(e, false, 0); }

void Screen::wheelEvent(QWheelEvent* event) {
    auto p = pixel(event->position());
    auto delta = event->angleDelta();
    if (delta.y() && runKey(wheelKey(delta.y(), event->modifiers()), false, p, std::abs(delta.y()) / 120.)) return;
    auto remote = viewport.remote(p.x, p.y);
    if (!client || locked || !remote) return;
    const bool touch = event->device()->type() == QInputDevice::DeviceType::TouchPad || !event->pixelDelta().isNull();
    const double factor = ((touch ? reverseTouch : reverseScroll) ? -1 : 1) * (touch ? touchSpeed : scrollSpeed) / 100.;
    delta *= factor;
    if (client->preciseScroll) {
        auto pixels = event->pixelDelta() * factor;
        if (pixels.isNull()) {
            horizontal += delta.x();
            vertical += delta.y();
            pixels = {horizontal / 3, vertical / 3};
            horizontal %= 3;
            vertical %= 3;
        }
        if (!pixels.isNull()) client->scroll(*remote, pixels.x(), pixels.y());
        return;
    }
    auto scroll = [&](int& pending, int amount, int positive, int negative) {
        pending += amount;
        while (std::abs(pending) >= 120) {
            client->pointer(*remote, mask | (pending > 0 ? positive : negative));
            client->pointer(*remote, mask);
            pending += pending > 0 ? -120 : 120;
        }
    };
    scroll(horizontal, delta.x(), 32, 64);
    scroll(vertical, delta.y(), 8, 16);
}

void Screen::inputMethodEvent(QInputMethodEvent* event) {
    if (!client || locked || !localInput || !hasFocus() || !window()->isActiveWindow()) return;
    const auto input = event->commitString();
    if (input.isEmpty()) return;
    Q_EMIT cancelPaste();
    if (pasteSymbols && std::ranges::any_of(input.toUcs4(), [](auto c) { return c > 0xffff; })) {
        Q_EMIT committed(input);
        return;
    }
    for (auto c : input.toUcs4()) client->character(c);
    event->accept();
}

void Screen::dragEnterEvent(QDragEnterEvent* e) {
    if (client && !locked && acceptDrops() && (e->possibleActions() & Qt::CopyAction) && e->mimeData()->hasUrls()) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
}

void Screen::dragMoveEvent(QDragMoveEvent* e) {
    auto p = pixel(e->position());
    if (!client || locked || !acceptDrops() || !viewport.remote(p.x, p.y)) return e->ignore();
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

void Screen::dropEvent(QDropEvent* e) {
    auto p = pixel(e->position());
    auto at = viewport.remote(p.x, p.y);
    if (!client || locked || !at || !acceptDrops() || !(e->possibleActions() & Qt::CopyAction)) return;
    e->setDropAction(Qt::CopyAction);
    e->accept();
    Q_EMIT dropped(e->mimeData()->urls(), *at, {image.width(), image.height()});
}

void Screen::paste() {
    if (!client || !canShare || locked || !hasFocus() || !window()->isActiveWindow()) return;
    if (!leftCtrl) client->key(-1, 0xffeb, true);
    client->key(-2, 'v', true);
    client->key(-2, 'v', false);
    if (!leftCtrl) client->key(-1, 0xffeb, false);
}

bool Screen::event(QEvent* e) {
    // Session bindings take precedence over the login page’s tab shortcuts.
    if (client && e->type() == QEvent::ShortcutOverride) {
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

bool Screen::runKey(int key, bool repeat, Point at, double steps) {
    if (!key || !client) return false;
    int action = keys.indexOf(key);
    if (action < 0 || (action < Fit && !canShare)) return false;
    if (action == ExitFull && !window()->isFullScreen()) return false;
    if (action == Copy || action == Paste) {
        // The native Ctrl+C/V path tracks left and right Ctrl individually.
        if (key == (Qt::CTRL | Qt::Key_C).toCombined() || key == (Qt::CTRL | Qt::Key_V).toCombined()) return false;
        if (repeat || !canShare || !crossKeys || !mapCtrl || locked || mask) return true;
        release();
        if (action == Paste) Q_EMIT pasteRequested();
        else {
            Q_EMIT copyRequested();
            client->key(-11, commandKey, true);
            client->key(-12, 'c', true);
            client->key(-12, 'c', false);
            client->key(-11, commandKey, false);
        }
        return true;
    }
    if (repeat) return true;
    if (action < SwitchApps) Q_EMIT shortcut(Qt::Key_F6 + action);
    else if (action < ExitFull) {
        if (!locked && !mask) {
            release();
            if (action == ForceQuit && forceQuitViaMenu) client->openAppleMenu();
            else client->shortcut(action - SwitchApps);
        }
    } else if (action == ExitFull) Q_EMIT shortcut(Qt::Key_Escape);
    else if (action == ZoomIn || action == ZoomOut) {
        viewport.zoom(viewport.scale() * std::pow(1.15, action == ZoomIn ? steps : -steps), at);
        update();
        Q_EMIT scaleChanged();
    } else if (action == Pan) {
        const auto bounds = viewport.bounds();
        if (mask || (bounds.width <= width() * density && bounds.height <= height() * density)) return false;
        panTrigger = int(QKeyCombination::fromCombined(key).key());
        panning = true;
        last = at;
    } else Q_EMIT tabAction(action);
    return true;
}

void Screen::key(QKeyEvent* event, bool down) {
    if (!client) return;
    const int k = event->key();
    if (!down && panning && k == panTrigger && !event->isAutoRepeat()) {
        panTrigger = 0;
        panning = false;
    }
    if (!down && consumed.contains(k)) {
        if (!event->isAutoRepeat()) consumed.remove(k);
        return;
    }
    const int binding = k == Qt::Key_Backtab ? (event->modifiers() | Qt::ShiftModifier).toInt() | int(Qt::Key_Tab) :
                                              event->keyCombination().toCombined();
    if (down && runKey(binding, event->isAutoRepeat(), pixel(mapFromGlobal(QCursor::pos())))) {
        consumed.insert(k);
        return;
    }
    if (locked || (!down && event->isAutoRepeat())) return;
    if (k == Qt::Key_Control && event->nativeVirtualKey() != 0xffe4)
        leftCtrl = down;
    const bool cross = canShare && crossKeys && mapCtrl && leftCtrl && event->modifiers() == Qt::ControlModifier;
    if (k == Qt::Key_V && (pasting || (cross && down && keys.value(Paste) == binding))) {
        pasting = down;
        if (down && !event->isAutoRepeat()) Q_EMIT pasteRequested();
        return;
    }
    if (down && !event->isAutoRepeat()) Q_EMIT cancelPaste();
    if (k == Qt::Key_C && down && !event->isAutoRepeat()) {
        copying = cross && keys.value(Copy) == binding;
        if (copying) Q_EMIT copyRequested();
    }
    auto code = symbol(*event, mapCtrl);
    int id = event->nativeScanCode() ? int(event->nativeScanCode()) : k;
    if (code || !down) client->key(id, code, down, event->isAutoRepeat());
}

void Screen::keyPressEvent(QKeyEvent* e) { key(e, true); }
void Screen::keyReleaseEvent(QKeyEvent* e) { key(e, false); }

} // namespace fit
