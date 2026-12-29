#include "appimage.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QSaveFile>
#include <sys/stat.h>
#include <unistd.h>

namespace fit::update {
namespace {
constexpr qint64 maxSize = 512LL * 1024 * 1024;

bool owned(const QString& name, bool directory) {
    struct stat st{};
    if (::lstat(QFile::encodeName(name).constData(), &st) || st.st_uid != ::geteuid() ||
        (st.st_mode & (S_IWGRP | S_IWOTH | S_ISUID | S_ISGID))) return false;
    if (directory) return S_ISDIR(st.st_mode) && (st.st_mode & S_IWUSR);
    return S_ISREG(st.st_mode) && (st.st_mode & S_IXUSR) && (st.st_mode & S_IWUSR) &&
           st.st_size > 0 && st.st_size <= maxSize;
}

bool eligible(const QString& path) {
    QFileInfo file(path);
    return path.endsWith(".AppImage") && file.isAbsolute() && file.canonicalFilePath() == path &&
           owned(file.absolutePath(), true) && owned(path, false);
}

bool header(QFile& file) {
    auto data = file.peek(12);
    return data.startsWith("\x7f" "ELF") && data.mid(8, 3) == "AI\x02";
}
} // namespace

QString runningAppImage() {
    const auto root = qEnvironmentVariable("APPDIR");
    const auto path = qEnvironmentVariable("APPIMAGE");
    if (::geteuid() == 0 || root.isEmpty() || !eligible(path)) return {};
    if (QFileInfo(root + "/usr/bin/CorgiDesk").canonicalFilePath() != QCoreApplication::applicationFilePath()) return {};
    QFile original(path);
    if (!original.open(QIODevice::ReadOnly) || !header(original)) return {};
    return path;
}

QByteArray appImageDigest(const QString& path) {
    if (!eligible(path)) return {};
    QFile original(path);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!original.open(QIODevice::ReadOnly) || !header(original) || !digest.addData(&original)) return {};
    return digest.result();
}

QString AppImageUpdate::payload() const {
    return staging.filePath("CorgiDesk-v" + version + "-linux-x86_64.AppImage");
}

QString AppImageUpdate::backup(const QString& current) const {
    return original + ".previous-v" + current + ".AppImage";
}

Error AppImageUpdate::install(const QString& current) const {
    if (!newer(version.toStdWString(), current.toStdWString())) return Error::Version;
    if (!currentReleaseKey()) return Error::Signature;
    std::string expected;
    try {
        expected = linuxDigest(version.toStdWString(), sums, signature, true);
    } catch (Error error) { return error; }

    if (baseline.isEmpty() || appImageDigest(original) != baseline) return Error::Busy;
    if (!staging.isValid() || !eligible(payload())) return Error::Write;
    QFile input(payload());
    if (!input.open(QIODevice::ReadOnly) || !header(input)) return Error::Invalid;

    // Verify the exact bytes copied into the private replacement, not just the
    // earlier download. Never fall back to truncating the running image.
    QSaveFile next(original);
    next.setDirectWriteFallback(false);
    if (!next.open(QIODevice::WriteOnly) ||
        !next.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return Error::Write;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    qint64 bytes = 0;
    while (!input.atEnd()) {
        auto chunk = input.read(256 * 1024);
        bytes += chunk.size();
        if (chunk.isEmpty() || bytes > maxSize || next.write(chunk) != chunk.size()) return Error::Write;
        digest.addData(chunk);
    }
    if (digest.result().toHex().toStdString() != expected) return Error::Checksum;
    if (!next.flush() || ::fsync(next.handle())) return Error::Write;

    // A hard link leaves the old image launchable across a crash and also
    // refuses an existing backup. A concurrent updater cannot win the same link.
    auto old = backup(current);
    if (::link(QFile::encodeName(original).constData(), QFile::encodeName(old).constData())) return Error::Write;
    if (appImageDigest(old) != baseline || appImageDigest(original) != baseline) return Error::Busy;
    if (!next.commit()) return Error::Write;
    return Error::None;
}

} // namespace fit::update
