#include "history.hpp"
#include "endpoint.hpp"
#include <libsecret/secret.h>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace fit {
namespace {
const SecretSchema schema = [] {
    SecretSchema s{};
    s.name = "org.corgidesk.Recent";
    s.attributes[0] = {"kind", SECRET_SCHEMA_ATTRIBUTE_STRING};
    return s;
}();

bool same(const QString& a, const QString& b) {
    return parseEndpoint(a.toCaseFolded().toStdWString()) == parseEndpoint(b.toCaseFolded().toStdWString());
}
} // namespace

void remember(QList<Recent>& items, const Recent& entry) {
    items.removeIf([&](const auto& item) { return same(item.address, entry.address); });
    items.prepend(entry);
    if (items.size() > 10) items.removeLast();
}

// Only a generic label is visible in Secret Service metadata. No file fallback.
HistoryResult history(HistoryAction action, const Recent& entry, GCancellable* cancel) {
    g_autoptr(GError) error = nullptr;
    if (action == HistoryAction::Clear) {
        secret_password_clear_sync(&schema, cancel, &error, "kind", "connections", nullptr);
        return {!error, {}};
    }
    auto raw = secret_password_lookup_sync(&schema, cancel, &error, "kind", "connections", nullptr);
    if (error) return {};
    QList<Recent> items;
    bool expired = false;
    if (raw) {
        auto doc = QJsonDocument::fromJson(raw);
        secret_password_free(raw);
        if (!doc.isArray() || doc.array().size() > 10) return {};
        auto now = QDateTime::currentSecsSinceEpoch();
        for (const auto value : doc.array()) {
            auto o = value.toObject();
            Recent saved{o["address"].toString(), o["user"].toString(), o["time"].toInteger()};
            if (!parseEndpoint(saved.address.toStdWString()) || saved.user.toUtf8().size() > 63 ||
                saved.when <= 0) return {};
            if (saved.when <= now - 90 * 86400) expired = true;
            else items.append(saved);
        }
    }
    if (action == HistoryAction::Save) remember(items, entry);
    if (expired || action == HistoryAction::Save) {
        QJsonArray data;
        for (const auto& item : items)
            data.append(QJsonObject{{"address", item.address}, {"user", item.user}, {"time", item.when}});
        auto payload = QJsonDocument(data).toJson(QJsonDocument::Compact);
        if (!secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "CorgiDesk",
                                        payload.constData(), cancel, &error, "kind", "connections", nullptr))
            return {};
    }
    return {true, items};
}

} // namespace fit
