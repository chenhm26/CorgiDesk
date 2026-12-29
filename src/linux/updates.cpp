#include "window.hpp"
#include "appimage.hpp"
#include <QCryptographicHash>
#include <QEventLoop>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QTemporaryFile>
#include <QSysInfo>
#include <QtConcurrentRun>

namespace fit::update {

Release latest(std::string_view json, std::wstring_view current) {
    if (json.empty() || json.size() > 4 * 1024 * 1024 || !parseVersion(current)) throw Error::Invalid;
    auto data = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), json.size()));
    if (!data.isArray() || data.array().size() > 100) throw Error::Invalid;
    Release result;
    for (const auto item : data.array()) {
        auto row = item.toObject();
        if (row["draft"].toBool(true) || !row["prerelease"].isBool()) continue;
        auto tag = row["tag_name"].toString();
        if (!tag.startsWith('v') || row["prerelease"].toBool() != tag.contains("-beta.")) continue;
        auto version = tag.mid(1).toStdWString();
        if (!newer(version, current) || parseVersion(result.version) >= parseVersion(version)) continue;
        result.version = version;
        result.notes = row["body"].toString().left(16384).toStdWString();
    }
    return result;
}

namespace {
using Cancel = std::shared_ptr<std::atomic_bool>;

// Runs entirely on a worker thread. Never interpret download URLs from release JSON.
QByteArray fetch(QString url, qint64 limit, const Cancel& cancel, QTemporaryFile* file = nullptr) {
    QNetworkAccessManager net;
    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, "CorgiDesk/" CORGIDESK_VERSION);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setTransferTimeout(15000);
    auto reply = net.get(request);
    reply->setReadBufferSize(128 * 1024);
    QEventLoop loop;
    QByteArray result;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    qint64 count{};
    Error error = Error::None;
    auto drain = [&] {
        auto bytes = reply->readAll();
        count += bytes.size();
        if (count > limit) error = Error::Invalid;
        if (error != Error::None) {
            reply->abort();
            return;
        }
        if (file) {
            if (file->write(bytes) != bytes.size()) {
                error = Error::Write;
                reply->abort();
                return;
            }
            digest.addData(bytes);
        } else result.append(bytes);
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, drain);
    QObject::connect(reply, &QNetworkReply::redirected, &loop, [reply](const QUrl& target) {
        if (target.scheme() == "https" && target.host() == "release-assets.githubusercontent.com" &&
            target.port(443) == 443 && target.userInfo().isEmpty()) reply->redirectAllowed();
        else reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &loop, [reply, cancel, deadline = ticks() + 180000] {
        if (*cancel || ticks() > deadline) reply->abort();
    });
    timer.start(100);
    if (!reply->isFinished()) loop.exec();
    if (*cancel) throw Error::Cancelled;
    if (error != Error::None) throw error;
    if (reply->error() != QNetworkReply::NoError ||
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) throw Error::Network;
    if (reply->bytesAvailable()) drain();
    if (error != Error::None) throw error;
    if (!count) throw Error::Invalid;
    return file ? digest.result().toHex() : result;
}

Error downloadLinux(QString version, QString folder, bool appImage, const Cancel& cancel,
                    const std::shared_ptr<AppImageUpdate>& upgrade) {
    try {
        auto v = version.toStdWString();
        if (!newer(v, QString(CORGIDESK_VERSION).toStdWString())) return Error::Version;
        if (!currentReleaseKey()) return Error::Signature;
        if (upgrade) {
            upgrade->baseline = appImageDigest(upgrade->original);
            if (upgrade->baseline.isEmpty()) return Error::Write;
        }
        auto base = "https://github.com/chenhm26/CorgiDesk/releases/download/v" + version + "/";
        auto sums = fetch(base + "SHA256SUMS-linux.txt", 4096, cancel);
        auto asc = fetch(base + "SHA256SUMS-linux.txt.asc", 512, cancel);
        auto expected = linuxDigest(v, sums.toStdString(), asc.toStdString(), appImage);
        auto name = "CorgiDesk-v" + version + "-linux-x86_64." + (appImage ? "AppImage" : "deb");
        QTemporaryFile file(folder + "/.corgidesk-XXXXXX");
        if (!file.open()) return Error::Write;
        auto actual = fetch(base + name, 512 * 1024 * 1024, cancel, &file);
        if (actual.toStdString() != expected) return Error::Checksum;
        if (!file.flush() || *cancel) return *cancel ? Error::Cancelled : Error::Write;
        if (appImage && !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return Error::Write;
        if (!file.rename(folder + "/" + name)) return Error::Write;
        file.setAutoRemove(false);
        if (upgrade) {
            upgrade->sums = sums.toStdString();
            upgrade->signature = asc.toStdString();
        }
        return Error::None;
    } catch (Error error) { return error; }
}
} // namespace
} // namespace fit::update

namespace fit {

void Window::checkUpdates(bool automaticCheck) {
    if (checking || session || workspace->upgrade) return;
    checking = true;
    if (!automaticCheck) status->setText(text("正在检查 GitHub 发行版…", "Checking GitHub releases…"));
    auto cancel = std::make_shared<std::atomic_bool>(false);
    auto feed = new QFutureWatcher<std::optional<update::Release>>(this);
    connect(this, &QObject::destroyed, [cancel] { *cancel = true; });
    connect(feed, &QFutureWatcher<std::optional<update::Release>>::finished, this, [this, feed, cancel, automaticCheck] {
        feed->deleteLater();
        checking = false;
        if (session || !foregroundSession || workspace->upgrade) return;
        auto release = feed->result();
        if (!release) {
            if (!automaticCheck) notice(text("更新检查失败，请检查网络。", "Update check failed. Check the network."));
            return;
        }
        auto version = QString::fromStdWString(release->version);
        if (version.isEmpty()) {
            if (!automaticCheck) status->setText(text("当前已是最新版本。", "Up to date."));
            return;
        }
        notice({});
        QMessageBox box(QMessageBox::Information, "CorgiDesk",
            text("发现新版本 %1。下载后会验证签名和文件。", "Version %1 is available. Downloads are verified.").arg(version),
            QMessageBox::Cancel, this);
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::Cancel);
        if (!release->notes.empty()) box.setDetailedText(QString::fromStdWString(release->notes));
        auto original = update::runningAppImage();
        auto install = original.isEmpty() ? nullptr :
            box.addButton(text("退出后更新…", "Update on exit…"), QMessageBox::AcceptRole);
        // The signed generic DEB uses the Debian 12 FFmpeg ABI.
        auto deb = QSysInfo::productType() == "debian" && QSysInfo::productVersion() == "12" ?
            box.addButton("DEB · Debian 12", QMessageBox::AcceptRole) : nullptr;
        auto image = box.addButton(text("下载 AppImage", "Download AppImage"), QMessageBox::AcceptRole);
        box.exec();
        auto chosen = box.clickedButton();
        if (!chosen || (chosen != deb && chosen != image && chosen != install)) return;
        QString folder;
        std::shared_ptr<update::AppImageUpdate> upgrade;
        if (chosen == install) {
            upgrade = std::make_shared<update::AppImageUpdate>();
            upgrade->original = original;
            upgrade->version = version;
            if (!upgrade->staging.isValid()) return notice(text("无法创建临时目录。", "Cannot create a temporary folder."));
            folder = upgrade->staging.path();
            auto message = text("退出所有标签后替换以下文件，下次启动生效。退出前可在设置中取消。\n%1\n\n回退时请关闭程序，将以下备份改回原名。\n%2",
                                "Replace this file when all tabs close. The update takes effect next launch. Cancel in Settings before quitting.\n%1\n\nTo roll back, close the app and restore this backup.\n%2");
            QMessageBox confirm(QMessageBox::Question, "CorgiDesk", message.arg(original, upgrade->backup(CORGIDESK_VERSION)),
                                QMessageBox::Yes | QMessageBox::Cancel, this);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setDefaultButton(QMessageBox::Cancel);
            if (confirm.exec() != QMessageBox::Yes) return;
        } else {
            folder = QFileDialog::getExistingDirectory(this, text("选择下载目录", "Select download folder"));
            if (folder.isEmpty()) return;
        }
        checking = true;
        auto progress = new QProgressDialog(text("正在下载并验证更新…", "Downloading and verifying…"),
                                           text("取消", "Cancel"), 0, 0, this);
        progress->setWindowModality(Qt::WindowModal);
        connect(progress, &QProgressDialog::canceled, this, [cancel] { *cancel = true; });
        auto work = new QFutureWatcher<update::Error>(this);
        connect(work, &QFutureWatcher<update::Error>::finished, this, [this, work, progress, upgrade, cancel] {
            checking = false;
            work->deleteLater();
            progress->hide();
            progress->deleteLater();
            if (*cancel) return;
            switch (work->result()) {
            case update::Error::Cancelled: return;
            case update::Error::None:
                if (upgrade) {
                    if (workspace->upgrade) return notice(text("已有待安装更新。", "An update is already scheduled."));
                    workspace->upgrade = upgrade;
                    workspace->english = english;
                    return status->setText(text("验证通过。退出后更新，可在设置中取消。", "Verified. Update on exit. Cancel in Settings."));
                }
                return status->setText(text("验证通过。请打开下载目录，安装 DEB 或运行 AppImage。",
                                            "Verified. Open the download folder to install the DEB or run the AppImage."));
            case update::Error::Write:
                return notice(text("无法保存更新，请检查权限或同名文件。", "Cannot save. Check folder permissions and existing files."));
            default:
                return notice(text("下载或验证失败，未保存更新。", "Download or verification failed. Nothing was saved."));
            }
        });
        work->setFuture(QtConcurrent::run(update::downloadLinux, version, folder, chosen != deb, cancel, upgrade));
    });
    feed->setFuture(QtConcurrent::run([cancel]() -> std::optional<update::Release> {
        try {
            auto json = update::fetch("https://api.github.com/repos/chenhm26/CorgiDesk/releases?per_page=100", 4 * 1024 * 1024, cancel);
            return update::latest(json.toStdString(), QString(CORGIDESK_VERSION).toStdWString());
        } catch (update::Error) { return std::nullopt; }
    }));
}

} // namespace fit
