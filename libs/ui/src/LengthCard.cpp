#include "twintailor/ui/LengthCard.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>

#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "Lists.h"

namespace twintailor::ui {

LengthCard::LengthCard(QWidget* parent) : CardFor("length", {}, parent) {
    setStyleSheet(styleSheet() +
                  QString("#lengthNumber QLineEdit { padding: 5px 4px 5px 10px; font-size: 16px; }"
                          "#lengthNumber QLabel#lengthNamed { color: %1; padding: 0 0 0 10px; font-size: 16px; font-weight: 500; }"
                          "#lengthCard QComboBox { background: %2; color: %3; border: 1px solid %4; border-radius: 6px; padding: 6px 8px; }")
                      .arg(theme::formula.name(), theme::panel.name(), theme::text.name(), theme::cardEdgeOpen.name()));

    QHBoxLayout* bar = addRow();
    // A length that is a parameter alone is typed as the parameter: its name stands before the number.
    QFrame* number = addFrame(bar, "=");
    number->setMinimumWidth(110);
    named_ = number->findChild<QLabel*>();
    named_->setObjectName("lengthNamed");
    field_ = addField(number, Unit::Length, "lengthEditor", "Type a length, or press on the number and pull sideways to change it.\nShift: faster · Alt: finer");
    scope_ = new QComboBox(this);
    scope_->setObjectName("lengthScope");
    scope_->setFocusPolicy(Qt::ClickFocus);
    takeWheelOnlyWithFocus(*scope_);
    scope_->addItems({"Edge only", "Shape's setting"});
    scope_->setToolTip("Edge only: this edge gets a length of its own and the rest of the shape keeps its setting.\n"
                       "The shape's setting: the shape sets this edge, and the edge opposite it with it.");
    bar->addWidget(scope_);
    addApplyAndCancel(bar, "Cancel · Esc");
    connect(scope_, &QComboBox::activated, this, [this](int chosen) {
        if (what_) emit scopeChosen(chosen == 0);
        field_->setFocus();
    });
}

void LengthCard::open(const session::Outcome::LengthField& what, const QString& text) {
    what_ = what;
    caption_->setText(QString::fromStdString(what.caption));
    const QString name = QString::fromStdString(what.parameterName);
    named_->setText(name + " =");
    named_->setToolTip(QString("This length is %1. What you type is %1's value: the edge keeps its name, and everything that uses %1 follows.").arg(name));
    named_->setVisible(what.parameter.has_value());
    {
        const QSignalBlocker quiet(scope_);
        scope_->setVisible(what.canSwitch);
        scope_->setItemText(1, what.shapeSetting.empty() ? QString("Shape's setting") : "Shape's " + QString::fromStdString(what.shapeSetting).toLower());
        scope_->setCurrentIndex(what.ownLength ? 0 : 1);
    }
    put(field_, what.field, Limits::any(), text);
    openAt(*field_);
}

QLineEdit* LengthCard::field() const { return field_; }

void LengthCard::leave() { cancel(); }

} // namespace twintailor::ui
