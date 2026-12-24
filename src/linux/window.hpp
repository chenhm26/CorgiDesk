#pragma once

#include "screen.hpp"
#include "history.hpp"
#include <QStackedWidget>
#include <QTimer>
#include <QLabel>
#include <QPushButton>
#include <QCheckBox>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QMimeData>
#include <QSettings>

namespace fit {

class Window : public QStackedWidget {
    Q_OBJECT
public:
    Window();
    ~Window() override;

protected:
    void changeEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QString text(const char* zh, const char* en) const;
    void buildLogin();
    void buildViewer();
    void appearance();
    void updateLabels();
    void profileDescription();
    void passwordToggle();
    void begin();
    void incoming();
    void disconnectMac(const QString& message = {});
    void notice(const QString& message);
    QString failure(Failure type) const;
    void setBusy(bool busy);
    void macMenu();
    void shortcut(int key);
    void stats();
    void zoomStatus();
    void about();
    void recent(HistoryAction);
    void tip(const QString& message);
    void setupClipboard();
    void sharingChanged();
    void clipMenu();
    void cancelClipboard();
    void pull(bool image = false);
    void push(bool paste = false, bool image = false);
    void clipboardResult(ClipResult result);
    void translate(QAbstractButton* widget, const char* zh, const char* en);
    QLabel* label(const char* zh, const char* en, const char* name = "");

    QSettings settings;
    bool english{}, dark{}, wasMaximized{};
    std::vector<std::function<void()>> labels;
    QWidget *login{}, *options{}, *desktop{};
    QLineEdit *host{}, *user{}, *password{};
    QPushButton *connectButton{}, *language{}, *theme{}, *reveal{}, *profile[3]{};
    QCheckBox *mapCtrl{}, *readOnly{}, *share{}, *saveHost{}, *saveUser{};
    QPushButton *recentButton{}, *clipButton{};
    GCancellable* keyring{};
    QMenu* clipboardMenu{};
    QLabel* toast{};
    enum class Pending { Idle, Copy, Pull, Send, Paste, Image };
    Pending pending{};
    bool sharing{}, clipboardChanged{};
    QPointer<const QMimeData> localOwner;
    void watchClipboard();
    QTimer timeout, delayedCopy, toastTimer;
    QLabel *description{}, *status{};
    Screen* screen{};
    QLabel *address{}, *metrics{}, *percent{};
    QPushButton *adapt{}, *one{}, *locked{}, *full{}, *viewerTheme{};
    QMenu* mac{};
    QTimer timer;
    uint64_t lastFrames{}, lastBytes{};
    std::unique_ptr<Session> session;
};

} // namespace fit
