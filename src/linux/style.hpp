#pragma once

#include <QIcon>
#include <QString>

namespace fit {
QString style(bool dark);
QIcon glyph(const QString& path, bool dark);
} // namespace fit
