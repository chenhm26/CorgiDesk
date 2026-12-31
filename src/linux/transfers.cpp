#include "window.hpp"
#include "clipboard_files.hpp"
#include "filenames.hpp"
#include <QFileInfo>
#include "platform.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QListWidget>
#include <QMessageBox>
#include <QUrl>
#include <QWindow>
#include <QtConcurrentRun>

namespace fit {
namespace {
class FileClipboard final : public QMimeData {
    std::shared_ptr<ClipboardFiles> keep;
public:
    explicit FileClipboard(std::shared_ptr<ClipboardFiles> cache) : keep(std::move(cache)) {
        QList<QUrl> urls;
        for (const auto& path : keep->files()) urls.append(QUrl::fromLocalFile(QString::fromStdWString(path)));
        setUrls(urls);
        // On Wayland a data source can outlive the selection it advertised.
        auto clipboard = QApplication::clipboard();
        connect(clipboard, &QClipboard::dataChanged, this, [this, clipboard] {
            if (clipboard->mimeData() != this) keep.reset();
        });
    }
};

struct Scan {
    TransferItems items;
    ClipCode error = ClipCode::Failed;
};

using UploadNames = std::vector<std::pair<std::wstring, std::wstring>>;

Scan prepare(const UploadNames& paths, std::stop_token stop) {
    Scan result;
    std::set<std::wstring> names;
    size_t count = 0, units = 0;
    try {
        for (const auto& [path, name] : paths) {
            auto item = std::make_shared<TransferItem>(path);
            item->alternateName = name;
            auto plan = scanUpload(item->local, stop);
            plan->alternateName = name;
            if (!names.insert(nameKey(item->savedName())).second) throw ClipCode::Exists;
            count += plan->items.size();
            units += plan->pathUnits;
            if (count > treeLimit || units > pathBudget) throw ClipCode::TreeLimit;
            item->upload = std::move(plan);
            result.items.push_back(std::move(item));
        }
    } catch (ClipCode error) { return {{}, error}; }
    catch (const std::exception&) { return {}; }
    return result;
}
} // namespace

void Window::buildTransfers(QBoxLayout* page) {
    progressRow = new QWidget;
    auto row = new QHBoxLayout(progressRow);
    progressName = new QLabel;
    progressName->setTextFormat(Qt::PlainText);
    progressName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(progressName, 2);
    progressBar = new QProgressBar;
    row->addWidget(progressBar, 1);
    cancelFile = new QPushButton;
    translate(cancelFile, "取消", "Cancel");
    row->addWidget(cancelFile);
    page->addWidget(progressRow);
    progressRow->hide();
    connect(cancelFile, &QPushButton::clicked, this, [this] { stopFiles(ClipCode::Changed); });
    connect(&progressTimer, &QTimer::timeout, this, &Window::updateProgress);
    connect(screen, &Screen::dropped, this, &Window::prepareFiles);
}

QString Window::fileError(ClipCode code) const {
    switch (code) {
    case ClipCode::StoppedForInput: return text("已为键鼠操作停止接收。", "Stopped receiving for local input.");
    case ClipCode::Changed: return text("传输已取消。", "Transfer canceled.");
    case ClipCode::Timeout: return text("传输超时。", "Transfer timed out.");
    case ClipCode::Exists: return text("名称冲突，未覆盖文件。", "Name conflict. Nothing overwritten.");
    case ClipCode::TooLarge: return text("单个文件必须小于 4 GiB。", "Each file must be under 4 GiB.");
    case ClipCode::DiskSpace: return text("本机磁盘空间不足。", "Not enough disk space.");
    case ClipCode::SourceChanged: return text("源文件已改变，请重新选择。", "Source changed. Select it again.");
    case ClipCode::TooMany: return text("一次最多选择 256 项。", "Select up to 256 items.");
    case ClipCode::TreeLimit: return text("目录层级或项目数超限。", "Too many entries or levels.");
    case ClipCode::InvalidFile: case ClipCode::Unsupported: case ClipCode::Invalid:
        return text("不支持链接、特殊文件或此路径。", "Unsupported link, special file or path.");
    default: return text("传输失败，请检查路径和读写权限。", "Transfer failed. Check paths and permissions.");
    }
}

bool Window::filesAllowed() const {
    return session && session->encrypted && session->appleFiles && sharing && allowFiles &&
           !locked->isChecked() && !session->interrupted && !session->done();
}

void Window::fileMenu() {
    clipboardMenu->addSeparator();
    if (transfer) {
        clipboardMenu->addAction(text("取消传输", "Cancel transfer"), cancelFile, &QPushButton::click);
    } else {
        auto manager = clipboardMenu->addAction(text("文件管理器…", "File manager…"), this, &Window::fileManager);
        manager->setObjectName("fileManager");
        manager->setEnabled(filesAllowed());
        auto send = clipboardMenu->addMenu(text("发送到 Mac", "Send to Mac"));
        send->addAction(text("选择文件…", "Choose files…"), this, [this] { chooseFiles(false); });
        send->addAction(text("选择文件夹…", "Choose folder…"), this, [this] { chooseFiles(true); });
        send->setEnabled(filesAllowed());
        auto receive = clipboardMenu->addMenu(text("从访达接收", "Receive from Finder"));
        receive->addAction(text("另存已拷贝的项目…", "Save copied items…"), this, [this] { requestFiles(false); });
        receive->addAction(text("复制到本机剪贴板…", "Copy to local clipboard…"), this, [this] { requestFiles(true); });
        auto interrupt = receive->addAction(text("操作键鼠时停止另存", "Stop saving on input"));
        interrupt->setCheckable(true);
        interrupt->setChecked(settings.value("stopOnInput", false).toBool());
        connect(interrupt, &QAction::triggered, this, [this](bool enabled) { settings.setValue("stopOnInput", enabled); });
        receive->setEnabled(filesAllowed());
    }
    if (readyFiles && filesAllowed()) {
        clipboardMenu->addAction(text("复制已取回的文件", "Copy retrieved files"), this, [this] {
            if (!readyFiles || !filesAllowed() || transfer) return;
            QApplication::clipboard()->setMimeData(new FileClipboard(std::move(readyFiles)));
        });
    }
    addTasks(clipboardMenu);
}

void Window::fileManager() {
    if (!filesAllowed() || transfer) return;
    QDialog dialog(this);
    // On Qt 6.2, changing X roots during showEvent can leave a mapped
    // dialog marked hidden, so Finder cancellation never closes it.
    dialog.setScreen(window()->screen());
    dialog.setWindowTitle(text("文件管理器", "File manager"));
    auto layout = new QHBoxLayout(&dialog);
    auto local = new QVBoxLayout;
    auto macSide = new QVBoxLayout;
    layout->addLayout(local, 3);
    layout->addLayout(macSide, 2);
    local->addWidget(new QLabel(text("本机项目", "Local items")));
    auto list = new QListWidget;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    local->addWidget(list, 1);
    auto row = new QHBoxLayout;
    local->addLayout(row);
    auto add = new QPushButton(text("添加文件", "Add files"));
    auto folder = new QPushButton(text("添加文件夹", "Add folder"));
    folder->setObjectName("addFolder");
    auto remove = new QPushButton(text("移除", "Remove"));
    for (auto b : {add, folder, remove}) row->addWidget(b);
    auto review = new QPushButton(text("核对并发送到 Mac…", "Review and send to Mac…"));
    local->addWidget(review);
    review->setEnabled(false);
    auto append = [&](const QStringList& paths) {
        for (const auto& path : paths) {
            if (path.isEmpty() || !list->findItems(path, Qt::MatchExactly).empty()) continue;
            list->addItem(path);
        }
        review->setEnabled(list->count() > 0);
    };
    connect(add, &QPushButton::clicked, &dialog, [&] {
        append(QFileDialog::getOpenFileNames(&dialog, add->text(), {}, {}, nullptr, QFileDialog::DontResolveSymlinks));
    });
    connect(folder, &QPushButton::clicked, &dialog, [&] {
        append({QFileDialog::getExistingDirectory(&dialog, folder->text(), {}, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks)});
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        for (auto item : list->selectedItems()) delete item;
        review->setEnabled(list->count() > 0);
    });
    connect(review, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto remote = new QLabel(text("访达 · ", "Finder · ") + host->text().trimmed());
    remote->setTextFormat(Qt::PlainText);
    remote->setWordWrap(true);
    macSide->addWidget(remote);
    auto note = new QLabel(text("在访达选中要取回的项目。读取选区会替换 Mac 剪贴板。确认清单后再选择本机目录。",
                                "Select items in Finder. Reading the selection replaces the Mac clipboard. Review the list and choose a local folder."));
    note->setWordWrap(true);
    macSide->addWidget(note);
    auto finder = new QPushButton(text("读取访达选区…", "Read Finder selection…"));
    finder->setObjectName("readFinder");
    auto save = new QPushButton(text("另存已拷贝的项目…", "Save copied items…"));
    macSide->addWidget(finder);
    macSide->addWidget(save);
    // Keep the initiating window focused for the entire copy. On Wayland,
    // closing it first would leave us without an owner for the remote keys.
    auto read = [&](bool selection) {
        if (!filesAllowed() || !foregroundSession || !dialog.isActiveWindow() || finderDialog) return;
        cancelClipboard();
        finderDialog = &dialog;
        for (auto b : {add, folder, remove, review, finder, save}) b->setEnabled(false);
        note->setText(text("正在读取访达项目…", "Reading Finder items…"));
        watchClipboard();
        pending = selection ? Pending::FinderBefore : Pending::Save;
        timeout.start(12000);
        if (selection) session->copyFromMac();
        else session->macFilePath();
    };
    connect(finder, &QPushButton::clicked, &dialog, [&] { read(true); });
    connect(save, &QPushButton::clicked, &dialog, [&] { read(false); });
    connect(qApp, &QGuiApplication::focusWindowChanged, &dialog, [&](QWindow* active) {
        if (finderDialog == &dialog && active != dialog.windowHandle()) cancelClipboard();
    });
    macSide->addStretch();
    auto close = new QPushButton(text("关闭", "Close"));
    macSide->addWidget(close);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.resize(690, 360);
    const int choice = dialog.exec();
    if (finderDialog == &dialog) cancelClipboard();
    if (!filesAllowed()) return;
    screen->setFocus();
    if (choice != QDialog::Accepted) return;
    QList<QUrl> urls;
    for (int i = 0; i < list->count(); ++i) urls << QUrl::fromLocalFile(list->item(i)->text());
    prepareFiles(urls);
}

void Window::chooseFiles(bool directory) {
    if (!filesAllowed()) return;
    auto paths = directory ? QStringList{QFileDialog::getExistingDirectory(this, text("选择文件夹", "Choose folder"),
                                    {}, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks)}
                           : QFileDialog::getOpenFileNames(this, text("选择文件", "Choose files"), {}, {}, nullptr,
                                                           QFileDialog::DontResolveSymlinks);
    QList<QUrl> urls;
    for (auto& path : paths) if (!path.isEmpty()) urls.append(QUrl::fromLocalFile(path));
    prepareFiles(urls);
}

std::wstring Window::resolveName(const std::wstring& name, std::set<std::wstring>& used, const std::wstring& folder) {
    auto next = availableName(name, used, folder);
    if (next != name) {
        QMessageBox choice(QMessageBox::Question, text("名称冲突", "Name conflict"),
            text("已存在“%1”。保留两份时，新项目将命名为“%2”。", "“%1” already exists. Keep both to use “%2”.")
                .arg(QString::fromStdWString(name), QString::fromStdWString(next)), QMessageBox::Cancel, this);
        choice.setTextFormat(Qt::PlainText);
        auto keep = choice.addButton(text("保留两份", "Keep both"), QMessageBox::AcceptRole);
        auto skip = choice.addButton(text("跳过", "Skip"), QMessageBox::ActionRole);
        choice.setDefaultButton(QMessageBox::Cancel);
        choice.exec();
        if (choice.clickedButton() == skip) return {};
        if (choice.clickedButton() != keep || !filesAllowed()) throw ClipCode::Changed;
    }
    used.insert(nameKey(next));
    return next;
}

void Window::prepareFiles(const QList<QUrl>& urls, Point at, Point frame) {
    if (urls.isEmpty() || !filesAllowed() || transfer) return;
    if (size_t(urls.size()) > fileCountLimit) return tip(fileError(ClipCode::TooMany));
    UploadNames paths;
    std::set<std::wstring> used;
    try {
        for (auto& url : urls) {
            if (!url.isLocalFile() || !url.host().isEmpty()) return tip(fileError(ClipCode::Invalid));
            auto original = QFileInfo(url.toLocalFile()).fileName().toStdWString();
            auto name = resolveName(original, used);
            if (!name.empty()) paths.emplace_back(url.toLocalFile().toStdWString(), name == original ? std::wstring{} : name);
        }
    } catch (ClipCode error) { return tip(fileError(error)); }
    if (paths.empty() || !filesAllowed()) return;
    cancelClipboard();
    auto job = transfer = std::make_shared<Transfer>();
    job->batch->target = liveTarget;
    job->batch->busy = true;
    job->destination = "~/Downloads";
    // Ask about the exact drop position before a later frame can move the target.
    if (frame.x && session->appleDrop && screen->hasFocus()) {
        pending = Pending::Drop;
        session->dropAt(at, frame);
        timeout.start(4000);
    }
    progressRow->show();
    progressBar->setRange(0, 0);
    progressName->setText(text("正在检查文件和文件夹…", "Checking files and folders…"));
    auto worker = new QFutureWatcher<Scan>(this);
    connect(worker, &QFutureWatcher<Scan>::finished, this, [this, worker, job] {
        auto result = worker->result();
        worker->deleteLater();
        if (job != transfer || !job->batch->busy) return;
        if (result.items.empty()) return stopFiles(result.error);
        if (!filesAllowed()) return stopFiles(ClipCode::Changed);
        job->queue = job->batch->items = std::move(result.items);
        if (pending != Pending::Drop) reviewFiles(job->destination);
    });
    worker->setFuture(QtConcurrent::run(prepare, paths, job->scan.get_token()));
}

void Window::reviewFiles(QString directory) {
    if (!transfer || !filesAllowed()) return stopFiles(ClipCode::Changed);
    auto job = transfer;
    progressRow->hide();
    auto dialog = new QDialog(this);
    dialog->setScreen(window()->screen());
    review = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setWindowTitle(text("发送到 Mac", "Send to Mac"));
    auto layout = new QVBoxLayout(dialog);
    auto items = new QListWidget;
    size_t hidden = 0, count = 0;
    uint64_t size = 0;
    for (const auto& item : job->queue) {
        QString label = QString::fromStdWString(item->local);
        if (!item->alternateName.empty()) label += " → " + QString::fromStdWString(item->alternateName);
        items->addItem(label);
        count += item->upload->items.size();
        size += item->upload->bytes;
        hidden += item->upload->hidden;
    }
    auto title = new QLabel(text("%1 项 · %2 · 含 %3 个隐藏项", "%1 items · %2 · %3 hidden")
                            .arg(count).arg(QLocale().formattedDataSize(size)).arg(hidden));
    layout->addWidget(title);
    layout->addWidget(items);
    auto name = new QLabel(text("目标文件夹 · ", "Destination · ") + host->text());
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    layout->addWidget(name);
    auto edit = new QLineEdit(directory);
    edit->setObjectName("directory");
    layout->addWidget(edit);
    auto shortcuts = new QHBoxLayout;
    for (auto place : {"Downloads", "Desktop", "Documents", "Pictures"}) {
        auto b = new QPushButton(place);
        shortcuts->addWidget(b);
        connect(b, &QPushButton::clicked, edit, [edit, place] { edit->setText(QString("~/") + place); });
    }
    layout->addLayout(shortcuts);
    auto finder = new QPushButton(text("使用访达所选文件夹（替换 Mac 剪贴板）", "Use Finder selection (replaces Mac clipboard)"));
    layout->addWidget(finder);
    connect(finder, &QPushButton::clicked, dialog, [this, edit, dialog, job] {
        if (transfer != job || !filesAllowed()) return;
        job->destination = edit->text();
        dialog->done(2);
        screen->setFocus();
        copyFinderPaths(false);
    });
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto send = buttons->addButton(text("发送", "Send"), QDialogButtonBox::AcceptRole);
    send->setObjectName("sendFiles");
    send->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(edit, &QLineEdit::textChanged, send, [send](const QString& value) {
        send->setEnabled(validMacPath(value.toStdString()));
    });
    connect(send, &QPushButton::clicked, dialog, [this, edit, job, dialog] {
        if (job != transfer || !filesAllowed() || !job->batch->busy) return;
        auto directory = edit->text().toStdString();
        if (!validMacPath(directory)) return;
        job->batch->directory = directory;
        workspace->batches.push_back(job->batch);
        dialog->accept();
        startFile();
    });
    connect(dialog, &QDialog::rejected, this, [this, job] {
        if (job == transfer && job->batch->busy) stopFiles(ClipCode::Changed);
    });
    connect(dialog, &QDialog::finished, this, [this] {
        if (session && currentWidget() == desktop) screen->setFocus();
    });
    dialog->resize(500, 400);
    dialog->open();
}

void Window::copyFinderPaths(bool retry) {
    auto job = transfer;
    if (!job || !job->batch->busy || !filesAllowed()) return;
    session->release();
    session->key(-10, 0xffe7, true);
    session->key(-11, 0xffeb, true);
    session->key(-12, 'c', true);
    session->key(-12, 'c', false);
    session->key(-11, 0xffeb, false);
    session->key(-10, 0xffe7, false);
    pending = retry ? Pending::Retry : Pending::Directory;
    watchClipboard();
    QTimer::singleShot(350, this, [this, job] {
        if (transfer != job || (pending != Pending::Directory && pending != Pending::Retry)) return;
        if (!filesAllowed() || !foregroundSession || !isActiveWindow()) return stopFiles(ClipCode::Changed);
        session->macFilePath();
        timeout.start(5000);
    });
}

void Window::requestFiles(bool clipboard) {
    if (!filesAllowed() || transfer) return;
    cancelClipboard();
    watchClipboard();
    pending = clipboard ? Pending::Cache : Pending::Save;
    session->macFilePath();
    timeout.start(12000);
}

void Window::receiveFiles(const std::vector<std::string>& paths, bool clipboard) {
    if (!filesAllowed() || paths.empty() || paths.size() > fileCountLimit) return;
    auto job = std::make_shared<Transfer>();
    job->batch->target = liveTarget;
    job->toClipboard = clipboard;
    std::vector<std::wstring> names;
    std::vector<std::string> sources;
    std::set<std::wstring> used;
    try {
        QString folder;
        if (!clipboard) {
            folder = QFileDialog::getExistingDirectory(this, text("保存到此文件夹，不覆盖已有项目", "Save without overwriting"),
                                                     {}, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
            if (folder.isEmpty() || !filesAllowed()) return;
        }
        for (const auto& path : paths) {
            auto name = resolveName(localPath(path.substr(path.rfind('/') + 1)), used, folder.toStdWString());
            if (name.empty()) continue;
            names.push_back(name);
            sources.push_back(path);
        }
        if (names.empty() || !filesAllowed()) return;
        if (clipboard) job->cache = std::make_shared<ClipboardFiles>(names);
        job->stopOnInput = !clipboard && settings.value("stopOnInput", false).toBool();
        for (size_t i = 0; i < sources.size(); ++i) {
            auto dest = clipboard ? job->cache->files()[i] : QDir(folder).filePath(QString::fromStdWString(names[i])).toStdWString();
            job->batch->items.push_back(std::make_shared<TransferItem>(dest, sources[i]));
        }
    } catch (ClipCode error) { return tip(fileError(error)); }
    if (clipboard) readyFiles.reset();
    else workspace->batches.push_back(job->batch);
    transfer = job;
    job->queue = job->batch->items;
    job->batch->busy = true;
    startFile();
}

void Window::retryFiles() {
    auto job = transfer;
    if (!job || !job->batch->busy || job->queue.empty()) return;
    if (!job->queue.front()->remote.empty()) return copyFinderPaths(true);
    job->scan = {};
    progressRow->show();
    progressBar->setRange(0, 0);
    progressName->setText(text("正在重新核对源文件…", "Rechecking original files…"));
    auto worker = new QFutureWatcher<ClipCode>(this);
    connect(worker, &QFutureWatcher<ClipCode>::finished, this, [this, worker, job, token = job->scan.get_token()] {
        worker->deleteLater();
        if (job != transfer || token.stop_requested() || !job->batch->busy) return;
        if (worker->result() != ClipCode::File) return stopFiles(worker->result());
        startFile();
    });
    worker->setFuture(QtConcurrent::run([items = job->queue, token = job->scan.get_token()] {
        try {
            for (const auto& item : items) {
                if (!item->upload || !sameSource(*item->upload, *scanUpload(item->local, token)))
                    return ClipCode::SourceChanged;
            }
            return ClipCode::File;
        } catch (ClipCode code) { return code; }
        catch (const std::exception&) { return ClipCode::Failed; }
    }));
}

void Window::startFile() {
    if (!filesAllowed()) return stopFiles(ClipCode::Changed);
    auto current = transfer;
    auto& job = *current;
    if (job.toClipboard && clipboardChanged) return stopFiles(ClipCode::Changed);
    while (job.index < job.queue.size() && job.queue[job.index]->state() == TaskState::Skipped) ++job.index;
    if (job.index == job.queue.size()) {
        transfer.reset();
        job.batch->busy = false;
        progressRow->hide();
        progressTimer.stop();
        cancelClipboard();
        if (job.cache) {
            if (!foregroundSession || !isActiveWindow()) {
                readyFiles = std::move(job.cache);
                return tip(text("回到本窗口后，请选择“传输 → 复制已取回的文件”。", "Return to Transfer → Copy retrieved files."));
            }
            QApplication::clipboard()->setMimeData(new FileClipboard(std::move(job.cache)));
            tip(text("文件已就绪，请在本机粘贴。", "Files ready. Paste in your file manager."));
        } else {
            const auto& batch = *job.batch;
            if (batch.remaining()) return tip(text("部分项目未完成，请查看传输任务。", "Some items are incomplete. See Transfer tasks."));
            auto last = std::find_if(job.queue.rbegin(), job.queue.rend(), [](const auto& item) {
                return item->state() == TaskState::Complete;
            });
            if (last == job.queue.rend()) return tip(text("没有新完成的项目。", "No new items completed."));
            const auto count = batch.count(TaskState::Complete);
            auto message = batch.directory.empty() ? text("已保存 %1 项", "Saved %1 items") :
                                                    text("已发送 %1 项", "Sent %1 items");
            message = message.arg(count) + " · " + QString::fromStdWString((*last)->savedName());
            if (auto skipped = batch.count(TaskState::Skipped))
                message += text(" · 跳过 %1 项", " · %1 skipped").arg(skipped);
            tip(message);
        }
        return;
    }
    auto& item = job.queue[job.index];
    job.running = true;
    screen->setFocus();
    job.meter = FileMeter(ticks());
    item->start();
    pending = Pending::File;
    if (item->remote.empty()) session->uploadFile(item->local, job.batch->directory, item->upload, item->receipt);
    else session->downloadFile(item->remote, item->local, job.cache, item->receipt,
                               job.stopOnInput ? std::stop_source{} : std::stop_source{std::nostopstate});
    progressRow->show();
    updateProgress();
    progressTimer.start(250);
}

void Window::updateProgress() {
    if (!session || !transfer || !transfer->running) return;
    auto& job = *transfer;
    auto now = ticks();
    job.meter.update(session->fileProgress(), now);
    if (now >= job.meter.deadline()) return stopFiles(ClipCode::Timeout);
    auto& p = job.meter.progress;
    auto name = QString::fromStdWString(p.currentName.empty() ? job.queue[job.index]->savedName() : p.currentName);
    progressName->setText(QString("%1/%2    %3    %4/s    %5").arg(job.index + 1).arg(job.queue.size())
                          .arg(QLocale().formattedDataSize(p.bytes), QLocale().formattedDataSize(job.meter.rate(now)), name));
    job.queue[job.index]->progress = (QLocale().formattedDataSize(p.bytes) + " · " +
                                     QLocale().formattedDataSize(job.meter.rate(now)) + "/s").toStdWString();
    progressBar->setRange(0, p.ready ? 100 : 0);
    progressBar->setValue(p.total ? int(p.bytes * 100 / p.total) : 0);
}

void Window::stopFiles(ClipCode error, bool report) {
    auto job = transfer;
    if (!job || !job->batch->busy) return;
    job->batch->busy = false;
    transfer.reset();
    job->scan.request_stop();
    if (job->running) job->queue[job->index]->stop(error);
    job->running = false;
    if (review) review->reject();
    progressTimer.stop();
    progressRow->hide();
    cancelClipboard();
    if (session) {
        session->setClipboardScope(ClipboardScope::Off);
        if (filesAllowed()) session->setClipboardScope(ClipboardScope::All);
    }
    if (job->cache) {
        job->cache.reset();
        job->queue.clear();
        job->batch->items.clear();
    }
    if (report) tip(fileError(error) + (job->batch->directory.empty() ? QString{} :
        text(" 请核对 Mac 上的未完成项目。", " Check for partial items on the Mac.")));
}

void Window::fileResult(ClipResult result) {
    auto request = pending;
    const bool active = clipboardFocused();
    if (request == Pending::File && transfer && transfer->running) {
        auto item = transfer->queue[transfer->index];
        if (result.code != (item->remote.empty() ? ClipCode::FileSent : ClipCode::File))
            return stopFiles(result.code);
        item->finish(result);
        transfer->running = false;
        ++transfer->index;
        return startFile();
    }
    cancelClipboard();
    if (!filesAllowed()) return stopFiles(ClipCode::Changed);
    if (request == Pending::Retry) {
        if (!transfer) return;
        if (result.code != ClipCode::Path || clipboardChanged || !foregroundSession || !isActiveWindow() ||
            result.paths.size() != transfer->queue.size()) return stopFiles(ClipCode::Changed);
        std::multiset<std::string> wanted, actual(result.paths.begin(), result.paths.end());
        for (auto& item : transfer->queue) wanted.insert(item->remote);
        if (wanted != actual) return stopFiles(ClipCode::Changed);
        return startFile();
    }
    if (request == Pending::Drop || request == Pending::Directory) {
        if (!transfer) return;
        if (result.code == ClipCode::DropTarget) transfer->destination = QString::fromStdString(result.text);
        else if (result.code == ClipCode::Path && result.paths.size() == 1)
            transfer->destination = QString::fromStdString(result.paths[0]);
        else tip(text("未取得目标目录，请手动核对路径。", "Check the destination folder manually."));
        if (!transfer->queue.empty()) reviewFiles(transfer->destination);
        return;
    }
    if (!active || clipboardChanged) return tip(fileError(ClipCode::Changed));
    if (result.code != ClipCode::Path) return tip(text("请先在访达拷贝文件或路径。", "Copy files or paths in Finder first."));
    QStringList lines;
    for (auto& p : result.paths) lines << QString::fromStdString(p);
    QMessageBox question(QMessageBox::Question, text("确认接收", "Receive files"),
                         lines.join('\n'), QMessageBox::Cancel | QMessageBox::Ok, this);
    question.setTextFormat(Qt::PlainText);
    question.setDefaultButton(QMessageBox::Cancel);
    if (question.exec() == QMessageBox::Ok && filesAllowed())
        receiveFiles(result.paths, request == Pending::Cache);
}

} // namespace fit
