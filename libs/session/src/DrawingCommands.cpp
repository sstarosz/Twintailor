#include "twintailor/session/DrawingCommands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Units.h"
#include "twintailor/session/Locks.h"
#include "Drags.h"
#include "Names.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// "panel1", "panel2" ...: the first name of this kind that is free.
std::string numberedName(const Document& doc,
                         const std::string& base) {
    return firstFreeNumbered(base, 1, [&](const std::string& name) { return panelNamed(doc, name); });
}

// A point of the shown outline, on the drawn side of a symmetric panel: a
// mirrored edge runs the other way.
struct DrawnPoint {
    EdgePoint at;
    std::vector<OpId> through;  // the mirrors whose image it was shown in
};
DrawnPoint onDrawnSide(const Document& doc,
                       PanelId panel,
                       const EdgePoint& shown) {
    const DrawnEdge drawn = drawnSide(doc, panel, shown.edge);
    if (!drawn.reversed()) {
        return {{drawn.edge, shown.along}, drawn.through};
    }
    const std::optional<double> number = asNumber(shown.along);
    return {{drawn.edge, number ? Expr(1.0 - *number) : Expr(1.0) - shown.along}, drawn.through};
}

constexpr const char* acrossTheMirror =
    "a line can't cross the mirror of a symmetric panel. Draw it on one half, or switch off \"Applied last\" on the mirror.";
constexpr const char* mirroredPanelTakesNoPoint =
    "A mirrored panel takes no line end inside it yet. Start or end the line on an edge or a corner, or switch off \"Applied last\" on its mirror.";

double tenth(double v) { return std::round(v * 10.0) / 10.0; }

// Where a line end inside the panel is placed from: the nearest corner or line end, and how far from it.
struct Anchored {
    CornerRef corner;
    Offset offset;
};
std::optional<Anchored> anchoredAt(const Pattern& shape,
                                   Vec2 at) {
    std::optional<std::pair<CornerRef, Vec2>> nearest;
    const auto consider = [&](const CornerRef& name, Vec2 position) {
        if (!nearest || length(at - position) < length(at - nearest->second)) {
            nearest = std::pair{name, position};
        }
    };
    for (const Vertex& vertex : shape.vertices) {
        consider(vertex.name, vertex.position);
    }
    for (const InnerPoint& point : shape.points) {
        consider(point.name, point.position);
    }
    if (!nearest) {
        return std::nullopt;
    }
    return Anchored{nearest->first, {Expr(tenth(at.x - nearest->second.x)), Expr(tenth(at.y - nearest->second.y))}};
}

// Where a place on an edge is, by length along it.
Vec2 placeOf(const Pattern& pattern,
             const OnEdge& place) {
    const std::vector<Vec2> points = edgePoints(pattern, pattern.edge(place.edge));
    double total = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        total += length(points[i] - points[i - 1]);
    }
    double left = std::clamp(place.at, 0.0, 1.0) * total;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const double piece = length(points[i] - points[i - 1]);
        if (piece >= left && piece > 0.0) {
            return points[i - 1] + (points[i] - points[i - 1]) * (left / piece);
        }
        left -= piece;
    }
    return points.back();
}

// A corner added on an edge splits it in two, and the part after it has a new name. The seams' ends on a split edge
// move to the piece they lie on now, at the same place, so that a seam over the edge sews both pieces.
void moveSeamEndsOntoPieces(Document& doc,
                            const Result& before,
                            const Result& after) {
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            for (SeamStretch& stretch : *side) {
                const PanelResult* was = findBy(before.panels, stretch.panel, &PanelResult::panel);
                const PanelResult* now = findBy(after.panels, stretch.panel, &PanelResult::panel);
                if (!was || !now) {
                    continue;
                }
                // The edges the outline has now and did not have: the pieces after the new corners.
                std::vector<EdgeRef> pieces;
                for (const Edge& edge : now->pattern.edges) {
                    if (!was->pattern.contains(edge.name)) {
                        pieces.push_back(edge.name);
                    }
                }
                if (pieces.empty()) {
                    continue;
                }
                // An end on a piece of an edge that is gone, as the piece after a point that was taken away again,
                // sews what is left of the edge only for as long as the edge has no other pieces: it is put on the
                // place it sews now, so that the pieces a new corner makes do not leave it on a name that none of
                // them has.
                const std::vector<SewnPart> sewnNow = partsOf(was->pattern, stretch);
                for (OnEdge* end : {&stretch.from, &stretch.to}) {
                    if (!was->pattern.contains(end->edge) && !sewnNow.empty()) {
                        const SewnPart& part = end == &stretch.from ? sewnNow.front() : sewnNow.back();
                        *end = OnEdge{part.edge.edge, end == &stretch.from ? part.from : part.to};
                        moved = true;
                    }
                    if (!was->pattern.contains(end->edge)) {
                        continue;
                    }
                    const Vec2 at = placeOf(was->pattern, *end);
                    // Its own edge first: at the new corner, where both pieces meet, it keeps its edge. Then the
                    // pieces of that edge, before what else is new: at the end of a dart's opening, where the edge
                    // goes on and a leg ends, it is on the edge.
                    std::vector<EdgeRef> candidates{end->edge};
                    for (const bool ofItsEdge : {true, false}) {
                        for (const EdgeRef& piece : pieces) {
                            if ((piece.op == end->edge.op && piece.role == end->edge.role) == ofItsEdge) {
                                candidates.push_back(piece);
                            }
                        }
                    }
                    std::optional<OnEdge> nearest;
                    double off = 1e300;
                    for (const EdgeRef& candidate : candidates) {
                        if (!now->pattern.contains(candidate)) {
                            continue;
                        }
                        const OnEdge place{candidate,
                                           std::round(fractionAlong(now->pattern, now->pattern.edge(candidate), at) * 1e6) / 1e6};
                        if (const double away = length(placeOf(now->pattern, place) - at); away < off - 1e-6) {
                            off = away, nearest = place;
                        }
                    }
                    if (nearest && !(*nearest == *end)) {
                        *end = *nearest, moved = true;
                    }
                }
            }
        }
        if (moved) {
            doc.set(id, seam);
        }
    }
}

// Where one side of a seam is divided: in the stretch `stretch`, at `inside`, or, with no place, between that
// stretch and the next.
struct Spot {
    std::size_t stretch = 0;
    std::optional<OnEdge> inside;
};

// One side of a seam as the pieces of edges it sews, in the order they are walked.
struct WalkedSide {
    std::vector<SewnPart> parts;
    double length = 0.0;
};

// Nothing when one of its edges is gone.
std::optional<WalkedSide> walked(const Result& now,
                                 const std::vector<SeamStretch>& side) {
    WalkedSide walk;
    for (std::size_t i = 0; i < side.size(); ++i) {
        const PanelResult* panel = findBy(now.panels, side[i].panel, &PanelResult::panel);
        if (!panel) {
            return std::nullopt;
        }
        std::vector<SewnPart> parts = partsOf(panel->pattern, side[i]);
        if (parts.empty()) {
            return std::nullopt;
        }
        for (SewnPart& part : parts) {
            part.stretch = i, walk.length += part.length;
        }
        walk.parts.insert(walk.parts.end(), parts.begin(), parts.end());
    }
    return walk;
}

constexpr double nearly = 1e-6_cm;

// Where on a side the share of its length is, or nothing at its very start or end.
std::optional<Spot> spotAt(const WalkedSide& side,
                           double share) {
    const double target = share * side.length;
    double done = 0.0;
    for (std::size_t i = 0; i < side.parts.size(); ++i) {
        const SewnPart& part = side.parts[i];
        const double end = done + part.length;
        if (target < end - nearly) {
            if (i == 0 && target < nearly) {
                return std::nullopt;
            }
            const bool startsStretch = i == 0 || side.parts[i - 1].stretch != part.stretch;
            if (target - done <= nearly && startsStretch) {
                return Spot{side.parts[i - 1].stretch, std::nullopt};
            }
            const double fraction = target - done <= nearly ? part.from : part.from + (part.to - part.from) * (target - done) / part.length;
            return Spot{part.stretch, OnEdge{part.edge.edge, fraction}};
        }
        done = end;
    }
    return std::nullopt;
}

// A side in as many pieces as it has cuts, and one more: every stretch whole or cut where the cuts say.
std::vector<std::vector<SeamStretch>> inPieces(const std::vector<SeamStretch>& side,
                                               const std::vector<Spot>& cuts) {
    std::vector<std::vector<SeamStretch>> pieces(1);
    std::size_t next = 0;
    for (std::size_t k = 0; k < side.size(); ++k) {
        SeamStretch rest = side[k];
        bool used = false;
        for (; next < cuts.size() && cuts[next].stretch == k; ++next) {
            if (const std::optional<OnEdge>& inside = cuts[next].inside) {
                pieces.back().push_back({rest.panel, rest.from, *inside, rest.forwards});
                rest.from = *inside;
            } else {
                pieces.back().push_back(rest);
                used = true;
            }
            pieces.emplace_back();
        }
        if (!used) {
            pieces.back().push_back(rest);
        }
    }
    return pieces;
}

// Divides one seam at these shares of its length, the same share of each side: it becomes as many seams as there
// are parts between them, which sew together what the one seam sewed. The first keeps the seam's place in the
// document. A share at the start or the end of either side divides nothing.
void divideAt(Document& doc,
              SeamId id,
              const Seam& seam,
              const std::array<const WalkedSide*, 2>& walks,
              std::vector<double> shares) {
    std::ranges::sort(shares);
    const auto [first, last] = std::ranges::unique(shares, [&](double x, double y) { return y - x < nearly / walks[0]->length; });
    shares.erase(first, last);

    std::array<std::vector<Spot>, 2> cuts;
    for (const double share : shares) {
        const std::optional<Spot> one = spotAt(*walks[0], share);
        const std::optional<Spot> other = spotAt(*walks[1], share);
        if (one && other) {
            cuts[0].push_back(*one);
            cuts[1].push_back(*other);
        }
    }
    if (cuts[0].empty()) {
        return;
    }

    const std::vector<std::vector<SeamStretch>> a = inPieces(seam.a, cuts[0]);
    const std::vector<std::vector<SeamStretch>> b = inPieces(seam.b, cuts[1]);
    for (std::size_t i = 0; i < a.size(); ++i) {
        const Seam piece{.a = a[i], .b = b[i], .on = seam.on, .fold = seam.fold, .opens = seam.opens, .hold = seam.hold};
        if (i == 0) {
            doc.set(id, piece);
        } else {
            doc.add(piece);
        }
    }
}

// What a dart in an edge does to the seams over it: each sews the edge on either side of the dart and not its
// legs, and is divided there into two. `after` is the pattern with the dart made.
void divideSeamsAtDart(Document& doc,
                       const Result& before,
                       const Result& after,
                       OpRef<Dart> dart) {
    moveSeamEndsOntoPieces(doc, before, after);
    const auto isLeg = [&](const SewnPart& part) { return part.edge.edge.op == dart.id; };
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        // After which stretch of which side the dart is.
        std::array<std::vector<std::size_t>, 2> darts;
        bool changed = false;
        for (std::size_t s = 0; s < 2; ++s) {
            std::vector<SeamStretch>& side = s == 0 ? seam.a : seam.b;
            for (std::size_t k = 0; k < side.size(); ++k) {
                const SeamStretch stretch = side[k];
                const PanelResult* now = findBy(after.panels, stretch.panel, &PanelResult::panel);
                if (!now) {
                    continue;
                }
                const std::vector<SewnPart> parts = partsOf(now->pattern, stretch);
                const auto first = std::ranges::find_if(parts, isLeg);
                if (first == parts.end()) {
                    continue;
                }
                const auto past = std::ranges::find_if_not(first, parts.end(), isLeg);
                std::vector<SeamStretch> pieces;
                if (first != parts.begin()) {
                    pieces.push_back(
                        {stretch.panel, stretch.from, OnEdge{std::prev(first)->edge.edge, std::prev(first)->to}, stretch.forwards});
                }
                if (past != parts.end()) {
                    pieces.push_back({stretch.panel, OnEdge{past->edge.edge, past->from}, stretch.to, stretch.forwards});
                }
                if (pieces.empty()) {
                    continue;  // it sews the legs alone
                }
                if (pieces.size() == 2) {
                    darts[s].push_back(k);
                }
                side.erase(side.begin() + static_cast<std::ptrdiff_t>(k));
                side.insert(side.begin() + static_cast<std::ptrdiff_t>(k), pieces.begin(), pieces.end());
                k += pieces.size() - 1;
                changed = true;
            }
        }
        if (!changed) {
            continue;
        }
        doc.set(id, seam);
        const std::array<std::optional<WalkedSide>, 2> walks{walked(after, seam.a), walked(after, seam.b)};
        if (!walks[0] || !walks[1] || walks[0]->length < nearly || walks[1]->length < nearly) {
            continue;
        }
        std::vector<double> shares;
        for (std::size_t s = 0; s < 2; ++s) {
            for (const std::size_t stretch : darts[s]) {
                double done = 0.0;
                for (const SewnPart& part : walks[s]->parts) {
                    if (part.stretch <= stretch) {
                        done += part.length;
                    }
                }
                shares.push_back(done / walks[s]->length);
            }
        }
        divideAt(doc, id, seam, {&*walks[0], &*walks[1]}, std::move(shares));
    }
}

// A place on an edge of the drawn side as a layer keeps it: in cm from the end it is nearer to, to a tenth of a
// centimetre, so that it stays where it is from that corner when the edge grows. Where one end of the edge is a
// point that a layer put on an edge, and the other is not, it is measured from the other: moving that point does
// not move this one. `from` asks for one end whatever the others are. A formula stays the share it is.
struct KeptPlace {
    EdgePoint at;
    AddPoint::Measured measured = AddPoint::Measured::Share;
};
KeptPlace fromTheNearerEnd(const Document& doc,
                           const Result& before,
                           PanelId panel,
                           EdgePoint drawn,
                           std::optional<AddPoint::Measured> from = {}) {
    KeptPlace kept{std::move(drawn), AddPoint::Measured::Share};
    const std::optional<double> share = asNumber(kept.at.along);
    if (const Pattern* shape = doc.contains(panel) ? &before[panel] : nullptr; share && shape && shape->contains(kept.at.edge)) {
        const double whole = shape->length(kept.at.edge);
        const double fromStart = shape->length(kept.at.edge, *share);
        const Edge& edge = shape->edge(kept.at.edge);
        const auto putOnAnEdge = [&](std::size_t corner) {
            const OpId made = shape->vertices[corner].name.op;
            return doc.contains(made) && (std::holds_alternative<AddPoint>(doc.get(made)) || std::holds_alternative<Dart>(doc.get(made)));
        };
        const bool startMoves = putOnAnEdge(edge.start);
        const bool endMoves = putOnAnEdge(edge.end);
        if (from) {
            kept.measured = *from;
        } else if (startMoves != endMoves) {
            kept.measured = startMoves ? AddPoint::Measured::FromEnd : AddPoint::Measured::FromStart;
        } else {
            kept.measured = fromStart <= whole / 2.0 ? AddPoint::Measured::FromStart : AddPoint::Measured::FromEnd;
        }
        const double fromNearer = kept.measured == AddPoint::Measured::FromStart ? fromStart : whole - fromStart;
        const double toTheMillimetre = std::round(fromNearer * 10.0) / 10.0;
        kept.at.along = Expr(toTheMillimetre > 0.0 && toTheMillimetre < whole ? toTheMillimetre : fromNearer);
    }
    return kept;
}

}  // namespace

std::expected<AddPanel::Done, std::string> AddPanel::apply(Document& doc,
                                                           const Result&) const {
    const char* kind = std::holds_alternative<Rect>(shape) ? "panel" : std::holds_alternative<Circle>(shape) ? "circle" : "ring";
    const PanelId panel = doc.add(Panel{.name = name.empty() ? numberedName(doc, kind) : name, .at = at});
    const OpId first = std::visit([&](const auto& starting) { return OpId(doc.add(panel, starting)); }, shape);
    return Done{panel, first};
}

std::expected<CurveEdge::Done, std::string> CurveEdge::apply(Document& doc,
                                                             const Result& before) const {
    // On a symmetric panel, bending a mirrored edge bends its original: both follow.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    if (curveOf(doc, panel, drawn)) {
        return std::unexpected("this edge is a free curve already: shape it with its handles");
    }
    const Pattern& shape = before[panel];
    if (!shape.contains(drawn)) {
        return std::unexpected("there is no such edge");
    }
    const auto handles = startingHandles(shape, shape.edge(drawn));
    if (!handles) {
        return std::unexpected(handles.error());
    }
    const auto [first, second] = *handles;
    return Done{doc.add(
        panel, Bezier{.edge = drawn, .startHandle = {Expr(first.x), Expr(first.y)}, .endHandle = {Expr(second.x), Expr(second.y)}})};
}

std::expected<Nothing, std::string> MoveCurveHandle::apply(Document& doc,
                                                           const Result& before) const {
    if (std::string why = handleLock(doc, panel, edge, endHandle); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    // On a symmetric panel, a handle on the mirrored side is the opposite
    // handle of the original edge, moved the mirrored way.
    const DrawnEdge drawn = drawnSide(doc, panel, edge);
    const bool atEnd = drawn.reversed() ? !endHandle : endHandle;
    const Vec2 own = turned(by, -doc.get(panel).angle);
    const Vec2 moved = acrossTheMirrors(doc, before, panel, own, drawn.through, std::nullopt);
    const std::optional<OpRef<Bezier>> shaping = curveOf(doc, panel, drawn.edge);
    if (!shaping) {
        return std::unexpected("this edge is no free curve");
    }
    const OpRef<Bezier> curve = *shaping;
    // A Scale after the curve stretches the handle's offset, so the offset moves by the drag divided by it.
    double stretchX = 1.0;
    double stretchY = 1.0;
    bool later = false;
    for (const OpId op : doc.operations(panel)) {
        if (later && doc.enabled(op)) {
            if (const Scale* scale = std::get_if<Scale>(&doc.get(op))) {
                const std::optional<double> x = asNumber(scale->x);
                const std::optional<double> y = asNumber(scale->y);
                if (x && y) {
                    stretchX *= *x;
                    stretchY *= *y;
                }
            }
        }
        if (op == OpId(curve)) {
            later = true;
        }
    }
    if (stretchX < 1e-9) {
        stretchX = 1.0;
    }
    if (stretchY < 1e-9) {
        stretchY = 1.0;
    }
    const Offset& was = atEnd ? doc.get(curve).endHandle : doc.get(curve).startHandle;
    const Offset handle = movedOn(was, {moved.x / stretchX, moved.y / stretchY});
    doc.set(curve, atEnd ? &Bezier::endHandle : &Bezier::startHandle, handle);
    return Nothing{};
}

std::expected<AddCorner::Done, std::string> AddCorner::apply(Document& doc,
                                                             const Result& before) const {
    // On a symmetric panel the point goes on the half that was drawn, and the mirror makes its image.
    // A neck point stays where it is from the centre front when the panel is made wider.
    const KeptPlace kept = fromTheNearerEnd(doc, before, panel, onDrawnSide(doc, panel, at).at);
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = kept.at, .measured = kept.measured});
    moveSeamEndsOntoPieces(doc, before, evaluate(doc));
    return Done{point.corner()};
}

double leanByHand(double degrees,
                  bool snapping) {
    return snapping ? std::clamp(std::round(degrees / 45.0) * 45.0, -45.0, 45.0)
                    : std::clamp(std::round(degrees * 10.0) / 10.0, -80.0, 80.0);
}

void sewDart(Document& doc,
             const Result& before,
             OpRef<Dart> dart) {
    const PanelId panel = doc.panelOf(dart.id);
    const Result after = evaluate(doc);
    const PanelResult* now = findBy(after.panels, panel, &PanelResult::panel);
    if (!now) {
        return;
    }
    // A dart switched off kept the seam of its legs: it is not sewn a second time.
    const auto sewnAlready = [&](const EdgeRef& leg) {
        return std::ranges::any_of(doc.seams(), [&](SeamId id) {
            return std::ranges::any_of(doc.get(id).a,
                                       [&](const SeamStretch& stretch) { return stretch.panel == panel && stretch.from.edge == leg; });
        });
    };
    if (!now->pattern.contains(dart.foot())) {
        // Into an edge: the seams over the edge sew it on either side of the dart.
        divideSeamsAtDart(doc, before, after, dart);
        // Its legs are sewn to each other, the tip to itself: on the drawn half and on each image of it.
        for (const Edge& edge : now->pattern.edges) {
            if (edge.name.op != dart.id || edge.name.role != std::to_underlying(Dart::Edge::FirstLeg)) {
                continue;
            }
            EdgeRef second = edge.name;
            second.role = std::to_underlying(Dart::Edge::SecondLeg);
            if (now->pattern.contains(second) && !sewnAlready(edge.name)) {
                doc.add(Seam::between({panel, edge.name}, {panel, second}));
            }
        }
        return;
    }
    moveSeamEndsOntoPieces(doc, before, after);
    // Its legs are sewn to each other from the tail to the tip: on the drawn half and on each image of it.
    for (const Edge& edge : now->pattern.edges) {
        if (edge.name.op != dart.id || edge.name.role != std::to_underlying(Dart::Edge::FirstLeg)) {
            continue;
        }
        const auto leg = [&](Dart::Edge role) {
            EdgeRef other = edge.name;
            other.role = std::to_underlying(role);
            return other;
        };
        const EdgeRef second = leg(Dart::Edge::SecondLeg);
        const EdgeRef firstTail = leg(Dart::Edge::FirstTailLeg);
        const EdgeRef secondTail = leg(Dart::Edge::SecondTailLeg);
        if (!now->pattern.contains(second) || !now->pattern.contains(firstTail) || !now->pattern.contains(secondTail) ||
            sewnAlready(edge.name)) {
            continue;
        }
        // Each side is walked from the tail to the tip, whichever way its legs run: an image's run the other way.
        const bool tailFirst = now->pattern.edge(firstTail).end == edge.start;
        Seam seam{.a = {SeamStretch::whole({panel, firstTail}), SeamStretch::whole({panel, edge.name})},
                  .b = {SeamStretch::whole({panel, secondTail}, false), SeamStretch::whole({panel, second}, false)}};
        if (!tailFirst) {
            std::ranges::reverse(seam.a);
            std::ranges::reverse(seam.b);
        }
        doc.add(std::move(seam));
    }
}

void unsewDart(Document& doc,
               const Result& before,
               OpId dart) {
    // The seam of a removed dart's legs has nothing else to sew. That of a dart switched off stays, and sews
    // nothing until the dart is switched on.
    for (const SeamId id : doc.contains(dart) ? std::vector<SeamId>{} : doc.seams()) {
        const Seam& seam = doc.get(id);
        const auto ofTheDart = [&](const SeamStretch& stretch) { return stretch.from.edge.op == dart && stretch.to.edge.op == dart; };
        if (std::ranges::all_of(seam.a, ofTheDart) && std::ranges::all_of(seam.b, ofTheDart)) {
            doc.remove(id);
        }
    }
    // The dart gave the part of its edge after it a name of its own, and left the edge's name to the part before
    // it. The seams' ends on either part go onto the edge as it is without the dart, at the same place, so that
    // a seam over the edge stays sewn, each along what it sewed.
    const Result after = evaluate(doc);
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            for (SeamStretch& stretch : *side) {
                const PanelResult* was = findBy(before.panels, stretch.panel, &PanelResult::panel);
                const PanelResult* now = findBy(after.panels, stretch.panel, &PanelResult::panel);
                if (!was || !now) {
                    continue;
                }
                for (OnEdge* end : {&stretch.from, &stretch.to}) {
                    // An end on the dart's own legs stays there, for when the dart is switched on.
                    if (end->edge.op == dart || !was->pattern.contains(end->edge)) {
                        continue;
                    }
                    const Vec2 at = placeOf(was->pattern, *end);
                    // The edge it was a part of, by its name without the dart; else whatever edge is there.
                    EdgeRef whole = end->edge;
                    std::erase(whole.via, dart);
                    OnEdge back = *end;
                    if (now->pattern.contains(whole)) {
                        back = OnEdge{whole, std::round(fractionAlong(now->pattern, now->pattern.edge(whole), at) * 1e6) / 1e6};
                    } else if (const std::optional<OutlinePoint> nearest = nearestOnOutline(now->pattern, at)) {
                        back = OnEdge{nearest->edge, std::round(nearest->along * 1e6) / 1e6};
                    }
                    if (back.edge == end->edge && std::abs(back.at - end->at) < 2e-6) {
                        continue;
                    }
                    *end = back;
                    moved = true;
                }
            }
        }
        if (moved) {
            doc.set(id, seam);
        }
    }
}

std::optional<DartFoot> dartFootFor(const Pattern& pattern,
                                    Vec2 inside,
                                    std::optional<Vec2> toward,
                                    bool snapping) {
    struct Under {
        const Edge* edge = nullptr;
        Vec2 at;
        double off = 0.0;
        // Degrees between square to the edge and the way the dart was drawn; of one clicked, the grain, which
        // runs along the panel's own y.
        double lean = 0.0;
    };
    // The place of an edge nearest a point, and how far off it is; square under the point unless that is an end
    // of the edge, which is no place to measure a dart from.
    const auto nearestOn = [&](const Edge& edge, Vec2 point) -> std::optional<std::pair<Vec2, double>> {
        const std::vector<Vec2> line = edgePoints(pattern, edge);
        Vec2 nearest{};
        double off = std::numeric_limits<double>::max();
        for (std::size_t i = 1; i < line.size(); ++i) {
            const Vec2 piece = line[i] - line[i - 1];
            const double share = dot(piece, piece) > 0.0 ? std::clamp(dot(point - line[i - 1], piece) / dot(piece, piece), 0.0, 1.0) : 0.0;
            const Vec2 at = line[i - 1] + piece * share;
            if (const double away = length(point - at); away < off) {
                off = away, nearest = at;
            }
        }
        if (line.size() < 2 || length(nearest - line.front()) < 1e-6 || length(nearest - line.back()) < 1e-6 || off < 1e-6) {
            return std::nullopt;
        }
        return std::pair{nearest, off};
    };
    const Vec2 to = toward.value_or(inside);
    const double drawn = length(to - inside);
    const bool byHand = drawn >= 1.0;
    const Vec2 way = byHand ? (to - inside) * (1.0 / drawn) : Vec2{0.0, 1.0};
    // The middle of its widest place: where it was clicked, or half way along what was drawn.
    Vec2 middle = byHand ? (inside + to) * 0.5 : inside;
    std::optional<Under> best;
    for (const Edge& edge : pattern.edges) {
        if (edge.seam) {
            continue;
        }
        const std::optional<std::pair<Vec2, double>> nearest = nearestOn(edge, middle);
        if (!nearest) {
            continue;
        }
        // The most upright wins; of two that lean within 5 degrees of each other, the nearer.
        const Under under{&edge, nearest->first, nearest->second,
                          degrees(std::acos(std::clamp(std::abs(dot(middle - nearest->first, way)) / nearest->second, 0.0, 1.0)))};
        if (!best || under.lean < best->lean - 5.0 || (under.lean <= best->lean + 5.0 && under.off < best->off)) {
            best = under;
        }
    }
    if (!best) {
        return std::nullopt;
    }
    DartFoot under{.fromEdge = best->off, .widest = middle};
    if (byHand) {
        // The outline runs counter-clockwise, so the edge runs on to the right of the way in. Its tip is the end
        // further from the edge.
        const Vec2 in = (middle - best->at) * (1.0 / best->off);
        const Vec2 ahead{in.y, -in.x};
        const bool tipLast = dot(way, in) >= 0.0;
        const Vec2 toTip = tipLast ? way : way * -1.0;
        under.lean = leanByHand(degrees(std::atan2(dot(toTip, ahead), dot(toTip, in))), snapping);
        // The end where it was pressed stays there: the dart runs from it the way it leans, as far as the pointer
        // went that way, and its widest place is half way along that.
        const Vec2 leaning = (in * std::cos(radians(under.lean)) + ahead * std::sin(radians(under.lean))) * (tipLast ? 1.0 : -1.0);
        const double along = dot(to - inside, leaning);
        if (along < 1.0) {
            return std::nullopt;
        }
        middle = inside + leaning * (along / 2.0);
        const std::optional<std::pair<Vec2, double>> nearest = nearestOn(*best->edge, middle);
        if (!nearest) {
            return std::nullopt;
        }
        best->at = nearest->first;
        under.fromEdge = nearest->second;
        under.widest = middle;
        under.depth = under.tail = along / 2.0;
    }
    const std::optional<OutlinePoint> foot = nearestOnOutline(pattern, best->at);
    if (!foot) {
        return std::nullopt;
    }
    under.foot = *foot;
    return under;
}

std::expected<AddDart::Done, std::string> AddDart::apply(Document& doc,
                                                         const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(at.edge)) {
        return std::unexpected("there is no such edge");
    }
    // On a symmetric panel the dart goes on the half that was drawn, and the mirror makes its image.
    const DrawnPoint drawn = onDrawnSide(doc, panel, at);
    KeptPlace kept = fromTheNearerEnd(doc, before, panel, drawn.at);
    if (fromEdge > 0.0) {
        const double in = tenth(fromEdge);
        if (in < 1.0) {
            return std::unexpected(
                "A dart inside the panel needs 1 cm between it and the edge. Click further in, or on the edge for a dart into it.");
        }
        // 2 cm wide, as deep and with as long a tail as asked; a tail that would reach the edge ends half a
        // centimetre from it, and where the panel has no room for the dart it is half the size, or a quarter.
        // In an image the dart leans the other way.
        const double leaning = drawn.through.size() % 2 == 1 ? -lean : lean;
        const double room = tenth((in - 0.5) / std::cos(radians(leaning)));  // for its tail
        // Its height is from the tail to the tip; where the two are not as far from the widest place, the
        // tip's own depth and the tail's own make up the difference.
        const auto sized = [&](const OpRef<Dart>& dart, double scale) {
            const double toTip = tenth(depth * scale);
            const double toTail = std::min(tenth(tail * scale), room);
            doc.set(dart, &Dart::height, Expr(toTip + toTail));
            doc.set(dart, &Dart::depth, Expr((toTip - toTail) / 2.0));
            doc.set(dart, &Dart::tail, Expr((toTail - toTip) / 2.0));
        };
        const OpRef<Dart> dart =
            doc.add(panel, Dart{.at = kept.at, .measured = kept.measured, .fromEdge = Expr(in), .lean = Expr(leaning)});
        sized(dart, 1.0);
        Result after = evaluate(doc);
        for (const double smaller : {0.5, 0.25}) {
            if (!after.failed(dart.id)) {
                break;
            }
            doc.set(dart, &Dart::width, Expr(2.0 * smaller));
            sized(dart, smaller);
            after = evaluate(doc);
        }
        sewDart(doc, before, dart);
        return Done{dart};
    }
    // 2 cm wide and 10 cm deep, as a waist dart; on a short edge a quarter of the edge wide, and five times as deep.
    const double whole = before[panel].length(at.edge);
    const double width = std::min(2.0, std::max(tenth(whole / 4.0), 0.1));
    // Not nearer a corner than it has room for, with a millimetre to spare.
    if (const std::optional<double> fromNearer = asNumber(kept.at.along); fromNearer && kept.measured != AddPoint::Measured::Share) {
        kept.at.along = Expr(std::max(*fromNearer, tenth(width / 2.0 + 0.1)));
    }
    const OpRef<Dart> dart =
        doc.add(panel, Dart{.at = kept.at, .measured = kept.measured, .width = Expr(width), .height = Expr(tenth(width * 5.0))});
    sewDart(doc, before, dart);
    return Done{dart};
}

std::expected<AddLine::Done, std::string> AddLine::apply(Document& doc,
                                                         const Result& before) const {
    if (!doc.contains(panel)) {
        return std::unexpected("there is no such panel");
    }
    const bool mirrored = !mirrorsOf(doc, panel).empty();
    // An end as the drawn side has it: a corner or point, a place on an edge, or a place inside.
    struct End {
        std::optional<CornerRef> corner;
        std::optional<EdgePoint> onEdge;
        std::optional<Vec2> inside;
        std::vector<OpId> through;  // the mirrors whose image the end was shown in
    };
    std::array<End, 2> ends;
    const std::array<const LineEnd*, 2> given{&from, &to};
    for (std::size_t i = 0; i < 2; ++i) {
        if (const CornerRef* corner = std::get_if<CornerRef>(given[i])) {
            const DrawnCorner drawn = drawnSide(doc, panel, *corner);
            ends[i] = {drawn.corner, std::nullopt, std::nullopt, drawn.through};
        } else if (const EdgePoint* point = std::get_if<EdgePoint>(given[i])) {
            const DrawnPoint drawn = onDrawnSide(doc, panel, *point);
            if (const std::optional<double> along = asNumber(drawn.at.along); along && (*along <= 0.0 || *along >= 1.0)) {
                return std::unexpected("a place on an edge lies between its two corners. Use the corner itself for an end.");
            }
            ends[i] = {std::nullopt, drawn.at, std::nullopt, drawn.through};
        } else {
            if (mirrored) {
                return std::unexpected(mirroredPanelTakesNoPoint);
            }
            ends[i].inside = std::get<Vec2>(*given[i]);
        }
    }
    if (ends[0].through != ends[1].through) {
        return std::unexpected(acrossTheMirror);
    }
    if (ends[0].corner && ends[0].corner == ends[1].corner) {
        return std::unexpected("a line needs two different ends");
    }

    // Two places on one edge: the one further along gets its corner first, and the other is measured from the
    // edge's start, which is the start of the piece it is then on: neither moves the other.
    std::array<std::size_t, 2> order{0, 1};
    std::array<std::optional<AddPoint::Measured>, 2> measuredFrom;
    const std::optional<EdgePoint>& a = ends[0].onEdge;
    const std::optional<EdgePoint>& b = ends[1].onEdge;
    if (a && b && a->edge == b->edge) {
        const std::optional<double> x = asNumber(a->along);
        const std::optional<double> y = asNumber(b->along);
        if (x && y) {
            if (*x == *y) {
                return std::unexpected("a line needs two different ends");
            }
            const std::size_t nearer = *x < *y ? 0 : 1;
            order = {1 - nearer, nearer};
            measuredFrom[nearer] = AddPoint::Measured::FromStart;
        }
    }

    const Pattern& shape = before[panel];
    std::array<Anchored, 2> placed;
    for (const std::size_t i : order) {
        End& end = ends[i];
        if (end.corner) {
            placed[i] = {*end.corner, {}};
        } else if (end.onEdge) {
            // Kept in cm from a corner, as the Point tool keeps a point, so that it stays where it is when another
            // point on its edge is moved.
            KeptPlace kept = fromTheNearerEnd(doc, before, panel, *end.onEdge, measuredFrom[i]);
            placed[i] = {doc.add(panel, AddPoint{.at = std::move(kept.at), .measured = kept.measured}).corner(), {}};
        } else {
            const std::optional<Anchored> anchored = end.inside ? anchoredAt(shape, *end.inside) : std::nullopt;
            if (!anchored) {
                return std::unexpected("there is no outline to draw a line in");
            }
            placed[i] = *anchored;
        }
    }
    const OpRef<LineBetween> line = doc.add(
        panel, LineBetween{.from = placed[0].corner, .fromOffset = placed[0].offset, .to = placed[1].corner, .toOffset = placed[1].offset});
    if (ends[0].onEdge || ends[1].onEdge) {
        moveSeamEndsOntoPieces(doc, before, evaluate(doc));
    }
    return Done{line};
}

namespace {

std::size_t placeAmong(const std::vector<OpId>& layers,
                       OpId layer) {
    return static_cast<std::size_t>(std::ranges::find(layers, layer) - layers.begin());
}

}  // namespace

std::expected<Nothing, std::string> MoveLineEnd::apply(Document& doc,
                                                       const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(line)) {
        return std::unexpected("there is no such line");
    }
    const LineBetween* between = doc.contains(line.op) ? std::get_if<LineBetween>(&doc.get(line.op)) : nullptr;
    if (!between) {
        return std::unexpected("This line was drawn by another layer, which says where it ends. Change that layer instead.");
    }
    const bool atStart = end == LineBetween::Corner::Start;
    const OpRef<LineBetween> layer(line.op);
    if (!(doc.panelOf(layer) == panel)) {
        return std::unexpected("This line comes from the panel " + doc.get(doc.panelOf(layer)).name + ". Change that panel instead.");
    }
    const Offset was = atStart ? between->fromOffset : between->toOffset;
    const std::optional<double> x = asNumber(was.x);
    const std::optional<double> y = asNumber(was.y);
    if (!x || !y) {
        return std::unexpected("Locked: where this line ends comes from a formula. Change the formula in its layer.");
    }
    const auto put = [&](Document& into, std::optional<CornerRef> corner, Offset offset) {
        if (corner) {
            into.set(layer, atStart ? &LineBetween::from : &LineBetween::to, *corner);
        }
        into.set(layer, atStart ? &LineBetween::fromOffset : &LineBetween::toOffset, std::move(offset));
    };
    const InternalLine& drawn = before[panel].line(line);

    if (const Vec2* inside = std::get_if<Vec2>(&to)) {
        const Vec2 by = *inside - (atStart ? drawn.start : drawn.end);
        put(doc, std::nullopt, {Expr(tenth(*x + by.x)), Expr(tenth(*y + by.y))});
        return Nothing{};
    }
    const std::vector<OpId> layers = doc.operations(panel);
    const std::size_t own = placeAmong(layers, layer);
    if (const CornerRef* shown = std::get_if<CornerRef>(&to)) {
        const DrawnCorner corner = drawnSide(doc, panel, *shown);
        if (!corner.through.empty()) {
            return std::unexpected(acrossTheMirror);
        }
        if (corner.corner == layer.start() || corner.corner == layer.end()) {
            return std::unexpected("a line needs two different ends");
        }
        put(doc, corner.corner, {});
        // A corner that a later layer makes is not there yet where the line is drawn.
        if (const std::size_t maker = placeAmong(layers, corner.corner.op); maker < layers.size() && maker > own) {
            doc.move(layer, maker);
        }
        return Nothing{};
    }
    const DrawnPoint shown = onDrawnSide(doc, panel, std::get<EdgePoint>(to));
    if (!shown.through.empty()) {
        return std::unexpected(acrossTheMirror);
    }
    if (const std::optional<double> along = asNumber(shown.at.along); along && (*along <= 0.0 || *along >= 1.0)) {
        return std::unexpected("a place on an edge lies between its two corners. Use the corner itself for an end.");
    }
    const KeptPlace kept = fromTheNearerEnd(doc, before, panel, shown.at);
    const Pattern& whole = before[panel];
    if (!whole.contains(shown.at.edge)) {
        return std::unexpected("there is no such edge");
    }
    const double share = asNumber(shown.at.along).value_or(0.5);
    const Vec2 wanted = placeOf(whole, OnEdge{shown.at.edge, whole.length(shown.at.edge, share) / whole.length(shown.at.edge)});
    // The new corner goes just before the line. Where a layer after the line made that edge, or moves it, the
    // corner goes after that layer instead, and the line with it.
    Document last = doc;
    for (const bool lineGoesLast : {false, true}) {
        Document made = doc;
        const OpRef<AddPoint> point = made.add(panel, AddPoint{.at = kept.at, .measured = kept.measured});
        if (lineGoesLast) {
            made.move(layer, made.operations(panel).size() - 1);
        } else {
            made.move(point, own);
        }
        put(made, point.corner(), {});
        const Result after = evaluate(made);
        moveSeamEndsOntoPieces(made, before, after);
        last = std::move(made);
        const Pattern& shape = after[panel];
        if (!after.failed(point) && !after.failed(layer) && shape.contains(line) &&
            length((atStart ? shape.line(line).start : shape.line(line).end) - wanted) < 0.1) {
            break;
        }
    }
    doc = std::move(last);
    return Nothing{};
}

std::expected<Nothing, std::string> BendLine::apply(Document& doc,
                                                    const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(line)) {
        return std::unexpected("there is no such line");
    }
    const LineBetween* between = doc.contains(line.op) ? std::get_if<LineBetween>(&doc.get(line.op)) : nullptr;
    if (!between) {
        return std::unexpected("This line was drawn by another layer, so it stays straight. Draw a line with the Line tool to curve it.");
    }
    const std::optional<double> field = asNumber(between->bulge);
    if (!field) {
        return std::unexpected("Locked: this line's bulge comes from a formula. Change the formula in its layer.");
    }
    const InternalLine& drawn = before[panel].line(line);
    const Vec2 along = drawn.end - drawn.start;
    const double chord = length(along);
    if (chord < 1e-6) {
        return std::unexpected("this line has no length to bend");
    }
    double wanted = 0.0;
    if (through) {
        // How far to the right of the line, which is the way a positive bulge goes, the point is from its middle.
        const Vec2 left = leftOf(normalized(along));
        const Vec2 right{-left.x, -left.y};
        wanted = tenth(dot(*through - (drawn.start + along * 0.5), right));
        // And how far along the line it is, unless a formula says so; not nearer an end than a tenth of the way.
        if (const std::optional<double> at = asNumber(between->bulgeAt); at && wanted != 0.0) {
            const auto shareOf = [&](Vec2 p) { return dot(p - drawn.start, along) / (chord * chord); };
            const double now = drawn.bulge == 0.0 ? *at : shareOf(topOfLine(drawn));
            doc.set(OpRef<LineBetween>(line.op), &LineBetween::bulgeAt,
                    Expr(std::clamp(std::round((*at + shareOf(*through) - now) * 100.0) / 100.0, 0.1, 0.9)));
        }
    } else {
        if (std::abs(drawn.bulge) > 1e-9) {
            return std::unexpected("this line is curved already: drag the handle in its middle");
        }
        wanted = std::max(tenth(chord / 6.0 * gently), 0.1);
    }
    // What a later layer does to the line (a scale) is left to it: only the difference is made here.
    doc.set(OpRef<LineBetween>(line.op), &LineBetween::bulge, Expr(*field + (wanted - drawn.bulge)));
    return Nothing{};
}

std::expected<Nothing, std::string> ArcEdge::apply(Document& doc,
                                                   const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(edge)) {
        return std::unexpected("there is no such edge");
    }
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    const std::optional<OpRef<Curve>> arc = arcOf(doc, panel, drawn);
    // The edge as it is drawn here: a mirror reflects and reverses it, which leaves its bulge as it is.
    const Pattern& shape = before[panel];
    const Edge& now = shape.edge(edge);
    const Vec2 start = shape.vertices[now.start].position;
    const Vec2 end = shape.vertices[now.end].position;
    const Vec2 along = end - start;
    const double chord = length(along);
    if (chord < 1e-6) {
        return std::unexpected("this edge has no length to bend");
    }
    const double bulgeNow = now.arc ? chord / 2.0 * std::tan(radians(now.arc->sweep) / 4.0) : 0.0;
    double wanted = 0.0;
    if (through) {
        if (!arc) {
            return std::unexpected("This edge is not bent by an arc layer of this panel: click it with the Curve tool first.");
        }
        // How far to the right of the edge, which is the way a positive bulge goes, the point is from its middle.
        const Vec2 left = leftOf(normalized(along));
        const Vec2 right{-left.x, -left.y};
        wanted = tenth(dot(*through - (start + along * 0.5), right));
    } else {
        if (arc) {
            return std::unexpected("this edge is curved already: drag the circle in its middle");
        }
        if (now.cubic) {
            return std::unexpected("this edge is a free curve: shape it with its handles");
        }
        if (now.arc) {
            return std::unexpected("this edge is round already: change the shape's numbers, or make it a free curve");
        }
        wanted = std::max(tenth(chord / 6.0 * gently), 0.1);  // to the right, out of the panel: the outline runs counter-clockwise
    }
    if (!arc) {
        doc.add(panel, Curve{.edge = drawn, .bulge = Expr(wanted)});
        return Nothing{};
    }
    const std::optional<double> field = asNumber(doc.get(*arc).bulge);
    if (!field) {
        return std::unexpected("Locked: this edge's bulge comes from a formula. Change the formula in its layer.");
    }
    // What a later layer does to the edge (a scale) is left to it: only the difference is made here.
    doc.set(*arc, &Curve::bulge, Expr(*field + (wanted - bulgeNow)));
    return Nothing{};
}

std::expected<CutPanel::Done, std::string> CutPanel::apply(Document& doc,
                                                           const Result& before) const {
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line, .keep = keep});
    // A cut that cannot be made is refused, with why, and leaves no layer behind; what it breaks after it
    // is allowed, as a problem there.
    const Result after = evaluate(doc);
    for (const Error& error : after.errors) {
        if (const OpId* where = std::get_if<OpId>(&error.where); where && *where == cut.id) {
            return std::unexpected(error.message);
        }
    }
    // Nor does a cut that takes nothing away, as along a line that lies on the panel's edge after an earlier cut.
    const auto area = [](const std::vector<Vec2>& outline) {
        double twice = 0.0;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            twice += cross(outline[i], outline[(i + 1) % outline.size()]);
        }
        return std::abs(twice) / 2.0;
    };
    const PanelResult* was = findBy(before.panels, panel, &PanelResult::panel);
    const PanelResult* now = findBy(after.panels, panel, &PanelResult::panel);
    if (was != nullptr && now != nullptr && std::abs(area(outlinePoints(now->pattern)) - area(outlinePoints(was->pattern))) < 0.01) {
        return std::unexpected("this cut takes nothing away: the line is on the panel's edge. Click a line across the panel.");
    }
    return Done{cut};
}

std::expected<FoldLine::Done, std::string> FoldLine::apply(Document& doc,
                                                           const Result& before) const {
    if (!doc.contains(panel)) {
        return std::unexpected("there is no such line to fold along");
    }
    // A pleat's fold, as it is pressed.
    std::optional<Fold> ofPleat;
    for (const Pleat& pleat : before[panel].pleats) {
        for (std::size_t k = 0; k < pleat.folds.size(); ++k) {
            if (pleat.folds[k] == line) {
                ofPleat = pleat.pressed[k];
            }
        }
    }
    if (!ofPleat && !before[panel].contains(line)) {
        return std::unexpected("there is no such line to fold along");
    }
    // The line's own crease layer, the latest that is on: it is turned round; else one is made.
    std::optional<OpRef<Crease>> own;
    for (const OpId op : doc.operations(panel)) {
        if (const Crease* crease = std::get_if<Crease>(&doc.get(op)); crease && crease->line == line && doc.enabled(op)) {
            own = OpRef<Crease>(op);
        }
    }
    if (ofPleat && own) {
        return std::unexpected(
            "this fold has a crease of its own already, and its pleat sets which way it turns: change the angle, the hold or the opening in its Crease layer");
    }
    if (ofPleat) {
        return Done{doc.add(
            panel,
            Crease{.line = line, .angle = Expr(std::abs(ofPleat->angle)), .hold = Expr(ofPleat->hold), .opens = Expr(ofPleat->opens)})};
    }
    if (!own) {
        return Done{doc.add(panel, Crease{.line = line})};
    }
    const std::optional<double> angle = asNumber(doc.get(*own).angle);
    if (!angle) {
        return std::unexpected("this crease's angle is a formula: change the formula, or the layer's angle");
    }
    doc.set(*own, &Crease::angle, Expr(-*angle));
    return Done{*own};
}

std::expected<SplitPanel::Done, std::string> SplitPanel::apply(Document& doc,
                                                               const Result&) const {
    // The panel keeps one side; a new panel is what the cut removes.
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line, .keep = Cut::Side::Left});
    const Panel& source = doc.get(panel);
    const Panel like{.name = numberedName(doc, source.name + " part"), .at = source.at};
    const PanelId part = doc.add(like);
    doc.add(part, Offcut{.of = cut});
    return Done{part};
}

std::expected<AddMirror::Done, std::string> AddMirror::apply(Document& doc,
                                                             const Result&) const {
    return Done{doc.add(panel, Mirror{.across = across})};
}

std::expected<AddPleats::Done, std::string> AddPleats::apply(Document& doc,
                                                             const Result& before) const {
    // On a symmetric panel, pleats on a mirrored edge go on its original: both have them.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    const Pattern& shape = before[panel];
    if (!shape.contains(drawn)) {
        return std::unexpected("there is no such edge");
    }
    const double width = shape.length(drawn);
    // Eight at first, as many as are usually wanted; fewer on an edge too short for eight 4 cm apart.
    const double count = std::clamp(std::round(width / 4_cm), 1.0, 8.0);
    double depth = std::max(0.5_cm, std::round(width / count) / 2.0);  // half the room, to the nearest half centimetre
    // On a ring the cloth of the pleats takes it further round: no deeper than leaves it open, to the half centimetre below.
    if (const Edge& curved = shape.edge(drawn); curved.arc) {
        const double room = curved.arc->radius * radians(350.0 - std::abs(curved.arc->sweep));
        depth = std::clamp(std::floor(room / (2.0 * count) * 2.0) / 2.0, 0.5_cm, depth);
    }
    // A hip line as a skirt's usually is: 18 cm down, or a third of the way across a shorter panel, and 1.25
    // times as wide there as the edge, so that the pleats get shallower over the hips and stay closed below them.
    // Pleats that fan out on a ring have none.
    double hipDown = 0.0;
    const Edge& pleated = shape.edge(drawn);
    if (!pleated.arc) {
        const Vec2 start = shape.vertices[pleated.start].position;
        const Vec2 end = shape.vertices[pleated.end].position;
        const Vec2 inward = leftOf(normalized(end - start));
        double reach = 0.0;
        for (const Vertex& corner : shape.vertices) {
            reach = std::max(reach, dot(corner.position - start, inward));
        }
        hipDown = std::round(std::min(18_cm, reach / 3.0) * 2.0) / 2.0;
    }
    const double hipWidth = std::round(1.25 * width * 2.0) / 2.0;  // to the half centimetre
    return Done{doc.add(
        panel, Pleats{.edge = drawn, .count = Expr(count), .depth = Expr(depth), .hipDown = Expr(hipDown), .hipWidth = Expr(hipWidth)})};
}

}  // namespace twintailor::session
