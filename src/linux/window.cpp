#include "window.hpp"
#include "transport.hpp"
#include <QBoxLayout>
#include <QApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QMessageBox>
#include <QScreen>
#include <QTabWidget>

namespace fit {

Window::Window(std::shared_ptr<LinuxWorkspace> shared)
    : settings("CorgiDesk", "CorgiDesk"), workspace(std::move(shared)) {
    english = settings.value("english", QLocale().language() != QLocale::Chinese).toBool();
    dark = settings.value("dark", palette().color(QPalette::Window).lightness() < 128).toBool();
    setWindowIcon(QIcon(":/assets/icon.svg"));
    setWindowTitle("CorgiDesk");
    buildLogin();
    buildViewer();
    loadKeys();
    setupClipboard();
    updateLabels();
    resize(900, 580);
    static bool firstWindow = true;
    if (firstWindow && settings.value("updateCheck", false).toBool())
        QTimer::singleShot(0, this, [this] { checkUpdates(true); });
    firstWindow = false;
    connect(&timer, &QTimer::timeout, this, &Window::stats);
}

Window::~Window() {
    if (transfer) transfer->scan.request_stop();
    if (loginCancel) g_cancellable_cancel(loginCancel.get());
    if (keyring) {
        g_cancellable_cancel(keyring);
        g_clear_object(&keyring);
    }
    screen->attach(nullptr, false, true);
    session.reset();
}

QString Window::failure(Failure type) const {
    switch (type) {
    case Failure::None: return {};
    case Failure::SavedPassword: return text("连接线路已变化或密码不可用。请核对 Mac 并手动输入密码。", "Network path changed or password unavailable. Verify the Mac and enter the password.");
    case Failure::VirtualDisplay: return text("Mac 未确认虚拟屏，请尝试共享原屏。", "Virtual display not confirmed. Try Shared screen.");
    case Failure::MediaNoUdp: return text("未收到 UDP 数据，请试兼容 TCP。", "No UDP packets received. Try TCP.");
    case Failure::MediaNoPicture: return text("已收到 UDP 数据，但没有可用画面。请试兼容 TCP。", "UDP received, no usable picture. Try TCP.");
    case Failure::Media: return text("高性能模式不可用，请试兼容 TCP 或共享原屏。", "High performance unavailable. Try TCP or Shared screen.");
    case Failure::RemoteEnded: return text("Mac 已结束共享。", "Sharing ended on the Mac.");
    case Failure::Dns: return text("无法解析主机名，请检查地址或使用 IP。", "Cannot resolve hostname. Check the address or use an IP.");
    case Failure::Connect: return text("连接失败，请检查地址、端口及 Mac 屏幕共享。", "Check the address, port and Mac Screen Sharing.");
    case Failure::Timeout: return text("连接超时，未收到桌面画面。", "Timed out waiting for the desktop.");
    case Failure::Auth: return text("登录失败，请检查 Mac 账号、密码和共享权限。", "Check the Mac account, password and sharing access.");
    case Failure::Method:
    case Failure::AppleRequired: return text("需要支持 Mac 账号登录的 macOS 原生屏幕共享。", "Requires macOS Screen Sharing with account login.");
    case Failure::AppleSession: return text("Mac 拒绝共享当前桌面。", "The Mac denied access to the current desktop.");
    case Failure::Size: return text("桌面尺寸超出支持范围。", "Desktop resolution is too large.");
    case Failure::EncryptionRequired: return text("对端不支持加密桌面，连接已停止。", "The Mac did not offer desktop encryption.");
    case Failure::Closed: return text("远程连接已断开。", "The remote connection closed.");
    default: return text("会话数据或加密校验异常，已断开。", "Invalid session data or encryption. Disconnected.");
    }
}

void Window::begin() {
    if (session) return disconnectMac();
    if (probe) checkConnection();
    if (keyring && saveHost->isChecked()) return notice(text("请等待密钥环操作完成。", "Wait for the keyring operation."));
    auto endpoint = parseEndpoint(host->text().toStdWString());
    if (!endpoint) {
        host->setFocus();
        return notice(text("请填写有效的 Mac 地址和端口。", "Enter a valid Mac hostname or IP and port."));
    }
    Options config;
    config.endpoint = *endpoint;
    config.username = user->text().trimmed().toStdString();
    if (config.username.empty() || config.username.size() >= 64 || config.username.find('\0') != std::string::npos) {
        user->setFocus();
        return notice(text("请输入 Mac 短用户名，最多 63 个 UTF-8 字节。", "Enter the Mac account name, up to 63 UTF-8 bytes."));
    }
    if (password->text().isEmpty() && offerSession()) return;
    config.password = password->text().toStdString();
    usingSaved = config.password.empty() && savePassword->isChecked() && identity.saved() &&
                 identity.address == host->text().trimmed() && identity.user == user->text().trimmed();
    if ((!usingSaved && config.password.empty()) || config.password.size() >= 64 || config.password.find('\0') != std::string::npos) {
        password->setFocus();
        return notice(text("请输入密码，最多 63 个 UTF-8 字节。", "Enter the password, up to 63 UTF-8 bytes."));
    }
    if (usingSaved) {
        loginCancel = std::shared_ptr<GCancellable>(g_cancellable_new(), g_object_unref);
        config.readPassword = [saved = identity, cancel = loginCancel](const SocketAddresses& addresses, std::string& value) {
            return readLogin(saved, addresses.passwordRoute(), value, cancel.get());
        };
    } else if (savePassword->isChecked()) {
        auto prompt = text("仅在个人电脑上使用。成功连接后，将密码存入系统密钥环。此 Mac 的身份无法验证。\n\n%1\n%2",
                           "Use only on a personal computer. Save the password in the system keyring after connecting. The Mac’s identity is unverified.\n\n%1\n%2");
        QMessageBox confirm(QMessageBox::Question, text("记住密码？", "Remember password?"),
                            prompt.arg(host->text(), user->text()), QMessageBox::Yes | QMessageBox::Cancel, this);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.setTextFormat(Qt::PlainText);
        if (confirm.exec() != QMessageBox::Yes) {
            eraseBytes(config.password.data(), config.password.size());
            return;
        }
        rememberSecret = std::make_shared<LoginSecret>(config.password);
    }
    config.profile = profile[1]->isChecked() ? Profile::Bandwidth :
                     profile[2]->isChecked() ? Profile::Local : Profile::Balanced;
    config.automaticProfile = automatic->isChecked();
    if (config.automaticProfile) config.profile = Profile::Balanced;
    config.tcpVirtual = displayMode->currentIndex() == 1;
    config.highPerformance = displayMode->currentIndex() == 2;
    if (config.tcpVirtual || config.highPerformance) {
        if (auto monitor = QWidget::screen()) config.monitorHz = monitor->refreshRate();
    }
    config.preferHardwareDecode = settings.value("hardware", true).toBool();
    config.viewOnly = readOnly->isChecked();
    config.advertiseClipboard = true; // Permission is granted separately, only after the first frame.
    auto name = QString::fromStdWString(endpoint->host).toCaseFolded();
    if (name.contains(':')) name = "[" + name + "]";
    liveTarget = {(name + ":" + QString::number(endpoint->port)).toStdWString(),
                  user->text().trimmed().toStdWString(), deviceAlias.toStdWString()};
    disconnectAfterLock = false;
    askLock = settings.value("askLock", false).toBool();
    reveal->setChecked(false);
    password->clear();
    setBusy(true);
    try {
        session = std::make_unique<Session>(std::move(config), [this] {
            QMetaObject::invokeMethod(this, &Window::incoming, Qt::QueuedConnection);
        });
    } catch (const std::exception&) {
        disconnectMac(text("无法启动会话，请检查系统资源。", "Cannot start the session. Check system resources."));
    }
}

void Window::incoming() {
    if (!session) return;
    if (session->done()) {
        if (session->failure() == Failure::SavedPassword || session->failure() == Failure::Auth) resetLogin();
        return disconnectMac(failure(session->failure()));
    }
    if (!session->updates) return;
    if (currentWidget() == login) {
        if (!session->encrypted) return disconnectMac(failure(Failure::EncryptionRequired));
        stages.stop();
        loginCancel.reset();
        session->background = !foregroundSession || !isActiveWindow();
        address->setText(address->fontMetrics().elidedText(host->text().trimmed(), Qt::ElideRight, 174));
        address->setToolTip(host->text().toHtmlEscaped());
        screen->attach(session.get(), mapCtrl->isChecked(), readOnly->isChecked());
        locked->setChecked(readOnly->isChecked());
        setCurrentWidget(desktop);
        setWindowTitle(host->text().trimmed() + " · CorgiDesk");
        screen->setFocus();
        if (saveHost->isChecked()) recent(HistoryAction::Save);
        rememberSecret.reset();
        sharing = !locked->isChecked() && share->isChecked() && session->appleClipboard;
        allowFiles = sharing && initialFiles;
        initialFiles = false;
        if (settings.value("chime").toBool()) QApplication::beep();
        sharingChanged();
        if (share->isChecked() && !session->appleClipboard)
            tip(text("Mac 未提供共享剪贴板。", "No shared clipboard available on the Mac."));
        lastFrames = lastBytes = 0;
        stats();
        timer.start(1000);
    }
    try {
        screen->receive();
        if (auto result = session->takeClipboard()) clipboardResult(std::move(*result));
    } catch (const std::bad_alloc&) {
        disconnectMac(failure(Failure::Size));
    }
}

void Window::disconnectMac(const QString& message) {
    if (currentWidget() == desktop && settings.value("chime").toBool()) QApplication::beep();
    lockTimer.stop();
    if (loginCancel) g_cancellable_cancel(loginCancel.get());
    loginCancel.reset();
    rememberSecret.reset();
    bool unconfirmed = lockTarget != 0;
    lockTarget = 0;
    stopFiles(ClipCode::Changed, false);
    timer.stop();
    mac->close();
    clipboardMenu->close();
    toast->hide();
    cancelClipboard();
    share->setChecked(false);
    sharing = allowFiles = initialFiles = false;
    screen->crossKeys = true;
    screen->attach(nullptr, false, true);
    screen->enableFiles(false);
    screen->pasteSymbols = false;
    readyFiles.reset();
    transfer.reset();
    session.reset();
    if (foregroundSession && window()->isFullScreen()) shortcut(Qt::Key_F11);
    setCurrentWidget(login);
    setWindowTitle("CorgiDesk");
    setBusy(false);
    notice(unconfirmed ? text("未确认 Mac 已锁屏。", "Lock not confirmed.") : message);
    password->setFocus();
    if (closing) {
        if (unconfirmed || (disconnectAfterLock && !message.isEmpty()))
            QMessageBox::information(this, "CorgiDesk", text("未确认 Mac 已锁屏，请在 Mac 上核对。", "Lock not confirmed. Check the Mac."));
        closing = false;
        Q_EMIT closeRequested();
    }
}

void Window::changeEvent(QEvent* e) {
    QStackedWidget::changeEvent(e);
    if (session && currentWidget() == desktop) {
        if (e->type() == QEvent::WindowStateChange) session->suspend(isMinimized());
        if (e->type() == QEvent::WindowStateChange || e->type() == QEvent::ActivationChange)
            session->background = !foregroundSession || isMinimized() || !isActiveWindow();
    }
}

void Window::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && session && currentWidget() == login)
        return disconnectMac();
    QStackedWidget::keyPressEvent(event);
}

void Window::about() {
    QMessageBox info(this);
    info.setWindowTitle(text("关于与隐私", "About & privacy"));
    info.setIconPixmap(windowIcon().pixmap(55, 55));
    info.setText("CorgiDesk " CORGIDESK_VERSION " · Linux");
    info.setInformativeText(text(
        "仅用于连接获授权的 Mac。登录后协商加密，无法验证目标身份。请使用可信内网或 VPN。\n\n设置保存在本机。可选择将地址、账号和密码存入系统密钥环。仅在确认并收到加密画面后保存密码。最近连接最多保留 10 条，读取或更新时清理 90 天未用的记录。已保存的设备和密码保留到删除。可在“我的 Mac”中删除。\n\n每次连接需要单独开启剪贴板。图片和文件另行授权。左 Ctrl+C/V 可触发传输。切到只读会关闭共享。检查更新会联系 GitHub，默认关闭自动检查。\n\nGPL-2.0-or-later",
        "Only connect to an authorized Mac. Encryption follows login. The Mac's identity is unverified. Use a trusted network or VPN.\n\nPreferences stay local. Optionally save devices and passwords in the system keyring until removed. Passwords require confirmation and an encrypted first frame. Up to 10 recent entries expire after 90 days of inactivity on read or update. Remove entries in My Macs.\n\nClipboard access is opt-in per session. Images and files require additional permission. Left Ctrl+C/V can initiate transfers. View only turns sharing off. Update checks contact GitHub. Automatic checks are off by default.\n\nGPL-2.0-or-later"));
    info.exec();
}

void Window::buildViewer() {
    desktop = new QWidget;
    addWidget(desktop);
    auto page = new QVBoxLayout(desktop);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(0);
    auto bar = new QWidget;
    bar->setObjectName("bar");
    auto row = new QHBoxLayout(bar);
    row->setSpacing(4);
    row->setContentsMargins(10, 7, 10, 7);
    auto icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(34, 34));
    row->addWidget(icon);
    auto summary = new QVBoxLayout;
    summary->setSpacing(0);
    address = new QLabel;
    address->setTextFormat(Qt::PlainText);
    address->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    metrics = new QLabel;
    metrics->setObjectName("metrics");
    summary->addWidget(address);
    summary->addWidget(metrics);
    row->addLayout(summary, 1);
    auto button = [&](const char* zh, const char* en, bool toggle = false) {
        auto b = new QPushButton;
        b->setFocusPolicy(Qt::NoFocus);
        b->setCheckable(toggle);
        translate(b, zh, en);
        row->addWidget(b);
        return b;
    };
    screen = new Screen(desktop);
    connect(button("−", "−"), &QPushButton::clicked, this, [this] { screen->zoom(1 / 1.15); });
    percent = new QLabel;
    row->addWidget(percent);
    connect(button("+", "+"), &QPushButton::clicked, this, [this] { screen->zoom(1.15); });
    adapt = button("自适应", "Fit", true);
    one = button("1:1", "1:1", true);
    connect(adapt, &QPushButton::clicked, screen, &Screen::fit);
    connect(one, &QPushButton::clicked, screen, &Screen::original);
    mac = new QMenu(this);
    mac->setObjectName("macMenu");
    button("Mac ▾", "Mac ▾")->setMenu(mac);
    connect(mac, &QMenu::aboutToShow, this, &Window::macMenu);
    clipButton = button("传输 ▾", "Transfer ▾");
    clipButton->setObjectName("clipboard");
    clipboardMenu = new QMenu(this);
    clipButton->setMenu(clipboardMenu);
    locked = button("只读", "View only", true);
    full = button("全屏", "Full screen");
    viewerTheme = button("", "");
    connect(viewerTheme, &QPushButton::clicked, theme, &QPushButton::click);
    auto exit = button("断开", "Disconnect");
    exit->setObjectName("disconnect");
    connect(exit, &QPushButton::clicked, this, &Window::endSession);
    connect(locked, &QPushButton::clicked, screen, &Screen::viewOnly);
    connect(full, &QPushButton::clicked, this, [this] { shortcut(Qt::Key_F11); });
    connect(screen, &Screen::shortcut, this, &Window::shortcut);
    connect(screen, &Screen::tabAction, this, [this](int action) {
        if (action == Screen::NewTab) return Q_EMIT newSession();
        if (action == Screen::CloseTab) return closeSession();
        auto tabs = qobject_cast<QTabWidget*>(window());
        if (!tabs || tabs->count() < 2) return;
        int offset = action == Screen::NextTab ? 1 : -1;
        tabs->setCurrentIndex((tabs->currentIndex() + tabs->count() + offset) % tabs->count());
    });
    connect(screen, &Screen::scaleChanged, this, &Window::zoomStatus);
    page->addWidget(bar);
    page->addWidget(screen, 1);
    buildTransfers(page);
}

void Window::zoomStatus() {
    percent->setText(QString::number(screen->percent()) + "%");
    adapt->setChecked(screen->automatic());
    one->setChecked(!screen->automatic() && screen->percent() == 100);
}

void Window::stats() {
    if (!session) return;
    auto frames = session->updates.load(), bytes = session->bytes.load();
    metrics->setText(session->interrupted ? text("连接中断，等待恢复", "Reconnecting…") :
                     text("已加密", "Encrypted") + QString(" · %1 fps").arg(frames - lastFrames));
    metrics->setToolTip(QString("%1 KiB/s").arg((bytes - lastBytes) / 1024));
    lastFrames = frames;
    lastBytes = bytes;
}

void Window::macMenu() {
    mac->clear();
    if (!session) return;
    sessionActions();
    windowActions(mac);
    auto picture = session->picture();
    auto option = [&](QString name, bool checked, auto action) {
        auto item = mac->addAction(name, this, action);
        item->setCheckable(true);
        item->setChecked(checked);
    };
    if (!session->mediaActive) {
        option(text("省流量", "Low data"), picture.profile == Profile::Bandwidth,
               [this](bool enabled) { if (session) session->lowBandwidth(enabled); });
        option(text("无损画质", "Lossless"), picture.lossless,
           [this](bool enabled) { if (session) session->fullQuality(enabled); });
    }
    if (picture.canScale) {
        mac->addSeparator();
        for (int edge : {-1, 0, 2560, 1920, 1600, 1280, 960, 800}) {
            auto name = edge == -1 ? text("自动分辨率", "Automatic resolution") :
                        edge == 0 ? text("原始分辨率", "Native resolution") :
                        text("传输长边 %1 像素", "Limit long edge to %1 px").arg(edge);
            option(name, picture.limit == edge, [this, edge] { if (session) session->limitPicture(edge); });
        }
    }
    if (picture.canSelect) {
        mac->addSeparator();
        option(text("所有显示器", "All displays"), !picture.selected, [this] { if (session) session->selectScreen(0); });
        int n = 0;
        for (auto& s : picture.screens) {
            auto name = text("显示器 %1 · %2 × %3", "Display %1 · %2 × %3").arg(++n).arg(s.pixels.x).arg(s.pixels.y);
            option(name, picture.selected == s.id, [this, id = s.id] { if (session) session->selectScreen(id); });
        }
    }
    mac->addSeparator();
    mac->addAction(text("出门前检查…", "Before you leave…"), this, &Window::awayCheck);
    mac->addAction(text("关于与隐私…", "About and privacy…"), this, &Window::about);
    mac->addAction(text("刷新画面", "Refresh picture"), this, [this] { if (session) session->refresh(); });
}

void Window::shortcut(int key) {
    switch (key) {
    case Qt::Key_F6: pull(); break;
    case Qt::Key_F7: push(); break;
    case Qt::Key_F8: screen->fit(); break;
    case Qt::Key_F9: screen->original(); break;
    case Qt::Key_F10: locked->click(); break;
    case Qt::Key_F11:
    case Qt::Key_Escape:
        if (window()->isFullScreen()) {
            if (wasMaximized) window()->showMaximized();
            else window()->showNormal();
            full->setText(text("全屏", "Full screen"));
        } else if (key != Qt::Key_Escape) {
            wasMaximized = window()->isMaximized();
            window()->showFullScreen();
            full->setText(text("退出全屏", "Exit full screen"));
        }
        break;
    }
}

} // namespace fit
