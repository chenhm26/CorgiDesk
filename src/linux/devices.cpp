#include "window.hpp"
#include "apple_wire.hpp"
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QProcess>
#include <QRegularExpression>
#include <QUdpSocket>

namespace fit {

void Window::checkConnection() {
    if (probe) {
        auto socket = probe.data();
        probe.clear();
        socket->abort();
        socket->deleteLater();
        check->setText(text("测试连接", "Test"));
        notice({});
        return;
    }
    auto endpoint = parseEndpoint(host->text().toStdWString());
    if (!endpoint) return notice(text("请填写有效的地址和端口。", "Enter a valid address and port."));
    auto socket = new QTcpSocket(this);
    probe = socket;
    check->setText(text("停止测试", "Stop test"));
    status->setText(text("等待屏幕共享响应…", "Waiting for Screen Sharing…"));
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->setReadBufferSize(apple::greeting.size());
    // Read the greeting only. No credentials or protocol messages leave this probe.
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, start = ticks()] {
        if (probe != socket || socket->bytesAvailable() < qint64(apple::greeting.size())) return;
        const bool ok = socket->readAll().toStdString() == apple::greeting;
        checkConnection();
        if (!ok) return notice(text("服务已响应，但未识别到 Apple 屏幕共享。", "Service responded without the Apple greeting."));
        const auto elapsed = ticks() - start;
        const auto advice = recommendedProfile(elapsed, displayMode->currentIndex() != 0);
        status->setText(text("屏幕共享已响应，%1 毫秒。建议%2。未登录。", "Screen Sharing replied in %1 ms. Try %2. No login attempted.")
                        .arg(elapsed).arg(profile[advice == Profile::Bandwidth ? 1 : 0]->text()));
    });
    connect(socket, &QTcpSocket::errorOccurred, this, [this, socket](auto error) {
        if (probe != socket) return;
        checkConnection();
        notice(failure(error == QAbstractSocket::HostNotFoundError ? Failure::Dns : Failure::Connect));
    });
    QTimer::singleShot(5000, socket, [this, socket] {
        if (probe != socket) return;
        checkConnection();
        notice(text("测试超时，请检查网络和屏幕共享。", "Timed out. Check your network and Screen Sharing."));
    });
    socket->connectToHost(QString::fromStdWString(endpoint->host), endpoint->port);
}

void Window::connectionStage() {
    if (!session || currentWidget() != login) return;
    auto p = session->connectionProgress();
    const QStringList names{text("解析地址", "Resolving"), text("连接 Mac", "Connecting"), text("验证账号", "Signing in"),
        text("协商加密", "Securing"), text("等待画面", "Waiting for picture"), text("打开桌面", "Opening desktop")};
    status->setText(names.at(int(p.phase)) + QString("…  %1 s").arg(p.elapsed(p.phase) / 1000));
}

void Window::settingsMenu() {
    optionsMenu->clear();
    addTasks(optionsMenu);
    windowActions(optionsMenu);
    optionsMenu->addAction(text("保存为设备…", "Save device…"), this, [this] {
        if (QMessageBox::question(this, "CorgiDesk",
            text("保存地址、显示方式、按键和只读偏好？只在勾选时保存用户名。密码需要另行确认登录后才能保存。",
                 "Save the address, display, keyboard and view-only preferences? Only a checked username is included. Saving a password requires a separate login confirmation."),
            QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Save) recent(HistoryAction::Pin);
    });
    optionsMenu->addAction(text("查找附近的 Mac…", "Find nearby Macs…"), this, &Window::findNearby);
    optionsMenu->addAction(text("局域网唤醒…", "Wake on LAN…"), this, &Window::wakeDevice);
    optionsMenu->addAction(text("自定义快捷键…", "Customize shortcuts…"), this, &Window::configureKeys)->setObjectName("editShortcuts");
    optionsMenu->addSeparator();
    auto toggle = [this](QString key, QString label, bool fallback = false) {
        auto action = optionsMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(settings.value(key, fallback).toBool());
        connect(action, &QAction::triggered, this, [this, key](bool on) { settings.setValue(key, on); });
    };
    toggle("hardware", text("优先硬件解码", "Prefer hardware decoding"), true);
    toggle("askLock", text("断开前询问锁屏", "Ask about locking on disconnect"));
    toggle("chime", text("连接和断开时提示音", "Connect and disconnect sounds"));
    optionsMenu->addSeparator();
    optionsMenu->addAction(text("新手教程…", "Get started…"), this, &Window::setupGuide)->setObjectName("setupGuide");
    optionsMenu->addAction(text("出门前检查…", "Before you leave…"), this, &Window::awayCheck);
    if (workspace->upgrade) {
        auto cancel = optionsMenu->addAction(text("取消退出后更新", "Cancel update on exit"), this, [this] {
            workspace->upgrade.reset();
            status->setText(text("已取消本次更新。", "Update canceled."));
        });
        cancel->setObjectName("cancelUpdate");
    } else {
        optionsMenu->addAction(text("在 GitHub 检查更新…", "Check GitHub for updates…"), this, [this] { checkUpdates(); });
    }
    toggle("updateCheck", text("启动时向 GitHub 检查更新", "Check GitHub at startup"));
}

void Window::wakeDevice() {
    bool accepted{};
    auto hardware = QInputDialog::getText(this, text("局域网唤醒", "Wake on LAN"),
        text("输入网卡地址。确认后将在本地网络广播一次唤醒请求。", "Enter a hardware address. OK broadcasts one wake request on the LAN."),
        QLineEdit::Normal, identity.wake, &accepted).trimmed().remove(':').remove('-');
    if (!accepted) return;
    auto macBytes = QByteArray::fromHex(hardware.toLatin1());
    if (!QRegularExpression("^[0-9A-Fa-f]{12}$").match(hardware).hasMatch() ||
        (macBytes[0] & 1) || macBytes == QByteArray(6, 0))
        return notice(text("请输入有效的网卡地址。", "Enter a valid hardware address."));
    QUdpSocket udp;
    udp.setProxy(QNetworkProxy::NoProxy);
    auto packet = QByteArray(6, char(0xff)) + macBytes.repeated(16);
    if (udp.writeDatagram(packet, QHostAddress::Broadcast, 9) != packet.size())
        return notice(text("无法发出唤醒请求。", "Unable to send wake request."));
    notice({});
    status->setText(text("唤醒请求已发出。稍后可测试连接。", "Wake request sent. Test the connection shortly."));
}

void Window::findNearby() {
    const QString program = "/usr/bin/avahi-browse";
    if (!QFileInfo(program).isExecutable())
        return notice(text("请先安装 avahi-utils，或直接填写地址。", "Install avahi-utils or enter the address manually."));
    auto browse = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("LD_LIBRARY_PATH");
    browse->setProcessEnvironment(environment);
    more->setEnabled(false);
    status->setText(text("查找本地网络公布的屏幕共享服务…", "Looking for Screen Sharing announcements…"));
    connect(browse, &QProcess::errorOccurred, this, [this, browse](auto error) {
        if (error != QProcess::FailedToStart) return;
        browse->deleteLater();
        more->setEnabled(!session);
        if (!session) notice(text("无法启动 Avahi。", "Cannot start Avahi."));
    });
    connect(browse, &QProcess::finished, this, [this, browse](int code, auto exit) {
        browse->deleteLater();
        more->setEnabled(!session);
        if (session || !foregroundSession) return;
        if (code || exit != QProcess::NormalExit) return notice(text("请检查 Avahi 服务。", "Check the Avahi service."));
        QStringList endpoints;
        for (const auto& row : browse->readAllStandardOutput().split('\n')) {
            const auto parts = row.split(';');
            if (parts.size() < 9 || parts[0] != "=" || parts[4] != "_rfb._tcp") continue;
            QHostAddress address(QString::fromLatin1(parts[7]));
            const auto port = parts[8].toUShort();
            if (!port || address.isNull() || address.isLoopback() || address.isMulticast()) continue;
            const bool ipv6 = address.protocol() == QAbstractSocket::IPv6Protocol;
            if (ipv6 && address.isLinkLocal()) continue;
            auto target = (ipv6 ? "[" + address.toString() + "]" : address.toString()) + ":" + QString::number(port);
            if (!endpoints.contains(target)) endpoints << target;
        }
        notice({});
        if (endpoints.isEmpty()) return status->setText(text("未发现屏幕共享服务。可直接填写地址。", "No services found. Enter the address manually."));
        auto selected = QInputDialog::getItem(this, text("附近的设备", "Nearby devices"),
            text("设备身份未经验证。选择后请先核对地址。", "Unverified devices. Verify the address before signing in."), endpoints, 0, false);
        if (selected.isEmpty() || session) return;
        resetLogin();
        host->setText(selected);
        user->clear();
        saveHost->setChecked(false);
        share->setChecked(false);
        readOnly->setChecked(true);
        user->setFocus();
    });
    QTimer::singleShot(7000, browse, [browse] { if (browse->state() != QProcess::NotRunning) browse->kill(); });
    browse->start(program, {"-rtpk", "_rfb._tcp"});
}

} // namespace fit
