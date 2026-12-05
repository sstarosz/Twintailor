#include "twintailor/session/DrawingCommands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/session/Locks.h"
#include "Drags.h"
#include "Names.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// "panel1", "panel2" ...: the first name of this kind that is free.
std::string numberedName(const Document& doc, const std::string& base) {
    return firstFreeNumbered(base, 1, [&](const std::string& name) { return panelNamed(doc, name); });
}

// A point of the shown outline, on the drawn side of a symmetric panel: a
// mirrored edge runs the other way.
struct DrawnPoint {
    EdgePoint at;
    std::vector<OpId> through;  // the mirrors whose image it was shown in
};
DrawnPoint onDrawnSide(const Document& doc, PanelId panel, const EdgePoint& shown) {
    const DrawnEdge drawn = drawnSide(doc, panel, shown.edge);
    if (!drawn.reversed()) return {{drawn.edge, shown.along}, drawn.through};
    const std::optional<double> number = asNumber(shown.along);
    return {{drawn.edge, number ? Expr(1.0 - *number) : Expr(1.0) - shown.along}, drawn.through};
}

constexpr const char* mirroredPanelTakesNoPoint =
    "A mirrored panel takes no line end inside it yet. Start or end the line on an edge or a corner, or switch off \"Applied last\" on its mirror.";

double tenth(double v) { return std::round(v * 10.0) / 10.0; }

// Where a line end inside the panel is placed from: the nearest corner or line end, and how far from it.
struct Anchored {
    CornerRef corner;
    Offset offset;
};
std::optional<Anchored> anchoredAt(const Pattern& shape, Vec2 at) {
    std::optional<std::pair<CornerRef, Vec2>> nearest;
    const auto consider = [&](const CornerRef& name, Vec2 position) {
        if (!nearest || length(at - position) < length(at - nearest->second)) nearest = std::pair{name, position};
    };
    for (const Vertex& vertex : shape.vertices) consider(vertex.name, vertex.position);
    for (const InnerPoint& point : shape.points) consider(point.name, point.position);
    if (!nearest) return std::nullopt;
    return Anchored{nearest->first, {Expr(tenth(at.x - nearest->second.x)), Expr(tenth(at.y - nearest->second.y))}};
}

// Where a place on an edge is, by length along it.
Vec2 placeOf(const Pattern& pattern, const OnEdge& place) {
    const std::vector<Vec2> points = edgePoints(pattern, pattern.edge(place.edge));
    double total = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) total += length(points[i] - points[i - 1]);
    double left = std::clamp(place.at, 0.0, 1.0) * total;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const double piece = length(points[i] - points[i - 1]);
        if (piece >= left && piece > 0.0) return points[i - 1] + (points[i] - points[i - 1]) * (left / piece);
        left -= piece;
    }
    return points.back();
}

// A corner added on an edge splits it in two, and the part after it has a new name. The seams' ends on a split edge
// move to the piece they lie on now, at the same place, so that a seam over the edge sews both pieces: it stays whole.
void keepSeamsWhole(Document& doc, const Result& before) {
    const Result after = evaluate(doc);
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b})
            for (SeamStretch& stretch : *side) {
                const PanelResult* was = findBy(before.panels, stretch.panel, &PanelResult::panel);
                const PanelResult* now = findBy(after.panels, stretch.panel, &PanelResult::panel);
                if (!was || !now) continue;
                // The edges the outline has now and did not have: the pieces after the new corners.
                std::vector<EdgeRef> pieces;
                for (const Edge& edge : now->pattern.edges)
                    if (!was->pattern.contains(edge.name)) pieces.push_back(edge.name);
                if (pieces.empty()) continue;
                for (OnEdge* end : {&stretch.from, &stretch.to}) {
                    if (!was->pattern.contains(end->edge)) continue;
                    const Vec2 at = placeOf(was->pattern, *end);
                    // Its own edge first: at the new corner, where both pieces meet, it keeps its edge.
                    std::vector<EdgeRef> candidates{end->edge};
                    candidates.insert(candidates.end(), pieces.begin(), pieces.end());
                    std::optional<OnEdge> nearest;
                    double off = 1e300;
                    for (const EdgeRef& candidate : candidates) {
                        if (!now->pattern.contains(candidate)) continue;
                        const OnEdge place{candidate, std::round(fractionAlong(now->pattern, now->pattern.edge(candidate), at) * 1e6) / 1e6};
                        if (const double away = length(placeOf(now->pattern, place) - at); away < off - 1e-6) off = away, nearest = place;
                    }
                    if (nearest && !(*nearest == *end)) *end = *nearest, moved = true;
                }
            }
        if (moved) doc.set(id, seam);
    }
}

// A cut can take away the piece of a sewn edge that an end of a seam lies on: a corner added on the edge split it, and the
// seam was made to sew both pieces. That end moves to where what is left of the stretch begins or ends, so that a cut
// along a line that ends on sewn edges keeps the seams on what is left of them.
void keepSeamsOnWhatIsLeft(Document& doc, const Result& before, PanelId panel) {
    const Result after = evaluate(doc);
    const PanelResult* was = findBy(before.panels, panel, &PanelResult::panel);
    const PanelResult* now = findBy(after.panels, panel, &PanelResult::panel);
    if (!was || !now) return;
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b})
            for (SeamStretch& stretch : *side) {
                const bool fromGone = !now->pattern.contains(stretch.from.edge), toGone = !now->pattern.contains(stretch.to.edge);
                if (stretch.panel != panel || (!fromGone && !toGone)) continue;
                const std::vector<SewnPart> parts = partsOf(was->pattern, stretch);
                const auto left = [&](const SewnPart& part) { return now->pattern.contains(part.edge.edge); };
                const auto first = std::ranges::find_if(parts, left);
                const auto last = std::ranges::find_if(parts | std::views::reverse, left);
                if (first == parts.end()) continue;
                SeamStretch kept = stretch;
                if (fromGone) kept.from = {first->edge.edge, stretch.forwards ? 0.0 : 1.0};
                if (toGone) kept.to = {last->edge.edge, stretch.forwards ? 1.0 : 0.0};
                if (partsOf(now->pattern, kept).empty()) continue;
                stretch = kept;
                moved = true;
            }
        if (moved) doc.set(id, seam);
    }
}

} // namespace

std::expected<AddPanel::Done, std::string> AddPanel::apply(Document& doc, const Result&) const {
    const char* kind = std::holds_alternative<Rect>(shape) ? "panel" : std::holds_alternative<Circle>(shape) ? "circle" : "skirt";
    const PanelId panel = doc.add(Panel{.name = name.empty() ? numberedName(doc, kind) : name, .at = at});
    const OpId first = std::visit([&](const auto& starting) { return OpId(doc.add(panel, starting)); }, shape);
    return Done{panel, first};
}

std::expected<CurveEdge::Done, std::string> CurveEdge::apply(Document& doc, const Result& before) const {
    // On a symmetric panel, bending a mirrored edge bends its original: both follow.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    if (curveOf(doc, panel, drawn)) return std::unexpected("this edge is a free curve already: shape it with its handles");
    const Pattern& shape = before[panel];
    if (!shape.contains(drawn)) return std::unexpected("there is no such edge");
    // Handles a third of the way along the edge: it starts out straight.
    const Edge& straight = shape.edge(drawn);
    const Vec2 start = shape.vertices[straight.start].position, end = shape.vertices[straight.end].position;
    const auto tenth = [](double v) { return std::round(v * 10.0) / 10.0; };
    Vec2 first{tenth((end.x - start.x) / 3.0), tenth((end.y - start.y) / 3.0)};
    Vec2 second{-first.x, -first.y};
    if (straight.arc) {
        // An arc becomes a free curve that follows it, so bending it starts from what is drawn.
        const std::optional<CubicCurve> follow = cubicFromArc(shape, straight);
        if (!follow) return std::unexpected("a whole circle has no ends to bend between. Make it a slice, or cut it first.");
        first = {tenth(follow->control1.x - start.x), tenth(follow->control1.y - start.y)};
        second = {tenth(follow->control2.x - end.x), tenth(follow->control2.y - end.y)};
    }
    return Done{doc.add(panel, Bezier{.edge = drawn, .startHandle = {Expr(first.x), Expr(first.y)}, .endHandle = {Expr(second.x), Expr(second.y)}})};
}

std::expected<Nothing, std::string> MoveCurveHandle::apply(Document& doc, const Result& before) const {
    if (std::string why = handleLock(doc, panel, edge, endHandle); !why.empty()) return std::unexpected(std::move(why));
    // On a symmetric panel, a handle on the mirrored side is the opposite
    // handle of the original edge, moved the mirrored way.
    const DrawnEdge drawn = drawnSide(doc, panel, edge);
    const bool atEnd = drawn.reversed() ? !endHandle : endHandle;
    const Vec2 own = turned(by, -doc.get(panel).angle);
    const Vec2 moved = acrossTheMirrors(doc, before, panel, own, drawn.through, std::nullopt);
    const OpRef<Bezier> curve = *curveOf(doc, panel, drawn.edge);
    // A Scale after the curve stretches the handle's offset, so the offset moves by the drag divided by it.
    double stretchX = 1.0, stretchY = 1.0;
    bool later = false;
    for (const OpId op : doc.operations(panel)) {
        if (later && doc.enabled(op))
            if (const Scale* scale = std::get_if<Scale>(&doc.get(op)); scale && asNumber(scale->x) && asNumber(scale->y)) {
                stretchX *= *asNumber(scale->x);
                stretchY *= *asNumber(scale->y);
            }
        if (op == OpId(curve)) later = true;
    }
    if (stretchX < 1e-9) stretchX = 1.0;
    if (stretchY < 1e-9) stretchY = 1.0;
    const Offset& was = atEnd ? doc.get(curve).endHandle : doc.get(curve).startHandle;
    const Offset handle{*asNumber(was.x) + moved.x / stretchX, *asNumber(was.y) + moved.y / stretchY};
    doc.set(curve, atEnd ? &Bezier::endHandle : &Bezier::startHandle, handle);
    return Nothing{};
}

std::expected<AddCorner::Done, std::string> AddCorner::apply(Document& doc, const Result& before) const {
    // On a symmetric panel the point goes on the half that was drawn, and the mirror makes its image.
    const EdgePoint drawn = onDrawnSide(doc, panel, at).at;
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = drawn});
    keepSeamsWhole(doc, before);
    return Done{point.corner()};
}

std::expected<AddLine::Done, std::string> AddLine::apply(Document& doc, const Result& before) const {
    if (!doc.contains(panel)) return std::unexpected("there is no such panel");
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
            if (const std::optional<double> along = asNumber(drawn.at.along); along && (*along <= 0.0 || *along >= 1.0))
                return std::unexpected("a place on an edge lies between its two corners. Use the corner itself for an end.");
            ends[i] = {std::nullopt, drawn.at, std::nullopt, drawn.through};
        } else {
            if (mirrored) return std::unexpected(mirroredPanelTakesNoPoint);
            ends[i].inside = std::get<Vec2>(*given[i]);
        }
    }
    if (ends[0].through != ends[1].through)
        return std::unexpected("a line can't cross the mirror of a symmetric panel. Draw it on one half, or switch off \"Applied last\" on the mirror.");
    if (ends[0].corner && ends[1].corner && *ends[0].corner == *ends[1].corner) return std::unexpected("a line needs two different ends");

    // Two places on one edge: the one further along gets its corner first, so that it does not move the other.
    std::array<std::size_t, 2> order{0, 1};
    EdgePoint* const a = ends[0].onEdge ? &*ends[0].onEdge : nullptr;
    EdgePoint* const b = ends[1].onEdge ? &*ends[1].onEdge : nullptr;
    if (a && b && a->edge == b->edge) {
        const std::optional<double> x = asNumber(a->along), y = asNumber(b->along);
        if (x && y) {
            if (*x == *y) return std::unexpected("a line needs two different ends");
            if (*x < *y) {
                order = {1, 0};
                a->along = Expr(*x / *y);
            } else {
                b->along = Expr(*y / *x);
            }
        }
    }

    const Pattern& shape = before[panel];
    std::array<Anchored, 2> placed;
    for (const std::size_t i : order) {
        End& end = ends[i];
        if (end.corner) {
            placed[i] = {*end.corner, {}};
        } else if (end.onEdge) {
            placed[i] = {doc.add(panel, AddPoint{.at = *end.onEdge}).corner(), {}};
        } else {
            const std::optional<Anchored> anchored = anchoredAt(shape, *end.inside);
            if (!anchored) return std::unexpected("there is no outline to draw a line in");
            placed[i] = *anchored;
        }
    }
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = placed[0].corner, .fromOffset = placed[0].offset, .to = placed[1].corner, .toOffset = placed[1].offset});
    if (ends[0].onEdge || ends[1].onEdge) keepSeamsWhole(doc, before);
    return Done{line};
}

std::expected<Nothing, std::string> BendLine::apply(Document& doc, const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(line)) return std::unexpected("there is no such line");
    const LineBetween* between = doc.contains(line.op) ? std::get_if<LineBetween>(&doc.get(line.op)) : nullptr;
    if (!between) return std::unexpected("This line was drawn by another layer, so it stays straight. Draw a line with the Line tool to curve it.");
    const std::optional<double> field = asNumber(between->bulge);
    if (!field) return std::unexpected("Locked: this line's bulge comes from a formula. Change the formula in its layer.");
    const InternalLine& drawn = before[panel].line(line);
    const Vec2 along = drawn.end - drawn.start;
    const double chord = length(along);
    if (chord < 1e-6) return std::unexpected("this line has no length to bend");
    double wanted = 0.0;
    if (through) {
        // How far to the right of the line, which is the way a positive bulge goes, the point is from its middle.
        const Vec2 left = leftOf(normalized(along)), right{-left.x, -left.y};
        wanted = tenth(dot(*through - (drawn.start + along * 0.5), right));
    } else {
        if (std::abs(drawn.bulge) > 1e-9) return std::unexpected("this line is curved already: drag the handle in its middle");
        wanted = std::max(tenth(chord / 6.0 * gently), 0.1);
    }
    // What a later layer does to the line (a scale) is left to it: only the difference is made here.
    doc.set(OpRef<LineBetween>(line.op), &LineBetween::bulge, Expr(*field + (wanted - drawn.bulge)));
    return Nothing{};
}

std::expected<CutPanel::Done, std::string> CutPanel::apply(Document& doc, const Result& before) const {
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line, .keep = keep});
    keepSeamsOnWhatIsLeft(doc, before, panel);
    return Done{cut};
}

std::expected<SplitPanel::Done, std::string> SplitPanel::apply(Document& doc, const Result& before) const {
    // The panel keeps one side; a new panel is what the cut removes.
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line, .keep = Cut::Side::Left});
    keepSeamsOnWhatIsLeft(doc, before, panel);
    const Panel& source = doc.get(panel);
    const Panel like{.name = numberedName(doc, source.name + " part"), .at = source.at};
    const PanelId part = doc.add(like);
    doc.add(part, Offcut{.of = cut});
    return Done{part};
}

std::expected<AddMirror::Done, std::string> AddMirror::apply(Document& doc, const Result&) const {
    return Done{doc.add(panel, Mirror{.across = across})};
}

std::expected<AddPleats::Done, std::string> AddPleats::apply(Document& doc, const Result& before) const {
    // On a symmetric panel, pleats on a mirrored edge go on its original: both have them.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    const Pattern& shape = before[panel];
    if (!shape.contains(drawn)) return std::unexpected("there is no such edge");
    if (const Edge& straight = shape.edge(drawn); straight.arc || straight.cubic) return std::unexpected("pleats go on a straight edge: choose a straight one");
    const double width = shape.length(drawn);
    const double count = std::max(1.0, std::round(width / 4_cm));
    const double depth = std::max(0.5_cm, std::round(width / count) / 2.0);  // half the room, to the nearest half centimetre
    // No hip line yet; given one, the panel is as wide there as at the edge until told otherwise.
    return Done{doc.add(panel, Pleats{.edge = drawn, .count = Expr(count), .depth = Expr(depth), .hipWidth = Expr(width)})};
}

} // namespace twintailor::session
