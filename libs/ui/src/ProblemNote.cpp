#include "twintailor/ui/ProblemNote.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QWheelEvent>
#include <algorithm>

#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

ProblemNote::ProblemNote(QWidget* parent) : QFrame(parent) {
    setObjectName("problemNote");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString("#problemNote { background: %1; border: 1px solid %2; border-radius: 6px; }"
                          "#problemNote QLabel { color: %2; padding: 2px 4px 2px 8px; }"
                          "#problemNote QToolButton { background: transparent; color: %3; border: 0; padding: 0 6px; }")
                      .arg(theme::panel.name(), theme::error.name(), theme::quiet.name()));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(4, 4, 4, 4);
    row->setSpacing(2);
    words_ = new QLabel(this);
    words_->setObjectName("problemWords");
    words_->setWordWrap(true);
    words_->setMaximumWidth(340);
    close_ = new QToolButton(this);
    close_->setObjectName("problemClose");
    close_->setText("✕");
    close_->setToolTip("Close");
    close_->setFocusPolicy(Qt::NoFocus);
    row->addWidget(words_, 1);
    row->addWidget(close_, 0, Qt::AlignTop);
    connect(close_, &QToolButton::clicked, this, [this] {
        hide();
        emit closed();
    });
    hide();
}

void ProblemNote::say(const QString& sentence) {
    words_->setText(sentence);
    setFixedWidth(std::min(360, words_->fontMetrics().horizontalAdvance(sentence) + 56));
    setFixedHeight(words_->heightForWidth(width() - 56) + 14);
    show();
    raise();
}

QString ProblemNote::sentence() const { return words_->text(); }

void ProblemNote::wheelEvent(QWheelEvent* event) { event->accept(); }

} // namespace twintailor::ui
