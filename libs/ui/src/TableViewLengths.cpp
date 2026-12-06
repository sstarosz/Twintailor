// A length typed on the table: the bar by the edge's label, the anchors that say
// which end stays, and the outline as it was.

#include "twintailor/ui/TableView.h"

#include <QFontMetricsF>
#include <QLineF>
#include <QPainter>
#include <algorithm>
#include <cmath>

#include "twintailor/core/Drawing.h"
#include "twintailor/ui/Theme.h"
#include "TableViewShared.h"

namespace twintailor::ui {

void TableView::closeLength() {
    card_->dismiss();
    typing_.reset();
    update();
}

void TableView::nameLength(const session::Outcome::NameField& what) {
    naming_ = what;
    nameCard_->open(QString::fromStdString(what.name));
    placeNameCard();
    update();
}

void TableView::closeName() {
    nameCard_->dismiss();
    naming_.reset();
    update();
}

void TableView::showKeeping(SetLength::Keeping keeping) {
    if (!typing_ || !typing_->keeping) return;
    typing_->keeping = keeping;
    update();
}

void TableView::typeLength(const session::Outcome::LengthField& what, const QString& text) {
    // The panel as it is when the bar first opens is what the preview is shown against.
    if (!card_->isVisible()) {
        const Drawn* d = chosen();
        ghost_ = d ? d->pattern : Pattern{};
    }
    typing_ = what;
    card_->open(what, text);
    placeEditor();
    update();
}

std::optional<TableView::Anchors> TableView::anchors() const {
    const Drawn* d = chosen();
    if (!typing_ || !typing_->keeping || !card_->isVisible() || !d) return std::nullopt;
    // The two ends of what is typed, on the screen: those of an edge, or of a line.
    QPointF start, end, outward;
    if (typing_->line) {
        const auto line = std::ranges::find(d->pattern.lines, *typing_->line, &InternalLine::name);
        if (line == d->pattern.lines.end()) return std::nullopt;
        start = toScreen(line->start);
        end = toScreen(line->end);
        outward = lineSideways(end - start);
    } else {
        if (!d->pattern.contains(typing_->edge)) return std::nullopt;
        const Edge& edge = d->pattern.edge(typing_->edge);
        start = toScreen(d->pattern.vertices[edge.start].position);
        end = toScreen(d->pattern.vertices[edge.end].position);
        outward = stepAway(*this, d->pattern, edge);
    }
    const QPointF along = end - start;
    // The ends are told apart by where they are on the screen: left and right for an edge that runs
    // across, top and bottom for one that runs up.
    const bool across = std::abs(along.x()) >= std::abs(along.y());
    const bool startFirst = across ? along.x() >= 0.0 : along.y() >= 0.0;
    Anchors set;
    set.at[0] = startFirst ? start : end;
    set.at[2] = startFirst ? end : start;
    set.at[1] = (start + end) / 2.0;
    set.keeps[0] = startFirst ? SetLength::Keeping::Start : SetLength::Keeping::End;
    set.keeps[1] = SetLength::Keeping::Middle;
    set.keeps[2] = startFirst ? SetLength::Keeping::End : SetLength::Keeping::Start;
    set.word[0] = across ? "Left" : "Top";
    set.word[1] = "Midpoint";
    set.word[2] = across ? "Right" : "Bottom";
    set.outward = outward;
    // On a short edge the three would lie on top of each other: they go in a row beside it, with a line from each.
    const double length = std::hypot(along.x(), along.y());
    set.beside = length < 190.0;
    if (!set.beside) {
        for (int i = 0; i < 3; ++i) set.target[i] = set.at[i];
    } else {
        const QPointF unit = length > 1e-6 ? (set.at[2] - set.at[0]) / std::hypot(set.at[2].x() - set.at[0].x(), set.at[2].y() - set.at[0].y()) : QPointF(1, 0);
        const QPointF centre = set.at[1] - set.outward * 44.0;
        set.target[0] = centre - unit * 68.0;
        set.target[1] = centre;
        set.target[2] = centre + unit * 68.0;
    }
    return set;
}

QString TableView::anchorWord(SetLength::Keeping keeping) const {
    const std::optional<Anchors> set = anchors();
    if (set)
        for (int i = 0; i < 3; ++i)
            if (set->keeps[i] == keeping) return set->word[i];
    return {};
}

QPointF TableView::anchorPosition(SetLength::Keeping keeping) const {
    const std::optional<Anchors> set = anchors();
    if (set)
        for (int i = 0; i < 3; ++i)
            if (set->keeps[i] == keeping) return set->target[i];
    return {};
}

std::optional<SetLength::Keeping> TableView::anchorAt(QPointF screen) const {
    const std::optional<Anchors> set = anchors();
    if (!set) return std::nullopt;
    for (int i = 0; i < 3; ++i)
        if (QLineF(screen, set->target[i]).length() <= 16.0) return set->keeps[i];
    return std::nullopt;
}

void TableView::placeEditor() {
    if (!typing_ || !card_->isVisible()) return;
    // By the edge's label, on the side away from the panel; where it has none (it was left out for
    // lying over another), by the pointer.
    QPointF anchor = pointer_;
    QPointF outward(0, -1);
    const Drawn* d = chosen();
    if (typing_->line) {
        for (const auto& [box, line] : lineLabels_) {
            if (!(line == *typing_->line)) continue;
            anchor = box.center();
            const auto drawn = d ? std::ranges::find(d->pattern.lines, line, &InternalLine::name) : std::vector<InternalLine>::const_iterator{};
            if (d && drawn != d->pattern.lines.end()) outward = lineSideways(toScreen(drawn->end) - toScreen(drawn->start));
        }
    } else {
        for (const auto& [box, edge] : lengthLabels_) {
            if (!(edge == typing_->edge)) continue;
            anchor = box.center();
            if (d && d->pattern.contains(edge)) outward = stepAway(*this, d->pattern, d->pattern.edge(edge));
        }
    }
    placeBeside(*card_, anchor, outward);
}

void TableView::placeBeside(QWidget& card, QPointF anchor, QPointF outward) {
    const QSize size = card.size();
    QPointF at = anchor - QPointF(size.width() / 2.0, size.height() / 2.0);
    if (std::abs(outward.y()) >= std::abs(outward.x())) at.ry() += outward.y() * (size.height() / 2.0 + 18);
    else at.rx() += outward.x() * (size.width() / 2.0 + 24);
    const int margin = 6;
    const int x = std::clamp(qRound(at.x()), margin, std::max(margin, width() - size.width() - margin));
    const int y = std::clamp(qRound(at.y()), margin, std::max(margin, height() - size.height() - margin));
    if (card.pos() != QPoint(x, y)) card.move(x, y);
}

namespace {

// The arrow for a way on the screen: across or up and down, whichever it goes more.
QString arrowFor(QPointF way) {
    if (std::abs(way.x()) >= std::abs(way.y())) return way.x() >= 0.0 ? "→" : "←";
    return way.y() >= 0.0 ? "↓" : "↑";
}

} // namespace

void TableView::openPleats(const session::Outcome::PleatsField& what, PleatsCard::Shown shown) {
    if (const Drawn* d = drawnOf(what.edge.panel); d && d->pattern.contains(what.edge.edge)) {
        const Edge& edge = d->pattern.edge(what.edge.edge);
        const QPointF runs = toScreen(d->pattern.vertices[edge.end].position) - toScreen(d->pattern.vertices[edge.start].position);
        shown.towardsEnd = arrowFor(runs);
        shown.towardsStart = arrowFor(-runs);
    }
    pleatsCard_->open(what, shown);
    placePleatsCard();
    update();
}

void TableView::placePleatsCard() {
    const std::optional<session::Outcome::PleatsField>& what = pleatsCard_->what();
    if (!what || !pleatsCard_->isVisible()) return;
    // By the middle of the edge, on the side away from the panel; where it is gone, by the pointer.
    QPointF anchor = pointer_;
    QPointF outward(0, -1);
    if (const Drawn* d = drawnOf(what->edge.panel); d && d->pattern.contains(what->edge.edge)) {
        const Edge& edge = d->pattern.edge(what->edge.edge);
        anchor = toScreen(midpoint(d->pattern, edge));
        outward = stepAway(*this, d->pattern, edge);
    }
    placeBeside(*pleatsCard_, anchor, outward);
}

void TableView::showProblem(const session::Problem& problem) {
    problemAbout_.reset();
    problemNote_->hide();
    if (!problem.panel || !drawnOf(*problem.panel)) return;
    problemAbout_ = problem;
    problemNote_->say(QString::fromStdString(problem.sentence));
    placeProblemNote();
    update();
}

void TableView::clearProblem() {
    if (!problemAbout_) return;
    problemAbout_.reset();
    problemNote_->hide();
    update();
}

void TableView::placeProblemNote() {
    if (!problemAbout_ || !problemNote_->isVisible()) return;
    const Drawn* d = problemAbout_->panel ? drawnOf(*problemAbout_->panel) : nullptr;
    if (!d) return;
    // By the edge's middle, away from its panel; by the corner, above it; else above the panel's outline.
    QPointF anchor, outward(0, -1);
    if (problemAbout_->edge && d->pattern.contains(*problemAbout_->edge)) {
        const Edge& edge = d->pattern.edge(*problemAbout_->edge);
        anchor = toScreen(midpoint(d->pattern, edge));
        outward = stepAway(*this, d->pattern, edge);
    } else if (problemAbout_->corner && d->pattern.contains(*problemAbout_->corner)) {
        anchor = toScreen(d->pattern.position(*problemAbout_->corner));
    } else {
        double top = 1e300, left = 1e300, right = -1e300;
        for (const Vertex& vertex : d->pattern.vertices) {
            const QPointF at = toScreen(vertex.position);
            top = std::min(top, at.y());
            left = std::min(left, at.x());
            right = std::max(right, at.x());
        }
        anchor = QPointF((left + right) / 2.0, top);
    }
    placeBeside(*problemNote_, anchor, outward);
}

void TableView::placeNameCard() {
    if (!naming_ || !nameCard_->isOpen()) return;
    // Under the label of the edge, where it is painted; where it has none, by the pointer.
    QPointF anchor = pointer_;
    const auto of = std::ranges::find_if(edgeLabels_, [&](const auto& painted) { return painted.second == naming_->edge; });
    if (of != edgeLabels_.end()) anchor = of->first.center() + QPointF(0, of->first.height() / 2.0);
    else if (const Drawn* d = chosen(); d && d->panel == naming_->edge.panel)
        for (const auto& [box, edge] : lengthLabels_)
            if (edge == naming_->edge.edge) anchor = box.center() + QPointF(0, box.height() / 2.0);
    const QSize size = nameCard_->size();
    const int margin = 6;
    const int x = std::clamp(qRound(anchor.x() - size.width() / 2.0), margin, std::max(margin, width() - size.width() - margin));
    const int y = std::clamp(qRound(anchor.y() + 10), margin, std::max(margin, height() - size.height() - margin));
    if (nameCard_->pos() != QPoint(x, y)) nameCard_->move(x, y);
}

void TableView::paintLengthEdit(QPainter& p) {
    const Drawn* d = chosen();
    if (!typing_ || !card_->isVisible() || !d) return;
    // The outline as it was, dashed, where the preview has moved it.
    QColor faint = theme::quiet;
    faint.setAlpha(150);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(faint, 1.0, Qt::DashLine));
    for (const Edge& edge : ghost_.edges) {
        if (edge.seam) continue;
        p.drawPolyline(onScreen(edgePoints(ghost_, edge)));
    }
    // Where each end of what is typed was, and is now.
    std::vector<std::pair<Vec2, Vec2>> moves;
    QPointF out;
    if (typing_->line) {
        const auto line = std::ranges::find(d->pattern.lines, *typing_->line, &InternalLine::name);
        if (line == d->pattern.lines.end()) return;
        const auto was = std::ranges::find(ghost_.lines, *typing_->line, &InternalLine::name);
        if (was != ghost_.lines.end()) moves = {{was->start, line->start}, {was->end, line->end}};
        out = lineSideways(toScreen(line->end) - toScreen(line->start));
    } else {
        if (!d->pattern.contains(typing_->edge)) return;
        const Edge& edge = d->pattern.edge(typing_->edge);
        for (const uint32_t corner : {edge.start, edge.end}) {
            const CornerRef& name = d->pattern.vertices[corner].name;
            if (ghost_.contains(name)) moves.emplace_back(ghost_.position(name), d->pattern.vertices[corner].position);
        }
        out = stepAway(*this, d->pattern, edge);
    }
    const std::optional<Anchors> set = anchors();
    if (set) out = set->outward;
    // How far each end has moved: an arrow from where it was.
    p.setPen(QPen(theme::selected, 1.5));
    for (const auto& [was3, now3] : moves) {
        const QPointF was = toScreen(was3), now = toScreen(now3);
        const QPointF shift = now - was;
        const double length = std::hypot(shift.x(), shift.y());
        if (length < 6.0) continue;
        const QPointF from = was + out * 20.0, to = now + out * 20.0, unit = shift / length;
        p.drawLine(from, to);
        const QPointF side(-unit.y(), unit.x());
        p.drawLine(to, to - unit * 6.0 + side * 4.0);
        p.drawLine(to, to - unit * 6.0 - side * 4.0);
    }
    if (!set) return;
    // The anchors: which end stays where it is. The one chosen is filled and marked on the edge itself.
    QFont small = p.font();
    small.setPointSizeF(std::max(6.5, small.pointSizeF() - 2.0));
    p.setFont(small);
    const QFontMetricsF metrics(small);
    for (int i = 0; i < 3; ++i) {
        const bool on = *typing_->keeping == set->keeps[i];
        if (set->beside) {
            p.setPen(QPen(faint, 1.0));
            p.drawLine(set->at[i], set->target[i] + (set->at[i] - set->target[i]) * (10.0 / std::max(1.0, std::hypot(set->at[i].x() - set->target[i].x(), set->at[i].y() - set->target[i].y()))));
        }
        if (on) {
            p.setBrush(theme::selected);
            p.setPen(QPen(theme::table, 2.0));
            p.drawEllipse(set->at[i], 4.0, 4.0);  // fixed, on the edge
        }
        p.setBrush(on ? theme::chosenFill : theme::panel);
        p.setPen(QPen(on ? theme::selected : theme::quiet, 2.0));
        p.drawEllipse(set->target[i], on ? 9.0 : 6.5, on ? 9.0 : 6.5);
        if (on) {
            p.setBrush(theme::selected);
            p.setPen(Qt::NoPen);
            p.drawEllipse(set->target[i], 3.0, 3.0);  // the pin
        }
        const QString words = set->word[i] + (on ? " fixed" : "");
        const QSizeF size = metrics.size(0, words) + QSizeF(10, 4);
        const QRectF label(set->target[i] + QPointF(-size.width() / 2.0, 13.0), size);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::table);
        p.drawRoundedRect(label, 3, 3);
        p.setPen(on ? theme::selected : theme::quiet);
        p.drawText(label, Qt::AlignCenter, words);
    }
}

} // namespace twintailor::ui
