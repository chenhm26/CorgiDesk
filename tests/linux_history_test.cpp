#include "linux/history.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)
using namespace fit;

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    try {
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
            CHECK(history(HistoryAction::Clear).ok);
            CHECK(history(HistoryAction::Load).items.empty());
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
