#include "update.hpp"
#include "linux/appimage.hpp"
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

int main(int argc, char** argv) {
    using namespace fit::update;
    // The public beta.32 Linux release. No signing key or network required.
    const std::string sums =
        "0fddb82924ead1a47e61295fed5831d3d61dd169d35c1d6c8e3ca267c12e7067  CorgiDesk-v0.14.0-beta.32-linux-x86_64.deb\n"
        "18bbe991f26baf75628726a526fdeedc21daa99e00e28bc3520dd167b0563156  CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage\n"
        "99f433a482aab12db4158079bdf8692fc59b18785f598df7dc381f6362d01e7b  SHA256SUMS.txt\n";
    const std::string signature =
        "-----BEGIN PGP SIGNATURE-----\n\n"
        "iHUEABYIAB0WIQQOrvRT24i6ReFSPFCobXtC03IRTwUCazMj7AAKCRCobXtC03IR\n"
        "T8OmAP9PIjPDovWvlXJPVEOiIWtrb4LJ145YfnpIl7eQ2gd0eQEAgAoAl07Evw6Z\n"
        "Eg+fQ0SNSU70ZuYb1BpTNk6eGY7ENw8=\n=cV3W\n-----END PGP SIGNATURE-----\n";
    try {
        CHECK(latest(R"([{"tag_name":"v0.15.0-beta.1","prerelease":true,"draft":false}])", L"0.14.0").version.empty());
        const char* feed = R"([{"tag_name":"v0.14.0-beta.33","body":"Release notes","prerelease":true,"draft":false},
                            {"tag_name":"v1.0.0","prerelease":false,"draft":true},
                            {"tag_name":"v2.0.0/../","prerelease":false,"draft":false}])";
        CHECK(latest(feed, L"0.14.0-beta.32").version == L"0.14.0-beta.33");
        CHECK(latest(feed, L"0.14.0-beta.32").notes == L"Release notes");
        CHECK(latest(feed, L"0.14.0-beta.33").version.empty());
        CHECK(linuxDigest(L"0.14.0-beta.32", sums, signature, false) == sums.substr(0, 64));
        CHECK(linuxDigest(L"0.14.0-beta.32", sums, signature, true) == sums.substr(sums.find('\n') + 1, 64));
        for (int i = 0; i < 3; ++i) {
            try {
                linuxDigest(i == 0 ? L"0.14.0-beta.33" : L"0.14.0-beta.32", i == 1 ? sums + "0" : sums,
                            i == 2 ? "" : signature, false);
                return 2;
            } catch (Error error) {
                CHECK(error == (i == 0 ? Error::Version : Error::Signature));
            }
        }
        QTemporaryDir home;
        CHECK(home.isValid());
        AppImageUpdate plan;
        plan.version = "0.14.0-beta.32";
        plan.original = home.filePath("CorgiDesk.AppImage");
        plan.sums = sums;
        plan.signature = signature;
        auto write = [](const QString& path, const QByteArray& contents) {
            QFile file(path);
            CHECK(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            CHECK(file.write(contents) == contents.size());
            CHECK(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        };
        const QByteArray before = QByteArray::fromHex("7f454c460201010041490200") + "test image";
        write(plan.original, before);
        plan.baseline = appImageDigest(plan.original);
        CHECK(plan.baseline == QCryptographicHash::hash(before, QCryptographicHash::Sha256));
        CHECK(QFile::link(plan.original, home.filePath("link.AppImage")));
        CHECK(appImageDigest(home.filePath("link.AppImage")).isEmpty());
        write(plan.payload(), before + "wrong file");
        CHECK(plan.install("0.14.0-beta.32") == Error::Version);
        CHECK(plan.install("0.14.0-beta.31") == (currentReleaseKey() ? Error::Checksum : Error::Signature));
        plan.signature.clear();
        CHECK(plan.install("0.14.0-beta.31") == Error::Signature);
        CHECK(!QFile::exists(plan.backup("0.14.0-beta.31")));
        CHECK(appImageDigest(plan.original) == plan.baseline);
        // Optionally exercise a real, previously downloaded signed release without running it.
        if (argc == 2) {
            plan.signature = signature;
            CHECK(QFile::remove(plan.payload()));
            CHECK(QFile::copy(QString::fromLocal8Bit(argv[1]), plan.payload()));
            const QString from = "0.14.0-beta.31";
            auto backup = plan.backup(from);
            write(backup, "keep this backup");
            CHECK(plan.install(from) == Error::Write);
            CHECK(QFile(backup).size() == 16);
            CHECK(QFile::remove(backup));
            auto baseline = plan.baseline;
            plan.baseline.fill('0');
            CHECK(plan.install(from) == Error::Busy);
            plan.baseline = baseline;
            CHECK(plan.install(from) == Error::None);
            CHECK(appImageDigest(backup) == baseline);
            CHECK(appImageDigest(plan.original).toHex().toStdString() == linuxDigest(plan.version.toStdWString(), sums, signature, true));
            CHECK(QFile::rename(plan.original, home.filePath("new.AppImage")));
            CHECK(QFile::rename(backup, plan.original));
            CHECK(appImageDigest(plan.original) == baseline);
            std::cout << "Signed AppImage replacement and manual rollback passed in temporary folder\n";
        }
    } catch (...) {
        std::cerr << "Release metadata verification failed\n";
        return 1;
    }
}
