// A layer dragged by its name to another place.

#include "twintailor/ui/AttributeEditor.h"

#include <QEasingCurve>
#include <QGraphicsEffect>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollBar>
#include <QStyleHints>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

#include "twintailor/core/Find.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

QRect AttributeEditor::placeOf(OpId layer) const {
    const LayerRow* row = findBy(rows_, layer, &LayerRow::layer);
    return row ? layerRows_->itemAt(layerRows_->indexOf(row->card))->geometry() : QRect();
}

// Where a dragged layer lands is read off the rows as the layout places them (not
// as they slide): the free rows whose middle is above `y` are newer than it, the
// rest older. A mirror applied last never moves, and nothing goes below the base.
std::optional<AttributeEditor::Drop> AttributeEditor::dropAt(OpId layer, int y) const {
    std::vector<OpId> passed;  // the other layers that can be passed, newest first
    for (const LayerRow& row : rows_)
        if (!(row.layer == layer) && !std::ranges::contains(onTop_, row.layer)) passed.push_back(row.layer);
    if (passed.empty()) return std::nullopt;
    std::size_t newer = 0;
    while (newer + 1 < passed.size() && placeOf(passed[newer]).center().y() < y) ++newer;
    std::vector<OpId> others = made_;  // without the dragged one: where it goes is counted among these
    std::erase(others, layer);
    // Right after the newest layer that stays older.
    return Drop{static_cast<std::size_t>(std::ranges::find(others, passed[newer]) - others.begin()) + 1, passed[newer]};
}

// The dragged row moves to just above `above` in the layout and every row that
// has to move slides to its new place, so that the gap follows the mouse.
void AttributeEditor::makeRoom(QWidget* row, OpId above) {
    const LayerRow* found = findBy(rows_, above, &LayerRow::layer);
    if (!found || layerRows_->indexOf(row) == layerRows_->indexOf(found->card) - 1) return;
    const QWidget* target = found->card;
    std::vector<std::pair<QWidget*, QPoint>> before;
    for (int i = 0; i < layerRows_->count(); ++i)
        if (QWidget* other = layerRows_->itemAt(i)->widget()) before.emplace_back(other, other->pos());
    layerRows_->removeWidget(row);
    layerRows_->insertWidget(layerRows_->indexOf(target), row);
    layerPage_->layout()->activate();
    for (const auto& [other, from] : before) {
        const QPoint to = other->pos();
        if (from == to) continue;
        for (const QPointer<QPropertyAnimation>& old : slides_)
            if (old && old->targetObject() == other) old->stop();
        std::erase_if(slides_, [](const QPointer<QPropertyAnimation>& slide) { return slide.isNull(); });
        other->move(from);
        auto* slide = new QPropertyAnimation(other, "pos", this);
        slide->setDuration(140);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setStartValue(from);
        slide->setEndValue(to);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
        slides_.emplace_back(slide);
    }
}

void AttributeEditor::endDrag(bool drop) {
    if (!dragging_) return;
    const Dragging was = std::move(*dragging_);
    dragging_.reset();
    if (was.picture) was.picture->deleteLater();
    if (!was.started) return;
    QGuiApplication::restoreOverrideCursor();
    if (was.row) was.row->setGraphicsEffect(nullptr);  // the gap is full again, where it will land
    const auto now = static_cast<std::size_t>(std::ranges::find(made_, was.layer) - made_.begin());
    // Reported after this event: the rows are made again, and this button goes with them.
    const auto later = [this](auto what) { QMetaObject::invokeMethod(this, what, Qt::QueuedConnection); };
    if (drop && was.drop && was.drop->to != now) later([this, layer = was.layer, to = was.drop->to] { moveLayer(layer, to); });
    else later([this] { shownLayers_.clear(); emit layerOpened(); });  // put back as it was
}

bool AttributeEditor::eventFilter(QObject* watched, QEvent* event) {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i) {
        if (seamCards_[i].card != watched) continue;
        if (event->type() == QEvent::Enter) hover(seams_[i]);
        if (event->type() == QEvent::Leave) hover(std::nullopt);
        return false;
    }
    const LayerRow* taken = findBy(rows_, watched, &LayerRow::name);
    if (!taken) return QScrollArea::eventFilter(watched, event);
    const OpId layer = taken->layer;
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease) return false;
    const auto* mouse = static_cast<QMouseEvent*>(event);
    const QPoint where = mouse->globalPosition().toPoint();
    if (type == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
        dragging_ = Dragging{.layer = layer, .from = where};
    } else if (type == QEvent::MouseMove && dragging_ && (mouse->buttons() & Qt::LeftButton)) {
        if (!dragging_->started && (where - dragging_->from).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
            QWidget* row = taken->card;
            dragging_->started = true;
            dragging_->row = row;
            dragging_->grabbed = layerPage_->mapFromGlobal(dragging_->from).y() - row->y();
            // A picture of the row follows the mouse; the row stays behind as a dim gap.
            auto* picture = new QLabel(layerPage_);
            picture->setPixmap(row->grab());
            picture->setAttribute(Qt::WA_TransparentForMouseEvents);
            picture->setStyleSheet(QString("border: 1px solid %1; border-radius: 6px; background: %2;").arg(theme::cardEdgeViewed.name(), theme::header.name()));
            picture->setGeometry(row->geometry());
            auto* fade = new QGraphicsOpacityEffect(picture);
            fade->setOpacity(0.9);
            picture->setGraphicsEffect(fade);
            picture->show();
            picture->raise();
            dragging_->picture = picture;
            auto* dim = new QGraphicsOpacityEffect(row);
            dim->setOpacity(0.25);
            row->setGraphicsEffect(dim);
            QGuiApplication::setOverrideCursor(Qt::ClosedHandCursor);
        }
        if (dragging_->started) {
            if (!dragging_->row || !dragging_->picture) return true;  // the rows were made again meanwhile
            // Near the top or bottom edge of the list, it scrolls on.
            const int inView = layerScroll_->viewport()->mapFromGlobal(where).y();
            QScrollBar* bar = layerScroll_->verticalScrollBar();
            if (inView < 28) bar->setValue(bar->value() - 14);
            else if (inView > layerScroll_->viewport()->height() - 28) bar->setValue(bar->value() + 14);
            const int top = layerPage_->mapFromGlobal(where).y() - dragging_->grabbed;
            const QRect room = layerRows_->geometry();
            const int height = dragging_->picture->height();
            dragging_->picture->move(dragging_->picture->x(), std::clamp(top, room.top(), std::max(room.top(), room.bottom() - height)));
            if (const std::optional<Drop> at = dropAt(layer, dragging_->picture->geometry().center().y())) {
                dragging_->drop = at;
                makeRoom(dragging_->row, at->above);
            }
            return true;
        }
    } else if (type == QEvent::MouseButtonRelease && dragging_) {
        const bool dragged = dragging_->started;
        endDrag(true);
        return dragged;  // a drag is not a click
    }
    return false;
}

} // namespace twintailor::ui
