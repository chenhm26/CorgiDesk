#include "window.hpp"
#include <QApplication>
#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::puts(CORGIDESK_VERSION);
        return 0;
    }
    QApplication app(argc, argv);
    QGuiApplication::setDesktopFileName("corgidesk");
    QCoreApplication::setOrganizationName("CorgiDesk");
    QCoreApplication::setApplicationName("CorgiDesk");
    QCoreApplication::setApplicationVersion(CORGIDESK_VERSION);
    fit::Window window;
    window.show();
    return app.exec();
}
