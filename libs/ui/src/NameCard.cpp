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
    setStyleSheet(
        QString(
            "#nameCard { background: transparent; }"
            "#nameCard > QLabel { background: %6; border-radius: 4px; padding: 2px 4px; }"
            "#nameCaption { color: %1; }"
            "#nameCard QLineEdit { background: %2; color: %3; border: 1px solid %4; border-radius: 6px; padding: 5px 10px; font-size: 16px; font-weight: 500; selection-background-color: %4; selection-color: %2; }"
            "#nameProblem { color: %5; background: %6; border-radius: 4px; padding: 3px 8px; }")
            .arg(theme::quiet.name(), theme::field.name(), theme::formula.name(), theme::selected.name(), theme::error.name(),
                 theme::panel.name()));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    m_caption = new QLabel("Name this length · Enter applies · Esc keeps its name", this);
    m_caption->setObjectName("nameCaption");
    m_caption->setAlignment(Qt::AlignHCenter);
    column->addWidget(m_caption);
    m_field = new QLineEdit(this);
    m_field->setObjectName("lengthName");
    m_field->setToolTip("A name for this length, to use in formulas: hem, waist.\nIt can be changed later in Parameters.");
    m_field->installEventFilter(this);
    column->addWidget(m_field);
    m_problem = new QLabel(this);
    m_problem->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    m_problem->setObjectName("nameProblem");
    m_problem->setAlignment(Qt::AlignHCenter);
    m_problem->setWordWrap(true);
    m_problem->hide();
    column->addWidget(m_problem);

    connect(m_field, &QLineEdit::textChanged, this, [this] { showProblem({}); });
    connect(m_field, &QLineEdit::returnPressed, this, &NameCard::accept);
    hide();
}

void NameCard::open(const QString& name) {
    m_was = name;
    m_open = true;
    m_field->setText(name);
    showProblem({});
    adjustSize();
    show();
    raise();
    m_field->setFocus();
    m_field->selectAll();
}

void NameCard::dismiss() {
    m_open = false;
    hide();
}

void NameCard::showProblem(const QString& problem) {
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    adjustSize();
}

QString NameCard::problem() const { return m_problem->text(); }

void NameCard::accept() {
    if (!m_open) {
        return;
    }
    const QString name = m_field->text().trimmed();
    if (name == m_was) {
        keep();
        return;
    }
    emit chosen(name);  // the owner closes it, or says what is wrong with the name
}

void NameCard::keep() {
    if (!m_open) {
        return;
    }
    if (parentWidget()) {
        parentWidget()->setFocus();
    }
    dismiss();
    emit kept();
}

void NameCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool NameCard::eventFilter(QObject* watched,
                           QEvent* event) {
    if (watched == m_field && event->type() == QEvent::KeyPress) {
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
    if (watched == m_field && event->type() == QEvent::FocusOut && m_open) {
        QTimer::singleShot(0, this, [this] {
            const QWidget* now = QApplication::focusWidget();
            const bool here = now && (now == this || isAncestorOf(now) || now == parentWidget());
            if (m_open && !here) {
                keep();
            }
        });
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace twintailor::ui
