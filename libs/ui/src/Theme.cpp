#include "twintailor/ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace twintailor::ui::theme {

void apply(QApplication& app) {
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    p.setColor(QPalette::Window, panel);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, field);
    p.setColor(QPalette::AlternateBase, header);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::PlaceholderText, quiet);
    p.setColor(QPalette::Button, header);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, selectedFill);
    p.setColor(QPalette::HighlightedText, selectedText);
    p.setColor(QPalette::ToolTipBase, QColor(15, 16, 18));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Mid, edge);
    p.setColor(QPalette::Dark, QColor(18, 19, 21));
    p.setColor(QPalette::Disabled, QPalette::Text, quiet.darker(140));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, quiet.darker(140));
    QApplication::setPalette(p);
    // Only what the palette cannot say: dock titles, the shelf, fields.
    app.setStyleSheet(QString(R"(
        QDockWidget::title { background: %1; padding: 4px 8px; }
        QToolBar#shelfRow { background: %1; border: 0; spacing: 3px; padding: 4px 6px; }
        QToolBar#shelfRow QToolButton { border-radius: 6px; padding: 4px; }
        QToolBar#shelfRow QToolButton:checked { background: %2; border: 1px solid %3; }
        QLineEdit { border: 1px solid %4; border-radius: 3px; padding: 1px 6px; }
        QLineEdit[formula="true"] { color: %5; border-color: #1f635e; }
        QLineEdit[refused="true"] { border-color: %6; }
        QPushButton#sectionHeader { text-align: left; background: #26282c; border: 0; border-top: 1px solid #1a1b1e; padding: 4px 8px; font-weight: 600; }
        QStatusBar { background: #121315; }
        QToolButton:hover, QPushButton:hover { background: %7; border: 1px solid %4; border-radius: 4px; }
        QToolButton#addOperation { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 3px 20px 3px 5px; }
        QToolButton#addOperation:hover { background: %7; border-color: %4; }
        QToolButton#addOperation::menu-indicator { subcontrol-origin: padding; subcontrol-position: center right; right: 4px; }
        QPushButton#sectionHeader:hover { background: %7; }
        QMenuBar::item { background: transparent; padding: 4px 9px; border-radius: 4px; }
        QMenuBar::item:selected, QMenuBar::item:pressed { background: %7; }
        QTabBar::tab { background: transparent; color: %8; border: 0; border-radius: 4px; padding: 4px 12px; margin: 1px 1px 0 1px; }
        QTabBar::tab:selected { background: %1; color: %9; }
        QTabBar::tab:hover:!selected { background: %7; color: %9; }
        QTreeView::item:hover:!selected { background: %7; }
    )")
                          .arg(header.name(), selectedFill.name(), selected.name(), edge.name(), formula.name(), error.name(), hovered.name(), quiet.name(), text.name()));
}

QColor creaseColour(double angle) {
    const double share = std::clamp(std::abs(angle) / 180.0, 0.0, 1.0);
    const QColor& full = angle < 0.0 ? creaseBack : crease;
    // Never quite grey: a crease of a few degrees is still a crease.
    const double strength = 0.3 + 0.7 * share;
    const auto mixed = [&](int from, int to) { return static_cast<int>(std::lround(from + (to - from) * strength)); };
    return {mixed(quiet.red(), full.red()), mixed(quiet.green(), full.green()), mixed(quiet.blue(), full.blue())};
}

QString textColour(const QColor& colour) { return QString("color: %1").arg(colour.name()); }

QString cardButtons(const QString& card, const QString& apply) {
    // A chosen button is amber. The apply button looks as the others do, and turns amber under the pointer:
    // amber that is always on would read as chosen. One that is switched off is neither.
    return QString("%1 QToolButton { background: %3; color: %4; border: 1px solid %5; border-radius: 6px; min-width: 30px; min-height: 30px; font-size: 15px; padding: 0 8px; }"
                   "%1 QToolButton:checked { background: %6; color: %7; border-color: %7; }"
                   "%1 QToolButton:disabled, %1 QToolButton%2:disabled { background: %3; color: %8; border-color: %5; }"
                   "%1 QToolButton:hover { background: %9; border-color: %8; }"
                   "%1 QToolButton:checked:hover { background: %10; border-color: %11; }"
                   "%1 QToolButton%2:hover { background: %6; color: %7; border-color: %7; }")
        .arg(card, apply, panel.name(), text.name(), cardEdgeOpen.name(), chosenFill.name(), selected.name(), quiet.name())
        .arg(hovered.name(), chosenHovered.name(), selectedText.name());
}

} // namespace twintailor::ui::theme
