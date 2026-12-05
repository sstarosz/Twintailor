// The drawing tools: what each would act on under the pointer, what a click
// does, and what is half drawn.

#include "twintailor/ui/TableView.h"

#include <QKeyEvent>
#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "TableViewShared.h"

namespace twintailor::ui {

namespace {

constexpr double snapPixels = 8.0;      // how near an end or the middle of an edge, in pixels, a dragged end snaps to it
constexpr double wayChosenAfter = 6.0;  // how far, in pixels, a drag along an outline goes before its way round is chosen

// Whether a stretch is one edge from end to end.
bool wholeEdge(const SeamStretch& stretch) {
    return stretch.from.edge == stretch.to.edge && std::abs(std::abs(stretch.to.at - stretch.from.at) - 1.0) < 1e-9;
}

// How far along a panel's outline a place is, counter-clockwise from the start of its first edge, in cm.
double roundTheOutline(const Pattern& pattern, const OnEdge& place) {
    double before = 0.0;
    for (const Edge& edge : pattern.edges) {
        if (edge.name == place.edge) return before + place.at * pattern.length(edge.name);
        before += pattern.length(edge.name);
    }
    return before;
}

// The stretch walked forwards round its panel's outline, or against it.
SeamStretch walked(const SeamStretch& stretch, bool forwards) { return stretch.forwards == forwards ? stretch : stretch.turned(); }

// The way a stretch added to a side walks so that the seam is sewn straight: every outline runs counter-clockwise
// and every panel lies front up on the table, so a straight seam's two sides run opposite ways round their panels.
// Each stretch walks the way of the first of its side; the first of the second side, the other way from the first
// side's. Empty for the very first stretch, whose way the click chooses.
std::optional<bool> straightWay(const std::array<std::vector<SeamStretch>, 2>& sides, std::size_t side) {
    if (!sides[side].empty()) return sides[side].front().forwards;
    if (side == 1 && !sides[0].empty()) return !sides[0].front().forwards;
    return std::nullopt;
}

double lengthOf(const Pattern& pattern, const SeamStretch& stretch) {
    double sum = 0.0;
    for (const SewnPart& part : partsOf(pattern, stretch)) sum += part.length;
    return sum;
}

// Whether a stretch starts where another ends round the same outline, so that the seam walks on from the one into
// the other.
bool walksOnInto(const Pattern& pattern, const SeamStretch& earlier, const SeamStretch& later) {
    if (!(earlier.panel == later.panel)) return false;
    double total = 0.0;
    for (const Edge& edge : pattern.edges) total += pattern.length(edge.name);
    if (total <= 0.0) return false;
    const double gap = std::fmod(std::abs(roundTheOutline(pattern, earlier.to) - roundTheOutline(pattern, later.from)), total);
    return gap < 1e-6 || total - gap < 1e-6;
}

// Whether a stretch passes an edge.
bool passes(const Pattern& pattern, const SeamStretch& stretch, const PanelEdge& edge) {
    return stretch.panel == edge.panel && std::ranges::any_of(partsOf(pattern, stretch), [&](const SewnPart& part) { return part.edge.edge == edge.edge; });
}

// The pleat of a layer of pleats with this number, counted from 1, as the PleatLine layer counts them.
const Pleat* numbered(const Pattern& pattern, OpId layer, int number) {
    int seen = 0;
    for (const Pleat& pleat : pattern.pleats)
        if (pleat.layer == layer && ++seen == number) return &pleat;
    return nullptr;
}

// A line along a pleat a share of the way across its cloth, from the pleated edge through the hip line to the side
// across, as the PleatLine layer draws it: between its fold and inner fold, or its inner fold and where it comes out.
std::array<Vec2, 3> alongThePleat(const Pleat& pleat, double across) {
    const PleatLines lines = linesOf(pleat);
    const auto at = [&](std::size_t k) {
        return across < 0.5 ? lines.fold[k] + (lines.inner[k] - lines.fold[k]) * (2.0 * across) : lines.inner[k] + (lines.laidOn[k] - lines.inner[k]) * (2.0 * across - 1.0);
    };
    return {at(0), at(1), at(2)};
}

} // namespace

std::optional<TableView::Offer> TableView::offerAt(QPointF screen) const {
    const Vec2 at = toTable(screen);
    std::optional<Offer> best;
    double nearest = reach * 1.5;
    switch (tool_) {
    case Tool::Curve:
    case Tool::Length:
    case Tool::Mirror:
    case Tool::Pleats:
    case Tool::Sew:
    case Tool::SewSeveral:
        nearest = reach;
        for (const Drawn& d : drawn_)
            for (const Edge& edge : d.pattern.edges) {
                if (edge.seam) continue;                                         // a ring's closing slit is not an edge of the cloth
                if ((tool_ == Tool::Mirror || tool_ == Tool::Pleats) && (edge.arc || edge.cubic)) continue;  // a mirror and pleats need a straight edge
                if (sewFrom_ && sewFrom_->panel == d.panel && sewFrom_->from.edge == edge.name && wholeEdge(*sewFrom_)) continue;
                if (const double off = pixelsFrom(screen, edgePoints(d.pattern, edge)); off < nearest) {
                    nearest = off;
                    best = Offer{.panel = d.panel, .edge = edge.name};
                    if (tool_ == Tool::Sew || tool_ == Tool::SewSeveral) {
                        best->note = QString::fromStdString(formatValue(d.pattern.length(edge.name), Unit::Length));
                        if (tool_ == Tool::SewSeveral && chosenToSew({d.panel, edge.name})) best->note += ": a click turns it round";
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
                    // On a pleated edge inside a pleat, a line along the pleat: as far across its cloth as the pointer,
                    // at its fold, inner fold or where it comes out when near them.
                    if (tool_ == Tool::Line && !lineFrom_) {
                        for (std::size_t k = 0; k < d.pattern.pleats.size(); ++k) {
                            const Pleat& pleat = d.pattern.pleats[k];
                            const auto number = static_cast<int>(1 + std::count_if(d.pattern.pleats.begin(), d.pattern.pleats.begin() + static_cast<std::ptrdiff_t>(k),
                                                                                    [&](const Pleat& other) { return other.layer == pleat.layer; }));
                            const PleatLines lines = linesOf(pleat);
                            const Vec2 across = lines.laidOn[0] - lines.fold[0];
                            const double wide = length(across);
                            if (wide < 1e-9 || distanceToSegment(point->position, lines.fold[0], lines.laidOn[0]) > 1e-6) continue;
                            double share = std::clamp(dot(point->position - lines.fold[0], across) / (wide * wide), 0.0, 1.0);
                            share = roundTo(share, 0.01);
                            for (const double snap : {0.0, 0.5, 1.0})
                                if (std::abs(share - snap) * wide * scale_ < snapPixels) share = snap;
                            best->place.reset();
                            best->alongPleat = session::DrawPleatLine{d.panel, OpRef<Pleats>(pleat.layer), number, share};
                            best->placeAt = alongThePleat(pleat, share)[0];
                            best->note = QString::fromStdString(std::format("along pleat {}, {} across", number, formatValue(share, Unit::Fraction)));
                            break;
                        }
                    }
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
        if (offer->alongPleat) {
            emit gestured(*offer->alongPleat);
        } else if (offer->edge) {
            const PanelEdge side{offer->panel, *offer->edge};
            if (tool_ == Tool::Curve) emit gestured(session::BendEdge{side.panel, side.edge});
            if (tool_ == Tool::Length) emit gestured(session::EditLength{side.panel, side.edge, true});
            if (tool_ == Tool::Mirror) emit gestured(session::MirrorAcross{side.panel, side.edge});
            if (tool_ == Tool::Pleats) emit gestured(session::PleatEdge{side.panel, side.edge});
            // A Sew tool's press is told on release: a click takes the whole edge, a drag along the outline part of it.
            if (tool_ == Tool::Sew || tool_ == Tool::SewSeveral) {
                const OnEdge pressed{side.edge, roundTo(offer->along, 0.001)};
                alongOutline_ = AlongOutline{side.panel, pressed, pressed, offer->along, screen, std::nullopt};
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

std::optional<SeamStretch> TableView::candidate() const {
    if (alongOutline_) {
        const AlongOutline& held = *alongOutline_;
        const Drawn* d = drawnOf(held.panel);
        if (!held.forwards || !d) return std::nullopt;  // not dragged yet: a click
        const SeamStretch dragged{held.panel, held.from, held.to, *held.forwards};
        return lengthOf(d->pattern, dragged) >= 0.1 ? std::optional(dragged) : std::nullopt;  // under a millimetre is a click
    }
    if (offer_ && offer_->edge) return sewnFrom({offer_->panel, *offer_->edge}, offer_->along);
    return std::nullopt;
}

std::array<std::vector<SeamStretch>, 2> TableView::sidesWith(const SeamStretch& stretch) const {
    std::array<std::vector<SeamStretch>, 2> sides = sewing_ ? sewing_->sides : std::array<std::vector<SeamStretch>, 2>{};
    // A click (a whole edge) on an edge that a chosen stretch of either side passes turns that stretch round.
    const PanelEdge clicked{stretch.panel, stretch.from.edge};
    const auto passesClicked = [&](const SeamStretch& chosen) {
        const Drawn* d = drawnOf(chosen.panel);
        return d && passes(d->pattern, chosen, clicked);
    };
    if (wholeEdge(stretch))
        for (std::vector<SeamStretch>& side : sides)
            if (const auto chosen = std::ranges::find_if(side, passesClicked); chosen != side.end()) {
                *chosen = chosen->turned();
                return sides;
            }
    const std::size_t side = sewing_ && sewing_->second ? 1 : 0;
    const std::optional<bool> way = straightWay(sides, side);
    sides[side].push_back(way ? walked(stretch, *way) : stretch);
    return sides;
}

bool TableView::chosenToSew(const PanelEdge& edge) const {
    if (!sewing_) return false;
    for (const std::vector<SeamStretch>& side : sewing_->sides)
        for (const SeamStretch& chosen : side)
            if (const Drawn* d = drawnOf(chosen.panel); d && passes(d->pattern, chosen, edge)) return true;
    return false;
}

std::vector<SeamStretch> TableView::walkOrdered(const std::vector<SeamStretch>& side) const {
    const auto follows = [&](const SeamStretch& earlier, const SeamStretch& later) {
        const Drawn* d = drawnOf(earlier.panel);
        return d && walksOnInto(d->pattern, earlier, later);
    };
    // Runs of stretches that walk on into each other, in the order their first was clicked. Where the side goes on
    // to other panels, as round a neck, the side starts where the first clicked starts: nothing goes before it,
    // and a stretch that ends where the side starts closes the ring at the end.
    std::vector<std::vector<SeamStretch>> runs;
    for (std::size_t i = 0; i < side.size(); ++i) {
        const SeamStretch& stretch = side[i];
        const bool goesRound = std::ranges::any_of(side.begin(), side.begin() + static_cast<std::ptrdiff_t>(i), [&](const SeamStretch& before) { return !(before.panel == stretch.panel); });
        const auto startsFirst = [&](const std::vector<SeamStretch>& run) { return goesRound && !runs.empty() && &run == &runs.front(); };
        const auto endsBefore = std::ranges::find_if(runs, [&](const std::vector<SeamStretch>& run) { return follows(run.back(), stretch); });
        const auto startsAfter = std::ranges::find_if(runs, [&](const std::vector<SeamStretch>& run) { return !startsFirst(run) && follows(stretch, run.front()); });
        std::size_t joined = 0;
        if (endsBefore != runs.end()) {
            endsBefore->push_back(stretch);
            joined = static_cast<std::size_t>(endsBefore - runs.begin());
        } else if (startsAfter != runs.end()) {
            startsAfter->insert(startsAfter->begin(), stretch);
            joined = static_cast<std::size_t>(startsAfter - runs.begin());
        } else {
            runs.push_back({stretch});
            continue;
        }
        // The stretch may fill the gap between two runs: they become one, in the place of the earlier.
        for (std::size_t r = 0; r < runs.size(); ++r) {
            if (r == joined) continue;
            const bool after = follows(runs[joined].back(), runs[r].front()), before = follows(runs[r].back(), runs[joined].front());
            if (!after && !before) continue;
            std::vector<SeamStretch> one = after ? runs[joined] : runs[r];
            const std::vector<SeamStretch>& rest = after ? runs[r] : runs[joined];
            one.insert(one.end(), rest.begin(), rest.end());
            if (goesRound && std::min(r, joined) == 0 && !(one.front() == runs.front().front())) continue;
            runs[std::min(r, joined)] = std::move(one);
            runs.erase(runs.begin() + static_cast<std::ptrdiff_t>(std::max(r, joined)));
            break;
        }
    }
    std::vector<SeamStretch> ordered;
    for (const std::vector<SeamStretch>& run : runs) ordered.insert(ordered.end(), run.begin(), run.end());
    return ordered;
}

void TableView::take(const SeamStretch& stretch) {
    if (tool_ == Tool::Sew && !sewFrom_) {
        sewFrom_ = stretch;
        emit hinted("Now click the edge to sew it to, or drag along an outline: it runs the way that sews the two straight. Esc cancels.");
    } else if (tool_ == Tool::Sew) {
        const SeamStretch first = *sewFrom_;
        sewFrom_.reset();
        emit gestured(session::Sew{.a = {first}, .b = {walked(stretch, !first.forwards)}});
    } else if (tool_ == Tool::SewSeveral) {
        const bool second = sewing_ && sewing_->second;
        const std::optional<SeamId> replacing = sewing_ ? sewing_->replacing : std::nullopt;
        sewing_ = Sewing{sidesWith(stretch), second, replacing};
        emit hinted(sewingHint());
    }
}

std::optional<OnEdge> TableView::outlinePlaceAt(const Drawn& d, QPointF screen) const {
    const Edge* nearest = nullptr;
    double off = 1e300;
    for (const Edge& edge : d.pattern.edges)
        if (!edge.seam)
            if (const double here = pixelsFrom(screen, edgePoints(d.pattern, edge)); here < off) off = here, nearest = &edge;
    if (!nearest) return std::nullopt;
    double at = fractionAlong(d.pattern, *nearest, toTable(screen));
    const double pixels = d.pattern.length(nearest->name) * scale_;
    for (const double snap : {0.0, 0.5, 1.0})
        if (std::abs(at - snap) * pixels < snapPixels) at = snap;
    return OnEdge{nearest->name, roundTo(at, 0.001)};
}

void TableView::dragAlongOutline(QPointF screen) {
    AlongOutline& held = *alongOutline_;
    const Drawn* d = drawnOf(held.panel);
    if (!d) return;
    const std::optional<OnEdge> place = outlinePlaceAt(*d, screen);
    if (!place) return;
    held.to = *place;
    // Which way round: the shorter way to where the pointer first went, and that way from then on.
    if (!held.forwards && distance(screen, held.pressedOnScreen) >= wayChosenAfter) {
        double total = 0.0;
        for (const Edge& edge : d->pattern.edges) total += d->pattern.length(edge.name);
        const double ahead = std::fmod(roundTheOutline(d->pattern, held.to) - roundTheOutline(d->pattern, held.from) + total, total);
        held.forwards = ahead <= total / 2.0;
    }
    offer_.reset();
    update();
}

bool TableView::takeBack() {
    if (tool_ == Tool::Sew && sewFrom_) {
        sewFrom_.reset();
        emit hinted(QString::fromUtf8(hintFor(Tool::Sew)));
        update();
        tellSewing();
        return true;
    }
    if (tool_ != Tool::SewSeveral || !sewing_) return false;
    std::vector<SeamStretch>& side = sewing_->sides[sewing_->second ? 1 : 0];
    if (!side.empty()) side.pop_back();
    else if (sewing_->second) sewing_->second = false;
    if (sewing_->sides[0].empty() && !sewing_->second && !sewing_->replacing) sewing_.reset();
    emit hinted(sewingHint());
    update();
    tellSewing();
    return true;
}

bool TableView::sewingKey(const QKeyEvent& event) {
    if (tool_ != Tool::SewSeveral || !sewing_) return false;
    if (event.key() == Qt::Key_Backspace) return takeBack();
    const std::vector<SeamStretch>& side = sewing_->sides[sewing_->second ? 1 : 0];
    if ((event.key() != Qt::Key_Return && event.key() != Qt::Key_Enter) || side.empty()) return false;
    if (sewing_->second) {
        const Sewing made = *sewing_;
        sewing_.reset();
        emit gestured(session::Sew{.a = walkOrdered(made.sides[0]), .b = walkOrdered(made.sides[1]), .replacing = made.replacing});
        update();
        return true;
    }
    sewing_->second = true;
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
        return lengths + ". Click more edges of this side, then Enter: each runs the way the first does, and edges that meet are sewn in the order round the outline. A chosen edge clicked again turns round; Backspace or Ctrl+Z takes the last back.";
    if (sewing_->sides[1].empty())
        return lengths + ". Now click the edges of the other side: they run the way that sews the two straight, starting where the first side starts.";
    if (sewing_->replacing)
        return lengths + ". Click a sewn edge to turn its stretch round, more edges to add them, Backspace or Ctrl+Z to take the last back; Enter puts the changed seam in its place, Esc leaves it as it was.";
    return lengths + ". Click more edges of this side, or Enter to sew. A chosen edge clicked again turns round; Backspace or Ctrl+Z takes the last back.";
}

std::optional<Seam> TableView::sewingNow() const {
    if (std::optional<Seam> held = seamAsHeld()) return held;
    const std::optional<SeamStretch> next = candidate();
    if (tool_ == Tool::SewSeveral) {
        if (!sewing_ && !next) return std::nullopt;
        // A stretch the pointer is over is shown added; one that a click would turn round is shown as it is, so that
        // what a click changes is seen when it is made.
        std::array<std::vector<SeamStretch>, 2> sides = sewing_ ? sewing_->sides : std::array<std::vector<SeamStretch>, 2>{};
        if (next && !(wholeEdge(*next) && chosenToSew({next->panel, next->from.edge}))) sides = sidesWith(*next);
        return Seam{.a = walkOrdered(sides[0]), .b = walkOrdered(sides[1])};
    }
    if (tool_ != Tool::Sew) return std::nullopt;
    if (sewFrom_) return Seam{.a = {*sewFrom_}, .b = next ? std::vector{walked(*next, !sewFrom_->forwards)} : std::vector<SeamStretch>{}};
    if (next) return Seam{.a = {*next}, .b = {}};
    return std::nullopt;
}

std::optional<session::TableSeam> TableView::sewPreview() const {
    const std::optional<Seam> seam = sewingNow();
    return seam ? std::optional(placedSeam(seam->a, seam->b)) : std::nullopt;
}

void TableView::tellSewing() {
    std::optional<Seam> now = sewingNow();
    if (now == sewingTold_) return;
    sewingTold_ = std::move(now);
    emit sewingChanged();
}

bool TableView::drawnAsSewn(SeamId seam) const {
    if (sewing_ && sewing_->replacing == seam) return false;
    return !(endHeld_ && endHeld_->to && selectedSeam_ && selectedSeam_->id == seam);
}

std::vector<TableView::SeamHandle> TableView::seamHandles() const {
    using Part = session::TableSeam::Part;
    std::vector<SeamHandle> handles;
    if (!pickingSeams() || !selectedSeam_) return handles;
    const session::TableSeam* seam = findBy(seams_, selectedSeam_->id, &session::TableSeam::seam);
    if (!seam) return handles;
    // Each stretch's ends: where its first part starts and where its last part ends.
    const auto same = [](const Part& one, const Part& other) { return one.sideB == other.sideB && one.stretch == other.stretch; };
    for (std::size_t i = 0; i < seam->parts.size(); ++i) {
        const Part& part = seam->parts[i];
        if (part.along.empty()) continue;
        if (i == 0 || !same(seam->parts[i - 1], part)) handles.push_back({SeamHandle::Kind::Start, part.sideB, part.stretch, toScreen(part.along.front())});
        if (i + 1 == seam->parts.size() || !same(seam->parts[i + 1], part))
            handles.push_back({SeamHandle::Kind::End, part.sideB, part.stretch, toScreen(part.along.back())});
    }
    for (const Part& part : seam->parts)
        if (const std::optional<AlongLine> notch = notchOf(onScreen(part.along))) handles.push_back({SeamHandle::Kind::Notch, part.sideB, part.stretch, notch->at});
    return handles;
}

std::optional<TableView::SeamHandle> TableView::seamHandleAt(QPointF screen) const {
    // A ring before a notch: a ring sits at an end, where a notch may be near.
    std::optional<SeamHandle> best;
    double nearest = reach;
    for (const bool rings : {true, false}) {
        for (const SeamHandle& handle : seamHandles())
            if ((handle.kind != SeamHandle::Kind::Notch) == rings)
                if (const double off = distance(screen, handle.at); off < nearest) nearest = off, best = handle;
        if (best) return best;
    }
    return std::nullopt;
}

std::optional<Seam> TableView::seamTurnedAt(const SeamHandle& notch) const {
    if (!selectedSeam_) return std::nullopt;
    Seam seam = selectedSeam_->seam;
    std::vector<SeamStretch>& side = notch.sideB ? seam.b : seam.a;
    if (notch.stretch >= side.size()) return std::nullopt;
    side[notch.stretch] = side[notch.stretch].turned();
    return seam;
}

std::optional<Seam> TableView::seamAsHeld() const {
    if (!selectedSeam_ || !endHeld_ || !endHeld_->to) return std::nullopt;
    Seam seam = selectedSeam_->seam;
    std::vector<SeamStretch>& side = endHeld_->handle.sideB ? seam.b : seam.a;
    if (endHeld_->handle.stretch >= side.size()) return std::nullopt;
    SeamStretch& stretch = side[endHeld_->handle.stretch];
    (endHeld_->handle.kind == SeamHandle::Kind::Start ? stretch.from : stretch.to) = *endHeld_->to;
    return seam;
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
    // The seam as a click would make it: its notches, its pieces and their numbers, drawn over the edges below, the
    // first side blue and the second green.
    const std::optional<session::TableSeam> preview = sewPreview();
    const auto paintSides = [&](const session::TableSeam& seam, double width) {
        for (const session::TableSeam::Part& part : seam.parts) {
            p.setPen(QPen(part.sideB ? theme::seamSecond : theme::seam, width, Qt::SolidLine, Qt::RoundCap));
            p.drawPolyline(onScreen(part.along));
        }
    };
    if (sewing_ && preview) {
        // Sew several: what is chosen, thick, as the first edge of Sew is.
        paintSides(*preview, 6);
        p.setPen(QPen(theme::seam, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) p.drawLine(toScreen(from), toScreen(to));
    }
    if (sewFrom_ && preview) {
        // Sew's first stretch, thick. Over a second, links show which ends would meet; else a line follows the pointer.
        paintSides(*preview, 6);
        QPolygonF first;
        for (const session::TableSeam::Part& part : preview->parts)
            if (!part.sideB) first += onScreen(part.along);
        p.setPen(QPen(theme::seam, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) p.drawLine(toScreen(from), toScreen(to));
        if (preview->links.empty() && !first.isEmpty()) p.drawLine(first[first.size() / 2], pointer_);
    }
    // The selected seam's end dots, as rings to take hold of; while one is dragged, the seam as it will be, and the
    // length of the stretch whose end it is by the pointer.
    if (const std::optional<Seam> held = seamAsHeld(); held && preview && endHeld_) {
        paintSides(*preview, 6);
        p.setPen(QPen(theme::selected, 1.5, Qt::DashLine));
        for (const auto& [from, to] : preview->links) p.drawLine(toScreen(from), toScreen(to));
        const SeamHandle& handle = endHeld_->handle;
        const SeamStretch& stretch = (handle.sideB ? held->b : held->a)[handle.stretch];
        if (const Drawn* d = drawnOf(stretch.panel)) {
            p.setPen(theme::offered);
            p.drawText(pointer_ + QPointF(14, 22), QString::fromStdString(formatValue(lengthOf(d->pattern, stretch), Unit::Length)));
        }
    } else {
        p.setPen(QPen(theme::selected, 1.5));
        for (const SeamHandle& handle : seamHandles())
            if (handle.kind != SeamHandle::Kind::Notch) p.drawEllipse(handle.at, 6, 6);
    }
    // A stretch being dragged along an outline: its length by the pointer.
    if (alongOutline_)
        if (const std::optional<SeamStretch> dragged = candidate())
            if (const Drawn* d = drawnOf(dragged->panel)) {
                const bool second = (sewing_ && sewing_->second) || sewFrom_.has_value();
                p.setPen(QPen(second ? theme::seamSecond : theme::seam, 6, Qt::SolidLine, Qt::RoundCap));
                for (const session::TableSeam::Part& part : placedSeam({*dragged}, {}).parts) p.drawPolyline(onScreen(part.along));
                p.setPen(theme::offered);
                p.drawText(pointer_ + QPointF(14, 22), QString::fromStdString(formatValue(lengthOf(d->pattern, *dragged), Unit::Length)));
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
    // The preview's pieces, stitch lines and ways, over the edges below.
    const auto paintPreview = [&] {
        if (!preview) return;
        paintMatching(p, *preview, true, true, 6.0);
        const std::array<const session::TableSeam*, 1> one{&*preview};
        paintSeamWays(p, one, true, true);
    };
    if (!offer_) {
        paintPreview();
        return;
    }
    if (const Drawn* d = drawnOf(offer_->panel)) {
        p.setPen(QPen(theme::offered, 6, Qt::SolidLine, Qt::RoundCap));
        // With edges chosen to sew, the edge under the pointer is in the preview already, in its side's colour.
        const bool inPreview = preview && (sewing_ || sewFrom_);
        if (offer_->edge && !inPreview) p.drawPolyline(polyline(*d, *offer_->edge));
        if (offer_->line)
            for (const InternalLine& line : d->pattern.lines)
                if (line.name == *offer_->line) p.drawPolyline(onScreen(linePoints(line)));
        if (offer_->alongPleat)
            if (const Pleat* pleat = numbered(d->pattern, offer_->alongPleat->pleats.id, offer_->alongPleat->pleat)) {
                const std::array<Vec2, 3> shape = alongThePleat(*pleat, offer_->alongPleat->across);
                p.setPen(QPen(theme::offered, 2.5, Qt::DashLine));
                p.drawPolyline(onScreen(shape));
            }
        if (offer_->place) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::offered);
            p.drawEllipse(toScreen(offer_->placeAt), 5, 5);
        }
    }
    if (!offer_->note.isEmpty()) {
        p.setPen(offer_->edge || offer_->place || offer_->line || offer_->alongPleat ? theme::offered : theme::quiet);
        p.drawText(pointer_ + QPointF(14, 22), offer_->note);
    }
    paintPreview();
}

} // namespace twintailor::ui
