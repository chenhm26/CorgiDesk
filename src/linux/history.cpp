#include "history.hpp"
#include "endpoint.hpp"
#include <libsecret/secret.h>
#include <QDateTime>
#include <cstring>
#include <algorithm>
#include <QSet>
#include <QLockFile>
#include <QUuid>
#include <QStandardPaths>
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

const SecretSchema loginSchema = [] {
    SecretSchema s{};
    s.name = "org.corgidesk.Desktop";
    s.attributes[0] = {"id", SECRET_SCHEMA_ATTRIBUTE_STRING};
    return s;
}();

bool same(const QString& a, const QString& b) {
    return parseEndpoint(a.toCaseFolded().toStdWString()) == parseEndpoint(b.toCaseFolded().toStdWString());
}
} // namespace

void remember(QList<Recent>& items, const Recent& entry) {
    items.removeIf([&](const auto& item) { return same(item.address, entry.address); });
    items.prepend(entry);
    int recent = 0;
    items.removeIf([&](const Recent& item) { return !item.pinned && ++recent > 10; });
}

// Only generic labels and random IDs are visible outside the keyring.
static bool forget(const QString& id, GCancellable* cancel) {
    g_autoptr(GError) error = nullptr;
    secret_password_clear_sync(&loginSchema, cancel, &error, "id", id.toUtf8().constData(), nullptr);
    return !error;
}

HistoryResult history(HistoryAction action, const Recent& entry, GCancellable* cancel,
                      const std::shared_ptr<LoginSecret>& secret) {
    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/corgidesk-history.lock");
    if (!lock.tryLock(500)) return {};
    g_autoptr(GError) error = nullptr;
    auto raw = secret_password_lookup_sync(&schema, cancel, &error, "kind", "connections", nullptr);
    if (error) return {};
    QList<Recent> items;
    QSet<QString> oldIds;
    bool changed = action != HistoryAction::Load;
    if (raw) {
        auto doc = QJsonDocument::fromJson(raw);
        secret_password_free(raw);
        if (!doc.isArray() || doc.array().size() > 74) return {};
        auto now = QDateTime::currentSecsSinceEpoch();
        for (const auto value : doc.array()) {
            auto o = value.toObject();
            Recent saved{o["address"].toString(), o["user"].toString(), o["time"].toInteger()};
            saved.id = o["id"].toString();
            saved.route = o["route"].toString();
            saved.alias = o["alias"].toString();
            saved.group = o["group"].toString();
            saved.wake = o["wake"].toString();
            saved.favorite = o["favorite"].toBool();
            saved.pinned = o["pinned"].toBool() || saved.saved();
            saved.viewOnly = o["viewOnly"].toBool();
            saved.mapCtrl = o["mapCtrl"].toBool(true);
            const auto keys = o["keys"].toArray();
            if (saved.pinned && keys.size() <= 64)
                for (const auto key : keys) saved.keys.append(key.toInt());
            saved.mode = o["mode"].toInt();
            saved.preset = o["preset"].toInt();
            if (!parseEndpoint(saved.address.toStdWString()) || saved.user.toUtf8().size() > 63 ||
                saved.when <= 0 || saved.mode < 0 || saved.mode > 2 || saved.preset < 0 || saved.preset > 3) return {};
            if (!saved.id.isEmpty()) {
                if (QUuid(saved.id).isNull() || oldIds.contains(saved.id) || !saved.saved()) return {};
                oldIds.insert(saved.id);
            }
            if (!saved.pinned && (saved.when <= now - 90 * 86400 || action == HistoryAction::ClearRecent))
                changed = true;
            else items.append(saved);
        }
    }
    if (!changed) return {true, items};
    if (action == HistoryAction::Clear) {
        for (auto& id : oldIds) if (!forget(id, cancel)) return {};
        secret_password_clear_sync(&schema, cancel, &error, "kind", "connections", nullptr);
        return {!error, {}};
    }
    auto found = std::find_if(items.begin(), items.end(), [&](const auto& item) { return same(item.address, entry.address); });
    QString newId;
    if (action == HistoryAction::Save || action == HistoryAction::Pin) {
        if (!parseEndpoint(entry.address.toStdWString()) || entry.when <= 0 || entry.user.toUtf8().size() > 63)
            return {};
        Recent next = entry;
        next.pinned = action == HistoryAction::Pin || bool(secret);
        next.id.clear();
        next.route.clear();
        if (found != items.end()) {
            if (found->pinned && found->user != entry.user && !found->user.isEmpty()) return {};
            next.pinned |= found->pinned;
            next.alias = found->alias;
            next.group = found->group;
            next.favorite = found->favorite;
            next.keys = found->keys;
            if (!found->wake.isEmpty()) next.wake = found->wake;
            if (found->user == entry.user) {
                next.id = found->id;
                next.route = found->route;
            }
        }
        if (!next.pinned) next.keys.clear();
        if (secret) {
            if (entry.user.isEmpty() || entry.route.isEmpty() || secret->password.empty() ||
                secret->password.size() > 63 || secret->password.find('\0') != std::string::npos) return {};
            next.route = entry.route;
            next.id = newId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        if (next.pinned && (found == items.end() || !found->pinned) &&
            std::ranges::count_if(items, [](const Recent& item) { return item.pinned; }) >= 64) return {};
        remember(items, next);
    } else if (action == HistoryAction::Shortcuts) {
        if (found == items.end() || !found->pinned || entry.keys.size() > 64) return {};
        found->keys = entry.keys;
    } else if (action != HistoryAction::Load && action != HistoryAction::ClearRecent) {
        if (found == items.end() || found->user != entry.user || found->id != entry.id) return {};
        if (action == HistoryAction::Forget) items.erase(found);
        else if (action == HistoryAction::ForgetPassword) {
            found->id.clear();
            found->route.clear();
        } else {
            found->alias = entry.alias;
            found->group = entry.group;
            found->wake = entry.wake;
            found->favorite = entry.favorite;
            if (!found->pinned && std::ranges::count_if(items, [](const Recent& item) { return item.pinned; }) >= 64) return {};
            found->pinned = true;
            found->viewOnly = entry.viewOnly;
            found->mapCtrl = entry.mapCtrl;
        }
    }
    QJsonArray data;
    for (const auto& item : items) {
        oldIds.remove(item.id);
        QJsonArray keys;
        for (int key : item.keys) keys.append(key);
        data.append(QJsonObject{{"address", item.address}, {"user", item.user}, {"time", item.when},
            {"id", item.id}, {"route", item.route}, {"alias", item.alias}, {"group", item.group},
            {"pinned", item.pinned}, {"viewOnly", item.viewOnly}, {"mapCtrl", item.mapCtrl},
            {"favorite", item.favorite}, {"mode", item.mode}, {"preset", item.preset}, {"wake", item.wake}, {"keys", keys}});
    }
    if (!newId.isEmpty() && !secret_password_store_sync(&loginSchema, SECRET_COLLECTION_DEFAULT, "CorgiDesk",
        secret->password.c_str(), cancel, &error, "id", newId.toUtf8().constData(), nullptr)) return {};
    auto payload = QJsonDocument(data).toJson(QJsonDocument::Compact);
    if (!secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "CorgiDesk",
                                    payload.constData(), cancel, &error, "kind", "connections", nullptr)) {
        if (!newId.isEmpty()) forget(newId, nullptr);
        return {};
    }
    for (auto& id : oldIds) if (!forget(id, nullptr)) return {};
    return {true, items};
}

bool readLogin(const Recent& identity, const std::string& route, std::string& result, GCancellable* cancel) {
    eraseBytes(result.data(), result.size());
    result.clear();
    if (!identity.saved() || identity.route.toStdString() != route) return false;
    auto current = history(HistoryAction::Load, {}, cancel);
    if (!current.ok || !std::ranges::any_of(current.items, [&](const auto& item) {
            return item.id == identity.id && same(item.address, identity.address) &&
                   item.user == identity.user && item.route == identity.route;
        })) return false;
    g_autoptr(GError) error = nullptr;
    auto raw = secret_password_lookup_sync(&loginSchema, cancel, &error, "id", identity.id.toUtf8().constData(), nullptr);
    if (!raw) return false;
    auto n = std::strlen(raw);
    if (n && n <= 63 && !g_cancellable_is_cancelled(cancel)) result.assign(raw, n);
    secret_password_free(raw);
    return !result.empty();
}
} // namespace fit
