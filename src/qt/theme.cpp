#include "theme.hpp"
#include <QApplication>
#include <QGuiApplication>
#include <QMap>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>

namespace {
bool g_dark = true, g_auto = true;
struct Tokens {
    QString btn, border, border2, hover, accent, panel, mute, input, dim, strong, tabhover, tree, itemhover, sel, selText, hoverBorder;
    QColor window, base, alt, text, link, mid, midlight;
};
Tokens darkTokens() {
    return {"#2b3038", "#3a404a", "#30353d", "#343b46", "#408cff", "#262a31", "#6a717c", "#181a1e", "#8c939e", "#e4e7ec", "#c8ccd2", "#1a1d21", "#262c35", "#2d4a78", "#ffffff", "#4a5260",
            QColor(30, 33, 38), QColor(24, 26, 30), QColor(37, 41, 48), QColor(228, 231, 236), QColor(120, 175, 255), QColor("#3a404a"), QColor("#262c35")};
}
Tokens lightTokens() {
    return {"#e8ebf0", "#c3c9d2", "#d3d8e0", "#dce1e9", "#2563eb", "#e9ecf1", "#8a919c", "#ffffff", "#5f6773", "#1c2128", "#3a424d", "#fbfcfd", "#e6ebf3", "#cfe0ff", "#0b1d40", "#aab2bf",
            QColor(240, 242, 245), QColor(255, 255, 255), QColor(245, 246, 248), QColor(28, 33, 40), QColor(30, 90, 200), QColor("#c3c9d2"), QColor("#e6ebf3")};
}
const char* kSheet = R"(
QToolButton { background:@btn@; border:1px solid @border@; border-radius:4px; padding:5px 10px; min-height:20px; }
QToolButton:hover { background:@hover@; border-color:@hoverBorder@; }
QToolButton:pressed, QToolButton:checked { background:@accent@; border-color:@accent@; color:white; }
QToolButton:disabled { color:@mute@; background:@panel@; border-color:@border2@; }
QToolButton:focus { border-color:@accent@; }
QToolButton::menu-indicator { image:none; }
QPushButton { background:@btn@; border:1px solid @border@; border-radius:4px; padding:6px 16px; min-height:20px; }
QPushButton:hover { background:@hover@; } QPushButton:default { border-color:@accent@; } QPushButton:disabled { color:@mute@; }
QComboBox, QDateEdit, QTimeEdit, QLineEdit, QSpinBox { background:@input@; border:1px solid @border@; border-radius:4px; padding:4px 8px; min-height:20px; }
QComboBox:focus, QDateEdit:focus, QTimeEdit:focus, QLineEdit:focus, QSpinBox:focus { border-color:@accent@; }
QCheckBox::indicator { width:16px; height:16px; border:1px solid @mute@; border-radius:3px; background:@input@; }
QCheckBox::indicator:checked { background:@accent@; border-color:@accent@; image:none; }
QCheckBox::indicator:focus { border-color:@accent@; }
QRadioButton::indicator { width:16px; height:16px; border:1px solid @mute@; border-radius:9px; background:@input@; }
QRadioButton::indicator:checked { background:qradialgradient(cx:0.5,cy:0.5,radius:0.5,fx:0.5,fy:0.5,stop:0 @accent@,stop:0.55 @accent@,stop:0.6 @input@,stop:1 @input@); border-color:@accent@; }
QTabWidget::pane { border:0; border-top:1px solid @border@; }
QTabBar::tab { padding:8px 22px; background:transparent; color:@dim@; border-bottom:2px solid transparent; }
QTabBar::tab:selected { color:@strong@; border-bottom:2px solid @accent@; }
QTabBar::tab:hover:!selected { color:@tabhover@; }
QDockWidget { font-weight:600; } QDockWidget::title { background:@panel@; padding:6px 8px; border-bottom:1px solid @border@; }
QTreeWidget, QListWidget { background:@tree@; border:0; outline:0; }
QTreeWidget::item, QListWidget::item { padding:4px 2px; } QTreeWidget::item:hover, QListWidget::item:hover { background:@itemhover@; }
QTreeWidget::item:selected, QListWidget::item:selected { background:@sel@; color:@selText@; }
QMenuBar { background:@panel@; } QMenuBar::item { padding:6px 12px; background:transparent; } QMenuBar::item:selected { background:@hover@; }
QMenu { background:@panel@; border:1px solid @border@; padding:4px; } QMenu::item { padding:6px 24px; border-radius:3px; } QMenu::item:selected { background:@sel@; color:@selText@; }
QStatusBar { background:@panel@; color:@dim@; } QStatusBar::item { border:0; }
QProgressBar { border:1px solid @border@; border-radius:4px; background:@input@; text-align:center; min-height:16px; } QProgressBar::chunk { background:@accent@; border-radius:3px; }
QToolTip { background:@panel@; color:@strong@; border:1px solid @hoverBorder@; padding:4px; }
)";
void apply(QApplication& app, bool dark) {
    g_dark = dark;
    Tokens t = dark ? darkTokens() : lightTokens();
    QPalette p; const QColor dim(t.dim);
    p.setColor(QPalette::Window, t.window); p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.base); p.setColor(QPalette::AlternateBase, t.alt);
    p.setColor(QPalette::Text, t.text); p.setColor(QPalette::Button, QColor(t.btn)); p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::ToolTipBase, QColor(t.panel)); p.setColor(QPalette::ToolTipText, t.text);
    p.setColor(QPalette::Highlight, QColor(t.accent)); p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, dim); p.setColor(QPalette::Link, t.link);
    p.setColor(QPalette::Mid, t.mid); p.setColor(QPalette::Midlight, t.midlight);
    p.setColor(QPalette::Disabled, QPalette::Text, dim); p.setColor(QPalette::Disabled, QPalette::ButtonText, dim); p.setColor(QPalette::Disabled, QPalette::WindowText, dim);
    app.setPalette(p);
    QString s = QString::fromUtf8(kSheet);
    const QMap<QString, QString> m = {{"btn", t.btn}, {"border", t.border}, {"border2", t.border2}, {"hover", t.hover}, {"accent", t.accent}, {"panel", t.panel}, {"mute", t.mute}, {"input", t.input},
                                      {"dim", t.dim}, {"strong", t.strong}, {"tabhover", t.tabhover}, {"tree", t.tree}, {"itemhover", t.itemhover}, {"sel", t.sel}, {"selText", t.selText}, {"hoverBorder", t.hoverBorder}};
    for (auto it = m.begin(); it != m.end(); ++it) s.replace("@" + it.key() + "@", it.value());
    app.setStyleSheet(s);
}
}  // namespace

bool themeIsDark() { return g_dark; }

void applyTheme(QApplication& app, const std::string& mode) {
    static bool first = true;
    if (first) {
        first = false;
        app.setStyle(QStyleFactory::create("Fusion"));
        // "auto" follows the system live: the colour scheme can change while the application runs (sunset schedule, user toggle)
        QObject::connect(app.styleHints(), &QStyleHints::colorSchemeChanged, &app, [&app] { if (g_auto) apply(app, QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light); });
    }
    g_auto = mode != "dark" && mode != "light";
    bool dark = mode == "dark" ? true : mode == "light" ? false : QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;   // unknown scheme: dark
    apply(app, dark);
}
