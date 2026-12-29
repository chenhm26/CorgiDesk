#include "window.hpp"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QUrl>

namespace fit {

void Window::addTasks(QMenu* menu) {
    if (workspace->batches.empty()) return;
    auto action = menu->addAction(text("传输任务…", "Transfer tasks…"), this, &Window::showTasks);
    action->setObjectName("tasks");
}

void Window::cancelItems(const TransferItems& items) {
    if (!transfer || !transfer->running || transfer->toClipboard) return;
    auto& job = *transfer;
    auto selected = [&](const auto& item) { return std::ranges::find(items, item) != items.end(); };
    for (size_t i = job.index + 1; i < job.queue.size(); ++i)
        if (selected(job.queue[i])) job.queue[i]->skip();
    auto& current = job.queue[job.index];
    if (!selected(current)) return;

    // Invalidate the outstanding reply before queuing the next file. A sent
    // file without a receipt stays in CheckMac until the user verifies it.
    if (!filesAllowed()) return stopFiles(ClipCode::Changed);
    session->setClipboardScope(ClipboardScope::Off);
    session->setClipboardScope(ClipboardScope::All);
    cancelClipboard();
    current->stop(ClipCode::Changed);
    job.running = false;
    ++job.index;
    startFile();
}

void Window::showTasks() {
    if (workspace->batches.empty()) return;
    screen->release();
    const auto history = workspace->batches;
    QDialog dialog(this);
    dialog.setWindowTitle(text("传输任务", "Transfer tasks"));
    auto layout = new QVBoxLayout(&dialog);
    auto select = new QComboBox;
    select->setObjectName("batches");
    select->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    int initial = int(history.size()) - 1;
    for (int i = 0; i < int(history.size()); ++i) {
        const auto& record = history[i];
        auto direction = record->directory.empty() ? "Mac → Linux" : "Linux → Mac";
        auto name = QString::fromStdWString(record->target.alias.empty() ? record->target.address : record->target.alias);
        select->addItem(QString("%1 / %2     %3     %4").arg(i + 1).arg(history.size()).arg(direction, name));
        if (session && record->target == liveTarget) initial = i;
    }
    if (transfer && !transfer->toClipboard) {
        auto active = std::ranges::find(history, transfer->batch);
        if (active != history.end()) initial = int(active - history.begin());
    }
    select->setCurrentIndex(initial);
    layout->addWidget(select);
    auto summary = new QLabel;
    layout->addWidget(summary);
    auto list = new QListWidget;
    list->setObjectName("taskRows");
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(list, 1);
    auto details = new QPlainTextEdit;
    details->setObjectName("taskDetails");
    details->setReadOnly(true);
    details->setMaximumHeight(95);
    layout->addWidget(details);
    auto checked = new QCheckBox(text("已在访达检查，确认所选项目尚未完成", "I checked Finder. These items are incomplete."));
    checked->setObjectName("checkedFinder");
    layout->addWidget(checked);
    auto hint = new QLabel;
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto add = [&](const char* id, const QString& name) {
        auto button = buttons->addButton(name, QDialogButtonBox::ActionRole);
        button->setObjectName(id);
        button->setAutoDefault(false);
        return button;
    };
    auto clear = add("clearBatch", text("清除本批记录", "Clear batch"));
    auto folder = add("openFolder", text("打开所在文件夹", "Show folder"));
    auto retry = add("retryItems", text("重试所选…", "Retry selected…"));
    auto skip = add("skipItems", text("跳过所选", "Skip selected"));
    auto cancel = add("cancelItems", text("取消所选", "Cancel selected"));
    auto stop = add("stopBatch", text("停止整批", "Stop batch"));
    layout->addWidget(buttons);

    auto batch = history[initial];
    const QStringList labels{text("等待", "Waiting"), text("传输中", "In progress"), text("完成", "Complete"),
        text("未完成", "Incomplete"), text("请核对 Mac", "Check Mac"), text("已跳过", "Skipped")};
    auto selected = [&] {
        TransferItems result;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->isSelected()) result.push_back(batch->items[i]);
        return result;
    };
    auto own = [&] { return transfer && transfer->batch == batch && transfer->running; };
    auto exists = [&] { return std::ranges::find(workspace->batches, batch) != workspace->batches.end(); };
    auto local = [&] { return exists() && (!session || batch->target == liveTarget); };
    auto idle = [&] {
        return local() && !transfer && !batch->busy && foregroundSession && filesAllowed() && pending == Pending::Idle;
    };
    auto refresh = [&] {
        summary->setText(text("剩余 %1 项    已完成 %2 项    已跳过 %3 项", "%1 remaining    %2 complete    %3 skipped")
            .arg(batch->remaining()).arg(batch->count(TaskState::Complete)).arg(batch->count(TaskState::Skipped)));
        for (int i = 0; i < list->count(); ++i) {
            const auto& item = batch->items[i];
            auto title = labels[int(item->state())] + "    " + QString::fromStdWString(item->savedName());
            if (item->state() == TaskState::Running) title += "    " + QString::fromStdWString(item->progress);
            if (list->item(i)->text() != title) list->item(i)->setText(title);
        }
        auto items = selected();
        bool check = false, cancellable = false;
        QStringList lines{QString::fromStdWString(batch->target.account) + " @ " + QString::fromStdWString(batch->target.address)};
        for (const auto& item : items) {
            check |= item->state() == TaskState::CheckMac;
            if (own() && item->state() != TaskState::Skipped)
                cancellable |= std::find(transfer->queue.begin() + transfer->index, transfer->queue.end(), item) != transfer->queue.end();
            auto path = QString::fromStdWString(item->local);
            lines << (item->remote.empty() ? path + " → " + QString::fromStdString(batch->directory) :
                                             QString::fromStdString(item->remote) + " → " + path);
            if (item->state() == TaskState::Incomplete) lines << fileError(item->error);
            for (const auto& leftover : item->residuePaths())
                lines << text("请检查残留文件 ", "Check leftover file ") + QString::fromStdWString(leftover);
        }
        auto contents = lines.join('\n');
        if (details->toPlainText() != contents) details->setPlainText(contents);
        checked->setVisible(check);
        checked->setEnabled(idle());
        clear->setVisible(!batch->busy);
        clear->setEnabled(local());
        folder->setVisible(batch->directory.empty());
        folder->setEnabled(local() && items.size() == 1);
        retry->setVisible(!batch->busy);
        retry->setEnabled(idle() && batch->canRetry(liveTarget, items, checked->isChecked()));
        skip->setVisible(!batch->busy && batch->remaining());
        skip->setEnabled(idle() && batch->canRetry(liveTarget, items, true));
        cancel->setVisible(own());
        cancel->setEnabled(cancellable);
        stop->setVisible(own());
        if (batch->busy) hint->setText(own() ? text("按住 Ctrl 多选。取消所选后，其他项目继续传输。",
            "Ctrl-click to select items. Other items will continue.") : text("此批正在其他标签传输或等待确认。", "Active in another tab or awaiting confirmation."));
        else if (batch->remaining() && !idle()) hint->setText(text("请用原设备、端口和账号登录，开启控制与文件共享，等待当前任务结束。",
            "Reconnect to the original Mac, port and account. Enable control and file sharing and wait for current tasks."));
        else hint->setText(text("重试会从头传输。清除记录会保留已保存的文件。", "Retries start over. Clearing a batch keeps saved files."));
    };
    auto display = [&](int index) {
        QSignalBlocker block(list);
        batch = history.at(index);
        checked->setChecked(false);
        list->clear();
        for (size_t i = 0; i < batch->items.size(); ++i) list->addItem(QString{});
        list->setCurrentRow(0);
        refresh();
    };
    connect(select, &QComboBox::currentIndexChanged, &dialog, display);
    connect(list, &QListWidget::itemSelectionChanged, &dialog, [&] { checked->setChecked(false); refresh(); });
    connect(checked, &QCheckBox::clicked, &dialog, refresh);
    connect(clear, &QPushButton::clicked, &dialog, [&] {
        if (!batch->busy && local()) std::erase(workspace->batches, batch);
        dialog.accept();
    });
    connect(folder, &QPushButton::clicked, &dialog, [&] {
        auto items = selected();
        if (!local() || items.size() != 1 || items.front()->remote.empty()) return;
        auto dir = QFileInfo(QString::fromStdWString(items.front()->local)).absolutePath();
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(dir)))
            QMessageBox::warning(&dialog, "CorgiDesk", text("无法打开文件夹。", "Cannot open folder."));
    });
    connect(cancel, &QPushButton::clicked, &dialog, [&] {
        if (own()) cancelItems(selected());
        dialog.accept();
    });
    connect(stop, &QPushButton::clicked, &dialog, [&] {
        if (own()) stopFiles(ClipCode::Changed);
        dialog.accept();
    });
    connect(skip, &QPushButton::clicked, &dialog, [&] {
        if (!idle()) return;
        for (auto& item : selected()) item->skip();
        refresh();
    });
    TransferItems retryQueue;
    connect(retry, &QPushButton::clicked, &dialog, [&] {
        auto items = selected();
        if (!idle() || !batch->canRetry(liveTarget, items, checked->isChecked())) return;
        if (batch->directory.empty() && QMessageBox::question(&dialog, "CorgiDesk",
            text("请先在访达选中相同项目。重新复制路径将替换 Mac 剪贴板，继续？",
                 "Select the same items in Finder. Replace the Mac clipboard to recheck paths?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        retryQueue = std::move(items);
        dialog.accept();
    });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dialog, refresh);
    timer.start(250);
    display(initial);
    dialog.resize(650, 450);
    dialog.exec();
    if (!retryQueue.empty() && idle() && batch->canRetry(liveTarget, retryQueue, checked->isChecked())) {
        transfer = std::make_shared<Transfer>();
        transfer->batch = batch;
        transfer->queue = std::move(retryQueue);
        transfer->stopOnInput = settings.value("stopOnInput", false).toBool();
        batch->busy = true;
        screen->setFocus();
        retryFiles();
    }
}

} // namespace fit
