#include "window.hpp"
#include "mac_keys.hpp"
#include "platform.hpp"
#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QMessageBox>

namespace fit {

void Window::sendText(QString input) {
    if (!session || locked->isChecked() || !sharing || transfer)
        return tip(text("请先允许共享文字并等待传输结束。", "Allow text sharing and wait for the transfer to finish."));
    auto value = checkedText(input.toStdString());
    if (value.code != ClipCode::Text) return tip(text("请输入不超过 64 KiB 的文字。", "Enter up to 64 KiB of text."));
    cancelClipboard();
    screen->setFocus();
    pending = Pending::Paste;
    watchClipboard();
    timeout.start(10000);
    session->pushClipboard(std::move(value.text));
}

void Window::details() {
    if (!session) return;
    auto p = session->picture();
    auto t = session->connectionProgress();
    auto device = host->text().trimmed();
    auto format = session->encoding.load();
    auto codec = format == 100 ? "HEVC" : format == 123 ? "H.264" :
                 format == 1011 ? "DCT" : format == 6 ? "Zlib" : "RFB";
    auto info = displayMode->currentText() + " · " + codec + " · " +
        (session->hardwareDecode ? "VA-API" : "CPU") + "\n";
    info += text("首帧 %1 ms · 往返 %2 ms · 解码 %3 ms\n", "First frame %1 ms · RTT %2 ms · Decode %3 ms\n")
            .arg(t.started[size_t(Phase::Desktop)] - t.started[0]).arg(session->rttUs / 1000.).arg(session->decodeUs / 1000.);
    info += text("画面 %1 帧 · 已接收 %2\n", "%1 frames · Received %2\n")
            .arg(session->updates).arg(QLocale().formattedDataSize(session->bytes));
    if (p.canResize) info += text("图像 %1 × %2 · 桌面 %3 × %4\n", "Pixels %1 × %2 · Desktop %3 × %4\n")
            .arg(p.display.pixels.x).arg(p.display.pixels.y).arg(p.display.logical.x).arg(p.display.logical.y);
    if (session->mediaActive) {
        info += text("丢包 %1 · 乱序恢复 %2 · 等待 %3 ms\n", "Lost %1 · Reordered %2 · Wait %3 ms\n")
                .arg(session->videoMissing).arg(session->videoRecovered).arg(session->reorderWaitMs);
        info += session->muted ? text("已静音", "Muted") : session->soundError ? text("音频不可用", "Audio unavailable") :
                session->audioOutput == AudioState::OutputError ? text("播放设备不可用", "Audio output unavailable") :
                session->audioFrames ? text("已解码音频", "Audio decoded") : text("等待音频", "Waiting for audio");
        info += QString(" · %1 AAC\n").arg(session->audioFrames);
    }
    info += text("已加密。无法验证 Mac 身份。", "Encrypted. Mac identity unverified.");
    QMessageBox box(QMessageBox::Information, text("连接详情", "Connection details"), device + "\n" + info, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    auto copy = box.addButton(text("复制诊断摘要（不含地址）", "Copy without address"), QMessageBox::ActionRole);
    box.exec();
    if (box.clickedButton() == copy) QApplication::clipboard()->setText("CorgiDesk " CORGIDESK_VERSION " · Linux\n" + info);
}

void Window::endSession() {
    if (!session || lockTarget) return;
    if (transfer && QMessageBox::question(this, "CorgiDesk",
        text("传输尚未完成，取消并断开？", "Cancel the transfer and disconnect?"),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    if (askLock && !locked->isChecked()) return requestLock(true);
    disconnectMac();
}

void Window::requestLock(bool disconnect) {
    if (!session || locked->isChecked() || lockTarget) return;
    auto prompt = disconnect ?
        text("请求锁屏后断开？Mac 不会回报锁屏结果。选“否”仅断开。", "Request a lock before disconnecting? The Mac cannot confirm it. Choose No to disconnect only.") :
        text("向 Mac 发送锁屏快捷键？请核对远程画面。", "Send the lock shortcut? Check the remote screen.");
    auto answer = QMessageBox::question(this, text("请求锁屏", "Request lock"), prompt,
                        QMessageBox::Yes | QMessageBox::Cancel | (disconnect ? QMessageBox::No : QMessageBox::NoButton),
                        QMessageBox::Cancel);
    if (disconnect && answer == QMessageBox::No) return disconnectMac();
    if (!session || answer != QMessageBox::Yes || locked->isChecked() || session->interrupted) return;
    screen->release();
    disconnectAfterLock = disconnect;
    lockTarget = session->locksSent + 1;
    session->lockScreen();
    lockTimer.disconnect(this);
    connect(&lockTimer, &QTimer::timeout, this, [this, deadline = ticks() + 3000] {
        if (!session) return;
        bool sent = session->locksSent >= lockTarget;
        if (!sent && ticks() < deadline) return;
        lockTimer.stop();
        lockTarget = 0;
        auto msg = sent ? text("快捷键已发出，未确认 Mac 已锁屏。", "Shortcut sent. Lock not confirmed.") :
                          text("无法确认快捷键已发出，请在 Mac 上核对。", "Shortcut not confirmed. Check the Mac.");
        if (sent && disconnectAfterLock) disconnectMac(msg);
        else {
            tip(msg);
            if (closing) {
                closing = false;
                Q_EMIT closeCanceled();
            }
        }
    });
    lockTimer.start(50);
}

void Window::sessionActions() {
    auto toggle = [this](QMenu* menu, const QString& label, bool checked, auto callback) {
        auto a = menu->addAction(label, this, callback);
        a->setCheckable(true);
        a->setChecked(checked);
        return a;
    };
    mac->addAction(text("新会话    %1", "New session    %1").arg(Screen::keyName(screen->keys.value(Screen::NewTab))), this, &Window::newSession);
    mac->addAction(text("连接详情…", "Connection details…"), this, &Window::details);
    if (session->mediaActive) {
        toggle(mac, text("播放 Mac 声音", "Play Mac audio"), !session->muted, [this](bool enabled) {
            if (session) session->muted = !enabled;
        });
    }
    auto remote = mac->addMenu(text("远程操作", "Remote actions"));
    remote->setEnabled(!locked->isChecked() && !session->interrupted);
    remote->addAction(text("释放按键", "Release keys"), this, [this] {
        screen->release();
        if (session) session->release(true);
    });
    remote->addAction(text("请求锁屏…", "Request lock…"), this, [this] { requestLock(false); });
    remote->addAction(text("请求锁屏后断开…", "Lock request and disconnect…"), this, [this] { requestLock(true); });
    toggle(remote, text("断开前询问锁屏", "Ask before disconnecting"), askLock, [this](bool on) { askLock = on; });
    remote->addAction(text("打开苹果菜单…", "Open Apple menu…"), this, [this] {
        if (session && !locked->isChecked()) session->openAppleMenu();
    });
    auto keys = mac->addMenu(text("键盘和鼠标", "Keyboard and mouse"));
    keys->addAction(text("自定义快捷键…", "Customize shortcuts…"), this, &Window::configureKeys);
    toggle(keys, text("左 Ctrl 映射为 Command", "Map left Ctrl to Command"), mapCtrl->isChecked(), [this](bool on) {
        mapCtrl->setChecked(on);
        screen->mapControl(on);
    });
    toggle(keys, text("使用 Linux 输入法", "Use Linux input method"), screen->localInput, [this](bool on) {
        screen->localInput = on;
        screen->setAttribute(Qt::WA_InputMethodEnabled, on);
    });
    toggle(keys, text("特殊字符用粘贴", "Paste special characters"), screen->pasteSymbols, [this](bool on) {
        screen->pasteSymbols = on;
    })->setEnabled(sharing);
    keys->addAction(text("发送一段文字…", "Send and paste text…"), this, [this] {
        auto input = QInputDialog::getMultiLineText(this, "CorgiDesk",
            text("确定后替换 Mac 剪贴板，回读一致才粘贴。", "Replace the Mac clipboard and paste after verification."));
        if (!input.isEmpty()) sendText(input);
    })->setEnabled(sharing && !locked->isChecked());
    toggle(keys, text("反向滚动", "Reverse scrolling"), screen->reverseScroll, [this](bool on) { screen->reverseScroll = on; settings.setValue("reverseScroll", on); });
    toggle(keys, text("反向滚动触控板", "Reverse touchpad"), screen->reverseTouch, [this](bool on) {
        screen->reverseTouch = on;
        settings.setValue("reverseTouch", on);
    });
    toggle(keys, text("侧键切换空间", "Side buttons switch Spaces"), screen->spaces, [this](bool on) { screen->spaces = on; });
    keys->addAction(text("滚动速度…", "Scroll speed…"), this, [this] {
        screen->scrollSpeed = QInputDialog::getInt(this, "CorgiDesk", text("滚动速度（%）", "Scroll speed (%)"),
                                                  screen->scrollSpeed, 25, 300, 25);
        settings.setValue("scrollSpeed", screen->scrollSpeed);
    });
    keys->addAction(text("触控板速度…", "Touchpad speed…"), this, [this] {
        screen->touchSpeed = QInputDialog::getInt(this, "CorgiDesk", text("触控板速度（%）", "Touchpad speed (%)"),
                                                 screen->touchSpeed, 25, 300, 25);
        settings.setValue("touchSpeed", screen->touchSpeed);
    });
    toggle(keys, text("本次强制退出用苹果菜单", "Use Apple menu for Force Quit this session"), screen->forceQuitViaMenu,
           [this](bool on) { screen->forceQuitViaMenu = on; });
    auto chords = mac->addMenu(text("发送 Mac 快捷键", "Send Mac shortcut"));
    chords->setEnabled(remote->isEnabled());
    QStringList names{text("切换应用", "Switch apps"), "Spotlight", text("强制退出窗口", "Force Quit window"),
                      "F8", "F9", "F10", "F11", text("聚焦菜单栏", "Focus menu bar"),
                      text("上一个空间", "Previous Space"), text("下一个空间", "Next Space")};
    for (int i = 0; i < names.size(); ++i)
        chords->addAction(names[i], this, [this, i] {
            if (!session || locked->isChecked()) return;
            if (i == Screen::ForceQuit - Screen::SwitchApps && screen->forceQuitViaMenu) session->openAppleMenu();
            else session->shortcut(i);
        });
    auto picture = session->picture();
    if (picture.canResize) {
        auto modes = mac->addMenu(text("虚拟屏幕尺寸", "Virtual display size"));
        modes->setEnabled(picture.resizeStatus != ResizeStatus::Pending && !locked->isChecked());
        for (bool retina : {false, true}) {
            modes->addAction(retina ? text("匹配窗口 · Retina", "Match window · Retina") : text("匹配窗口", "Match window"),
                             this, [this, retina] {
                auto ratio = screen->devicePixelRatioF();
                auto mode = matchDisplay({qRound(screen->width() * ratio), qRound(screen->height() * ratio)},
                                         qRound(96 * ratio), retina);
                if (mode && session) session->resizeDisplay(*mode);
            });
            for (auto logical : {Point{1280, 720}, Point{1600, 900}, Point{1920, 1080}}) {
                DisplayMode mode{retina ? Point{2 * logical.x, 2 * logical.y} : logical, logical};
                auto title = QString("%1 × %2").arg(logical.x).arg(logical.y) + (retina ? " · Retina" : "");
                toggle(modes, title, picture.display == mode, [this, mode] { if (session) session->resizeDisplay(mode); });
            }
        }
    }
    mac->addSeparator();
}
} // namespace fit
