#include "window.hpp"
#include "transport.hpp"
#include <QtConcurrentRun>
#include <QFutureWatcher>
#include <QDateTime>
#include <QMessageBox>
#include <QListWidget>
#include <QInputDialog>
#include <QFormLayout>
#include <QDialogButtonBox>

namespace fit {

void Window::resetLogin() {
    identity = {};
    password->clear();
    reveal->setChecked(false);
    savePassword->setChecked(false);
}

void Window::selectDevice(const Recent& entry) {
    if (session) return;
    resetLogin();
    host->setText(entry.address);
    user->setText(entry.user);
    identity = entry;
    keyDevice(entry);
    saveHost->setChecked(true);
    saveUser->setChecked(!entry.user.isEmpty());
    savePassword->setChecked(entry.saved());
    share->setChecked(false);
    readOnly->setChecked(entry.viewOnly);
    mapCtrl->setChecked(entry.mapCtrl);
    displayMode->setCurrentIndex(entry.mode);
    if (entry.preset) profile[entry.preset - 1]->setChecked(true);
    automatic->setChecked(!entry.preset);
    updateLabels();
    if (entry.user.isEmpty()) user->setFocus();
    else if (entry.saved()) connectButton->setFocus();
    else password->setFocus();
}

void Window::recent(HistoryAction action, Recent entry) {
    if (keyring) return;
    std::shared_ptr<LoginSecret> secret;
    if (action == HistoryAction::Save || action == HistoryAction::Pin) {
        if (!parseEndpoint(host->text().toStdWString())) return notice(text("请先填写有效的 Mac 地址。", "Enter a valid Mac address first."));
        entry = {host->text().trimmed(), saveUser->isChecked() ? user->text().trimmed() : QString{},
                 QDateTime::currentSecsSinceEpoch()};
        entry.viewOnly = readOnly->isChecked();
        entry.mapCtrl = mapCtrl->isChecked();
        entry.mode = displayMode->currentIndex();
        entry.preset = automatic->isChecked() ? 0 : profile[1]->isChecked() ? 2 : profile[2]->isChecked() ? 3 : 1;
        if (auto route = session ? session->addresses() : nullptr) {
            entry.route = QString::fromStdString(route->passwordRoute());
            entry.wake = QString::fromStdString(route->hardware);
        }
        if (rememberSecret && entry.route.isEmpty())
            return tip(text("无法确认网络线路，未保存密码。", "Network path unavailable. Password not saved."));
        secret = std::move(rememberSecret);
    }
    keyring = g_cancellable_new();
    recentButton->setEnabled(false);
    auto work = new QFutureWatcher<HistoryResult>(this);
    connect(work, &QFutureWatcher<HistoryResult>::finished, this, [this, work, action, entry, saving = bool(secret)] {
        auto result = work->result();
        work->deleteLater();
        g_clear_object(&keyring);
        recentButton->setEnabled(true);
        if (!result.ok) {
            const auto error = text("密钥环操作失败，请核对系统密钥环。不会另存明文。", "Keyring operation failed. Check the keyring. No plaintext fallback.");
            if (currentWidget() == login) notice(error);
            else tip(error);
            return;
        }
        if (action == HistoryAction::Shortcuts) {
            if (host->text().trimmed() == entry.address && pinnedKeys) {
                deviceKeys = entry.keys;
                loadKeys();
                auto message = deviceKeys.isEmpty() ? text("此 Mac 已改用通用快捷键。", "Using general shortcuts.") :
                    text("已保存此 Mac 的快捷键。", "Saved shortcuts for this Mac.");
                if (session) tip(message);
                else status->setText(message);
            }
            return;
        }
        if ((action == HistoryAction::Pin || action == HistoryAction::Save) &&
            !result.items.empty() && host->text().trimmed() == entry.address) keyDevice(result.items.front());
        if (action == HistoryAction::Pin) {
            if (!session && !result.items.empty() && host->text().trimmed() == entry.address) {
                identity = result.items.front();
                saveHost->setChecked(true);
                notice({});
                status->setText(text("已保存到“我的 Mac”。", "Saved in My Macs."));
            }
            return;
        }
        if (action == HistoryAction::Save) {
            if (!result.items.isEmpty() && (saving || usingSaved) &&
                host->text().trimmed() == entry.address && user->text().trimmed() == entry.user) {
                identity = result.items.front();
                password->setPlaceholderText(text("将使用已保存的密码", "Using saved password"));
                if (saving) tip(text("密码已存入系统密钥环。", "Password saved in the system keyring."));
            }
            return;
        }
        if (currentWidget() != login || session || !foregroundSession) return;
        if (action == HistoryAction::Clear) {
            keyDevice({});
            resetLogin();
            saveHost->setChecked(false);
            notice({});
            return;
        }
        if (action == HistoryAction::ClearRecent && !identity.pinned) {
            resetLogin();
            saveHost->setChecked(false);
        }
        if (action == HistoryAction::Forget && host->text().trimmed() == entry.address) keyDevice({});
        if (action == HistoryAction::Forget || action == HistoryAction::ForgetPassword) {
            if (identity.address == entry.address) {
                resetLogin();
                if (action == HistoryAction::Forget) saveHost->setChecked(false);
            }
        }
        chooseDevice(std::move(result.items));
    });
    auto cancel = std::shared_ptr<GCancellable>(G_CANCELLABLE(g_object_ref(keyring)), g_object_unref);
    work->setFuture(QtConcurrent::run([action, entry, cancel, secret] {
        return history(action, entry, cancel.get(), secret);
    }));
}

void Window::chooseDevice(QList<Recent> entries) {
    QDialog dialog(this);
    dialog.setWindowTitle(text("我的 Mac", "My Macs"));
    auto layout = new QVBoxLayout(&dialog);
    auto search = new QLineEdit;
    search->setPlaceholderText(text("按名称、分组或地址查找", "Search name, group or address"));
    layout->addWidget(search);
    auto list = new QListWidget;
    list->setObjectName("devices");
    layout->addWidget(list);
    std::stable_sort(entries.begin(), entries.end(), [](const Recent& a, const Recent& b) { return a.favorite > b.favorite; });
    for (auto& item : entries) {
        auto name = (item.favorite ? QString("★  ") : QString{}) + item.alias;
        if (!item.pinned) name += text("  最近", "  Recent");
        if (!item.group.isEmpty()) name += "  " + item.group;
        if (!name.isEmpty()) name += "    ";
        name += item.address;
        if (!item.user.isEmpty()) name += "    " + item.user;
        if (item.saved()) name += text("    已记住密码", "    Saved password");
        list->addItem(name);
    }
    if (entries.empty()) {
        list->addItem(text("连接前勾选“记住地址”，成功后会显示在这里。", "Select Remember address before connecting."));
        list->setEnabled(false);
    }
    auto buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto clearRecent = new QPushButton(text("清空最近连接…", "Clear recent…"));
    auto clear = new QPushButton(text("全部清空…", "Clear all…"));
    auto edit = new QPushButton(text("编辑…", "Edit…"));
    auto forget = new QPushButton(text("忘记密码", "Forget password"));
    auto remove = new QPushButton(text("移除", "Remove"));
    auto load = new QPushButton(text("带入登录页", "Use this Mac"));
    for (auto b : {clearRecent, clear, edit, forget, remove, load}) buttons->addWidget(b);
    load->setDefault(true);
    clear->setEnabled(!entries.isEmpty());
    clearRecent->setEnabled(std::ranges::any_of(entries, [](const auto& item) { return !item.pinned; }));
    connect(clearRecent, &QPushButton::clicked, &dialog, [&] { dialog.done(6); });
    auto selection = [&] {
        int i = list->currentRow();
        bool active = i >= 0 && i < entries.size() && !list->item(i)->isHidden();
        for (auto b : {edit, remove, load}) b->setEnabled(active);
        forget->setEnabled(active && entries[i].saved());
    };
    connect(list, &QListWidget::currentRowChanged, &dialog, selection);
    connect(search, &QLineEdit::textChanged, &dialog, [&](QString text) {
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setHidden(!list->item(i)->text().contains(text, Qt::CaseInsensitive));
        selection();
    });
    connect(list, &QListWidget::itemDoubleClicked, load, &QPushButton::click);
    connect(load, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(clear, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    connect(forget, &QPushButton::clicked, &dialog, [&] { dialog.done(3); });
    connect(remove, &QPushButton::clicked, &dialog, [&] { dialog.done(4); });
    connect(edit, &QPushButton::clicked, &dialog, [&] { dialog.done(5); });
    list->setCurrentRow(0);
    selection();
    dialog.resize(640, 390);
    auto choice = dialog.exec();
    if (!choice) return;
    if (choice == 6) {
        if (QMessageBox::question(this, "CorgiDesk", text("清空最近连接？已保存的设备和密码会保留。",
            "Clear recent connections? Saved devices and passwords will stay."),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) recent(HistoryAction::ClearRecent);
        return;
    }
    if (choice == 2) {
        if (QMessageBox::question(this, "CorgiDesk", text("清空所有地址、用户名和密码？",
            "Clear all saved addresses, usernames and passwords?"), QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) == QMessageBox::Yes) recent(HistoryAction::Clear);
        return;
    }
    if (!load->isEnabled()) return;
    auto entry = entries[list->currentRow()];
    if (choice == 1) return selectDevice(entry);
    if (choice == 5) {
        QDialog editor(this);
        editor.setWindowTitle(entry.address);
        auto form = new QFormLayout(&editor);
        auto alias = new QLineEdit(entry.alias);
        auto group = new QLineEdit(entry.group);
        auto wake = new QLineEdit(entry.wake);
        auto favorite = new QCheckBox(text("收藏", "Favorite"));
        favorite->setChecked(entry.favorite);
        alias->setMaxLength(80);
        group->setMaxLength(50);
        wake->setMaxLength(17);
        form->addRow(text("名称", "Name"), alias);
        form->addRow(text("分组", "Group"), group);
        form->addRow(text("唤醒用网卡地址", "Wake address"), wake);
        form->addRow(favorite);
        auto view = new QCheckBox(text("只读模式", "View only"));
        view->setChecked(entry.viewOnly);
        auto mapping = new QCheckBox(text("左 Ctrl 映射为 Command", "Map left Ctrl to Command"));
        mapping->setChecked(entry.mapCtrl);
        form->addRow(view);
        form->addRow(mapping);
        auto done = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        connect(done, &QDialogButtonBox::accepted, &editor, &QDialog::accept);
        connect(done, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
        form->addRow(done);
        if (editor.exec() != QDialog::Accepted) return;
        entry.alias = alias->text().trimmed();
        entry.group = group->text().trimmed();
        entry.wake = wake->text().trimmed();
        entry.favorite = favorite->isChecked();
        entry.viewOnly = view->isChecked();
        entry.mapCtrl = mapping->isChecked();
        return recent(HistoryAction::Edit, entry);
    }
    auto prompt = choice == 3 ? text("忘记这台 Mac 的密码？", "Forget this password?") :
                               text("删除这台 Mac 的记录和密码？", "Remove this Mac and its password?");
    if (QMessageBox::question(this, entry.address, prompt, QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Cancel) == QMessageBox::Yes)
        recent(choice == 3 ? HistoryAction::ForgetPassword : HistoryAction::Forget, entry);
}
} // namespace fit
