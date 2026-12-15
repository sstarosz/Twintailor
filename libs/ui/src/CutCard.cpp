#include "twintailor/ui/CutCard.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

CutCard::CutCard(QWidget* parent) : QFrame(parent) {
    setObjectName("cutCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setFocusPolicy(Qt::StrongFocus);  // for Escape
    setStyleSheet(QString("#cutCard { background: transparent; }"
                          "#cutCaption { color: %1; }")
                      .arg(theme::quiet.name()) +
                  theme::cardButtons("#cutCard", "#cutNoApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    auto* caption = new QLabel("Cut · which side stays? · Esc cuts nothing", this);
    caption->setObjectName("cutCaption");
    caption->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    const auto button = [&](const char* name, const QString& tip) {
        auto* made = new QToolButton(this);
        made->setObjectName(name);
        made->setToolTip(tip);
        made->setFocusPolicy(Qt::ClickFocus);
        made->setAttribute(Qt::WA_Hover, true);
        made->installEventFilter(this);
        bar->addWidget(made);
        return made;
    };
    keep_[static_cast<std::size_t>(Cut::Side::Left)] = button("cutKeepLeft", "Keep this side; the other is cut away. The shaded cloth goes.");
    keep_[static_cast<std::size_t>(Cut::Side::Right)] = button("cutKeepRight", "Keep this side; the other is cut away. The shaded cloth goes.");
    both_ = button("cutKeepBoth", "Keep both sides, as two panels sewn to nothing: a split");
    both_->setText("Keep both");
    cancel_ = button("cutNothing", "Cut nothing · Esc");
    cancel_->setText("✕");
    column->addLayout(bar);

    connect(keep_[0], &QToolButton::clicked, this, [this] {
        if (const std::optional<What> was = what_) {
            dismiss();
            emit chosen(was->panel, was->line, Cut::Side::Left);
        }
    });
    connect(keep_[1], &QToolButton::clicked, this, [this] {
        if (const std::optional<What> was = what_) {
            dismiss();
            emit chosen(was->panel, was->line, Cut::Side::Right);
        }
    });
    connect(both_, &QToolButton::clicked, this, [this] {
        if (const std::optional<What> was = what_) {
            dismiss();
            emit split(was->panel, was->line);
        }
    });
    connect(cancel_, &QToolButton::clicked, this, &CutCard::cancel);
    hide();
}

void CutCard::open(PanelId panel, LineRef line, const Sides& sides) {
    keep_[static_cast<std::size_t>(Cut::Side::Left)]->setText("Keep " + sides.left);
    keep_[static_cast<std::size_t>(Cut::Side::Right)]->setText("Keep " + sides.right);
    what_ = What{panel, line};
    point(std::nullopt);
    adjustSize();
    show();
    raise();
    setFocus();
}

void CutCard::dismiss() {
    what_.reset();
    point(std::nullopt);
    hide();
}

void CutCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void CutCard::point(std::optional<Cut::Side> keep) {
    if (keep == pointedAt_) return;
    pointedAt_ = keep;
    emit pointed(keep);
}

void CutCard::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        cancel();
        return;
    }
    QFrame::keyPressEvent(event);
}

void CutCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool CutCard::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Enter || event->type() == QEvent::HoverEnter) {
        if (watched == keep_[0]) point(Cut::Side::Left);
        else if (watched == keep_[1]) point(Cut::Side::Right);
        else point(std::nullopt);
    }
    if ((event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave) && (watched == keep_[0] || watched == keep_[1])) point(std::nullopt);
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        cancel();
        return true;
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace twintailor::ui
