#include "window.hpp"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QStyle>

namespace fit {
namespace {
bool acceptable(QSize size) {
    return size.width() > 0 && size.height() > 0 && qint64(size.width()) * size.height() <= 16000000;
}

QImage readPicture(const std::string& bytes) {
    QBuffer buffer;
    buffer.setData(QByteArray::fromRawData(bytes.data(), bytes.size()));
    buffer.open(QIODevice::ReadOnly);
    auto format = QImageReader::imageFormat(&buffer);
    if (format != "png" && format != "jpeg" && format != "tiff") return {};
    QImageReader reader(&buffer, format);
    if (!acceptable(reader.size())) return {};
    return reader.read();
}
} // namespace

void Window::tip(const QString& message) {
    toast->setText(message);
    toast->adjustSize();
    toast->move((screen->width() - toast->width()) / 2, screen->height() - toast->height() - 26);
    toast->raise();
    toast->show();
    toastTimer.start(3200);
}

void Window::setupClipboard() {
    toast = new QLabel(screen);
    toast->setObjectName("clipboardTip");
    toast->setTextFormat(Qt::PlainText);
    toast->setAttribute(Qt::WA_TransparentForMouseEvents);
    toast->setStyleSheet("background:#26364d;color:white;border-radius:8px;padding:10px 18px;");
    toast->hide();
    for (auto timer : {&timeout, &delayedCopy, &toastTimer}) timer->setSingleShot(true);
    connect(&toastTimer, &QTimer::timeout, toast, &QLabel::hide);
    connect(clipboardMenu, &QMenu::aboutToShow, this, &Window::clipMenu);
    connect(locked, &QPushButton::clicked, this, &Window::sharingChanged);
    connect(screen, &Screen::pasteRequested, this, [this] { push(true); });
    connect(screen, &Screen::copyRequested, this, [this] {
        cancelClipboard();
        pending = Pending::Copy;
        watchClipboard();
        delayedCopy.start(250);
    });
    connect(screen, &Screen::cancelPaste, this, [this] {
        if (pending == Pending::Paste || pending == Pending::Copy) cancelClipboard();
    });
    connect(&delayedCopy, &QTimer::timeout, this, [this] {
        if (!clipboardChanged && screen->hasFocus() && isActiveWindow()) pull();
        else cancelClipboard();
    });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (pending == Pending::Idle) return;
        // Wayland can acknowledge a prior setText after a new request starts.
        // Only ignore a notification for the very same locally owned object.
        auto clipboard = QGuiApplication::clipboard();
        if (localOwner && clipboard->ownsClipboard() && clipboard->mimeData() == localOwner.data()) return;
        clipboardChanged = true;
    });
    connect(&timeout, &QTimer::timeout, this, [this] {
        cancelClipboard();
        tip(text("剪贴板请求超时。", "Clipboard request timed out."));
    });
}

void Window::watchClipboard() {
    auto clipboard = QGuiApplication::clipboard();
    localOwner = clipboard->ownsClipboard() ? clipboard->mimeData() : nullptr;
    clipboardChanged = false;
}

void Window::sharingChanged() {
    cancelClipboard();
    const bool available = session && session->appleClipboard && session->encrypted && !locked->isChecked();
    clipButton->setEnabled(available);
    const bool active = sharing && available;
    clipButton->setProperty("active", active);
    clipButton->style()->unpolish(clipButton);
    clipButton->style()->polish(clipButton);
    screen->allowClipboard(active);
    if (session) session->setClipboardEnabled(active);
    clipButton->setToolTip(active ? text("共享已开启", "Sharing enabled") :
                           available ? text("单击可重新开启共享。", "Click to enable sharing again.") :
                           text("在连接前开启共享，退出只读后可用。", "Enable sharing before connecting and exit view only."));
}

void Window::cancelClipboard() {
    delayedCopy.stop();
    timeout.stop();
    localOwner.clear();
    pending = Pending::Idle;
}

void Window::clipMenu() {
    clipboardMenu->clear();
    auto toggle = clipboardMenu->addAction(text("共享剪贴板", "Share clipboard"), this, [this] {
        sharing = !sharing;
        sharingChanged();
    });
    toggle->setCheckable(true);
    toggle->setChecked(sharing);
    if (!sharing) return;
    clipboardMenu->addSeparator();
    clipboardMenu->addAction(text("取回 Mac 文字    F6", "Get Mac text    F6"), this, [this] { pull(); });
    clipboardMenu->addAction(text("发送本机文字    F7", "Send local text    F7"), this, [this] { push(); });
    clipboardMenu->addSeparator();
    clipboardMenu->addAction(text("取回 Mac 图片", "Get Mac image"), this, [this] { pull(true); });
    clipboardMenu->addAction(text("发送本机图片", "Send local image"), this, [this] { push(false, true); });
}

void Window::pull(bool image) {
    if (!session || !sharing || !clipButton->isEnabled()) return;
    cancelClipboard();
    watchClipboard();
    pending = image ? Pending::Image : Pending::Pull;
    timeout.start(12000);
    if (image) session->image();
    else session->pullClipboard();
}

void Window::push(bool paste, bool image) {
    if (!session || !sharing || !clipButton->isEnabled()) return;
    cancelClipboard();
    auto clipboard = QGuiApplication::clipboard();
    const auto* data = clipboard->mimeData();
    if (!data || data->hasUrls())
        return tip(text("请选择纯文字或图片，暂不传输文件。", "Select plain text or an image. Files are not supported."));
    if (image) {
        auto picture = clipboard->image();
        if (!acceptable(picture.size())) return tip(text("没有可发送的图片或图片过大。", "Image missing or too large."));
        QBuffer png;
        png.open(QIODevice::WriteOnly);
        if (!picture.save(&png, "PNG") || png.size() > qint64(imageLimit))
            return tip(text("图片无法编码或超过 12 MiB。", "Cannot encode image or size exceeds 12 MiB."));
        session->image(png.data().toStdString());
    } else {
        auto value = checkedText(clipboard->text().toStdString());
        if (value.code != ClipCode::Text)
            return tip(text("请先复制纯文字，最多 64 KiB。", "Copy plain text first, up to 64 KiB."));
        session->pushClipboard(std::move(value.text));
    }
    pending = paste ? Pending::Paste : Pending::Send;
    watchClipboard();
    timeout.start(12000);
}

void Window::clipboardResult(ClipResult result) {
    auto request = pending;
    if (request == Pending::Idle || request == Pending::Copy) return;
    cancelClipboard();
    if (clipboardChanged)
        return tip(text("已保留本机新复制的内容。", "Kept newer local clipboard content."));
    if (!isActiveWindow() || !sharing || locked->isChecked())
        return tip(text("窗口失去焦点或共享已暂停，已取消。", "Focus lost or sharing paused. Canceled."));
    if (request == Pending::Pull && result.code == ClipCode::Text) {
        QGuiApplication::clipboard()->setText(QString::fromStdString(result.text));
        tip(text("文字已复制到本机。", "Text copied to this computer."));
    } else if (request == Pending::Image && result.code == ClipCode::Image) {
        auto image = readPicture(result.text);
        if (image.isNull()) return tip(text("图片过大或格式不支持。", "Unsupported or oversized image."));
        QGuiApplication::clipboard()->setImage(image);
        tip(text("图片已复制到本机。", "Image copied to this computer."));
    } else if (request == Pending::Paste && result.code == ClipCode::Sent) {
        screen->paste();
    } else if (result.code == ClipCode::Sent || result.code == ClipCode::ImageSent) {
        tip(text("已发送到 Mac 剪贴板。", "Sent to the Mac clipboard."));
    } else if (result.code == ClipCode::Mismatch) {
        tip(text("Mac 返回内容不一致，未粘贴。", "Clipboard mismatch. Paste canceled."));
    } else if (result.code == ClipCode::TooLarge) {
        tip(text("剪贴板内容过大。", "Clipboard content is too large."));
    } else {
        tip(text("剪贴板为空或格式不支持。", "Clipboard empty or unsupported."));
    }
}

} // namespace fit
