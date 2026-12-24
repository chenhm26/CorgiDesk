#include "window.hpp"
#include <QtConcurrentRun>
#include <QFutureWatcher>
#include <QDateTime>
#include <QMessageBox>

namespace fit {

void Window::recent(HistoryAction action) {
    if (keyring) return;
    keyring = g_cancellable_new();
    recentButton->setEnabled(false);
    auto work = new QFutureWatcher<HistoryResult>(this);
    connect(work, &QFutureWatcher<HistoryResult>::finished, this, [this, work, action] {
        auto result = work->result();
        work->deleteLater();
        g_clear_object(&keyring);
        recentButton->setEnabled(true);
        if (!result.ok) {
            const auto error = text("系统密钥环不可用或操作失败，未写入明文。", "Keyring unavailable or action failed. No plaintext was stored.");
            if (currentWidget() == login) notice(error);
            else tip(error);
            return;
        }
        if (action == HistoryAction::Save || currentWidget() != login || session) return;
        if (action == HistoryAction::Clear) {
            saveHost->setChecked(false);
            notice({});
            return;
        }
        auto menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (auto entry : result.items) {
            auto title = entry.address;
            if (!entry.user.isEmpty()) title += "   ·   " + entry.user;
            menu->addAction(title.replace("&", "&&"), this, [this, entry] {
                password->clear();
                reveal->setChecked(false);
                host->setText(entry.address);
                user->setText(entry.user);
                saveHost->setChecked(true);
                saveUser->setChecked(!entry.user.isEmpty());
                if (entry.user.isEmpty()) user->setFocus();
                else password->setFocus();
                notice({});
            });
        }
        if (result.items.empty())
            menu->addAction(text("暂无记录", "No recent connections"))->setEnabled(false);
        else {
            menu->addSeparator();
            menu->addAction(text("清空记录", "Clear history"), this, [this] {
                if (QMessageBox::question(this, "CorgiDesk", text("清空已保存的地址和用户名？",
                    "Remove all saved addresses and usernames?")) == QMessageBox::Yes)
                    recent(HistoryAction::Clear);
            });
        }
        menu->popup(recentButton->mapToGlobal(QPoint(0, recentButton->height())));
    });
    Recent entry;
    if (action == HistoryAction::Save)
        entry = {host->text().trimmed(), saveUser->isChecked() ? user->text().trimmed() : QString{},
                 QDateTime::currentSecsSinceEpoch()};
    auto cancel = std::shared_ptr<GCancellable>(G_CANCELLABLE(g_object_ref(keyring)), g_object_unref);
    work->setFuture(QtConcurrent::run([action, entry, cancel] { return history(action, entry, cancel.get()); }));
}

} // namespace fit
