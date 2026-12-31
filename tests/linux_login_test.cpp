#include "linux/tabs.hpp"
#include <QApplication>
#include <QLocale>
#include <QMessageBox>
#include <QTest>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::Chinese));
    try {
        CHECK(argc == 2 && qEnvironmentVariable("CORGIDESK_TEST_KEYRING") == "disposable");
        fit::Sessions tabs;
        tabs.show();
        tabs.activateWindow();
        auto first = tabs.currentWidget();
        auto field = [&](auto name) { return first->findChild<QLineEdit*>(name); };
        auto button = [&](auto name) { return first->findChild<QPushButton*>(name); };
        auto host = field("host");
        auto password = field("password");
        auto save = first->findChild<QCheckBox*>("savePassword");
        auto screen = first->findChild<fit::Screen*>();
        auto status = [&] {
            for (auto label : first->findChildren<QLabel*>())
                if (label->property("connectionStatus").toBool()) return label->text();
            return QString{};
        };
        host->setText(QString("127.0.0.1:") + argv[1]);
        field("user")->setText("desktop");
        password->setText("test");
        auto options = button("settings")->menu();
        options->aboutToShow();
        auto tutorial = options->findChild<QAction*>("setupGuide");
        CHECK(tutorial);
        bool tutorialLoaded = false;
        QTimer::singleShot(20, [&] {
            auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto photo = dialog->findChild<QLabel*>("macSetup");
            tutorialLoaded = photo && !photo->pixmap().isNull();
            dialog->reject();
        });
        tutorial->trigger();
        CHECK(tutorialLoaded);
        auto shortcuts = options->findChild<QAction*>("editShortcuts");
        CHECK(shortcuts);
        QTimer::singleShot(20, [&] {
            auto box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!box) return;
            auto field = box->findChild<QLineEdit*>("shortcut0");
            auto save = box->findChild<QPushButton*>("saveShortcuts");
            if (field && save) {
                box->findChild<QTabWidget*>()->setCurrentIndex(2);
                field->setFocus();
                QTest::keyClick(field, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier);
                save->click();
            } else box->reject();
        });
        shortcuts->trigger();
        CHECK(screen->keys[0] == QKeySequence("Ctrl+Shift+K")[0].toCombined());
        button("checkConnection")->click();
        CHECK(QTest::qWaitFor([&] { return status().contains("未登录"); }, 2000));
        save->click();
        CHECK(save->isChecked() && first->findChild<QCheckBox*>("saveHost")->isChecked());
        QTimer::singleShot(0, [&] {
            auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box && box->defaultButton() == box->button(QMessageBox::Cancel)) box->button(QMessageBox::Yes)->click();
            else if (box) box->reject();
        });
        button("connect")->click();
        CHECK(QTest::qWaitFor([&] { return screen->isVisible() && password->placeholderText().contains("已保存"); }, 5000));
        CHECK(password->text().isEmpty());
        const auto universal = screen->keys;
        CHECK(universal.size() == 26);
        CHECK(universal[20] == Qt::Key_F12);
        QTimer::singleShot(20, [&] {
            auto box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!box) return;
            auto own = box->findChild<QCheckBox*>("deviceKeys");
            auto field = box->findChild<QLineEdit*>("shortcut20");
            if (!own || !own->isEnabled() || !field) return box->reject();
            own->click();
            box->findChild<QTabWidget*>()->setCurrentIndex(2);
            field->setFocus();
            QTest::keyClick(field, Qt::Key_F5);
            box->findChild<QPushButton*>("saveShortcuts")->click();
        });
        shortcuts->trigger();
        CHECK(QTest::qWaitFor([&] { return screen->keys[20] == Qt::Key_F5; }, 2500));
        CHECK(fit::history(fit::HistoryAction::Load).items.front().keys == screen->keys);
        CHECK(!first->findChild<QPushButton*>("clipboard")->property("active").toBool());
        tabs.activateWindow();
        screen->setFocus();
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }));
        QTest::keyClick(screen, Qt::Key_F5);
        CHECK(QTest::qWaitFor([&] { return tabs.count() == 2 && tabs.currentWidget() != first; }, 1000));
        CHECK(tabs.currentWidget()->findChild<QLineEdit*>("host")->text().isEmpty());
        CHECK(!tabs.currentWidget()->findChild<QCheckBox*>("share")->isChecked());
        CHECK(tabs.currentWidget()->findChild<fit::Screen*>()->keys == universal);
        CHECK(!tabs.currentWidget()->findChild<QCheckBox*>("savePassword")->isChecked());
        QTest::keyClick(tabs.currentWidget()->findChild<QLineEdit*>("host"), Qt::Key_Tab, Qt::ControlModifier);
        CHECK(tabs.currentWidget() == first && screen->isVisible());
        CHECK(screen->keys[20] == Qt::Key_F5);
        tabs.setCurrentIndex(1);
        auto second = tabs.currentWidget();
        second->findChild<QLineEdit*>("host")->setText(host->text());
        second->findChild<QLineEdit*>("user")->setText("desktop");
        QTimer::singleShot(20, [&] {
            auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box && box->button(QMessageBox::Yes)) box->button(QMessageBox::Yes)->click();
            else if (box) box->reject();
        });
        second->findChild<QPushButton*>("connect")->click();
        CHECK(tabs.currentWidget() == first);
        button("disconnect")->click();
        CHECK(host->isVisible());
        button("connect")->click();
        CHECK(QTest::qWaitFor([&] { return screen->isVisible(); }, 5000));
        button("disconnect")->click();
        CHECK(screen->keys[20] == Qt::Key_F5);
        host->setText("other.local");
        CHECK(screen->keys == universal);
        CHECK(!save->isChecked() && !password->placeholderText().contains("已保存"));
        CHECK(fit::history(fit::HistoryAction::Clear).ok);
        tabs.close();
        CHECK(QTest::qWaitFor([&] { return !tabs.isVisible(); }, 1500));
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
