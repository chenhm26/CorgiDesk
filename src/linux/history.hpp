#pragma once

#include <QList>
#include <QString>
#include <gio/gio.h>

namespace fit {

struct Recent {
    QString address, user;
    qint64 when{};
};
struct HistoryResult {
    bool ok{};
    QList<Recent> items;
};
enum class HistoryAction { Save, Load, Clear };
void remember(QList<Recent>& items, const Recent& entry);
HistoryResult history(HistoryAction action, const Recent& entry = {}, GCancellable* cancel = nullptr);

} // namespace fit
