// The drawing tools: what each would act on under the pointer, what a click
// does, and what is half drawn.

#include "twintailor/ui/TableView.h"

#include <QKeyEvent>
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
    case Tool::SewSeveral:
        nearest = reach;
        for (const Drawn& d : drawn_)
            for (const Edge& edge : d.pattern.edges) {
                if (edge.seam) continue;                                         // a ring's closing slit is not an edge of the cloth
                if (tool_ == Tool::Mirror && (edge.arc || edge.cubic)) continue;  // a mirror needs a straight edge
                if (sewFrom_ && sewFrom_->side.panel == d.panel && sewFrom_->side.edge == edge.name) continue;
                // Sew several: an edge of the side already finished is not sewn to itself.
                if (sewing_ && sewing_->second && std::ranges::any_of(sewing_->sides[0], [&](const SeamStretch& s) { return s.panel == d.panel && s.from.edge == edge.name; }))
                    continue;
                if (const double off = pixelsFrom(screen, edgePoints(d.pattern, edge)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .edge = edge.name};
                    if (tool_ == Tool::Sew || tool_ == Tool::SewSeveral) {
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

void TableView::pressWithTool(QPointF screen, bool snapping) {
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
            if (tool_ == Tool::Sew && !sewFrom_) {
                sewFrom_ = SewStart{side, offer->along};
                emit hinted("Now click the edge to sew it to, near the end that meets. Esc cancels.");
            } else if (tool_ == Tool::Sew) {
                const SewStart first = *sewFrom_;
                sewFrom_.reset();
                emit gestured(session::Sew{.a = {sewnFrom(first.side, first.along)}, .b = {sewnFrom(side, offer->along)}});
            }
            if (tool_ == Tool::SewSeveral) {
                offer_ = offer;  // the sides as this click leaves them
                const std::array<std::vector<SeamStretch>, 2> sides = sidesWithOffer();
                const bool second = sewing_ && sewing_->second;
                sewing_ = Sewing{sides, second};
                offer_.reset();
                emit hinted(sewingHint());
            }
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

SeamStretch TableView::sewnFrom(const PanelEdge& edge, double along) { return SeamStretch::whole(edge, along < 0.5); }

session::TableSeam TableView::placedSeam(const std::vector<SeamStretch>& a, const std::vector<SeamStretch>& b) const {
    // The parts of the stretches on the panels as the table has them: the same names and lengths, turned and moved.
    const auto partsOfSide = [&](const std::vector<SeamStretch>& side) {
        std::vector<SewnPart> parts;
        for (const SeamStretch& stretch : side)
            if (const Drawn* d = drawnOf(stretch.panel)) {
                const std::vector<SewnPart> here = partsOf(d->pattern, stretch);
                parts.insert(parts.end(), here.begin(), here.end());
            }
        return parts;
    };
    const session::EdgeOnTable edgeAt = [&](const PanelEdge& edge) -> std::vector<Vec2> {
        const Drawn* d = drawnOf(edge.panel);
        return d && d->pattern.contains(edge.edge) ? edgePoints(d->pattern, d->pattern.edge(edge.edge)) : std::vector<Vec2>{};
    };
    return session::tableSeamOf(edgeAt, partsOfSide(a), partsOfSide(b));
}

std::array<std::vector<SeamStretch>, 2> TableView::sidesWithOffer() const {
    std::array<std::vector<SeamStretch>, 2> sides = sewing_ ? sewing_->sides : std::array<std::vector<SeamStretch>, 2>{};
    if (!offer_ || !offer_->edge) return sides;
    std::vector<SeamStretch>& side = sides[sewing_ && sewing_->second ? 1 : 0];
    const auto here = [&](const SeamStretch& s) { return s.panel == offer_->panel && s.from.edge == *offer_->edge && s.to.edge == *offer_->edge; };
    if (const auto chosen = std::ranges::find_if(side, here); chosen != side.end()) *chosen = chosen->turned();  // a chosen one clicked again turns round
    else side.push_back(sewnFrom({offer_->panel, *offer_->edge}, offer_->along));
    return sides;
}

bool TableView::sewingKey(const QKeyEvent& event) {
    if (tool_ != Tool::SewSeveral || !sewing_) return false;
    std::vector<SeamStretch>& side = sewing_->sides[sewing_->second ? 1 : 0];
    if (event.key() == Qt::Key_Backspace) {
        if (!side.empty()) side.pop_back();
        else if (sewing_->second) sewing_->second = false;
        if (sewing_->sides[0].empty() && !sewing_->second) sewing_.reset();
    } else if ((event.key() == Qt::Key_Return || event.key() == Qt::Key_Enter) && !side.empty()) {
        if (!sewing_->second) {
            sewing_->second = true;
        } else {
            const Sewing made = *sewing_;
            sewing_.reset();
            emit gestured(session::Sew{.a = made.sides[0], .b = made.sides[1]});
            update();
            return true;
        }
    } else {
        return false;
    }
    emit hinted(sewingHint());
    update();
    return true;
}

QString TableView::sewingHint() const {
    if (!sewing_) return QString::fromUtf8(hintFor(Tool::SewSeveral));
    // Each side's length, from the drawn panels' own lengths.
    const auto lengthOf = [&](const std::vector<SeamStretch>& side) {
        double sum = 0.0;
        for (const SeamStretch& stretch : side)
            if (const Drawn* d = drawnOf(stretch.panel))
                for (const SewnPart& part : partsOf(d->pattern, stretch)) sum += part.length;
        return sum;
    };
    const double first = lengthOf(sewing_->sides[0]), second = lengthOf(sewing_->sides[1]);
    QString lengths = QString::fromStdString("side 1: " + formatValue(first, Unit::Length));
    if (sewing_->second) {
        lengths += QString::fromStdString(" · side 2: " + formatValue(second, Unit::Length));
        if (!sewing_->sides[1].empty() && std::abs(first - second) >= 0.05)
            lengths += QString::fromStdString(", " + formatValue(std::abs(first - second), Unit::Length) + " gathered");
    }
    if (!sewing_->second)
        return lengths + ". Click more edges of this side in order, then Enter. A chosen edge clicked again turns round; Backspace takes the last back.";
    if (sewing_->sides[1].empty()) return lengths + ". Now click the edges of the other side in order, starting where the first side starts.";
    return lengths + ". Click more edges of this side, or Enter to sew. A chosen edge clicked again turns round; Backspace takes the last back.";
}

std::optional<session::TableSeam> TableView::sewPreview() const {
    if (tool_ == Tool::SewSeveral) {
        if (!sewing_ && !(offer_ && offer_->edge)) return std::nullopt;
        const std::array<std::vector<SeamStretch>, 2> sides = sidesWithOffer();
        return placedSeam(sides[0], sides[1]);
    }
    if (tool_ != Tool::Sew) return std::nullopt;
    std::vector<SeamStretch> over;
    if (offer_ && offer_->edge) over.push_back(sewnFrom({offer_->panel, *offer_->edge}, offer_->along));
    if (sewFrom_) return placedSeam({sewnFrom(sewFrom_->side, sewFrom_->along)}, over);
    if (!over.empty()) return placedSeam(over, {});
    return std::nullopt;
}

std::vector<std::pair<Vec2, Vec2>> TableView::previewLinks() const {
    const std::optional<session::TableSeam> preview = sewPreview();
    return preview ? preview->links : std::vector<std::pair<Vec2, Vec2>>{};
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
    // The seam as a click would make it: its arrows and stitch lines, drawn over the edges below.
    const std::optional<session::TableSeam> preview = sewPreview();
    if (sewing_ && preview) {
        // Sew several: what is chosen, thick, as the first edge of Sew is.
        p.setPen(QPen(theme::seam, 6, Qt::SolidLine, Qt::RoundCap));
        for (const session::TableSeam::Part& part : preview->parts) p.drawPolyline(onScreen(part.along));
        QColor dim = theme::seam;
        dim.setAlpha(110);
        p.setPen(QPen(dim, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) p.drawLine(toScreen(from), toScreen(to));
    }
    if (sewFrom_)
        if (const Drawn* d = drawnOf(sewFrom_->side.panel)) {
            const QPolygonF first = polyline(*d, sewFrom_->side.edge);
            p.setPen(QPen(theme::seam, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawPolyline(first);
            // Over a second edge, dimmed links show which ends would meet; else a line follows the pointer.
            const std::vector<std::pair<Vec2, Vec2>> would = preview ? preview->links : std::vector<std::pair<Vec2, Vec2>>{};
            QColor dim = theme::seam;
            dim.setAlpha(110);
            p.setPen(QPen(would.empty() ? theme::seam : dim, 1.5, Qt::DashLine));
            for (const auto& [from, to] : would) p.drawLine(toScreen(from), toScreen(to));
            if (would.empty() && !first.isEmpty()) p.drawLine(first[first.size() / 2], pointer_);
        }
    if (lineFrom_)
        if (drawnOf(lineFrom_->panel)) {
            const QPointF from = toScreen(lineFrom_->at);
            p.setPen(QPen(theme::offered, 2, Qt::DashLine));
            p.drawLine(from, offer_ && offer_->place ? toScreen(offer_->placeAt) : pointer_);
            p.setBrush(theme::offered);
            p.drawEllipse(from, 5, 5);
            p.setBrush(Qt::NoBrush);
        }
    // The preview's stitch lines and ways, over the edges below.
    const auto paintPreview = [&] {
        if (!preview) return;
        paintStitches(p, *preview, theme::seam);
        const std::array<const session::TableSeam*, 1> one{&*preview};
        paintSeamWays(p, one, theme::seam);
    };
    if (!offer_) {
        paintPreview();
        return;
    }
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
    paintPreview();
}

} // namespace twintailor::ui
