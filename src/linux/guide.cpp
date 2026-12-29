#include "window.hpp"
#include <QDialogButtonBox>
#include <QScrollArea>

namespace fit {

void Window::setupGuide() {
    QDialog dialog(this);
    dialog.setWindowTitle(text("第一次连接 Mac", "First connection"));
    auto layout = new QVBoxLayout(&dialog);
    auto body = new QWidget;
    auto steps = new QVBoxLayout(body);
    auto paragraph = [&](const QString& title, const QString& detail) {
        auto heading = new QLabel(title);
        heading->setObjectName("heading");
        auto label = new QLabel(detail);
        label->setWordWrap(true);
        steps->addWidget(heading);
        steps->addWidget(label);
    };
    auto example = [&](int step) {
        auto picture = new QLabel;
        picture->setObjectName("macSetup");
        QPixmap image(QString(":/docs/setup-%1-%2.png").arg(english ? "en" : "zh").arg(step));
        picture->setPixmap(image.scaledToWidth(580, Qt::SmoothTransformation));
        picture->setAccessibleName(step == 1 ? text("在通用的共享页面找到屏幕共享", "Find Screen Sharing in General, Sharing")
                                              : text("为账号授权", "Allow your account"));
        steps->addWidget(picture);
    };
    paragraph(text("1　打开屏幕共享", "1   Enable Screen Sharing"),
              text("在 Mac 上打开「系统设置 → 通用 → 共享」，点「屏幕共享」旁的信息按钮。已启用远程管理的设备，请先联系管理员。",
                   "On the Mac, open System Settings → General → Sharing. Click the info button next to Screen Sharing. Ask your administrator if Remote Management is enabled."));
    example(1);
    paragraph(text("2　允许自己的账号访问", "2   Allow your account"),
              text("打开屏幕共享，选择「仅这些用户」，添加你要使用的账号。无需另设 VNC 密码。",
                   "Turn on Screen Sharing and choose Only these users. Add your account. No separate VNC password is needed."));
    example(2);
    paragraph(text("3　核对地址和账号", "3   Check the address and account"),
              text("在 Mac 网络设置里查看当前 IP，或在本机「设置 → 查找附近的 Mac」中选择。Mac 终端执行 whoami 可查看短用户名。",
                   "Find the current IP in Network settings on the Mac, or use Settings → Find nearby Macs. Run whoami in Terminal on the Mac for your short username."));
    paragraph(text("4　连接和断开", "4   Connect and disconnect"),
              text("在可信内网或 VPN 中测试连接。确认地址后填入账号和 Mac 登录密码，先用共享原屏。按 F10 切到只读，F11 全屏。离开前在远程画面核对锁屏状态。",
                   "Use a trusted network or VPN. Test the connection and check the address before signing in. Start with Shared screen. F10 enables view only and F11 toggles full screen. Check the lock screen before leaving."));
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    layout->addWidget(scroll);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(690, 550);
    dialog.exec();
}

void Window::awayCheck() {
    QDialog dialog(this);
    dialog.setWindowTitle(text("出门前检查", "Before you leave"));
    auto layout = new QVBoxLayout(&dialog);
    auto info = new QLabel(text("请在能接触 Mac 时逐项实测。这里只在本标签临时记下勾选结果。",
                                 "Test while you can reach the Mac in person. This checklist stays in this tab only."));
    info->setWordWrap(true);
    layout->addWidget(info);
    const QStringList checks{
        text("用外部网络和自己的 VPN 连接成功", "Connect from outside your LAN over your VPN"),
        text("锁屏后可以重连，断开后现场确认仍需认证", "Reconnect after locking and check authentication after disconnect"),
        text("睡眠后可以唤醒并连接", "Wake the Mac from sleep and reconnect"),
        text("已确认重启后的网络、磁盘解锁和备用入口", "Check network access, disk unlock and fallback access after a restart")};
    for (int i = 0; i < checks.size(); ++i) {
        auto box = new QCheckBox(checks[i]);
        layout->addWidget(box);
        box->setChecked(away[i]);
        connect(box, &QCheckBox::toggled, &dialog, [this, i](bool on) { away[i] = on; });
    }
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    if (!session && !probe) {
        auto test = buttons->addButton(text("测试屏幕共享", "Test Screen Sharing"), QDialogButtonBox::ActionRole);
        connect(test, &QPushButton::clicked, &dialog, &QDialog::accept);
    }
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() == QDialog::Accepted && !session && !probe) checkConnection();
}
} // namespace fit
