#include "linux/window.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QClipboard>
#include <QPushButton>
#include <QTest>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try {
        CHECK(argc == 3);
        const auto folder = QString::fromLocal8Bit(argv[2]);
        fit::Window window;
        window.show();
        window.activateWindow();
        QTest::qWait(100);
        auto field = [&](auto name) { return window.findChild<QLineEdit*>(name); };
        auto button = [&](auto name) { return window.findChild<QPushButton*>(name); };
        CHECK(field("host") && field("user") && field("password") && button("connect"));
        CHECK(window.grab().save(folder + "/linux-connect.png"));
        button("theme")->click();
        button("language")->click();
        QTest::qWait(80);
        CHECK(button("connect")->text().contains("Connect"));
        CHECK(window.grab().save(folder + "/linux-dark.png"));
        button("theme")->click();
        button("language")->click();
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
        QPoint center(screen->width() / 2, screen->height() / 2);
        auto image = screen->grab().toImage();
        CHECK(image.pixelColor(image.width() / 2, image.height() / 2) == QColor(33, 82, 255));
        QTest::keyClick(screen, Qt::Key_F9);
        QTest::keyClick(screen, Qt::Key_F10);
        QTest::keyClick(screen, Qt::Key_B);
        QTest::keyClick(screen, Qt::Key_F10);
        // A key held across a read-only period must not resume on auto-repeat.
        QKeyEvent repeated(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, "b", true);
        QApplication::sendEvent(screen, &repeated);
        QTest::mouseClick(screen, Qt::LeftButton, {}, center);
        QTest::keyClick(screen, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(screen, Qt::Key_F8);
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
        QTest::keyClick(screen, Qt::Key_V, Qt::ControlModifier);
        QFocusEvent lost(QEvent::FocusOut);
        QApplication::sendEvent(screen, &lost);
        QTest::qWait(170);
        QTest::keyClick(screen, Qt::Key_Z);
        QTest::qWait(100);
        QTest::keyClick(screen, Qt::Key_C, Qt::ControlModifier);
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "Mac copy"; }, 2500));
        QImage red(16, 12, QImage::Format_RGB32);
        red.fill(Qt::red);
        clipboard->setImage(red);
        auto menu = button("clipboard")->menu();
        menu->popup(window.mapToGlobal(QPoint(20, 30)));
        QTest::qWait(60);
        auto actions = menu->actions();
        CHECK(actions.size() == 7);
        QTest::keyClick(menu, Qt::Key_Escape);
        CHECK(QTest::qWaitFor([&] { return !menu->isVisible() && window.isActiveWindow() && screen->hasFocus(); }, 2500));
        actions[6]->trigger();
        QTest::qWait(180);
        clipboard->setText("no image");
        CHECK(QTest::qWaitFor([&] { return clipboard->text() == "no image"; }, 1000));
        actions[5]->trigger();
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
        button("disconnect")->click();
        CHECK(!screen->isVisible() && field("host")->isVisible() && !sharing->isChecked());
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
