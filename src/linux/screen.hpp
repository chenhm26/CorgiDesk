#pragma once

#include "session.hpp"
#include <QWidget>

namespace fit {

class Screen : public QWidget {
    Q_OBJECT
public:
    explicit Screen(QWidget* parent);
    void attach(Session* session, bool mapControl, bool readOnly);
    void receive();
    void release();
    void allowClipboard(bool enable) { canShare = enable; }
    void paste();
    void viewOnly(bool enabled);
    void fit();
    void original();
    void zoom(double ratio);
    int percent() const;
    bool automatic() const { return viewport.fit(); }

Q_SIGNALS:
    void shortcut(int key);
    void scaleChanged();
    void copyRequested();
    void pasteRequested();
    void cancelPaste();

protected:
    bool focusNextPrevChild(bool) override { return false; }
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;

private:
    void mouse(QMouseEvent*, bool down, int count);
    void key(QKeyEvent*, bool down);
    void resizeViewport();
    Point pixel(QPointF position) const;

    Session* client{};
    Viewport viewport;
    QImage image;
    bool mapCtrl{}, locked{}, panning{}, canShare{}, leftCtrl{}, copying{}, pasting{};
    int mask{}, clicks{}, horizontal{}, vertical{};
    Point last{};
    double density{};
};

} // namespace fit
