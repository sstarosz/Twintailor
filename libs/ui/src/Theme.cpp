#include "twintailor/ui/Theme.h"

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
        QPushButton#sectionHeader:hover { background: %7; }
    )")
                          .arg(header.name(), selectedFill.name(), selected.name(), edge.name(), formula.name(), error.name(), hovered.name()));
}

QString textColour(const QColor& colour) { return QString("color: %1").arg(colour.name()); }

QString cardButtonHover(const QString& card, const QString& apply) {
    return QString("%1 QToolButton:hover { background: %3; border-color: %4; }"
                   "%1 QToolButton:checked:hover, %1 QToolButton%2:hover { background: %5; border-color: %6; }")
        .arg(card, apply, hovered.name(), quiet.name(), chosenHovered.name(), selectedText.name());
}

} // namespace twintailor::ui::theme
