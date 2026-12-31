#include "linux/window.hpp"

#include <QApplication>
#include <QLocale>
#include <QScreen>
#include <QWindow>
#include <QLineEdit>
#include <QClipboard>
#include <QPushButton>
#include <QTest>
#include <QComboBox>
#include <QInputMethodEvent>
#include <QDialogButtonBox>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try {
        CHECK(argc == 3);
        const auto folder = QString::fromLocal8Bit(argv[2]);
        QLocale::setDefault(QLocale(QLocale::English));
        {
            fit::Window first;
            CHECK(first.findChild<QPushButton*>("connect")->text().contains("Connect"));
            auto language = first.findChild<QPushButton*>("language");
            CHECK(language && language->accessibleName() == "Switch to Chinese");
            CHECK(language->text() == "ZH" || (language->text() == "中文" &&
                  language->fontMetrics().inFont(u'中') && language->fontMetrics().inFont(u'文')));
        }
        QLocale::setDefault(QLocale(QLocale::Chinese));
        fit::Window window;
        window.show();
        window.activateWindow();
        QTest::qWait(100);
        auto field = [&](auto name) { return window.findChild<QLineEdit*>(name); };
        auto button = [&](auto name) { return window.findChild<QPushButton*>(name); };
        CHECK(field("host") && field("user") && field("password") && button("connect"));
        auto save = window.findChild<QCheckBox*>("savePassword");
        CHECK(save && !save->isChecked());
        CHECK(window.findChild<QPushButton*>("checkConnection"));
        auto readOnly = window.findChild<QCheckBox*>("readOnly");
        auto permission = window.findChild<QCheckBox*>("share");
        CHECK(readOnly && permission);
        permission->click();
        readOnly->click();
        CHECK(!permission->isEnabled() && !permission->isChecked());
        readOnly->click();
        CHECK(permission->isEnabled() && !permission->isChecked());
        auto display = window.findChild<QComboBox*>("displayMode");
        CHECK(display && display->count() == 3 && !display->currentIndex());
        CHECK(window.grab().save(folder + "/linux-connect.png"));
        button("theme")->click();
        button("language")->click();
        QTest::qWait(80);
        CHECK(button("connect")->text().contains("Connect"));
        {
            fit::Window saved;
            CHECK(saved.findChild<QPushButton*>("connect")->text().contains("Connect"));
        }
        CHECK(window.grab().save(folder + "/linux-dark.png"));
        button("theme")->click();
        button("language")->click();
        QLocale::setDefault(QLocale(QLocale::English));
        {
            fit::Window saved;
            CHECK(saved.findChild<QPushButton*>("connect")->text().contains("连接"));
        }
        QLocale::setDefault(QLocale(QLocale::Chinese));
        button("connect")->click();
        CHECK(field("host")->isVisible());
        field("host")->setText(QString("127.0.0.1:") + argv[1]);
        field("user")->setText("desktop");
        field("password")->setText("test");
        auto sharing = window.findChild<QCheckBox*>("share");
        CHECK(sharing && !sharing->isChecked());
        sharing->click();
        button("connect")->click();
        auto screen = window.findChild<QWidget*>("screen");
        CHECK(screen && QTest::qWaitFor([&] { return screen->isVisible(); }, 5000));
        CHECK(field("password")->text().isEmpty());
        QTest::qWait(100);
        CHECK(window.grab().save(folder + "/linux-desktop.png"));
        const auto mixed = qgetenv("CORGIDESK_TEST_MIXED_DPI");
        const bool transferOnSecondary = mixed == "transfer";
        auto moveToScreen = [&](int index, qreal scale) {
            // Distinct X roots recreate the native window. Qt 6.4 needs an
            // explicit hide/show pair before the new surface accepts input.
            window.hide();
            window.windowHandle()->setScreen(app.screens().at(index));
            window.show();
            CHECK(QTest::qWaitForWindowExposed(&window, 2000));
            window.activateWindow();
            screen->setFocus();
            CHECK(QTest::qWaitFor([&] {
                return screen->devicePixelRatioF() == scale && screen->hasFocus();
            }, 2500));
        };
        if (!mixed.isEmpty()) {
            CHECK(app.screens().size() == 2);
            CHECK(screen->devicePixelRatioF() == 1.0);
            moveToScreen(1, 1.5);
            CHECK(window.grab().save(folder + "/linux-mixed-dpi.png"));
        }
        QPoint center(screen->width() / 2, screen->height() / 2);
        auto waitForColor = [&](QColor color) {
            return QTest::qWaitFor([&] {
                auto image = screen->grab().toImage();
                return image.pixelColor(image.width() / 2, image.height() / 2) == color;
            }, 2500);
        };
        CHECK(waitForColor(QColor(33, 82, 255)));
        auto view = window.findChild<fit::Screen*>();
        CHECK(view->keys.size() == fit::Screen::BindingCount);
        QTest::keyClick(screen, Qt::Key_F9);
        CHECK(view->percent() == 100);
        view->keys[fit::Screen::ZoomIn] = Qt::Key_F3;
        QTest::keyClick(screen, Qt::Key_F3);
        CHECK(view->percent() == 115);
        QTest::keyClick(screen, Qt::Key_F9);
        QTest::keyClick(screen, Qt::Key_F10);
        QTest::keyClick(screen, Qt::Key_B);
        QTest::keyClick(screen, Qt::Key_F10);
        auto transferButton = button("clipboard");
        CHECK(transferButton->isEnabled() && !transferButton->property("active").toBool());
        auto permissions = transferButton->menu();
        permissions->popup(window.mapToGlobal(QPoint(20, 30)));
        QTest::qWait(60);
        auto grant = permissions->findChild<QAction*>("allowText");
        CHECK(grant && !grant->isChecked());
        QTest::keyClick(permissions, Qt::Key_Escape);
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }, 2500));
        grant->trigger();
        CHECK(transferButton->property("active").toBool());
        // A key held across a read-only period must not resume on auto-repeat.
        QKeyEvent repeated(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, "b", true);
        QApplication::sendEvent(screen, &repeated);
        QTest::mouseClick(screen, Qt::LeftButton, {}, center);
        QTest::keyClick(screen, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(screen, Qt::Key_F8);
        QInputMethodEvent ime;
        ime.setCommitString("中文");
        QApplication::sendEvent(screen, &ime);
        auto clipboard = app.clipboard();
        CHECK(window.isActiveWindow());
        CHECK(screen->hasFocus());
        QTest::keyClick(screen, Qt::Key_F6);
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "Mac 中文🙂"; }, 2500));
        clipboard->setText("Linux 中文🙂");
        QTest::keyClick(screen, Qt::Key_F7);
        QTest::qWait(160);
        QTest::keyClick(screen, Qt::Key_V, Qt::ControlModifier);
        QTest::qWait(170);
        QTest::keyPress(screen, Qt::Key_V, Qt::ControlModifier);
        CHECK(waitForColor(QColor(51, 170, 85)));
        QFocusEvent lost(QEvent::FocusOut);
        QApplication::sendEvent(screen, &lost);
        QTest::keyRelease(screen, Qt::Key_V, Qt::ControlModifier);
        CHECK(waitForColor(QColor(33, 82, 255)));
        QTest::keyClick(screen, Qt::Key_Z);
        QTest::qWait(100);
        QTest::keyClick(screen, Qt::Key_C, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "Mac copy"; }, 2500));
        clipboard->setText("keep local");
        QTest::keyClick(screen, Qt::Key_C, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return window.findChild<QLabel*>("clipboardTip")->text().contains("屏幕已切换"); }, 2000));
        CHECK(clipboard->text() == "keep local");
        CHECK(waitForColor(QColor(170, 85, 51)));
        QTest::keyClick(screen, Qt::Key_C, Qt::ControlModifier);
        QTest::qWait(850);
        CHECK(clipboard->text() == "keep local");
        const auto copy = view->keys[fit::Screen::Copy];
        view->keys[fit::Screen::Copy] = Qt::Key_F4;
        QTest::keyClick(screen, Qt::Key_F4);
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "custom copy"; }, 2000));
        QTest::keyClick(screen, Qt::Key_F4);
        CHECK(QTest::qWaitFor([&] { return window.findChild<QLabel*>("clipboardTip")->text().contains("无法核对"); }, 1500));
        CHECK(clipboard->text() == "custom copy");
        view->keys[fit::Screen::Copy] = copy;
        // Exercise both a round trip and a complete transfer on the second X root.
        if (!mixed.isEmpty() && !transferOnSecondary) moveToScreen(0, 1.0);
        QImage red(16, 12, QImage::Format_RGB32);
        red.fill(Qt::red);
        clipboard->setImage(red);
        auto menu = button("clipboard")->menu();
        menu->popup(window.mapToGlobal(QPoint(20, 30)));
        QTest::qWait(60);
        auto action = [&](const char* name) {
            auto item = menu->findChild<QAction*>(name);
            CHECK(item);
            return item;
        };
        CHECK(!action("allowFiles")->isChecked() && !action("getImage")->isEnabled());
        CHECK(action("crossKeys")->isChecked() && !action("fileManager")->isEnabled());
        QTest::keyClick(menu, Qt::Key_Escape);
        CHECK(QTest::qWaitFor([&] { return !menu->isVisible() && window.isActiveWindow() && screen->hasFocus(); }, 2500));
        action("crossKeys")->trigger();
        CHECK(!window.findChild<fit::Screen*>()->crossKeys);
        QTest::keyClick(screen, Qt::Key_V, Qt::ControlModifier);
        QTest::qWait(80);
        action("crossKeys")->trigger();
        action("allowFiles")->trigger();
        menu->popup(window.mapToGlobal(QPoint(20, 30)));
        QTest::qWait(60);
        CHECK(action("allowFiles")->isChecked() && action("getImage")->isEnabled());
        QTest::keyClick(menu, Qt::Key_Escape);
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }, 2500));
        CHECK(action("fileManager")->isEnabled());
        bool manager = false;
        bool visibleOnOwner = false;
        QTimer::singleShot(30, [&] {
            auto box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (box) {
                visibleOnOwner = box->isVisible() && box->screen() == window.windowHandle()->screen();
                manager = box->findChild<QPushButton*>("addFolder") && box->findChild<QPushButton*>("readFinder");
                box->reject();
            }
        });
        action("fileManager")->trigger();
        CHECK(manager);
        CHECK(visibleOnOwner);
        manager = false;
        QPixmap reading;
        window.activateWindow();
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }, 2500));
        QTimer::singleShot(30, [&] {
            auto box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!box) return;
            if (!QTest::qWaitFor([&] { return box->isActiveWindow(); }, 2500)) return box->reject();
            box->findChild<QPushButton*>("readFinder")->click();
            manager = box->isVisible() && !box->findChild<QPushButton*>("readFinder")->isEnabled();
            if (transferOnSecondary) reading = box->grab();
        });
        action("fileManager")->trigger();
        window.activateWindow();
        if (!QTest::qWaitFor([&] { return window.findChild<QLabel*>("clipboardTip")->text().contains("未取得新选区"); }, 2600)) {
            std::cerr << "Finder focus=" << screen->hasFocus() << " active=" << window.isActiveWindow()
                      << " tip=" << window.findChild<QLabel*>("clipboardTip")->text().toStdString() << '\n';
            return 1;
        }
        CHECK(manager);
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus() && window.isActiveWindow(); }, 2500));
        CHECK(!QApplication::activeModalWidget());
        if (transferOnSecondary) CHECK(reading.save(folder + "/linux-finder-reading.png"));
        CHECK(clipboard->image().size() == red.size() && clipboard->image().pixelColor(0, 0) == Qt::red);
        action("sendImage")->trigger();
        QTest::qWait(180);
        clipboard->setText("no image");
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "no image"; }, 1000));
        action("getImage")->trigger();
        if (!QTest::qWaitFor([&] { return !clipboard->image().isNull(); }, 2500)) {
            std::cerr << "Image reception failed, active window: " << window.isActiveWindow()
                      << ", message: " << window.findChild<QLabel*>("clipboardTip")->text().toStdString() << '\n';
            return 1;
        }
        CHECK(clipboard->image().size() == red.size() && clipboard->image().pixelColor(0, 0) == Qt::red);
        QTest::keyClick(screen, Qt::Key_F6);
        clipboard->setText("new local selection");
        QTest::qWait(270);
        CHECK(clipboard->text() == "new local selection");
        QTemporaryDir source;
        QFile proof(source.filePath("核对.txt"));
        CHECK(proof.open(QIODevice::WriteOnly) && proof.write("hello") == 5);
        proof.close();
        auto mime = new QMimeData;
        mime->setUrls({QUrl::fromLocalFile(proof.fileName())});
        clipboard->setMimeData(mime);
        QTest::qWait(80);
        QTest::keyClick(screen, Qt::Key_V, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return button("sendFiles") && button("sendFiles")->isVisible(); }, 3000));
        CHECK(button("sendFiles")->window()->screen() == window.windowHandle()->screen());
        CHECK(field("directory")->text() == "~/Downloads");
        field("directory")->setText("~/Documents");
        button("sendFiles")->click();
        // Headless Qt has no window manager to reactivate the parent on close.
        window.activateWindow();
        auto tip = window.findChild<QLabel*>("clipboardTip");
        CHECK(QTest::qWaitFor([&] { return tip->text().contains("已发送 1"); }, 3000));
        CHECK(QTest::qWaitFor([&] { return screen->hasFocus(); }, 2500));
        QTest::keyClick(screen, Qt::Key_C, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return tip->text().contains("文件已就绪"); }, 3500));
        auto urls = clipboard->mimeData()->urls();
        CHECK(urls.size() == 1);
        QFile received(urls.front().toLocalFile());
        CHECK(received.open(QIODevice::ReadOnly) && received.readAll() == "hello");
        received.close();
        clipboard->setText("end");
        CHECK(QTest::qWaitFor([&] { return !received.exists(); }, 1500));
        if (transferOnSecondary) moveToScreen(0, 1.0);
        button("disconnect")->click();
        CHECK(!screen->isVisible() && field("host")->isVisible() && !sharing->isChecked());
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
