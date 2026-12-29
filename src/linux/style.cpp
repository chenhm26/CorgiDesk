#include "style.hpp"
#include <QPainter>
#include <QSvgRenderer>

namespace fit {

QIcon glyph(const QString& path, bool dark) {
    QIcon icon;
    for (bool selected : {false, true}) {
        auto color = selected ? (dark ? "#92b8ff" : "#215ce0") : (dark ? "#bccce5" : "#586d8c");
        auto svg = QString(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">
          <path d="%1" fill="none" stroke="%2" stroke-width="1.7" stroke-linecap="round"
                stroke-linejoin="round"/></svg>)").arg(path, color);
        QSvgRenderer render(svg.toUtf8());
        QPixmap image(64, 64);
        image.fill(Qt::transparent);
        QPainter draw(&image);
        render.render(&draw);
        draw.end();
        image.setDevicePixelRatio(2);
        icon.addPixmap(image, QIcon::Normal, selected ? QIcon::On : QIcon::Off);
    }
    return icon;
}

QString style(bool dark) {
    QString css = R"(
        QWidget { color: TEXT; background: BASE; font-size: 14px; }
        QLabel, QCheckBox { background: transparent; }
        #side, #side QWidget { background-color: PANEL; }
        #side { border-left: 1px solid RULE; }
        #header, #bar { border-bottom: 1px solid RULE; }
        #footer { border-top: 1px solid RULE; }
        #title { font-size: 25px; font-weight: 600; }
        #heading { font-size: 19px; font-weight: 600; }
        #caption { font-weight: 600; }
        #muted, #metrics { color: MUTED; font-size: 13px; }
        #metrics { font-size: 12px; color: GOOD; }
        #error { color: ALERT; }
        QComboBox { background: BASE; padding: 6px 10px; border: 1px solid BORDER; border-radius: 7px; }
        QComboBox::drop-down { border: none; width: 23px; }
        QComboBox:focus { border: 1px solid BLUE; }
        QComboBox QAbstractItemView { selection-background-color: TINT; selection-color: BLUE; }
        #side QCheckBox#autoProfile { padding: 2px; border: none; }
        QLineEdit { background: BASE; padding: 8px 12px; border: 1px solid BORDER;
                    border-radius: 8px; min-height: 25px; selection-background-color: #245ee5; }
        QLineEdit:focus { border: 2px solid BLUE; padding: 7px 11px; }
        QLineEdit:disabled, QCheckBox:disabled, QPushButton:disabled { color: MUTED; }
        QPushButton { padding: 7px 11px; border-radius: 8px; border: 1px solid transparent;
                      font-weight: 500; min-height: 20px; background-color: transparent; }
        QPushButton:hover, QPushButton:focus { background-color: TINT; color: BLUE; }
        QPushButton:focus { border: 1px solid BLUE; }
        QPushButton:checked, QPushButton[active="true"], #quiet { color: BLUE; background-color: TINT; }
        #connect { font-weight: 600; font-size: 16px; min-width: 168px; min-height: 32px;
                   color: white; background-color: #255ee2; }
        #connect:hover, #connect:focus { background-color: #184ec9; border-color: #82aeff; }
        #disconnect { background-color: ROSE; color: ALERT; border-color: REDBORDER; }
        #disconnect:hover { color: white; background-color: #c83443; }
        #side QPushButton { min-height: 48px; border: 1px solid BORDER; background-color: BASE; padding: 7px 4px; }
        #side QPushButton#grants { font-size: 17px; min-height: 26px; padding: 1px 8px; }
        #side QPushButton:hover { border-color: BLUE; }
        #side QPushButton:checked { border: 2px solid BLUE; background-color: TINT; color: BLUE;
                                    padding: 6px 3px; font-weight: 600; }
        #side QCheckBox { spacing: 14px; padding: 9px 0; border-bottom: 1px solid RULE; }
        QCheckBox:focus { color: BLUE; }
        QCheckBox::indicator { width: 15px; height: 15px; border-radius: 4px;
                               border: 1px solid BORDER; background-color: BASE; }
        QCheckBox::indicator:disabled { background-color: PANEL; }
        QCheckBox::indicator:checked { background: #255ee2; border-color: #255ee2; }
        #bar QPushButton { padding: 5px 6px; }
        QPushButton::menu-indicator { width: 0; }
        QMenu { border: 1px solid RULE; padding: 5px; }
        QMenu::item { padding: 6px 24px; border-radius: 5px; }
        QMenu::item:selected { background: TINT; color: BLUE; }
        QMenu::item:disabled { color: MUTED; }
        QMenu::separator { height: 1px; background: RULE; margin: 4px; }
        QToolTip { color: TEXT; background: PANEL; border: 1px solid BORDER; padding: 4px; }
    )";
    auto set = [&](const char* name, const char* light, const char* night) {
        css.replace(name, dark ? night : light);
    };
    set("REDBORDER", "#ffbdc3", "#7d4053");
    set("TEXT", "#172339", "#e6edfc");
    set("BASE", "#ffffff", "#182235");
    set("PANEL", "#f5f8fd", "#101a2d");
    set("RULE", "#dce5f2", "#34435b");
    set("BORDER", "#bfcee2", "#4b5e7b");
    set("BLUE", "#205cdb", "#95baff");
    set("TINT", "#e8f0ff", "#203a64");
    set("MUTED", "#586c8c", "#a8b7ce");
    set("ALERT", "#c6243d", "#ff99a6");
    set("ROSE", "#fff2f3", "#402939");
    set("GOOD", "#365b99", "#acbee1");
    return css;
}

} // namespace fit
