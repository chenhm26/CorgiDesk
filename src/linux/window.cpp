#include "window.hpp"
#include <QBoxLayout>
#include <QKeyEvent>
#include <QMessageBox>

namespace fit {

Window::Window() : settings("CorgiDesk", "CorgiDesk") {
    english = settings.value("english", false).toBool();
    dark = settings.value("dark", palette().color(QPalette::Window).lightness() < 128).toBool();
    setWindowIcon(QIcon(":/assets/icon.svg"));
    setWindowTitle("CorgiDesk");
    buildLogin();
    buildViewer();
    setupClipboard();
    updateLabels();
    resize(900, 580);
    connect(&timer, &QTimer::timeout, this, &Window::stats);
}

Window::~Window() {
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
    config.password = password->text().toStdString();
    if (config.password.empty() || config.password.size() >= 64 || config.password.find('\0') != std::string::npos) {
        password->setFocus();
        return notice(text("请输入密码，最多 63 个 UTF-8 字节。", "Enter the password, up to 63 UTF-8 bytes."));
    }
    config.profile = profile[1]->isChecked() ? Profile::Bandwidth :
                     profile[2]->isChecked() ? Profile::Local : Profile::Balanced;
    config.viewOnly = readOnly->isChecked();
    config.advertiseClipboard = share->isChecked();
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
    if (session->done()) return disconnectMac(failure(session->failure()));
    if (!session->updates) return;
    if (currentWidget() == login) {
        if (!session->encrypted) return disconnectMac(failure(Failure::EncryptionRequired));
        address->setText(address->fontMetrics().elidedText(host->text().trimmed(), Qt::ElideRight, 174));
        address->setToolTip(host->text().toHtmlEscaped());
        screen->attach(session.get(), mapCtrl->isChecked(), readOnly->isChecked());
        locked->setChecked(readOnly->isChecked());
        setCurrentWidget(desktop);
        setWindowTitle(host->text().trimmed() + " · CorgiDesk");
        screen->setFocus();
        if (saveHost->isChecked()) recent(HistoryAction::Save);
        sharing = share->isChecked() && session->appleClipboard;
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
    timer.stop();
    mac->close();
    clipboardMenu->close();
    toast->hide();
    cancelClipboard();
    share->setChecked(false);
    sharing = false;
    screen->attach(nullptr, false, true);
    session.reset();
    if (isFullScreen()) shortcut(Qt::Key_F11);
    setCurrentWidget(login);
    setWindowTitle("CorgiDesk");
    setBusy(false);
    notice(message);
    password->setFocus();
}

void Window::changeEvent(QEvent* e) {
    QStackedWidget::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange && session && currentWidget() == desktop)
        session->suspend(isMinimized());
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
        "仅用于连接获授权的 Mac。登录后协商加密，无法验证目标身份。请使用可信内网或 VPN。\n\n不保存密码。语言和主题保存在本机。勾选记住后，收到首帧才将地址和可选用户名存入系统密钥环，最多 10 条。读取或更新时清理 90 天未使用的记录。可在最近连接中清空记录。\n\n每次连接需要单独开启剪贴板。仅应请求传输文字或图片，左 Ctrl+C/V 可触发双向文字共享。只读时暂停。\n\nGPL-2.0-or-later",
        "Only connect to an authorized Mac. Encryption follows login. The Mac's identity is unverified. Use a trusted network or VPN.\n\nPasswords are never saved. Language and theme stay on this computer. If requested, up to 10 addresses and optional usernames are saved in the system keyring after the first frame. Entries unused for 90 days are removed on read or update. Clear them under Recent.\n\nClipboard access is opt-in per session. Text and images transfer on request. Left Ctrl+C/V can share text. View only pauses sharing.\n\nGPL-2.0-or-later"));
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
    button("Mac ▾", "Mac ▾")->setMenu(mac);
    connect(mac, &QMenu::aboutToShow, this, &Window::macMenu);
    clipButton = button("剪贴板 ▾", "Clipboard ▾");
    clipButton->setObjectName("clipboard");
    clipboardMenu = new QMenu(this);
    clipButton->setMenu(clipboardMenu);
    locked = button("只读", "View only", true);
    full = button("全屏", "Full screen");
    viewerTheme = button("", "");
    connect(viewerTheme, &QPushButton::clicked, theme, &QPushButton::click);
    auto exit = button("断开", "Disconnect");
    exit->setObjectName("disconnect");
    connect(exit, &QPushButton::clicked, this, [this] { disconnectMac(); });
    connect(locked, &QPushButton::clicked, screen, &Screen::viewOnly);
    connect(full, &QPushButton::clicked, this, [this] { shortcut(Qt::Key_F11); });
    connect(screen, &Screen::shortcut, this, &Window::shortcut);
    connect(screen, &Screen::scaleChanged, this, &Window::zoomStatus);
    page->addWidget(bar);
    page->addWidget(screen, 1);
}

void Window::zoomStatus() {
    percent->setText(QString::number(screen->percent()) + "%");
    adapt->setChecked(screen->automatic());
    one->setChecked(!screen->automatic() && screen->percent() == 100);
}

void Window::stats() {
    if (!session) return;
    auto frames = session->updates.load(), bytes = session->bytes.load();
    metrics->setText(text("已加密", "Encrypted") + QString(" · %1 fps").arg(frames - lastFrames));
    metrics->setToolTip(QString("%1 KiB/s").arg((bytes - lastBytes) / 1024));
    lastFrames = frames;
    lastBytes = bytes;
}

void Window::macMenu() {
    mac->clear();
    if (!session) return;
    auto picture = session->picture();
    auto option = [&](QString name, bool checked, auto action) {
        auto item = mac->addAction(name, this, action);
        item->setCheckable(true);
        item->setChecked(checked);
    };
    option(text("无损画质", "Lossless"), picture.lossless,
           [this](bool enabled) { if (session) session->fullQuality(enabled); });
    if (picture.canScale) {
        mac->addSeparator();
        for (int edge : {-1, 0, 1280, 960, 800}) {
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
        if (isFullScreen()) {
            if (wasMaximized) showMaximized();
            else showNormal();
            full->setText(text("全屏", "Full screen"));
        } else if (key != Qt::Key_Escape) {
            wasMaximized = isMaximized();
            showFullScreen();
            full->setText(text("退出全屏", "Exit full screen"));
        }
        break;
    }
}

} // namespace fit
