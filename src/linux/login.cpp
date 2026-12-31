#include "window.hpp"
#include "style.hpp"

#include <QButtonGroup>
#include <QBoxLayout>
#include <QPainter>
#include <QStyle>
#include <QMessageBox>

namespace fit {
namespace {
class Switch final : public QCheckBox {
public:
    Switch() {
        setMinimumHeight(45);
        setCursor(Qt::PointingHandCursor);
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()) + 72, 45}; }
    bool hitButton(const QPoint& point) const override { return rect().contains(point); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(hasFocus() ? QColor("#4581ff") : palette().color(QPalette::WindowText));
        p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, text());
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? QColor("#2762e4") : QColor("#9cabc2"));
        int x = width() - 40, y = height() / 2 - 11;
        p.drawRoundedRect(x, y, 40, 22, 11, 11);
        p.setBrush(Qt::white);
        p.drawEllipse(x + (isChecked() ? 21 : 3), y + 3, 16, 16);
    }
};
} // namespace

QString Window::text(const char* zh, const char* en) const {
    return QString::fromUtf8(english ? en : zh);
}

void Window::translate(QAbstractButton* widget, const char* zh, const char* en) {
    labels.emplace_back([=, this] { widget->setText(text(zh, en)); });
}

QLabel* Window::label(const char* zh, const char* en, const char* name) {
    auto item = new QLabel;
    item->setObjectName(name);
    item->setTextFormat(Qt::PlainText);
    labels.emplace_back([=, this] { item->setText(text(zh, en)); });
    return item;
}

void Window::buildLogin() {
    login = new QWidget;
    addWidget(login);
    auto page = new QVBoxLayout(login);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(0);

    auto header = new QWidget;
    header->setObjectName("header");
    auto top = new QHBoxLayout(header);
    top->setContentsMargins(30, 14, 24, 14);
    auto icon = new QLabel;
    icon->setPixmap(windowIcon().pixmap(44, 44));
    top->addWidget(icon);
    top->addSpacing(6);
    top->addWidget(label("CorgiDesk", "CorgiDesk", "title"));
    top->addStretch();
    auto add = new QPushButton;
    add->setObjectName("newSession");
    translate(add, "新会话", "New session");
    connect(add, &QPushButton::clicked, this, &Window::newSession);
    top->addWidget(add);
    more = new QPushButton;
    more->setObjectName("settings");
    translate(more, "设置 ▾", "Settings ▾");
    optionsMenu = new QMenu(this);
    more->setMenu(optionsMenu);
    connect(optionsMenu, &QMenu::aboutToShow, this, &Window::settingsMenu);
    top->addWidget(more);
    auto info = new QPushButton;
    translate(info, "关于与隐私", "About && privacy");
    connect(info, &QPushButton::clicked, this, &Window::about);
    top->addWidget(info);
    language = new QPushButton;
    language->setObjectName("language");
    const auto metrics = language->fontMetrics();
    translate(language, "EN", metrics.inFont(u'中') && metrics.inFont(u'文') ? "中文" : "ZH");
    top->addWidget(language);
    theme = new QPushButton;
    theme->setObjectName("theme");
    top->addWidget(theme);
    page->addWidget(header);

    options = new QWidget;
    auto columns = new QHBoxLayout(options);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(0);
    auto left = new QVBoxLayout;
    left->setContentsMargins(30, 23, 30, 22);
    left->setSpacing(9);
    columns->addLayout(left, 11);
    auto recentRow = new QHBoxLayout;
    recentRow->addWidget(label("连接信息", "Connection", "heading"));
    recentRow->addStretch();
    check = new QPushButton;
    check->setObjectName("checkConnection");
    translate(check, "测试连接", "Test");
    connect(check, &QPushButton::clicked, this, &Window::checkConnection);
    recentRow->addWidget(check);
    recentButton = new QPushButton;
    recentButton->setObjectName("quiet");
    translate(recentButton, "我的 Mac  ›", "My Macs  ›");
    connect(recentButton, &QPushButton::clicked, this, [this] { recent(HistoryAction::Load); });
    recentRow->addWidget(recentButton);
    left->addLayout(recentRow);
    auto hostLabel = new QHBoxLayout;
    hostLabel->addWidget(label("Mac 地址", "Mac address", "caption"));
    hostLabel->addStretch();
    hostLabel->addWidget(label("默认端口 5900", "Default port 5900", "muted"));
    left->addLayout(hostLabel);
    auto field = [&](const char* name, const char* zh, const char* en) {
        auto edit = new QLineEdit;
        edit->setObjectName(name);
        edit->setMaxLength(270);
        labels.emplace_back([=, this] { edit->setPlaceholderText(text(zh, en)); });
        left->addWidget(edit);
        return edit;
    };
    host = field("host", "主机名或 IP 地址", "Hostname or IP address");
    left->addWidget(label("用户名", "Username", "caption"));
    user = field("user", "Mac 短用户名", "Mac account name");
    auto passwordLabel = new QHBoxLayout;
    passwordLabel->addWidget(label("密码", "Password", "caption"));
    passwordLabel->addStretch();
    reveal = new QPushButton;
    reveal->setCheckable(true);
    reveal->setFixedHeight(28);
    passwordLabel->addWidget(reveal);
    left->addLayout(passwordLabel);
    password = field("password", "Mac 登录密码", "Mac login password");
    password->setEchoMode(QLineEdit::Password);
    password->setContextMenuPolicy(Qt::NoContextMenu);
    left->addStretch();
    auto save = new QHBoxLayout;
    saveHost = new QCheckBox;
    saveUser = new QCheckBox;
    savePassword = new QCheckBox;
    savePassword->setObjectName("savePassword");
    translate(savePassword, "记住密码", "Password");
    translate(saveHost, "记住地址", "Remember address");
    translate(saveUser, "记住用户名", "Username");
    saveUser->setEnabled(false);
    saveHost->setObjectName("saveHost");
    save->addWidget(saveHost);
    save->addStretch();
    save->addWidget(saveUser);
    save->addStretch();
    save->addWidget(savePassword);
    connect(savePassword, &QCheckBox::clicked, this, [this](bool on) {
        if (on) {
            saveHost->setChecked(true);
            saveUser->setChecked(true);
        }
        password->setPlaceholderText(on && identity.saved() ? text("将使用已保存的密码", "Using saved password") :
                                    text("Mac 登录密码", "Mac login password"));
    });
    connect(saveUser, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) savePassword->setChecked(false);
    });
    left->addLayout(save);
    connect(saveHost, &QCheckBox::toggled, this, [this](bool on) {
        saveUser->setEnabled(on);
        if (!on) saveUser->setChecked(false);
    });
    left->addWidget(label("仅在个人电脑上保存密码。可在“我的 Mac”中删除。", "Use the keyring on a personal computer only.", "muted"));
    auto side = new QWidget;
    side->setObjectName("side");
    auto right = new QVBoxLayout(side);
    right->setContentsMargins(28, 16, 28, 16);
    right->setSpacing(8);
    auto modeRow = new QHBoxLayout;
    modeRow->addWidget(label("显示方式", "Display", "heading"));
    displayMode = new QComboBox;
    displayMode->setObjectName("displayMode");
    auto arrowRow = new QHBoxLayout(displayMode);
    arrowRow->setContentsMargins(0, 0, 8, 0);
    arrowRow->addStretch();
    auto arrow = new QLabel(displayMode);
    arrow->setObjectName("modeArrow");
    arrow->setAttribute(Qt::WA_TransparentForMouseEvents);
    arrowRow->addWidget(arrow);
    displayMode->addItems({"", "", ""});
    labels.emplace_back([this] {
        displayMode->setItemText(0, text("共享原屏", "Shared screen"));
        displayMode->setItemText(1, text("虚拟屏幕 · 兼容 TCP", "Virtual display · TCP"));
        displayMode->setItemText(2, text("虚拟屏幕 · 高性能 UDP", "Virtual display · UDP"));
    });
    modeRow->addStretch();
    modeRow->addWidget(displayMode);
    right->addLayout(modeRow);
    auto quality = new QHBoxLayout;
    quality->addWidget(label("画面模式", "Picture mode", "heading"));
    quality->addStretch();
    automatic = new QCheckBox;
    automatic->setObjectName("autoProfile");
    translate(automatic, "自动选择", "Automatic");
    automatic->setChecked(true);
    quality->addWidget(automatic);
    right->addLayout(quality);
    auto choices = new QHBoxLayout;
    auto group = new QButtonGroup(this);
    for (auto& item : profile) {
        item = new QPushButton;
        item->setCheckable(true);
        item->setIconSize(QSize(21, 21));
        group->addButton(item);
        choices->addWidget(item, 1);
    }
    translate(profile[0], "均衡", "Balanced");
    translate(profile[1], "省流量", "Low data");
    translate(profile[2], "局域网", "LAN");
    profile[0]->setChecked(true);
    right->addLayout(choices);
    description = new QLabel;
    description->setWordWrap(true);
    description->setObjectName("muted");
    description->setMinimumHeight(42);
    right->addWidget(description);
    right->addStretch();
    right->addWidget(label("会话选项", "Session options", "heading"));
    mapCtrl = new Switch;
    mapCtrl->setChecked(true);
    translate(mapCtrl, "左 Ctrl 映射为 Command", "Map left Ctrl to Command");
    right->addWidget(mapCtrl);
    share = new Switch;
    share->setObjectName("share");
    translate(share, "本次共享文字", "Share text this session");
    auto sharingRow = new QHBoxLayout;
    sharingRow->addWidget(share, 1);
    auto grants = new QPushButton("…");
    grants->setAccessibleName(text("共享设置", "Sharing settings"));
    grants->setObjectName("grants");
    connect(grants, &QPushButton::clicked, this, &Window::shareOptions);
    connect(share, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) {
            initialFiles = false;
            share->setText(text("本次共享文字", "Share text this session"));
        }
    });
    sharingRow->addWidget(grants);
    right->addLayout(sharingRow);
    readOnly = new Switch;
    readOnly->setObjectName("readOnly");
    translate(readOnly, "只读模式", "View only");
    right->addWidget(readOnly);
    connect(readOnly, &QCheckBox::toggled, grants, &QPushButton::setDisabled);
    connect(readOnly, &QCheckBox::toggled, this, [this](bool on) {
        if (on) share->setChecked(false);
        share->setEnabled(!on);
    });
    columns->addWidget(side, 10);
    page->addWidget(options, 1);

    auto footer = new QWidget;
    footer->setObjectName("footer");
    auto bottom = new QHBoxLayout(footer);
    bottom->setContentsMargins(30, 15, 30, 15);
    status = new QLabel;
    status->setProperty("connectionStatus", true);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    bottom->addWidget(status, 1);
    connectButton = new QPushButton;
    connectButton->setObjectName("connect");
    bottom->addWidget(connectButton);
    page->addWidget(footer);
    connect(reveal, &QPushButton::toggled, this, &Window::passwordToggle);
    connect(connectButton, &QPushButton::clicked, this, &Window::begin);
    connect(host, &QLineEdit::textChanged, this, [this] {
        if (probe) checkConnection();
        away = {};
        resetLogin();
        keyDevice({});
        saveHost->setChecked(false);
        share->setChecked(false);
        notice({});
    });
    connect(user, &QLineEdit::textChanged, this, [this] {
        resetLogin();
        share->setChecked(false);
    });
    connect(savePassword, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) password->setPlaceholderText(text("Mac 登录密码", "Mac login password"));
    });
    connect(&stages, &QTimer::timeout, this, &Window::connectionStage);
    connect(host, &QLineEdit::returnPressed, this, [this] { user->setFocus(); });
    connect(user, &QLineEdit::returnPressed, this, [this] { password->setFocus(); });
    connect(password, &QLineEdit::returnPressed, this, &Window::begin);
    connect(group, &QButtonGroup::buttonClicked, this, [this] {
        automatic->setChecked(false);
        profileDescription();
    });
    connect(automatic, &QCheckBox::toggled, this, &Window::profileDescription);
    connect(displayMode, &QComboBox::currentIndexChanged, this, &Window::profileDescription);
    connect(language, &QPushButton::clicked, this, [this] {
        english = !english;
        settings.setValue("english", english);
        updateLabels();
    });
    connect(theme, &QPushButton::clicked, this, [this] {
        dark = !dark;
        settings.setValue("dark", dark);
        appearance();
    });
    setTabOrder(host, user);
    setTabOrder(user, password);
    setTabOrder(password, connectButton);
    host->setFocus();
}

void Window::profileDescription() {
    if (displayMode->currentIndex() == 2)
        description->setText(text("需 Mac 和网络支持 UDP。连接后可开启声音。", "Requires UDP support. Enable audio after connecting."));
    else if (automatic->isChecked())
        description->setText(text("根据响应速度选择均衡或省流量。", "Choose Balanced or Low data based on response time."));
    else if (profile[1]->isChecked())
        description->setText(text("根据网速调整传输分辨率，适合跨网连接。",
                                  "Adjust resolution to use less bandwidth."));
    else if (profile[2]->isChecked())
        description->setText(text("优先无损画质，适合高速局域网。", "Lossless quality for fast networks."));
    else
        description->setText(text("保留原始分辨率，适合日常办公。", "Full resolution for everyday work."));
}

void Window::passwordToggle() {
    bool show = reveal->isChecked();
    reveal->setText(show ? text("隐藏", "Hide") : text("显示", "Show"));
    password->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
}

void Window::appearance() {
    setStyleSheet(fit::style(dark));
    displayMode->findChild<QLabel*>("modeArrow")->setPixmap(glyph("M5 8l7 7 7-7", dark).pixmap(16, 16));
    profile[0]->setIcon(glyph("M3 19a10 10 0 1 1 18 0H3 M12 14l5-6 M7 12h1 M11 7h1", dark));
    profile[1]->setIcon(glyph("M3 19a16 16 0 0 1 16-16 M8 19a11 11 0 0 1 11-11 M13 19a6 6 0 0 1 6-6 M18 19h1", dark));
    profile[2]->setIcon(glyph("M2 4h20v13H2z M12 17v4 M7 21h10 M2 13h20", dark));
    auto icon = glyph(dark ? "M12 1v3 M12 20v3 M1 12h3 M20 12h3 M4 4l2 2 M18 18l2 2 M4 20l2-2 M18 6l2-2 M6 12a6 6 0 1 0 12 0a6 6 0 1 0-12 0"
                           : "M20 15A9 9 0 1 1 9 3a9 9 0 0 0 11 12Z", dark);
    for (auto button : {theme, viewerTheme}) {
        button->setIcon(icon);
        button->setToolTip(dark ? text("切换浅色", "Light mode") : text("切换深色", "Dark mode"));
        button->setAccessibleName(button->toolTip());
    }
}

void Window::updateLabels() {
    for (auto& bind : labels) bind();
    language->setToolTip(text("切换为英文", "Switch to Chinese"));
    language->setAccessibleName(language->toolTip());
    passwordToggle();
    if (initialFiles) share->setText(text("共享文字、图片和文件", "Text, images and files"));
    if (identity.saved() && savePassword->isChecked())
        password->setPlaceholderText(text("将使用已保存的密码", "Using saved password"));
    profileDescription();
    appearance();
    setBusy(bool(session));
}

void Window::notice(const QString& message) {
    status->setObjectName(message.isEmpty() ? "muted" : "error");
    status->style()->unpolish(status);
    status->style()->polish(status);
    status->setText(message.isEmpty()
        ? text("仅允许加密桌面。无法验证 Mac 身份，请使用可信内网或 VPN。",
               "Encrypted desktop only. Mac identity is unverified. Use a trusted network or VPN.")
        : message);
}

void Window::setBusy(bool busy) {
    options->setEnabled(!busy);
    more->setEnabled(!busy);
    if (busy) stages.start(150);
    else stages.stop();
    language->setEnabled(!busy);
    connectButton->setText(busy ? text("取消连接", "Cancel") : text("连接到 Mac  →", "Connect to Mac  →"));
    notice({});
    if (busy) status->setText(text("正在连接，等待加密画面…", "Connecting and waiting for an encrypted desktop…"));
}

} // namespace fit
