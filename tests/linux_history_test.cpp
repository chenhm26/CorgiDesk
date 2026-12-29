#include "linux/history.hpp"
#include "linux/transport.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)
using namespace fit;

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try {
        CHECK(SocketAddresses{}.passwordRoute().empty());
        SocketAddresses socket{"localhost", "test.local", "lo", {}};
        CHECK(socket.passwordRoute() == "lo/localhost/test.local/");
        QList<Recent> items;
        for (int i = 1; i <= 12; ++i)
            remember(items, {QString("sample:%1").arg(i), "demo", 42});
        CHECK(items.size() == 10 && items.front().address == "sample:12");
        remember(items, {"SAMPLE:3", "", 42});
        CHECK(items.size() == 10 && items.front().user.isEmpty());
        remember(items, {"test.local:5900", "name", 42});
        remember(items, {"Test.local", "other", 43});
        CHECK(items.size() == 10 && items[1].address == "SAMPLE:3");
        if (argc == 2 && QByteArray(argv[1]) == "isolated-keyring") {
            CHECK(qEnvironmentVariable("CORGIDESK_TEST_KEYRING") == "disposable");
            CHECK(history(HistoryAction::Load).ok);
            CHECK(history(HistoryAction::Save, {"test.local", "演示", QDateTime::currentSecsSinceEpoch()}).ok);
            const auto result = history(HistoryAction::Load);
            CHECK(result.ok && result.items.size() == 1 && result.items[0].user == "演示");
            Recent sample = result.items[0];
            sample.route = QString::fromStdString(socket.passwordRoute());
            auto secret = std::make_shared<LoginSecret>("dummy");
            auto saved = history(HistoryAction::Save, sample, nullptr, secret);
            CHECK(saved.ok && saved.items[0].saved());
            auto device = saved.items[0];
            std::string loaded;
            CHECK(!readLogin(device, "other network", loaded, nullptr) && loaded.empty());
            CHECK(readLogin(device, socket.passwordRoute(), loaded, nullptr) && loaded == "dummy");
            auto other = device;
            other.user = "other";
            CHECK(!readLogin(other, socket.passwordRoute(), loaded, nullptr) && loaded.empty());
            other = device;
            other.address = "test.local:5901";
            CHECK(!readLogin(other, socket.passwordRoute(), loaded, nullptr));
            CHECK(history(HistoryAction::ClearRecent).ok);
            CHECK(readLogin(device, socket.passwordRoute(), loaded, nullptr));
            CHECK(history(HistoryAction::ForgetPassword, device).ok);
            CHECK(!readLogin(device, socket.passwordRoute(), loaded, nullptr));
            CHECK(history(HistoryAction::Load).items[0].user == sample.user);
            CHECK(!history(HistoryAction::Load).items[0].saved());
            auto again = history(HistoryAction::Save, sample, nullptr, secret);
            CHECK(again.ok && again.items[0].id != device.id);
            CHECK(!readLogin(device, socket.passwordRoute(), loaded, nullptr));
            CHECK(history(HistoryAction::Clear).ok);
            CHECK(!readLogin(again.items[0], socket.passwordRoute(), loaded, nullptr));
            CHECK(history(HistoryAction::Load).items.empty());
            Recent manual{"new-device.local", {}, QDateTime::currentSecsSinceEpoch()};
            manual.alias = "Office";
            manual.viewOnly = true;
            manual.mapCtrl = false;
            CHECK(history(HistoryAction::Pin, manual).ok);
            CHECK(history(HistoryAction::Save, sample).ok);
            CHECK(history(HistoryAction::ClearRecent).ok);
            auto pinned = history(HistoryAction::Load);
            CHECK(pinned.items.size() == 1 && pinned.items[0].alias == manual.alias);
            CHECK(pinned.items[0].viewOnly && !pinned.items[0].mapCtrl);
            auto mapping = pinned.items[0];
            mapping.address = "NEW-device.local:5900";
            mapping.keys = {1, 2, 3};
            CHECK(history(HistoryAction::Shortcuts, mapping).ok);
            CHECK(history(HistoryAction::Save, manual).ok);
            CHECK(history(HistoryAction::Load).items[0].keys == mapping.keys);
            mapping.keys.clear();
            CHECK(history(HistoryAction::Shortcuts, mapping).ok);
            CHECK(history(HistoryAction::Load).items[0].keys.empty());
            CHECK(history(HistoryAction::Forget, pinned.items[0]).ok);
            CHECK(!history(HistoryAction::Shortcuts, mapping).ok);
            CHECK(history(HistoryAction::Load).items.empty());
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
