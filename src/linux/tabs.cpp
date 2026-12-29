#include "tabs.hpp"
#include "appimage.hpp"

#include <QCloseEvent>
#include <QShortcut>
#include <QMessageBox>
#include <QNetworkInterface>
#include "transport.hpp"

namespace fit {

Sessions::Sessions(std::shared_ptr<LinuxWorkspace> shared) : Sessions(std::move(shared), nullptr) {}

Sessions::Sessions(std::shared_ptr<LinuxWorkspace> shared, Window* initial) : workspace(std::move(shared)) {
    workspace->windows.append(this);
    setTabsClosable(true);
    setTabBarAutoHide(true);
    setDocumentMode(true);
    setMovable(true);
    setElideMode(Qt::ElideRight);
    setWindowIcon(QIcon(":/assets/icon.svg"));
    connect(this, &QTabWidget::currentChanged, this, &Sessions::activate);
    connect(this, &QTabWidget::tabCloseRequested, this, [this](int index) {
        setCurrentIndex(index);
        static_cast<Window*>(widget(index))->closeSession();
    });
    new QShortcut(QKeySequence("F12"), this, [this] { addSession(); });
    new QShortcut(QKeySequence("Ctrl+Tab"), this, [this] {
        if (count() > 1) setCurrentIndex((currentIndex() + 1) % count());
    });
    new QShortcut(QKeySequence("Ctrl+Shift+Tab"), this, [this] {
        if (count() > 1) setCurrentIndex((currentIndex() + count() - 1) % count());
    });
    new QShortcut(QKeySequence("Ctrl+F4"), this, [this] {
        if (auto active = currentWidget()) static_cast<Window*>(active)->closeSession();
    });
    if (initial) adopt(initial);
    else addSession();
    resize(900, 580);
}

Sessions::~Sessions() {
    workspace->windows.removeAll(this);
}

void Sessions::addSession() {
    if (!closingAll) adopt(new Window(workspace));
}

void Sessions::adopt(Window* view) {
    connect(view, &Window::newSession, this, &Sessions::addSession);
    connect(view, &Window::closeCanceled, this, [this] { closingAll = false; });
    connect(view, &Window::closeRequested, this, [this, view] {
        removeTab(indexOf(view));
        view->deleteLater();
        QTimer::singleShot(0, this, &Sessions::closeNext);
    });
    auto rename = [this, view](QString title) {
        int index = indexOf(view);
        if (index < 0) return;
        setTabText(index, title.section(" · ", 0, 0).replace('&', "&&"));
        setTabToolTip(index, title.toHtmlEscaped());
        if (view == currentWidget()) setWindowTitle(title);
    };
    connect(view, &Window::windowTitleChanged, this, rename);
    setCurrentIndex(addTab(view, view->windowTitle()));
    rename(view->windowTitle());
    auto screen = view->findChild<Screen*>();
    if (screen->isVisibleTo(view)) screen->setFocus();
    else view->findChild<QLineEdit*>("host")->setFocus();
}

void Sessions::moveSession(Window* view, Sessions* destination) {
    if (!available() || currentWidget() != view || destination == this) return;
    if (destination) {
        if (!workspace->windows.contains(destination) || !destination->available()) return;
    } else if (count() < 2) return;

    if (isFullScreen()) showNormal();
    view->foreground(false);
    view->disconnect(this);
    removeTab(indexOf(view));
    if (destination) {
        destination->adopt(view);
        if (destination->isMinimized()) destination->showNormal();
    } else {
        destination = new Sessions(workspace, view);
        destination->setAttribute(Qt::WA_DeleteOnClose);
        destination->resize(size());
        destination->move(pos() + QPoint(28, 28));
        destination->show();
    }
    destination->raise();
    destination->activateWindow();
    if (!count()) close();
}

void Window::windowActions(QMenu* menu) {
    auto from = dynamic_cast<Sessions*>(window());
    if (!from || !from->available() || closing || lockTarget || review || finderDialog) return;
    if (from->count() > 1) {
        menu->addAction(text("移到新窗口", "Move to new window"), this, [this, from] {
            if (from == window()) from->moveSession(this, nullptr);
        })->setObjectName("detachTab");
        return;
    }
    for (auto other : workspace->windows) {
        if (other == from || !other->available()) continue;
        auto label = text("合并到窗口 %1", "Merge into window %1").arg(other->windowTitle().replace('&', "&&"));
        menu->addAction(label, this, [this, from, target = QPointer<Sessions>(other)] {
            if (from == window() && target) from->moveSession(this, target);
        })->setObjectName("mergeTab");
    }
}

void Sessions::activate() {
    for (int i = 0; i < count(); ++i)
        static_cast<Window*>(widget(i))->foreground(i == currentIndex());
    if (currentWidget()) setWindowTitle(currentWidget()->windowTitle());
}

void Sessions::changeEvent(QEvent* event) {
    QTabWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::ActivationChange) activate();
}

void Sessions::closeNext() {
    if (!count()) {
        close();
        return;
    }
    if (closingAll) static_cast<Window*>(currentWidget())->closeSession();
}

void Sessions::closeEvent(QCloseEvent* event) {
    if (!count()) {
        closingAll = true;
        workspace->windows.removeAll(this);
        if (workspace->windows.isEmpty() && workspace->upgrade) {
            auto pending = std::move(workspace->upgrade);
            const auto result = pending->install(CORGIDESK_VERSION);
            if (result != update::Error::None) {
                QMessageBox::warning(this, "CorgiDesk", workspace->english ?
                    "AppImage update failed. Check the current file, backup and folder permissions." :
                    "未能更新 AppImage。请核对原文件、已有备份和文件夹权限。");
            }
        }
        return event->accept();
    }
    event->ignore();
    if (closingAll) return;
    closingAll = true;
    closeNext();
}

bool Window::offerSession() {
    QList<Window*> candidates;
    for (auto group : workspace->windows) {
        if (!group->available()) continue;
        for (int i = 0; i < group->count(); ++i)
            candidates.append(static_cast<Window*>(group->widget(i)));
    }
    auto requested = parseEndpoint(host->text().toCaseFolded().toStdWString());
    QPointer<Window> match;
    for (auto other : candidates) {
        if (!other || other == this || other->currentWidget() != other->desktop || other->closing ||
            !other->session || other->session->interrupted || other->session->done() ||
            parseEndpoint(other->host->text().toCaseFolded().toStdWString()) != requested ||
            other->user->text().trimmed() != user->text().trimmed() ||
            other->displayMode->currentIndex() != displayMode->currentIndex() ||
            other->locked->isChecked() != readOnly->isChecked() || other->allowFiles != initialFiles ||
            other->screen->crossKeys != screen->crossKeys || other->sharing != share->isChecked() || other->mapCtrl->isChecked() != mapCtrl->isChecked()) continue;
        auto path = other->session->addresses();
        if (!path || path->passwordRoute().empty()) continue;
        auto link = QNetworkInterface::interfaceFromName(QString::fromStdString(path->device));
        if (!link.flags().testFlag(QNetworkInterface::IsUp) || !std::ranges::any_of(link.addressEntries(),
            [path](const auto& entry) { return entry.ip() == QHostAddress(QString::fromStdString(path->local)); })) continue;
        if (match) {
            notice(text("有多个匹配标签，请手动选择。", "Multiple sessions match. Select a tab."));
            return true;
        }
        match = other;
    }
    if (!match) return false;
    auto answer = QMessageBox::question(this, "CorgiDesk",
        text("已有相同地址、账号和权限的会话，返回该标签？选择“否”可单独连接。",
             "A tab with the same address, account and permissions is open. Return to it? Choose No for a separate connection."),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer == QMessageBox::Yes && match && match->session && !match->session->done()) {
        auto group = dynamic_cast<Sessions*>(match->window());
        if (!group || !group->available()) return true;
        group->setCurrentWidget(match);
        if (group->isMinimized()) group->showNormal();
        group->raise();
        group->activateWindow();
        match->screen->setFocus();
    }
    return answer != QMessageBox::No;
}

void Window::closeSession() {
    if (closing) return;
    if (!session) {
        Q_EMIT closeRequested();
        return;
    }
    if (lockTarget) {
        Q_EMIT closeCanceled();
        return;
    }
    closing = true;
    if (currentWidget() == login) return disconnectMac();
    endSession();
    if (closing && !lockTarget) {
        closing = false;
        Q_EMIT closeCanceled();
    }
}

void Window::foreground(bool active) {
    if (!active && foregroundSession) {
        reveal->setChecked(false);
        if (finderDialog) cancelClipboard();
        screen->release();
        if (pending != Pending::Idle && pending != Pending::File) clipboardChanged = true;
        if (pending == Pending::Directory || pending == Pending::Drop || pending == Pending::Retry) stopFiles(ClipCode::Changed);
    }
    if (active && !foregroundSession) loadKeys();
    foregroundSession = active;
    full->setText(window()->isFullScreen() ? text("退出全屏", "Exit full screen") : text("全屏", "Full screen"));
    if (!session || currentWidget() != desktop) return;
    session->background = !active || window()->isMinimized() || !isActiveWindow();
    session->suspend(window()->isMinimized());
}

} // namespace fit
