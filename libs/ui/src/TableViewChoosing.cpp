// An edge, corner or line chosen by a click, for a layer's reference.

#include "twintailor/ui/TableView.h"

#include <QPainter>

#include "twintailor/ui/Theme.h"
#include "TableViewShared.h"

namespace twintailor::ui {

void TableView::choose(std::optional<Choice> choice) {
    std::optional<std::vector<Candidate>> now;
    if (choice)
        if (const Drawn* d = drawnOf(choice->panel)) {
            const Pattern placed = placedOnTable(choice->candidates, d->angle, d->place);
            now.emplace();
            switch (choice->kind) {
            case Choice::Kind::Edge:
                for (const Edge& edge : placed.edges)
                    if (!edge.seam) now->push_back({Reference(edge.name), edgePoints(placed, edge)});
                break;
            case Choice::Kind::Corner:
                for (const Vertex& vertex : placed.vertices) now->push_back({Reference(vertex.name), {vertex.position}});
                for (const InnerPoint& point : placed.points) now->push_back({Reference(point.name), {point.position}});
                break;
            case Choice::Kind::Line:
                for (const InternalLine& line : placed.lines) now->push_back({Reference(line.name), {line.start, line.end}});
                break;
            }
        }
    if (now == choosing_) return;  // offered again after every change: painted only when it is another choice
    choosing_ = std::move(now);
    if (!choosing_) choiceOffered_.reset();
    update();
}

std::optional<Reference> TableView::choiceAt(QPointF screen) const {
    if (!choosing_) return std::nullopt;
    std::optional<Reference> nearest;
    double best = reach;
    for (const Candidate& candidate : *choosing_)
        if (const double off = pixelsFrom(screen, candidate.shape); off < best) best = off, nearest = candidate.reference;
    return nearest;
}

void TableView::paintChoice(QPainter& p) const {
    if (!choosing_) return;
    // Every candidate in faint teal; the one under the pointer brighter and thicker.
    QColor faint = theme::formula;
    faint.setAlpha(150);
    for (const auto& [reference, shape] : *choosing_) {
        const bool lit = choiceOffered_ && *choiceOffered_ == reference;
        if (shape.size() == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(lit ? theme::offered : faint);
            p.drawEllipse(toScreen(shape.front()), lit ? 8 : 6, lit ? 8 : 6);
            continue;
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(lit ? theme::offered : faint, lit ? 6 : 3, Qt::SolidLine, Qt::RoundCap));
        p.drawPolyline(onScreen(shape));
    }
}

} // namespace twintailor::ui
