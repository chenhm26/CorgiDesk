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
#include <QBoxLayout>
#include <QComboBox>
#include <QDialog>
#include <QProgressBar>
#include "transfer_tasks.hpp"
#include <QTcpSocket>

namespace fit {

namespace update { struct AppImageUpdate; }

class Sessions;

struct LinuxWorkspace {
    QList<Sessions*> windows;
    std::vector<std::shared_ptr<TransferBatch>> batches;
    std::shared_ptr<update::AppImageUpdate> upgrade;
    bool english{};
};

class Window : public QStackedWidget {
    Q_OBJECT
public:
    explicit Window(std::shared_ptr<LinuxWorkspace> shared = std::make_shared<LinuxWorkspace>());
    ~Window() override;
    void foreground(bool active);
    void closeSession();

Q_SIGNALS:
    void newSession();
    void closeRequested();
    void closeCanceled();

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
    bool offerSession();
    void setupGuide();
    void awayCheck();
    void incoming();
    void disconnectMac(const QString& message = {});
    void notice(const QString& message);
    QString failure(Failure type) const;
    void setBusy(bool busy);
    void macMenu();
    void shortcut(int key);
    void sessionActions();
    void windowActions(QMenu* menu);
    void requestLock(bool disconnect);
    void endSession();
    void details();
    void sendText(QString input);
    void buildTransfers(QBoxLayout* page);
    bool filesAllowed() const;
    void chooseFiles(bool directory);
    void fileManager();
    bool clipboardFocused() const;
    void shareOptions();
    bool mayRevoke();
    std::wstring resolveName(const std::wstring&, std::set<std::wstring>&, const std::wstring& folder = {});
    void prepareFiles(const QList<QUrl>& urls, Point at = {}, Point frame = {});
    void reviewFiles(QString directory);
    void receiveFiles(const std::vector<std::string>& paths, bool clipboard);
    void requestFiles(bool clipboard);
    void fileResult(ClipResult result);
    void startFile();
    void retryFiles();
    void copyFinderPaths(bool retry);
    void stopFiles(ClipCode error, bool report = true);
    void updateProgress();
    void addTasks(QMenu* menu);
    void showTasks();
    void cancelItems(const TransferItems& items);
    QString fileError(ClipCode code) const;
    void fileMenu();
    void stats();
    void zoomStatus();
    void about();
    void recent(HistoryAction, Recent entry = {});
    void chooseDevice(QList<Recent> entries);
    void selectDevice(const Recent&);
    void resetLogin();
    void checkConnection();
    void connectionStage();
    void settingsMenu();
    void wakeDevice();
    void findNearby();
    void checkUpdates(bool automaticCheck = false);
    bool checking{};
    void configureKeys();
    void loadKeys();
    void keyDevice(const Recent& entry);
    bool pinnedKeys{};
    QList<int> deviceKeys;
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
    std::shared_ptr<GCancellable> loginCancel;
    std::shared_ptr<LoginSecret> rememberSecret;
    Recent identity;
    QCheckBox* savePassword{};
    QPushButton *check{}, *more{};
    QMenu* optionsMenu{};
    QPointer<QTcpSocket> probe;
    QTimer stages;
    std::array<bool, 4> away{};
    bool foregroundSession = true, closing{}, usingSaved{};
    QMenu* clipboardMenu{};
    QLabel* toast{};
    enum class Pending { Idle, Retry, FinderBefore, FinderAfter, Copy, Pull, Send, Paste, Image, AutoCopy, Drop, Directory, Save, Cache, File };
    Pending pending{};
    QByteArray copyBefore;
    uint32_t copyTarget{};
    bool copyRetried{};
    bool initialFiles{}, sharing{}, clipboardChanged{}, allowFiles{}, disconnectAfterLock{}, askLock{};
    unsigned lockTarget{};
    QTimer lockTimer;
    QComboBox* displayMode{};
    QCheckBox* automatic{};
    std::shared_ptr<LinuxWorkspace> workspace;
    TransferTarget liveTarget;
    QString deviceAlias;
    std::shared_ptr<ClipboardFiles> readyFiles;
    struct Transfer {
        std::shared_ptr<TransferBatch> batch = std::make_shared<TransferBatch>();
        TransferItems queue;
        size_t index{};
        std::shared_ptr<ClipboardFiles> cache;
        std::stop_source scan;
        FileMeter meter;
        bool running{}, toClipboard{}, stopOnInput{};
        QString destination;
    };
    std::shared_ptr<Transfer> transfer;
    QPointer<QDialog> review;
    QWidget* progressRow{};
    QLabel* progressName{};
    QProgressBar* progressBar{};
    QPushButton* cancelFile{};
    QTimer progressTimer;
    QPointer<const QMimeData> localOwner;
    void watchClipboard();
    QTimer timeout, delayedCopy, toastTimer;
    QPointer<QDialog> finderDialog;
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
