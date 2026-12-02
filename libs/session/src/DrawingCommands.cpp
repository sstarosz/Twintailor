#include "twintailor/session/DrawingCommands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <span>
#include <utility>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Locks.h"
#include "Drags.h"
#include "Names.h"
#include "Sewn.h"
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

// Where a line end inside the panel is placed from: the nearest corner of the outline, and how far from it. Not from the end
// of another line, which would make the one move with the other.
struct Anchored {
    CornerRef corner;
    Offset offset;
};
std::optional<Anchored> anchoredAt(const Pattern& shape, Vec2 at, double precision) {
    std::optional<std::pair<CornerRef, Vec2>> nearest;
    const auto consider = [&](const CornerRef& name, Vec2 position) {
        if (!nearest || length(at - position) < length(at - nearest->second)) nearest = std::pair{name, position};
    };
    for (const Vertex& vertex : shape.vertices) consider(vertex.name, vertex.position);
    if (!nearest) return std::nullopt;
    const auto rounded = [&](double v) { return std::round(v / precision) * precision; };
    return Anchored{nearest->first, {Expr(rounded(at.x - nearest->second.x)), Expr(rounded(at.y - nearest->second.y))}};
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

std::expected<AddCorner::Done, std::string> AddCorner::apply(Document& doc, const Result&) const {
    // On a symmetric panel the point goes on the half that was drawn, and the mirror makes its image.
    const EdgePoint drawn = onDrawnSide(doc, panel, at).at;
    const bool splitsSeam = sewn(doc, SeamSide{panel, drawn.edge});
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = drawn});
    return Done{point.corner(), splitsSeam};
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
    bool splitsSeam = false;
    for (const std::size_t i : order) {
        End& end = ends[i];
        if (end.corner) {
            placed[i] = {*end.corner, {}};
        } else if (end.onEdge) {
            splitsSeam = splitsSeam || sewn(doc, SeamSide{panel, end.onEdge->edge});
            placed[i] = {doc.add(panel, AddPoint{.at = *end.onEdge}).corner(), {}};
        } else {
            const std::optional<Anchored> anchored = anchoredAt(shape, *end.inside, 0.1);
            if (!anchored) return std::unexpected("there is no outline to draw a line in");
            placed[i] = *anchored;
        }
    }
    return Done{doc.add(panel, LineBetween{.from = placed[0].corner, .fromOffset = placed[0].offset, .to = placed[1].corner, .toOffset = placed[1].offset}), splitsSeam};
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

std::expected<ExtendLine::Done, std::string> ExtendLine::apply(Document& doc, const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(line)) return std::unexpected("there is no such line");
    const LineBetween* between = doc.contains(line.op) ? std::get_if<LineBetween>(&doc.get(line.op)) : nullptr;
    if (!between) return std::unexpected("This line was drawn by another layer, so its ends stay. Draw a line with the Line tool to carry it on.");
    // With no target given, the first edge or line the end meets going on.
    std::variant<EdgeRef, LineRef> aim;
    if (to) {
        aim = *to;
    } else {
        const Result sofar = evaluateUpTo(doc, line.op);
        const Pattern& then0 = sofar[panel];
        if (!then0.contains(line)) return std::unexpected("there is no such line");
        const InternalLine& now = then0.line(line);
        const Vec2 end = atEnd ? now.end : now.start;
        std::optional<double> nearest;
        const auto consider = [&](std::span<const Vec2> path, const std::variant<EdgeRef, LineRef>& what) {
            const std::optional<InternalLine> moved = reaching(now, atEnd, path, true);
            if (!moved) return;
            const double far = length((atEnd ? moved->end : moved->start) - end);
            if (!nearest || far < *nearest) nearest = far, aim = what;
        };
        for (const Edge& edge : then0.edges) {
            if (edge.seam || !drawnSide(doc, panel, edge.name).through.empty()) continue;
            consider(edgePoints(then0, edge), edge.name);
        }
        if (mirrorsOf(doc, panel).empty())
            for (const InternalLine& other : before[panel].lines)
                if (!(other.name == line)) consider(linePoints(other), other.name);
        if (!nearest) return std::unexpected("Nothing is ahead of this end: the line, carried on, meets no edge and no other line. Choose the other end.");
    }
    // A line made after this one is reached from where this one is made: the layer goes after it, when no layer between them starts from this line.
    if (const LineRef* later = std::get_if<LineRef>(&aim); later && *later != line && doc.contains(later->op)) {
        const std::vector<OpId> layers = doc.operations(panel);
        const auto from = std::ranges::find(layers, line.op), target = std::ranges::find(layers, later->op);
        if (from < target) {
            const LineBetween::Names names{line.op};
            for (auto layer = from + 1; layer <= target; ++layer)
                for (const ReferenceField& slot : references(doc.get(*layer)))
                    if (const CornerRef* corner = std::get_if<CornerRef>(&slot.value); corner && (*corner == names.start() || *corner == names.end()))
                        return std::unexpected(std::format("Layer \"{}\" starts from this line, so the line can't be made after the other one. Move that layer below the other line first.", layerName(*layer, doc)));
                    else if (const LineRef* used = std::get_if<LineRef>(&slot.value); used && *used == line)
                        return std::unexpected(std::format("Layer \"{}\" works on this line, so the line can't be made after the other one. Move that layer below the other line first.", layerName(*layer, doc)));
            doc.move(line.op, static_cast<std::size_t>(target - layers.begin()));
        }
    }
    // What the line and the outline were when the line was made: the layers after it do not count, and an end is
    // worked out there, where the line's own offsets are applied.
    const Result then = evaluateUpTo(doc, line.op);
    const Pattern& shape = then[panel];
    if (!shape.contains(line)) return std::unexpected("there is no such line");
    const InternalLine& drawn = shape.line(line);
    const std::optional<double> field = asNumber(std::get<LineBetween>(doc.get(line.op)).bulge);  // not `between`: moving the layer may have moved it in memory
    if (std::abs(drawn.bulge) > 1e-9 && !field) return std::unexpected("Locked: this line's bulge comes from a formula. Change the formula in its layer.");
    const bool mirrored = !mirrorsOf(doc, panel).empty();

    InternalLine moved;
    CornerRef corner;                 // the end goes on this corner or line end ...
    Offset offset;                    // ... and this far from it
    bool splitsSeam = false;
    std::optional<EdgePoint> newPoint;  // a corner to make on the edge for it
    std::size_t index = 0;
    if (const EdgeRef* shown = std::get_if<EdgeRef>(&aim)) {
        const DrawnEdge side = drawnSide(doc, panel, *shown);
        if (!side.through.empty()) return std::unexpected("a line can't cross the mirror of a symmetric panel. Take it to an edge of the drawn half, or switch off \"Applied last\" on the mirror.");
        if (!shape.contains(side.edge)) return std::unexpected("That edge is made by a layer after the line. Move the line's layer below it first.");
        const Edge& edge = shape.edge(side.edge);
        const std::optional<InternalLine> reached = reaching(drawn, atEnd, edgePoints(shape, edge));
        if (!reached) return std::unexpected("This end of the line never meets that edge. Choose the other end, or another edge.");
        moved = *reached;
        const double along = fractionAlong(shape, edge, atEnd ? moved.end : moved.start);
        if (along < 1e-6) {
            corner = shape.vertices[edge.start].name;
        } else if (along > 1.0 - 1e-6) {
            corner = shape.vertices[edge.end].name;
        } else {
            // The point goes before the line, on the edge as it was then: a layer after the line that works on this edge would change meaning.
            const std::vector<OpId> layers = doc.operations(panel);
            const auto at = std::ranges::find(layers, line.op);
            for (auto later = at + 1; later != layers.end(); ++later)
                for (const ReferenceField& slot : references(doc.get(*later)))
                    if (const EdgeRef* used = std::get_if<EdgeRef>(&slot.value); used && *used == side.edge)
                        return std::unexpected(std::format("Layer \"{}\" works on that edge after the line. Move the line's layer below it first.", layerName(*later, doc)));
            index = static_cast<std::size_t>(at - layers.begin());
            splitsSeam = sewn(doc, SeamSide{panel, side.edge});
            newPoint = EdgePoint{side.edge, Expr(along)};
        }
    } else {
        const LineRef other = std::get<LineRef>(aim);
        if (other == line) return std::unexpected("A line can't be carried on to itself. Choose another line or an edge.");
        if (!shape.contains(other)) return std::unexpected("That line is made by a layer after this one. Move this line's layer below it first.");
        if (mirrored) return std::unexpected(mirroredPanelTakesNoPoint);
        const std::optional<InternalLine> reached = reaching(drawn, atEnd, linePoints(shape.line(other)));
        if (!reached) return std::unexpected("This end of the line never meets that line. Choose the other end, or another line.");
        moved = *reached;
        const std::optional<Anchored> anchored = anchoredAt(shape, atEnd ? moved.end : moved.start, 0.001);
        if (!anchored) return std::unexpected("there is no outline to draw a line in");
        corner = anchored->corner;
        offset = anchored->offset;
    }

    if (newPoint) {
        const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = *newPoint});
        doc.move(point, index);
        corner = point.corner();
    }
    const OpRef<LineBetween> made(line.op);
    if (atEnd) {
        doc.set(made, &LineBetween::to, corner);
        doc.set(made, &LineBetween::toOffset, offset);
    } else {
        doc.set(made, &LineBetween::from, corner);
        doc.set(made, &LineBetween::fromOffset, offset);
    }
    if (std::abs(drawn.bulge) > 1e-9) doc.set(made, &LineBetween::bulge, Expr(*field + (moved.bulge - drawn.bulge)));
    return Done{splitsSeam};
}

std::expected<CutPanel::Done, std::string> CutPanel::apply(Document& doc, const Result&) const {
    return Done{doc.add(panel, Cut{.along = line, .keep = keep})};
}

std::expected<SplitPanel::Done, std::string> SplitPanel::apply(Document& doc, const Result&) const {
    // The panel keeps one side; a new panel is what the cut removes.
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line, .keep = Cut::Side::Left});
    const Panel& source = doc.get(panel);
    const Panel like{.name = numberedName(doc, source.name + " part"), .at = source.at};
    const PanelId part = doc.add(like);
    doc.add(part, Offcut{.of = cut});
    return Done{part};
}

std::expected<AddMirror::Done, std::string> AddMirror::apply(Document& doc, const Result&) const {
    return Done{doc.add(panel, Mirror{.across = across})};
}

} // namespace twintailor::session
