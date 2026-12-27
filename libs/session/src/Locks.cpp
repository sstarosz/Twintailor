#include "twintailor/session/Locks.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Operations.h"
#include "Drags.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

bool usesAFormula(const OpData& operation) {
    return std::ranges::any_of(fields(operation), [](const Field& field) { return !asNumber(field.value); });
}

// The instance a panel starts as, if it does.
const Instance* instanceOf(const Document& doc,
                           PanelId panel) {
    const std::vector<OpId> layers = doc.operations(panel);
    return layers.empty() ? nullptr : std::get_if<Instance>(&doc.get(layers.front()));
}

// Why a corner of an exact copy can't be dragged: its shape is its source's.
std::string exactCopyLock(const Document& doc,
                          const Instance& instance) {
    const std::string source = doc.contains(instance.source) ? doc.get(instance.source).name : std::string("its source");
    return std::format("Locked: this panel is an exact copy of {}. Change {}, or untick Exact copy in its Instance layer.", source, source);
}

// The names of the parameters an operation's formulas are, "hem" or "hem and height", when each of its
// formulas is a parameter alone (NameLength): those are changed by typing a length on the table.
// Empty when one of them computes anything.
std::string namedLengths(const Document& doc,
                         const OpData& operation) {
    std::vector<std::string> names;
    for (const Field& field : fields(operation)) {
        if (asNumber(field.value)) {
            continue;
        }
        const std::optional<Param> named = asParameter(field.value);
        if (!named || !doc.contains(*named)) {
            return {};
        }
        if (!std::ranges::contains(names, doc.get(*named).name)) {
            names.push_back(doc.get(*named).name);
        }
    }
    std::string said;
    for (std::size_t i = 0; i < names.size(); ++i) {
        said += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    }
    return said;
}

// Why a corner that a formula places can't be dragged, and where it is changed.
std::string lockedBy(const Document& doc,
                     const OpData& operation,
                     std::string_view what) {
    if (const std::string named = namedLengths(doc, operation); !named.empty()) {
        return std::format("Locked: {} {}. Double-click a length on the table to change it.", what, named);
    }
    return std::format("Locked: {} a formula. Change the formula in its layer.", what);
}

// Whether a formula's adjustment of `corner` is among the layers that shape `panel`: its own that are
// on, up to `until`, and those of the panel it was cut from (up to the cut). Those of the panel it is an
// instance of lock nothing: a drag adds a layer to the instance, and leaves the source's formulas be.
bool adjustedByAFormula(const Document& doc,
                        PanelId panel,
                        const CornerRef& corner,
                        std::optional<OpId> until = std::nullopt,
                        int depth = 0) {
    if (depth > 16) {
        return false;  // panels made from each other in a loop
    }
    for (const OpId op : doc.operations(panel)) {
        if (op == until) {
            break;
        }
        if (!doc.enabled(op)) {
            continue;
        }
        const OpData& data = doc.get(op);
        if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&data); adjust && adjust->corner == corner && usesAFormula(data)) {
            return true;
        }
        if (const Offcut* offcut = std::get_if<Offcut>(&data); offcut && doc.contains(offcut->of.id)) {
            if (adjustedByAFormula(doc, doc.panelOf(offcut->of.id), corner, offcut->of.id, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

// An edge whose length a formula gives, and the two corners that length places.
struct HeldEdge {
    OpId length;
    CornerRef start;
    CornerRef end;
};

// The edges of `panel` whose length a formula gives, if that is the length in force: a later length
// of the same edge, or a corner moved after it, leaves the formula with nothing to hold. A point put
// on the edge later leaves it in force: the edge of that name is shorter, and the formula still
// places the corners it moved. Those are asked of the outline as the length left it, which is worked
// out only for a length that the edge of its name does not have at the end.
std::vector<HeldEdge> edgesHeldByFormulas(const Document& doc,
                                          const Result& shapes,
                                          PanelId panel) {
    std::vector<HeldEdge> held;
    const Pattern& shape = shapes[panel];
    const std::vector<OpId>& layers = doc.operations(panel);
    for (std::size_t at = 0; at < layers.size(); ++at) {
        const OpId op = layers[at];
        const SetLength* set = std::get_if<SetLength>(&doc.get(op));
        if (!set || !doc.enabled(op) || !usesAFormula(doc.get(op))) {
            continue;
        }
        if (shape.contains(set->edge)) {
            if (const std::optional<LengthSetting> inForce = lengthSetBy(doc, shapes, panel, set->edge);
                inForce && inForce->operation == op) {
                const Edge& edge = shape.edge(set->edge);
                held.push_back({op, shape.vertices[edge.start].name, shape.vertices[edge.end].name});
                continue;
            }
        }
        const bool lastOfItsEdge =
            std::ranges::none_of(layers.begin() + static_cast<std::ptrdiff_t>(at) + 1, layers.end(), [&](OpId later) {
                const SetLength* other = std::get_if<SetLength>(&doc.get(later));
                return other && other->edge == set->edge && doc.enabled(later);
            });
        const std::optional<double> length = valueOf(set->length, shapes);
        if (!lastOfItsEdge || !length || at + 1 == layers.size()) {
            continue;
        }
        const Pattern left = outlineBefore(doc, layers[at + 1]);
        if (!left.contains(set->edge) || std::abs(left.length(set->edge) - *length) > 1e-6) {
            continue;
        }
        const Edge& edge = left.edge(set->edge);
        const Vertex& start = left.vertices[edge.start];
        const Vertex& end = left.vertices[edge.end];
        const auto stayed = [&](const Vertex& corner) {
            return shape.contains(corner.name) && twintailor::length(shape.position(corner.name) - corner.position) <= 1e-6;
        };
        if (stayed(start) && stayed(end)) {
            held.push_back({op, start.name, end.name});
        }
    }
    return held;
}

// Why the drawn corner `drawn` can't be dragged, with the edges that formulas hold already found.
std::string lockOf(const Document& doc,
                   const Result& shapes,
                   PanelId panel,
                   const CornerRef& drawn,
                   const std::vector<HeldEdge>& held);

}  // namespace

std::string cornerLock(const Document& doc,
                       const Result& shapes,
                       PanelId panel,
                       const CornerRef& corner) {
    return lockOf(doc, shapes, panel, drawnSide(doc, panel, corner).corner, edgesHeldByFormulas(doc, shapes, panel));
}

std::vector<std::string> cornerLocks(const Document& doc,
                                     const Result& shapes,
                                     PanelId panel) {
    const std::vector<HeldEdge> held = edgesHeldByFormulas(doc, shapes, panel);
    std::vector<std::string> locks;
    for (const Vertex& corner : shapes[panel].vertices) {
        locks.push_back(lockOf(doc, shapes, panel, drawnSide(doc, panel, corner.name).corner, held));
    }
    return locks;
}

namespace {

std::string lockOf(const Document& doc,
                   const Result& shapes,
                   PanelId panel,
                   const CornerRef& drawn,
                   const std::vector<HeldEdge>& held) {
    const Instance* instance = instanceOf(doc, panel);
    if (instance && instance->exact) {
        return exactCopyLock(doc, *instance);
    }
    // The operation that made the corner decides where it is, unless it shapes the source of an instance.
    const bool sourceMadeIt = instance != nullptr && doc.contains(drawn.op) && !(doc.panelOf(drawn.op) == panel);
    if (doc.contains(drawn.op) && !sourceMadeIt && usesAFormula(doc.get(drawn.op))) {
        return lockedBy(doc, doc.get(drawn.op), "this corner's position comes from");
    }
    // So does a length that a formula gives to an edge it ends, if that is the length in force.
    const Pattern& shape = shapes[panel];
    for (const HeldEdge& edge : held) {
        if (edge.start == drawn || edge.end == drawn) {
            return lockedBy(doc, doc.get(edge.length), "this corner is an end of an edge whose length comes from");
        }
    }
    // And a distance that a formula gives to a line it is an end of.
    for (const OpId op : doc.operations(panel)) {
        const SetLineLength* set = std::get_if<SetLineLength>(&doc.get(op));
        if (!set || !doc.enabled(op) || !usesAFormula(doc.get(op)) || !shape.contains(set->line)) {
            continue;
        }
        const InternalLine& line = shape.line(set->line);
        for (const std::optional<CornerRef>& end : {line.startCorner, line.endCorner}) {
            if (const InnerPoint* point = end ? findBy(shape.points, *end, &InnerPoint::name) : nullptr; point && point->anchor == drawn) {
                return lockedBy(doc, doc.get(op), "this corner is an end of a line whose length comes from");
            }
        }
    }
    // So does an adjustment already made to it.
    if (adjustedByAFormula(doc, panel, drawn)) {
        return "Locked: this corner is moved by a formula. Change the formula in its layer.";
    }
    return {};
}

}  // namespace

std::string handleLock(const Document& doc,
                       PanelId panel,
                       const EdgeRef& edge,
                       bool endHandle) {
    if (const Instance* instance = instanceOf(doc, panel); instance && instance->exact) {
        return exactCopyLock(doc, *instance);
    }
    // On the mirrored side of a symmetric panel, the handle stands for the
    // opposite handle of the original edge.
    const DrawnEdge drawn = drawnSide(doc, panel, edge);
    const bool drawnEnd = drawn.reversed() ? !endHandle : endHandle;
    const std::optional<OpRef<Bezier>> curve = curveOf(doc, panel, drawn.edge);
    if (!curve) {
        return "This curve is shaped in another panel, or by a mirror that is not applied last. Change it there.";
    }
    const Offset& handle = drawnEnd ? doc.get(*curve).endHandle : doc.get(*curve).startHandle;
    if (!asNumber(handle.x) || !asNumber(handle.y)) {
        return "Locked: this handle comes from a formula. Change the formula in its layer.";
    }
    return {};
}

std::optional<std::string> bulgeLock(const Document& doc,
                                     PanelId panel,
                                     const EdgeRef& edge) {
    // On the mirrored side of a symmetric panel, the circle stands for the original edge's.
    const std::optional<OpRef<Curve>> arc = arcOf(doc, panel, drawnSide(doc, panel, edge).edge);
    if (!arc) {
        return std::nullopt;
    }
    if (const Instance* instance = instanceOf(doc, panel); instance && instance->exact) {
        return exactCopyLock(doc, *instance);
    }
    if (!asNumber(doc.get(*arc).bulge)) {
        return "Locked: this edge's bulge comes from a formula. Change the formula in its layer.";
    }
    return std::string{};
}

}  // namespace twintailor::session
