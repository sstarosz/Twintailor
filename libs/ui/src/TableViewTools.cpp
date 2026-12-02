// The drawing tools: what each would act on under the pointer, what a click
// does, and what is half drawn.

#include "twintailor/ui/TableView.h"

#include <QGuiApplication>
#include <QPainter>
#include <array>
#include <cmath>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "TableViewShared.h"

namespace twintailor::ui {

std::optional<TableView::Offer> TableView::offerAt(QPointF screen) const {
    const Vec2 at = toTable(screen);
    std::optional<Offer> best;
    double nearest = reach * 1.5;
    switch (tool_) {
    case Tool::Curve:
    case Tool::Length:
    case Tool::Mirror:
    case Tool::Sew:
        nearest = reach;
        for (const Drawn& d : drawn_)
            for (const Edge& edge : d.pattern.edges) {
                if (edge.seam) continue;                                         // a ring's closing slit is not an edge of the cloth
                if (tool_ == Tool::Mirror && (edge.arc || edge.cubic)) continue;  // a mirror needs a straight edge
                if (sewFrom_ && sewFrom_->side.panel == d.panel && sewFrom_->side.edge == edge.name) continue;
                if (const double off = pixelsFrom(screen, edgePoints(d.pattern, edge)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .edge = edge.name};
                    if (tool_ == Tool::Sew) {
                        best->note = QString::fromStdString(formatValue(d.pattern.length(edge.name), Unit::Length));
                        best->along = fractionAlong(d.pattern, edge, at);
                    }
                }
            }
        return best;

    case Tool::Point:
    case Tool::Line:
        for (const Drawn& d : drawn_) {
            if (tool_ == Tool::Line && lineFrom_ && !(lineFrom_->panel == d.panel)) continue;  // the second end goes on the same panel
            std::optional<OutlinePoint> point = nearestOnOutline(d.pattern, at);
            if (!point) continue;
            const Edge& edge = d.pattern.edge(point->edge);
            bool onACorner = false;
            for (const double end : {0.0, 1.0}) {
                const Vec2 corner = d.pattern.vertices[end == 0.0 ? edge.start : edge.end].position;
                if (distance(screen, toScreen(corner)) >= reach) continue;
                onACorner = true;
                if (tool_ == Tool::Line) point->along = end, point->position = corner;  // a line may end on a corner exactly
            }
            point->along = roundTo(point->along, 0.001);
            const double off = distance(screen, toScreen(point->position));
            if (off >= nearest) continue;
            nearest = off;
            best = Offer{.panel = d.panel};
            if (tool_ == Tool::Point && onACorner) {
                best->note = "A corner is here already.";
            } else {
                best->point = point;
                best->note = QString::fromStdString(formatValue(point->along, Unit::Fraction) + " along");
            }
        }
        return best;

    case Tool::Cut:
    case Tool::Split: {
        // Split takes any line near the pointer; Cut a line of the panel the pointer is in.
        const Drawn* inside = under(at);
        if (tool_ == Tool::Cut) nearest = 1e300;
        for (const Drawn& d : drawn_) {
            if (tool_ == Tool::Cut && &d != inside) continue;
            for (const InternalLine& line : d.pattern.lines) {
                const double off = pixelsFrom(screen, std::array{line.start, line.end});
                if (off >= nearest) continue;
                nearest = off;
                // The pointer's side of the line is cut away; looking along the line, left is where the turn is positive.
                const double side = (line.end.x - line.start.x) * (at.y - line.start.y) - (line.end.y - line.start.y) * (at.x - line.start.x);
                best = Offer{.panel = d.panel, .line = line.name, .keep = side > 0 ? Cut::Side::Right : Cut::Side::Left};
            }
        }
        if (!best && inside && tool_ == Tool::Cut) best = Offer{.panel = inside->panel, .note = "Draw a line across it first."};
        return best;
    }
    default: return std::nullopt;
    }
}

void TableView::pressWithTool(QPointF screen, bool snapping, bool alternate) {
    const Vec2 at = toTable(screen);
    switch (tool_) {
    case Tool::Guide: {
        // On the panel under the click, or on the chosen one when the click is beside it.
        const Drawn* on = under(at);
        if (!on) on = chosen();
        if (!on) emit told("Click on a panel to put a guide line on it.");
        else emit gestured(session::PlaceGuide{on->panel, snapped(at, snapping), alternate ? GuideDirection::Upright : GuideDirection::Level});
        break;
    }
    case Tool::Rectangle: drawFrom_ = snapped(at, snapping); break;
    case Tool::Circle: drawFrom_ = snapped({roundTo(at.x, 0.5), roundTo(at.y, 0.5)}, snapping); break;
    case Tool::Ring: {
        const Vec2 centre = snapped({roundTo(at.x, 0.5), roundTo(at.y, 0.5)}, snapping);
        emit gestured(session::PlaceRing{centre});
        break;
    }
    default: {
        const std::optional<Offer> offer = offerAt(screen);
        offer_.reset();
        if (!offer) break;
        if (offer->edge) {
            const SeamSide side{offer->panel, *offer->edge};
            if (tool_ == Tool::Curve) emit gestured(session::BendEdge{side.panel, side.edge});
            if (tool_ == Tool::Length) emit gestured(session::EditLength{side.panel, side.edge, true});
            if (tool_ == Tool::Mirror) emit gestured(session::MirrorAcross{side.panel, side.edge});
            if (tool_ == Tool::Sew && !sewFrom_) {
                sewFrom_ = SewStart{side, offer->along};
                emit hinted("Now click the edge to sew it to, near the end that meets. Esc cancels.");
            } else if (tool_ == Tool::Sew) {
                const SewStart first = *sewFrom_;
                sewFrom_.reset();
                emit gestured(session::SewEdges{first.side, side, first.along, offer->along});
            }
        } else if (offer->point) {
            if (tool_ == Tool::Point) emit gestured(session::AddPointOn{offer->panel, *offer->point});
            if (tool_ == Tool::Line && !lineFrom_) {
                lineFrom_ = LineStart{offer->panel, *offer->point};
                emit hinted("Now click the second point on the same outline. Esc cancels.");
            } else if (tool_ == Tool::Line) {
                const LineStart first = *lineFrom_;
                lineFrom_.reset();
                emit gestured(session::DrawLine{first.panel, first.point, *offer->point});
            }
        } else if (offer->line) {
            if (tool_ == Tool::Cut) emit gestured(session::CutAway{offer->panel, *offer->line, offer->keep});
            if (tool_ == Tool::Split) emit gestured(session::SplitAt{offer->panel, *offer->line});
        } else if (!offer->note.isEmpty()) {
            emit told(offer->note);
        }
    }
    }
    update();
}

std::vector<std::pair<Vec2, Vec2>> TableView::previewLinks() const {
    if (tool_ != Tool::Sew || !sewFrom_ || !offer_ || !offer_->edge) return {};
    const Drawn* a = drawnOf(sewFrom_->side.panel);
    const Drawn* b = drawnOf(offer_->panel);
    if (!a || !b || !a->pattern.contains(sewFrom_->side.edge) || !b->pattern.contains(*offer_->edge)) return {};
    const auto links = session::linksBetween(edgePoints(a->pattern, a->pattern.edge(sewFrom_->side.edge)), edgePoints(b->pattern, b->pattern.edge(*offer_->edge)),
                                    session::sewsReversed(sewFrom_->along, offer_->along));
    return {links.begin(), links.end()};
}

void TableView::paintTool(QPainter& p) const {
    const auto polyline = [&](const Drawn& d, const EdgeRef& edge) {
        return d.pattern.contains(edge) ? onScreen(edgePoints(d.pattern, d.pattern.edge(edge))) : QPolygonF();
    };
    p.setBrush(Qt::NoBrush);
    if (tool_ == Tool::Guide && pointerInside_)  {
        // Where a click would put the line: across the panel under the pointer, or beside it across the chosen one.
        const Drawn* on = under(toTable(pointer_));
        if (!on) on = chosen();
        if (on)
            if (const std::optional<Bounds> box = bounds(on->pattern)) {
                const bool upright = QGuiApplication::keyboardModifiers() & Qt::ShiftModifier;
                QColor faint = theme::guide;
                faint.setAlpha(150);
                p.setPen(QPen(faint, 1.2, Qt::DashLine));
                if (upright) p.drawLine(QPointF(pointer_.x(), toScreen({box->min.x, box->max.y + 2}).y()), QPointF(pointer_.x(), toScreen({box->min.x, box->min.y - 2}).y()));
                else p.drawLine(QPointF(toScreen({box->min.x - 2, box->min.y}).x(), pointer_.y()), QPointF(toScreen({box->max.x + 2, box->min.y}).x(), pointer_.y()));
            }
    }
    if (drawFrom_) {
        const Vec2 to = toTable(pointer_);
        p.setPen(QPen(theme::offered, 2));
        if (tool_ == Tool::Rectangle) {
            p.drawRect(QRectF(toScreen(*drawFrom_), toScreen(to)).normalized());
            p.drawText(pointer_ + QPointF(14, 22), QString::number(std::abs(to.x - drawFrom_->x), 'f', 1) + " × " +
                                                        QString::number(std::abs(to.y - drawFrom_->y), 'f', 1) + " cm");
        } else {
            const double radius = std::hypot(to.x - drawFrom_->x, to.y - drawFrom_->y);
            p.drawEllipse(toScreen(*drawFrom_), radius * scale_, radius * scale_);
            p.drawText(pointer_ + QPointF(14, 22), "radius " + QString::fromStdString(formatValue(roundTo(radius, 0.5), Unit::Length)));
        }
    }
    if (sewFrom_)
        if (const Drawn* d = drawnOf(sewFrom_->side.panel)) {
            const QPolygonF first = polyline(*d, sewFrom_->side.edge);
            p.setPen(QPen(theme::seam, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawPolyline(first);
            // Over a second edge, dimmed links show which ends would meet; else a line follows the pointer.
            const std::vector<std::pair<Vec2, Vec2>> would = previewLinks();
            QColor dim = theme::seam;
            dim.setAlpha(110);
            p.setPen(QPen(would.empty() ? theme::seam : dim, 1.5, Qt::DashLine));
            for (const auto& [from, to] : would) p.drawLine(toScreen(from), toScreen(to));
            if (would.empty() && !first.isEmpty()) p.drawLine(first[first.size() / 2], pointer_);
        }
    if (lineFrom_)
        if (drawnOf(lineFrom_->panel)) {
            const QPointF from = toScreen(lineFrom_->point.position);
            p.setPen(QPen(theme::offered, 2, Qt::DashLine));
            p.drawLine(from, offer_ && offer_->point ? toScreen(offer_->point->position) : pointer_);
            p.setBrush(theme::offered);
            p.drawEllipse(from, 5, 5);
            p.setBrush(Qt::NoBrush);
        }
    if (!offer_) return;
    if (const Drawn* d = drawnOf(offer_->panel)) {
        p.setPen(QPen(theme::offered, 6, Qt::SolidLine, Qt::RoundCap));
        if (offer_->edge) p.drawPolyline(polyline(*d, *offer_->edge));
        if (offer_->line)
            for (const InternalLine& line : d->pattern.lines)
                if (line.name == *offer_->line) p.drawLine(toScreen(line.start), toScreen(line.end));
        if (offer_->point) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(offer_->point->position), 5, 5);
        }
    }
    if (!offer_->note.isEmpty()) {
        p.setPen(offer_->edge || offer_->point || offer_->line ? theme::offered : theme::quiet);
        p.drawText(pointer_ + QPointF(14, 22), offer_->note);
    }
}

} // namespace twintailor::ui
