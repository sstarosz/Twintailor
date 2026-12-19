#include "twintailor/ui/NameCard.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

NameCard::NameCard(QWidget* parent) : QFrame(parent) {
    setObjectName("nameCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the bar stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#nameCard { background: transparent; }"
        "#nameCard > QLabel { background: %6; border-radius: 4px; padding: 2px 4px; }"
        "#nameCaption { color: %1; }"
        "#nameCard QLineEdit { background: %2; color: %3; border: 1px solid %4; border-radius: 6px; padding: 5px 10px; font-size: 16px; font-weight: 500; selection-background-color: %4; selection-color: %2; }"
        "#nameProblem { color: %5; background: %6; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::quiet.name(), theme::field.name(), theme::formula.name(), theme::selected.name(), theme::error.name(), theme::panel.name()));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    caption_ = new QLabel("Name this length · Enter applies · Esc keeps its name", this);
    caption_->setObjectName("nameCaption");
    caption_->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption_);
    field_ = new QLineEdit(this);
    field_->setObjectName("lengthName");
    field_->setToolTip("A name for this length, to use in formulas: hem, waist.\nIt can be changed later in Parameters.");
    field_->installEventFilter(this);
    column->addWidget(field_);
    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("nameProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(field_, &QLineEdit::textChanged, this, [this] { showProblem({}); });
    connect(field_, &QLineEdit::returnPressed, this, &NameCard::accept);
    hide();
}

void NameCard::open(const QString& name) {
    was_ = name;
    open_ = true;
    field_->setText(name);
    showProblem({});
    adjustSize();
    show();
    raise();
    field_->setFocus();
    field_->selectAll();
}

void NameCard::dismiss() {
    open_ = false;
    hide();
}

void NameCard::showProblem(const QString& problem) {
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    adjustSize();
}

QString NameCard::problem() const { return problem_->text(); }

void NameCard::accept() {
    if (!open_) return;
    const QString name = field_->text().trimmed();
    if (name == was_) {
        keep();
        return;
    }
    emit chosen(name);  // the owner closes it, or says what is wrong with the name
}

void NameCard::keep() {
    if (!open_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void NameCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool NameCard::eventFilter(QObject* watched, QEvent* event) {
    if (watched == field_ && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            keep();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            accept();
            return true;
        }
    }
    // Leaving the field for anywhere but the bar or the table it is on keeps the name it has.
    if (watched == field_ && event->type() == QEvent::FocusOut && open_) {
        QTimer::singleShot(0, this, [this] {
            const QWidget* now = QApplication::focusWidget();
            const bool here = now && (now == this || isAncestorOf(now) || now == parentWidget());
            if (open_ && !here) keep();
        });
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace twintailor::ui
