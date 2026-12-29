#pragma once

#include <QList>
#include <QString>
#include <gio/gio.h>
#include <memory>
#include <string>
#include "platform.hpp"

namespace fit {

struct Recent {
    QString address, user;
    qint64 when{};
    QString id{}, route{}, alias{}, group{}, wake{};
    bool favorite{}, pinned{}, viewOnly{}, mapCtrl = true;
    int mode{}, preset{};
    QList<int> keys{};
    bool saved() const { return !user.isEmpty() && !id.isEmpty() && !route.isEmpty(); }
};
struct LoginSecret {
    explicit LoginSecret(const std::string& value) : password(value) {}
    LoginSecret(const LoginSecret&) = delete;
    ~LoginSecret() { eraseBytes(password.data(), password.size()); }
    std::string password;
};
struct HistoryResult {
    bool ok{};
    QList<Recent> items;
};
enum class HistoryAction { Save, Pin, Load, Clear, ClearRecent, Forget, ForgetPassword, Edit, Shortcuts };
bool readLogin(const Recent& identity, const std::string& route, std::string& result, GCancellable* cancel);
void remember(QList<Recent>& items, const Recent& entry);
HistoryResult history(HistoryAction action, const Recent& entry = {}, GCancellable* cancel = nullptr,
                      const std::shared_ptr<LoginSecret>& secret = {});

} // namespace fit
