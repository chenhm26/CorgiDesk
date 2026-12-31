#include "linux/tabs.hpp"
#include "linux/appimage.hpp"
#include <QApplication>
#include <QLocale>
#include <QClipboard>
#include <QFile>
#include <QDir>
#include <QListWidget>
#include <QTemporaryDir>
#include <QTest>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

namespace {
template<class Check>
void tasks(QMenu* menu, Check inspect) {
    menu->aboutToShow();
    auto action = menu->findChild<QAction*>("tasks");
    CHECK(action && action->isEnabled());
    bool ok = false;
    QTimer::singleShot(30, [&] {
        auto box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!box) return;
        auto batches = box->findChild<QComboBox*>("batches");
        auto rows = box->findChild<QListWidget*>("taskRows");
        if (batches && rows) ok = inspect(box, batches, rows);
        if (box->isVisible()) box->reject();
    });
    action->trigger();
    CHECK(ok);
}
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::Chinese));
    try {
        CHECK(argc == 2);
        auto workspace = std::make_shared<fit::LinuxWorkspace>();
        fit::Sessions tabs(workspace);
        tabs.show();
        tabs.activateWindow();
        auto view = tabs.currentWidget();
        auto button = [&](auto name) { return view->findChild<QPushButton*>(name); };
        auto input = [&](auto name) { return view->findChild<QLineEdit*>(name); };
        input("host")->setText(QString("127.0.0.1:") + argv[1]);
        input("user")->setText("desktop");
        input("password")->setText("test");
        view->findChild<QCheckBox*>("share")->setChecked(true);
        button("connect")->click();
        auto screen = view->findChild<fit::Screen*>();
        CHECK(QTest::qWaitFor([&] { return screen->isVisible() && screen->hasFocus(); }, 3500));
        auto menu = button("clipboard")->menu();
        menu->aboutToShow();
        auto allow = menu->findChild<QAction*>("allowFiles");
        CHECK(allow);
        allow->trigger();
        auto tip = view->findChild<QLabel*>("clipboardTip");
        QTemporaryDir source;
        auto send = [&](const QStringList& names) {
            QList<QUrl> urls;
            for (const auto& name : names) {
                QFile file(source.filePath(name));
                CHECK(file.open(QIODevice::WriteOnly) && file.write(name.toUtf8()) == name.toUtf8().size());
                urls << QUrl::fromLocalFile(file.fileName());
            }
            tip->clear();
            auto data = new QMimeData;
            data->setUrls(urls);
            app.clipboard()->setMimeData(data);
            tabs.activateWindow();
            screen->setFocus();
            CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }));
            QTest::keyClick(screen, Qt::Key_V, Qt::ControlModifier);
            CHECK(QTest::qWaitFor([&] { return button("sendFiles") && button("sendFiles")->isVisible(); }, 2500));
            button("sendFiles")->click();
            tabs.activateWindow();
        };
        for (auto name : {"one.txt", "two.txt"}) {
            send({name});
            CHECK(QTest::qWaitFor([&] { return tip->text().contains("已发送 1"); }, 2500));
        }
        auto inspect = [](QDialog* box, QComboBox* batches, QListWidget* rows) {
            if (batches->count() != 2 || rows->count() != 1 || !rows->item(0)->text().contains("two.txt")) return false;
            batches->setCurrentIndex(0);
            auto retry = box->findChild<QPushButton*>("retryItems");
            return rows->count() == 1 && rows->item(0)->text().contains("one.txt") && retry && !retry->isEnabled();
        };
        tasks(menu, inspect);
        auto moveTab = [&](QMenu* actions, const char* name) {
            CHECK(actions);
            actions->aboutToShow();
            auto move = actions->findChild<QAction*>(name);
            CHECK(move && move->isEnabled());
            move->trigger();
        };
        button("newSession")->click();
        CHECK(tabs.count() == 2);
        tabs.setCurrentWidget(view);
        auto mac = view->findChild<QMenu*>("macMenu");
        QTest::keyPress(screen, Qt::Key_B);
        CHECK(QTest::qWaitFor([] { return QFile::exists(QDir::home().filePath("held")); }));
        moveTab(mac, "detachTab");
        QPointer<QWidget> detached = view->window();
        CHECK(detached && detached != &tabs && detached->isVisible() && tabs.count() == 1);
        CHECK(screen->isVisible());
        CHECK(QTest::qWaitFor([] { return QFile::exists(QDir::home().filePath("released")); }));
        tasks(menu, inspect);
        moveTab(mac, "mergeTab");
        CHECK(QTest::qWaitFor([&] { return detached.isNull(); }));
        CHECK(tabs.count() == 2 && tabs.currentWidget() == view && screen->isVisible());
        menu->aboutToShow();
        auto retained = menu->findChild<QAction*>("allowFiles");
        CHECK(retained && retained->isChecked());
        QTest::keyClick(screen, Qt::Key_C);
        CHECK(QTest::qWaitFor([] { return QFile::exists(QDir::home().filePath("merged")); }));
        button("disconnect")->click();
        CHECK(input("host")->isVisible());
        tasks(button("settings")->menu(), inspect);
        tabs.setCurrentIndex(0);
        CHECK(tabs.currentWidget() != view);
        auto other = tabs.currentWidget()->findChild<QPushButton*>("settings")->menu();
        tasks(other, inspect);
        tasks(other, [](QDialog* box, QComboBox* batches, QListWidget*) {
            batches->setCurrentIndex(0);
            auto clear = box->findChild<QPushButton*>("clearBatch");
            if (!clear || !clear->isEnabled()) return false;
            clear->click();
            return true;
        });
        tasks(button("settings")->menu(), [](QDialog*, QComboBox* batches, QListWidget* rows) {
            return batches->count() == 1 && rows->count() == 1 && rows->item(0)->text().contains("two.txt");
        });
        CHECK(QFile::exists(source.filePath("one.txt")));
        tabs.setCurrentWidget(view);
        auto login = [&](const QString& account) {
            input("user")->setText(account);
            input("password")->setText("test");
            view->findChild<QCheckBox*>("share")->setChecked(true);
            button("connect")->click();
            tabs.activateWindow();
            CHECK(QTest::qWaitFor([&] { return screen->isVisible() && screen->hasFocus(); }, 3500));
        };
        auto grant = [&] {
            menu->aboutToShow();
            auto permission = menu->findChild<QAction*>("allowFiles");
            CHECK(permission && !permission->isChecked());
            permission->trigger();
        };
        login("desktop");
        grant();
        send({"first.txt", "skip.txt", "last.txt"});
        CHECK(QTest::qWaitFor([] { return QFile::exists(QDir::home().filePath("pending")); }, 3000));
        tasks(menu, [](QDialog* box, QComboBox* batches, QListWidget* rows) {
            auto cancel = box->findChild<QPushButton*>("cancelItems");
            if (!cancel || batches->count() != 2 || rows->count() != 3) return false;
            rows->item(1)->setSelected(true);
            if (!cancel->isEnabled()) return false;
            cancel->click();
            return true;
        });
        CHECK(QTest::qWaitFor([&] { return tip->text().contains("未完成"); }, 2500));
        auto blocked = [](QDialog* box, QComboBox* batches, QListWidget* rows) {
            batches->setCurrentIndex(batches->count() - 1);
            auto retry = box->findChild<QPushButton*>("retryItems");
            auto confirm = box->findChild<QCheckBox*>("checkedFinder");
            return rows->count() == 3 && rows->item(0)->text().contains("请核对 Mac") &&
                   rows->item(1)->text().contains("已跳过") && rows->item(2)->text().contains("完成") &&
                   confirm && !confirm->isEnabled() && retry && !retry->isEnabled();
        };
        button("disconnect")->click();
        login("other");
        grant();
        tasks(menu, blocked);
        button("disconnect")->click();
        login("desktop");
        tasks(menu, blocked);
        grant();
        tip->clear();
        tasks(menu, [](QDialog* box, QComboBox*, QListWidget* rows) {
            auto retry = box->findChild<QPushButton*>("retryItems");
            auto confirm = box->findChild<QCheckBox*>("checkedFinder");
            if (!confirm || !retry || retry->isEnabled() || !confirm->isEnabled()) return false;
            confirm->click();
            if (!retry->isEnabled()) return false;
            rows->setCurrentRow(2);
            if (confirm->isChecked() || retry->isEnabled()) return false;
            rows->setCurrentRow(0);
            confirm->click();
            retry->click();
            return true;
        });
        CHECK(QTest::qWaitFor([&] { return tip->text().contains("已发送 2"); }, 3000));
        tasks(menu, [](QDialog*, QComboBox* batches, QListWidget* rows) {
            return batches->count() == 2 && rows->count() == 3 && rows->item(0)->text().startsWith("完成") &&
                   rows->item(1)->text().startsWith("已跳过") && rows->item(2)->text().startsWith("完成");
        });
        button("disconnect")->click();
        // Closing one window must not install or discard the app-wide update.
        moveTab(button("settings")->menu(), "detachTab");
        detached = view->window();
        CHECK(detached && detached != &tabs && tabs.count() == 1);
        workspace->upgrade = std::make_shared<fit::update::AppImageUpdate>();
        std::weak_ptr<fit::update::AppImageUpdate> staged = workspace->upgrade;
        detached->activateWindow();
        input("host")->setFocus();
        CHECK(QTest::qWaitFor([&] { return detached && detached->isActiveWindow() && input("host")->hasFocus(); }, 2500));
        QTest::keyClick(input("host"), Qt::Key_F4, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return detached.isNull() && tabs.count() == 1; }, 1500));
        CHECK(!staged.expired());
        other->aboutToShow();
        auto cancelUpdate = other->findChild<QAction*>("cancelUpdate");
        CHECK(cancelUpdate && cancelUpdate->isEnabled());
        cancelUpdate->trigger();
        CHECK(staged.expired());
        tabs.close();
        CHECK(QTest::qWaitFor([&] { return !tabs.isVisible(); }));
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
