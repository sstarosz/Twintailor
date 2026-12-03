// The drawing tools: what each would act on under the pointer, what a click
// does, and what is half drawn.

#include "twintailor/ui/TableView.h"

#include <QFontMetricsF>
#include <QPainter>
#include <algorithm>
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
                if (sewFirst_ && std::ranges::contains(sewFirst_->edges, PanelEdge{d.panel, edge.name})) continue;
                if (const double off = pixelsFrom(screen, edgePoints(d.pattern, edge)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .edge = edge.name};
                    if (tool_ == Tool::Sew) {
                        best->note = QString::fromStdString(formatValue(d.pattern.length(edge.name), Unit::Length));
                        best->along = fractionAlong(d.pattern, edge, at);
                    }
                }
            }
        // The Curve tool bends a line of the Line tool, and the Length tool gives it the distance between its ends.
        if (tool_ == Tool::Curve || tool_ == Tool::Length)
            for (const Drawn& d : drawn_)
                for (const InternalLine& line : d.pattern.lines) {
                    if (!line.startCorner) continue;
                    if (const double off = pixelsFrom(screen, linePoints(line)); off < nearest) {
                        nearest = off;
                        best = Offer{.panel = d.panel, .line = line.name};
                    }
                }
        return best;

    case Tool::Point:
    case Tool::Line: {
        // A corner or a point inside that is near, a place on an edge that is near, or else a place inside the
        // panel the pointer is in.
        const Drawn* inside = under(at);
        for (const Drawn& d : drawn_) {
            if (tool_ == Tool::Line && lineFrom_ && !(lineFrom_->panel == d.panel)) continue;  // the second end goes on the same panel
            bool onACorner = false;
            const auto here = [&](const CornerRef& name, Vec2 position) {
                const double off = distance(screen, toScreen(position));
                if (off >= std::min(nearest, reach)) return;
                onACorner = true;
                nearest = off;
                best = Offer{.panel = d.panel};
                if (tool_ == Tool::Line) {
                    best->place = name;
                    best->placeAt = position;
                } else {
                    best->note = "A corner is here already.";
                }
            };
            for (const Vertex& vertex : d.pattern.vertices) here(vertex.name, vertex.position);
            if (tool_ == Tool::Line)
                for (const InnerPoint& point : d.pattern.points) here(point.name, point.position);
            if (onACorner) continue;  // a corner under the pointer is what is meant, not the edge beside it
            if (std::optional<OutlinePoint> point = nearestOnOutline(d.pattern, at)) {
                point->along = roundTo(point->along, 0.001);
                const double off = distance(screen, toScreen(point->position));
                if (off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel};
                    best->place = *point;
                    best->placeAt = point->position;
                    best->note = QString::fromStdString(formatValue(point->along, Unit::Fraction) + " along");
                }
            }
        }
        // Nothing of the outline is near: a place inside a panel, for a line to start or end on.
        if (!best && inside && tool_ == Tool::Line && (!lineFrom_ || lineFrom_->panel == inside->panel)) {
            best = Offer{.panel = inside->panel};
            best->placeAt = {roundTo(at.x, 0.1), roundTo(at.y, 0.1)};
            best->place = best->placeAt;
            best->note = "a point inside";
        }
        return best;
    }

    case Tool::Cut:
    case Tool::Split: {
        // Split takes any line near the pointer; Cut a line of the panel the pointer is in.
        const Drawn* inside = under(at);
        if (tool_ == Tool::Cut) nearest = 1e300;
        for (const Drawn& d : drawn_) {
            if (tool_ == Tool::Cut && &d != inside) continue;
            for (const InternalLine& line : d.pattern.lines) {
                // A line that ends inside the panel goes from nowhere to nowhere: it cuts nothing.
                const auto onOutline = [&](Vec2 end) {
                    const std::optional<OutlinePoint> nearest = nearestOnOutline(d.pattern, end);
                    return nearest && length(nearest->position - end) < 1e-5;
                };
                if (!onOutline(line.start) || !onOutline(line.end)) continue;
                const std::vector<Vec2> shape = linePoints(line);
                const double off = pixelsFrom(screen, shape);
                if (off >= nearest) continue;
                nearest = off;
                // The pointer's side of the line is cut away; looking along the line, left is where the turn is positive.
                // For a curved line, the side of the piece of it nearest the pointer.
                std::size_t piece = 0;
                for (std::size_t k = 1; k + 1 < shape.size(); ++k)
                    if (distanceToSegment(at, shape[k], shape[k + 1]) < distanceToSegment(at, shape[piece], shape[piece + 1])) piece = k;
                const Vec2 from = shape[piece], to = shape[piece + 1];
                const double side = (to.x - from.x) * (at.y - from.y) - (to.y - from.y) * (at.x - from.x);
                best = Offer{.panel = d.panel, .line = line.name, .keep = side > 0 ? Cut::Side::Right : Cut::Side::Left};
            }
        }
        if (!best && inside && tool_ == Tool::Cut) best = Offer{.panel = inside->panel, .note = "Draw a line across it first."};
        return best;
    }
    default: return std::nullopt;
    }
}

void TableView::pressWithTool(QPointF screen, bool snapping, bool adding) {
    const Vec2 at = toTable(screen);
    switch (tool_) {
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
            const PanelEdge side{offer->panel, *offer->edge};
            if (tool_ == Tool::Curve) emit gestured(session::BendEdge{side.panel, side.edge});
            if (tool_ == Tool::Length) emit gestured(session::EditLength{side.panel, side.edge, true});
            if (tool_ == Tool::Mirror) emit gestured(session::MirrorAcross{side.panel, side.edge});
            if (tool_ == Tool::Sew) sewClick(*offer, adding);
        } else if (offer->place) {
            if (tool_ == Tool::Point)
                if (const OutlinePoint* onEdge = std::get_if<OutlinePoint>(&*offer->place)) emit gestured(session::AddPointOn{offer->panel, *onEdge});
            if (tool_ == Tool::Line && !lineFrom_) {
                lineFrom_ = LineStart{offer->panel, *offer->place, offer->placeAt};
                emit hinted("Now click where the line ends: a corner, a place on an edge, or inside the panel. Esc cancels.");
            } else if (tool_ == Tool::Line) {
                const LineStart first = *lineFrom_;
                lineFrom_.reset();
                emit gestured(session::DrawLine{first.panel, first.place, *offer->place});
            }
        } else if (offer->line) {
            if (tool_ == Tool::Curve) emit gestured(session::BendLineAt{offer->panel, *offer->line});
            if (tool_ == Tool::Length) emit gestured(session::EditLineLength{offer->panel, *offer->line});
            if (tool_ == Tool::Cut) emit gestured(session::CutAway{offer->panel, *offer->line, offer->keep});
            if (tool_ == Tool::Split) emit gestured(session::SplitAt{offer->panel, *offer->line});
        } else if (!offer->note.isEmpty()) {
            emit told(offer->note);
        }
    }
    }
    update();
}

void TableView::sewClick(const Offer& offer, bool adding) {
    const PanelEdge edge{offer.panel, *offer.edge};
    const bool chosen = std::ranges::contains(sewNow_.edges, edge);
    if (adding && chosen) {
        std::erase(sewNow_.edges, edge);  // Shift-click on a chosen edge lets it go
    } else if (adding || !chosen) {
        if (!chosen) sewNow_.edges.push_back(edge);
        sewNow_.along = offer.along;
    }
    if (!adding) {
        // A click without Shift is the last edge of the side.
        if (!sewFirst_) {
            sewFirst_ = std::move(sewNow_);
            sewNow_ = {};
        } else {
            const SewSide first = std::move(*sewFirst_);
            const SewSide second = std::move(sewNow_);
            sewFirst_.reset();
            sewNow_ = {};
            emit gestured(session::SewSides{first.edges, second.edges, first.along, second.along});
            return;  // the outcome says what was sewn, or why not
        }
    }
    emit hinted(sewCaption());
}

std::optional<std::vector<session::PlacedEdge>> TableView::placed(const std::vector<PanelEdge>& edges) const {
    std::vector<session::PlacedEdge> placed;
    placed.reserve(edges.size());
    for (const PanelEdge& edge : edges) {
        const Drawn* d = drawnOf(edge.panel);
        if (!d || !d->pattern.contains(edge.edge)) return std::nullopt;
        placed.push_back({edge, edgePoints(d->pattern, d->pattern.edge(edge.edge)), d->pattern.length(edge.edge)});
        if (placed.back().along.size() < 2) return std::nullopt;
    }
    return placed;
}

std::optional<session::SewingPlan> TableView::planned() const {
    if (tool_ != Tool::Sew || !sewFirst_) return std::nullopt;
    std::vector<PanelEdge> second = sewNow_.edges;
    double along = sewNow_.along;
    if (offer_ && offer_->edge) {
        const PanelEdge hovered{offer_->panel, *offer_->edge};
        if (!std::ranges::contains(second, hovered)) second.push_back(hovered);
        along = offer_->along;
    }
    if (second.empty()) return std::nullopt;
    const auto a = placed(sewFirst_->edges);
    const auto b = placed(second);
    if (!a || !b) return std::nullopt;
    return session::planSewing(*a, *b, sewFirst_->along, along);
}

std::vector<std::pair<Vec2, Vec2>> TableView::previewLinks() const {
    const std::optional<session::SewingPlan> plan = planned();
    return plan ? plan->links : std::vector<std::pair<Vec2, Vec2>>{};
}

QString TableView::sewCaption() const {
    if (tool_ != Tool::Sew) return {};
    const auto edges = [](std::size_t n) { return n == 1 ? QString("1 edge") : QString::number(n) + " edges"; };
    const bool overEdge = offer_ && offer_->edge;
    if (!sewFirst_) {
        if (sewNow_.edges.empty()) return "Sew: click the first edge, near the end that should meet. Shift-click adds more edges to this side. Esc cancels.";
        return "Sew: " + edges(sewNow_.edges.size()) + " chosen. Shift-click more, then click the last edge of this side. Esc cancels.";
    }
    const std::size_t count = sewNow_.edges.size() + (overEdge && !std::ranges::contains(sewNow_.edges, PanelEdge{offer_->panel, *offer_->edge}) ? 1 : 0);
    if (count == 0) return "Sew: now click the edge to sew it to, near the end that should meet. Shift-click adds more edges to this side. Esc cancels.";
    if (!overEdge) return "Sew: " + edges(sewNow_.edges.size()) + " chosen for the other side. Shift-click more, then click the last edge. Esc cancels.";
    QString says = "Click to sew " + edges(sewFirst_->edges.size()) + " to " + edges(count) + ".";
    if (sewFirst_->edges.size() == 1 && count == 1) says += " Near the other end, the ends turn round.";
    return says;
}

void TableView::paintSew(QPainter& p) const {
    // The edges chosen, each side in its colour, numbered in the order along the seam when there are several.
    const auto mark = [&](const std::vector<PanelEdge>& edges, const QColor& colour) {
        p.setPen(QPen(colour, 6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        for (const PanelEdge& edge : edges)
            if (const Drawn* d = drawnOf(edge.panel); d && d->pattern.contains(edge.edge)) p.drawPolyline(onScreen(edgePoints(d->pattern, d->pattern.edge(edge.edge))));
        if (edges.size() < 2) return;
        for (std::size_t i = 0; i < edges.size(); ++i)
            if (const Drawn* d = drawnOf(edges[i].panel); d && d->pattern.contains(edges[i].edge)) {
                const QPointF at = toScreen(midpoint(d->pattern, d->pattern.edge(edges[i].edge)));
                p.setPen(Qt::NoPen);
                p.setBrush(colour);
                p.drawEllipse(at, 9, 9);
                p.setPen(theme::table);
                p.drawText(QRectF(at.x() - 9, at.y() - 9, 18, 18), Qt::AlignCenter, QString::number(i + 1));
            }
    };
    mark(sewFirst_ ? sewFirst_->edges : std::vector<PanelEdge>{}, theme::seam);
    mark(sewNow_.edges, sewFirst_ ? theme::formula : theme::seam);
    // Where the ends would meet: dimmed links over a second side; else a line follows the pointer.
    const std::vector<std::pair<Vec2, Vec2>> would = previewLinks();
    QColor dim = theme::seam;
    dim.setAlpha(230);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(would.empty() ? theme::seam : dim, 2, Qt::DashLine));
    for (const auto& [from, to] : would) p.drawLine(toScreen(from), toScreen(to));
    if (would.empty() && sewFirst_ && !sewFirst_->edges.empty())
        if (const Drawn* d = drawnOf(sewFirst_->edges.back().panel); d && d->pattern.contains(sewFirst_->edges.back().edge))
            p.drawLine(toScreen(midpoint(d->pattern, d->pattern.edge(sewFirst_->edges.back().edge))), pointer_);
    // The step the tool is at, where it is seen whatever is under the pointer.
    const QString caption = sewCaption();
    const QRectF box = QFontMetricsF(p.font()).boundingRect(QRectF(0, 0, std::max(120.0, width() - 40.0), 0), Qt::TextWordWrap, caption).adjusted(-10, -6, 10, 6);
    const QRectF where = box.translated(14, 14);
    p.setPen(QPen(theme::seam, 1));
    p.setBrush(QColor(theme::panel.red(), theme::panel.green(), theme::panel.blue(), 225));
    p.drawRoundedRect(where, 6, 6);
    p.setPen(theme::text);
    p.drawText(where.adjusted(10, 6, -10, -6), Qt::TextWordWrap, caption);
}

void TableView::paintTool(QPainter& p) const {
    const auto polyline = [&](const Drawn& d, const EdgeRef& edge) {
        return d.pattern.contains(edge) ? onScreen(edgePoints(d.pattern, d.pattern.edge(edge))) : QPolygonF();
    };
    p.setBrush(Qt::NoBrush);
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
    if (tool_ == Tool::Sew) paintSew(p);
    if (lineFrom_)
        if (drawnOf(lineFrom_->panel)) {
            const QPointF from = toScreen(lineFrom_->at);
            p.setPen(QPen(theme::offered, 2, Qt::DashLine));
            p.drawLine(from, offer_ && offer_->place ? toScreen(offer_->placeAt) : pointer_);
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
                if (line.name == *offer_->line) p.drawPolyline(onScreen(linePoints(line)));
        if (offer_->place) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(offer_->placeAt), 5, 5);
        }
    }
    if (!offer_->note.isEmpty()) {
        p.setPen(offer_->edge || offer_->place || offer_->line ? theme::offered : theme::quiet);
        p.drawText(pointer_ + QPointF(14, 22), offer_->note);
    }
}

} // namespace twintailor::ui
