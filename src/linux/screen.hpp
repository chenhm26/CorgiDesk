#pragma once

#include "session.hpp"
#include <QWidget>
#include <QUrl>
#include <QSet>

namespace fit {

class Screen : public QWidget {
    Q_OBJECT
public:
    explicit Screen(QWidget* parent);
    void attach(Session* session, bool mapControl, bool readOnly);
    void receive();
    void release();
    // Keep the first 16 positions stable for existing Linux preferences.
    enum BindingIndex {
        FetchText, SendText, Fit, Original, ReadOnly, FullScreen, SwitchApps, Spotlight, ForceQuit,
        MacF8, MacF9, MacF10, MacF11, MenuBar, PrevSpace, NextSpace, ExitFull, ZoomIn, ZoomOut,
        Pan, NewTab, NextTab, PreviousTab, CloseTab, Copy, Paste, BindingCount
    };
    static constexpr int mouseBase = 0x01001000;
    static int pointerKey(Qt::MouseButton button, Qt::KeyboardModifiers mods);
    static int wheelKey(int delta, Qt::KeyboardModifiers mods);
    static QString keyName(int key);
    void allowClipboard(bool enable) { canShare = enable; }
    void paste();
    void enableFiles(bool enabled) { setAcceptDrops(enabled); }
    QList<int> keys{Qt::Key_F6, Qt::Key_F7, Qt::Key_F8, Qt::Key_F9, Qt::Key_F10, Qt::Key_F11};
    bool localInput = true, crossKeys = true;
    bool pasteSymbols{};
    bool reverseScroll{}, reverseTouch{};
    bool spaces{}, forceQuitViaMenu{};
    int scrollSpeed = 100, touchSpeed = 100;
    void mapControl(bool enabled) { release(); mapCtrl = enabled; }
    void viewOnly(bool enabled);
    void fit();
    void original();
    void zoom(double ratio);
    int percent() const;
    bool automatic() const { return viewport.fit(); }

Q_SIGNALS:
    void shortcut(int key);
    void tabAction(int action);
    void scaleChanged();
    void copyRequested();
    void pasteRequested();
    void cancelPaste();
    void dropped(QList<QUrl> urls, Point at, Point frame);
    void committed(QString input);

protected:
    bool event(QEvent*) override;
    bool focusNextPrevChild(bool) override { return false; }
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void inputMethodEvent(QInputMethodEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;

private:
    static int mouseCode(Qt::MouseButton button);
    void mouse(QMouseEvent*, bool down, int count);
    void key(QKeyEvent*, bool down);
    bool runKey(int key, bool repeat, Point at, double steps = 1.);
    int panTrigger{};
    QSet<int> consumed;
    Qt::MouseButtons consumedButtons;
    void resizeViewport();
    Point pixel(QPointF position) const;

    Session* client{};
    Viewport viewport;
    QImage image;
    uint32_t imageGeneration{};
    bool mapCtrl{}, locked{}, panning{}, canShare{}, leftCtrl{}, copying{}, pasting{};
    int mask{}, clicks{}, horizontal{}, vertical{};
    Point last{};
    double density{};
};

} // namespace fit
