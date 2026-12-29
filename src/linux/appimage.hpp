#pragma once

#include "update.hpp"
#include <QTemporaryDir>

namespace fit::update {

QString runningAppImage();
QByteArray appImageDigest(const QString& path);

struct AppImageUpdate {
    QTemporaryDir staging;
    QString original, version;
    QByteArray baseline;
    std::string sums, signature;

    QString payload() const;
    QString backup(const QString& current) const;
    Error install(const QString& current) const;
};

} // namespace fit::update
