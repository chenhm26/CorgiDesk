#include "window.hpp"
#include <QDialogButtonBox>
#include <QMessageBox>

#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QStyle>
#include "platform.hpp"

namespace fit {
namespace {
QByteArray signature(const ClipResult& result) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray(1, char(result.code)));
    auto add = [&](const std::string& value) {
        hash.addData(QByteArray::fromRawData(value.data(), value.size()));
        hash.addData(QByteArray(1, 0));
    };
    add(result.text);
    for (auto& path : result.paths) add(path);
    return hash.result();
}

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
    toast->setMaximumWidth(std::max(160, screen->width() - 24));
    toast->setWordWrap(true);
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
    connect(screen, &Screen::committed, this, &Window::sendText);
    connect(screen, &Screen::copyRequested, this, [this] {
        if (transfer) return;
        cancelClipboard();
        pending = Pending::Copy;
        watchClipboard();
        timeout.start(10000);
        session->copyFromMac(); // Queue before C, without delaying the actual key.
    });
    connect(screen, &Screen::cancelPaste, this, [this] {
        if (pending == Pending::Paste || pending == Pending::Copy || pending == Pending::AutoCopy ||
            pending == Pending::FinderBefore || pending == Pending::FinderAfter) cancelClipboard();
    });
    connect(&delayedCopy, &QTimer::timeout, this, [this] {
        if (clipboardChanged || !clipboardFocused() || (!finderDialog && !screen->hasFocus())) return cancelClipboard();
        if (!session || (pending != Pending::Copy && pending != Pending::FinderAfter)) return;
        if (session->interrupted || copyTarget != session->clipboardTarget())
            return clipboardResult({ClipCode::ScreenChanged});
        if (pending == Pending::Copy) pending = Pending::AutoCopy;
        timeout.start(12000);
        session->copyFromMac();
    });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (pending == Pending::Idle) return;
        // Wayland can acknowledge a prior setText after a new request starts.
        // Only ignore a notification for the very same locally owned object.
        auto clipboard = QGuiApplication::clipboard();
        if (localOwner && clipboard->ownsClipboard() && clipboard->mimeData() == localOwner.data()) return;
        clipboardChanged = true;
        if (transfer && transfer->toClipboard) stopFiles(ClipCode::Changed);
    });
    connect(&timeout, &QTimer::timeout, this, [this] {
        if (pending == Pending::Drop || pending == Pending::Directory || pending == Pending::Retry) return fileResult({ClipCode::Timeout});
        cancelClipboard();
        tip(text("剪贴板请求超时。", "Clipboard request timed out."));
    });
}

void Window::watchClipboard() {
    copyTarget = session->clipboardTarget();
    auto clipboard = QGuiApplication::clipboard();
    localOwner = clipboard->ownsClipboard() ? clipboard->mimeData() : nullptr;
    clipboardChanged = false;
}

void Window::sharingChanged() {
    if (transfer) stopFiles(ClipCode::Changed);
    cancelClipboard();
    if (locked->isChecked()) sharing = false;
    if (!sharing) {
        allowFiles = false;
        screen->pasteSymbols = false;
    }
    const bool available = session && session->appleClipboard && session->encrypted && !locked->isChecked();
    clipButton->setEnabled(available);
    const bool active = sharing && available;
    if (!active || !allowFiles) readyFiles.reset();
    clipButton->setProperty("active", active);
    clipButton->style()->unpolish(clipButton);
    clipButton->style()->polish(clipButton);
    screen->allowClipboard(active);
    screen->enableFiles(active && allowFiles && session->appleFiles);
    if (session) session->setClipboardScope(!active ? ClipboardScope::Off :
                                            allowFiles ? ClipboardScope::All : ClipboardScope::Text);
    clipButton->setToolTip(active ? text("共享已开启", "Sharing enabled") :
                           available ? text("单击可重新开启共享。", "Click to enable sharing again.") :
                           text("只读或 Mac 不支持共享。", "View only or sharing unavailable."));
}

bool Window::clipboardFocused() const {
    if (!foregroundSession) return false;
    if (finderDialog) return finderDialog->isActiveWindow() && QApplication::activeModalWidget() == finderDialog;
    return isActiveWindow();
}

void Window::cancelClipboard() {
    if (session && pending != Pending::Idle) session->cancelClipboardRequest();
    copyBefore.clear();
    copyRetried = false;
    delayedCopy.stop();
    timeout.stop();
    localOwner.clear();
    pending = Pending::Idle;
    if (auto dialog = finderDialog.data()) {
        finderDialog.clear();
        if (dialog->isVisible()) dialog->reject();
    }
}

bool Window::mayRevoke() {
    if (!transfer) return true;
    return QMessageBox::question(this, "CorgiDesk", text("关闭共享会停止当前传输，继续？", "Stop the current transfer and revoke sharing?"),
                                 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes;
}

void Window::shareOptions() {
    if (session || readOnly->isChecked()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(text("本次共享设置", "Sharing for this session"));
    auto page = new QVBoxLayout(&dialog);
    auto allow = new QCheckBox(text("允许文字", "Allow text"));
    auto extra = new QCheckBox(text("同时允许图片和文件", "Also allow images and files"));
    auto cross = new QCheckBox(text("快捷键跨设备复制粘贴（默认左 Ctrl+C / V）", "Share using shortcuts (default left Ctrl+C / V)"));
    allow->setChecked(share->isChecked());
    extra->setChecked(initialFiles);
    cross->setChecked(screen->crossKeys);
    page->addWidget(allow);
    for (auto box : {extra, cross}) {
        page->addWidget(box);
        box->setEnabled(allow->isChecked());
        connect(allow, &QCheckBox::toggled, box, &QCheckBox::setEnabled);
    }
    auto done = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(done, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(done, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    page->addWidget(done);
    if (dialog.exec() != QDialog::Accepted) return;
    share->setChecked(allow->isChecked());
    initialFiles = share->isChecked() && extra->isChecked();
    screen->crossKeys = cross->isChecked();
    share->setText(initialFiles ? text("共享文字、图片和文件", "Text, images and files") :
                                   text("本次共享文字", "Share text this session"));
}

void Window::clipMenu() {
    clipboardMenu->clear();
    auto toggle = clipboardMenu->addAction(text("允许文字", "Allow text"), this, [this] {
        if ((sharing && !mayRevoke()) || !session) return;
        sharing = !sharing;
        sharingChanged();
    });
    toggle->setObjectName("allowText");
    toggle->setCheckable(true);
    toggle->setChecked(sharing);
    if (!sharing) return addTasks(clipboardMenu);
    auto files = clipboardMenu->addAction(text("同时允许图片和文件", "Also allow images and files"), this, [this] {
        if ((allowFiles && !mayRevoke()) || !session) return;
        allowFiles = !allowFiles;
        sharingChanged();
    });
    files->setObjectName("allowFiles");
    files->setCheckable(true);
    files->setChecked(allowFiles);
    auto cross = clipboardMenu->addAction(text("快捷键跨设备复制粘贴（默认左 Ctrl+C / V）", "Share using shortcuts (default left Ctrl+C / V)"), this, [this](bool on) {
        screen->crossKeys = on;
        if (pending == Pending::Paste || pending == Pending::AutoCopy || pending == Pending::Copy) cancelClipboard();
    });
    cross->setObjectName("crossKeys");
    cross->setCheckable(true);
    cross->setChecked(screen->crossKeys);
    cross->setEnabled(mapCtrl->isChecked());
    if (transfer) return fileMenu();
    clipboardMenu->addSeparator();
    clipboardMenu->addAction(text("取回 Mac 文字    %1", "Get Mac text    %1").arg(Screen::keyName(screen->keys[0])), this, [this] { pull(); });
    clipboardMenu->addAction(text("发送本机文字    %1", "Send local text    %1").arg(Screen::keyName(screen->keys[1])), this, [this] { push(); });
    clipboardMenu->addSeparator();
    auto get = clipboardMenu->addAction(text("取回 Mac 图片", "Get Mac image"), this, [this] { pull(true); });
    auto send = clipboardMenu->addAction(text("发送本机图片", "Send local image"), this, [this] { push(false, true); });
    get->setObjectName("getImage");
    send->setObjectName("sendImage");
    get->setEnabled(allowFiles);
    send->setEnabled(allowFiles);
    fileMenu();
}

void Window::pull(bool image) {
    if (!session || !sharing || !clipButton->isEnabled() || (image && !allowFiles) ||
        transfer) return;
    cancelClipboard();
    watchClipboard();
    pending = image ? Pending::Image : Pending::Pull;
    timeout.start(12000);
    if (image) session->image();
    else session->pullClipboard();
}

void Window::push(bool paste, bool image) {
    if (!session || !sharing || !clipButton->isEnabled() || (image && !allowFiles) ||
        transfer) return;
    cancelClipboard();
    auto clipboard = QGuiApplication::clipboard();
    const auto* data = clipboard->mimeData();
    if (!data) return;
    if (data->hasUrls() && std::ranges::any_of(data->urls(), [](const QUrl& url) { return url.isLocalFile(); })) {
        if (paste && filesAllowed()) return prepareFiles(data->urls());
        return tip(text("在传输菜单中允许图片和文件后再粘贴。", "Allow images and files before pasting files."));
    }
    if (paste && !data->hasText() && data->hasImage()) {
        if (!allowFiles) return tip(text("请先允许图片和文件。", "Allow images and files first."));
        image = true;
    }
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
    if (request == Pending::Idle) return;
    if (result.code == ClipCode::ScreenChanged && request < Pending::Drop && request != Pending::Retry) {
        cancelClipboard();
        return tip(text("屏幕已切换或连接中断，操作已停止。请核对剪贴板。",
                        "Display changed or connection interrupted. Check the clipboard."));
    }
    if ((request == Pending::Copy || request == Pending::FinderBefore) &&
        (result.code == ClipCode::Invalid || result.code == ClipCode::Failed || result.code == ClipCode::Timeout ||
         result.code == ClipCode::Unsupported || result.code == ClipCode::Busy || result.code == ClipCode::Changed)) {
        cancelClipboard();
        return tip(text("无法核对原内容，已保留本机剪贴板。", "Could not verify the previous contents. Local clipboard unchanged."));
    }
    if (request == Pending::FinderBefore || request == Pending::FinderAfter) {
        if (!filesAllowed() || !finderDialog || !clipboardFocused() || clipboardChanged)
            return cancelClipboard();
        if (request == Pending::FinderBefore) {
            copyBefore = signature(result);
            pending = Pending::FinderAfter;
            session->release();
            session->key(-11, 0xffeb, true);
            session->key(-12, 'c', true);
            session->key(-12, 'c', false);
            session->key(-11, 0xffeb, false);
            delayedCopy.start(350);
            return;
        }
        if (signature(result) == copyBefore || result.code != ClipCode::Path) {
            cancelClipboard();
            return tip(text("未取得新选区。可在访达拷贝后选择“另存已拷贝的项目”。",
                            "No new selection. Copy in Finder and choose Save copied items."));
        }
        pending = Pending::Save;
        return fileResult(std::move(result));
    }
    if (request == Pending::Copy) {
        copyBefore = signature(result);
        delayedCopy.start(250);
        return;
    }
    if (request == Pending::AutoCopy && (result.code == ClipCode::Empty || signature(result) == copyBefore)) {
        if (!copyRetried) {
            copyRetried = true;
            pending = Pending::Copy;
            delayedCopy.start(250);
            return;
        }
        cancelClipboard();
        return tip(text("Mac 剪贴板未变化，已保留本机内容。", "Mac clipboard unchanged. Kept local content."));
    }
    if (request == Pending::Retry || request >= Pending::Drop) return fileResult(std::move(result));
    cancelClipboard();
    if (clipboardChanged)
        return tip(text("已保留本机新复制的内容。", "Kept newer local clipboard content."));
    if (!foregroundSession || !isActiveWindow() || !sharing || locked->isChecked())
        return tip(text("窗口失去焦点或共享已暂停，已取消。", "Focus lost or sharing paused. Canceled."));
    if (request == Pending::AutoCopy && result.code == ClipCode::Path && filesAllowed()) {
        receiveFiles(result.paths, true);
    } else if ((request == Pending::Pull || request == Pending::AutoCopy) && result.code == ClipCode::Text) {
        QGuiApplication::clipboard()->setText(QString::fromStdString(result.text));
        tip(text("文字已复制到本机。", "Text copied to this computer."));
    } else if (request == Pending::Image && result.code == ClipCode::Image) {
        auto image = readPicture(result.text);
        if (image.isNull()) return tip(text("图片过大或格式不支持。", "Unsupported or oversized image."));
        QGuiApplication::clipboard()->setImage(image);
        tip(text("图片已复制到本机。", "Image copied to this computer."));
    } else if (request == Pending::Paste && (result.code == ClipCode::Sent || result.code == ClipCode::ImageSent)) {
        screen->paste();
    } else if (result.code == ClipCode::Sent || result.code == ClipCode::ImageSent) {
        tip(text("已发送到 Mac 剪贴板。", "Sent to the Mac clipboard."));
    } else if (result.code == ClipCode::NeedsTransfer) {
        tip(text("请先允许图片和文件。", "Allow images and files first."));
    } else if (result.code == ClipCode::FinderName) {
        tip(text("只取得名称，请在访达拷贝路径后选择另存。", "Only a name was received. Copy the path in Finder and choose Save."));
    } else if (result.code == ClipCode::Mismatch) {
        tip(text("Mac 返回内容不一致，未粘贴。", "Clipboard mismatch. Paste canceled."));
    } else if (result.code == ClipCode::TooLarge) {
        tip(text("剪贴板内容过大。", "Clipboard content is too large."));
    } else {
        tip(text("剪贴板为空或格式不支持。", "Clipboard empty or unsupported."));
    }
}

} // namespace fit
