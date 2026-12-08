#include "twintailor/session/Locks.h"

#include <algorithm>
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

// The names of the parameters an operation's formulas are, "hem" or "hem and height", when each of its
// formulas is a parameter alone (NameLength): those are changed by typing a length on the table.
// Empty when one of them computes anything.
std::string namedLengths(const Document& doc, const OpData& operation) {
    std::vector<std::string> names;
    for (const Field& field : fields(operation)) {
        if (asNumber(field.value)) continue;
        const std::optional<Param> named = asParameter(field.value);
        if (!named || !doc.contains(*named)) return {};
        if (!std::ranges::contains(names, doc.get(*named).name)) names.push_back(doc.get(*named).name);
    }
    std::string said;
    for (std::size_t i = 0; i < names.size(); ++i) said += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return said;
}

// Why a corner that a formula places can't be dragged, and where it is changed.
std::string lockedBy(const Document& doc, const OpData& operation, std::string_view what) {
    if (const std::string named = namedLengths(doc, operation); !named.empty())
        return std::format("Locked: {} {}. Double-click a length on the table to change it.", what, named);
    return std::format("Locked: {} a formula. Change the formula in its layer.", what);
}

// Whether a formula's adjustment of `corner` is among the layers that shape `panel`: its own that are
// on, up to `until`, and those of the panel it is an instance of, or was cut from (up to the cut).
bool adjustedByAFormula(const Document& doc, PanelId panel, const CornerRef& corner, std::optional<OpId> until = std::nullopt, int depth = 0) {
    if (depth > 16) return false;  // panels made from each other in a loop
    for (const OpId op : doc.operations(panel)) {
        if (op == until) break;
        if (!doc.enabled(op)) continue;
        const OpData& data = doc.get(op);
        if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&data); adjust && adjust->corner == corner && usesAFormula(data)) return true;
        if (const Instance* instance = std::get_if<Instance>(&data); instance && doc.contains(instance->source))
            if (adjustedByAFormula(doc, instance->source, corner, std::nullopt, depth + 1)) return true;
        if (const Offcut* offcut = std::get_if<Offcut>(&data); offcut && doc.contains(offcut->of.id))
            if (adjustedByAFormula(doc, doc.panelOf(offcut->of.id), corner, offcut->of.id, depth + 1)) return true;
    }
    return false;
}

} // namespace

std::string cornerLock(const Document& doc, const Result& shapes, PanelId panel, const CornerRef& corner) {
    const CornerRef drawn = drawnSide(doc, panel, corner).corner;
    // The operation that made the corner decides where it is.
    if (doc.contains(drawn.op) && usesAFormula(doc.get(drawn.op))) return lockedBy(doc, doc.get(drawn.op), "this corner's position comes from");
    // So does a length that a formula gives to an edge it ends, if that is the length in force: a
    // later length of the same edge, or a corner moved after it, leaves the formula with nothing to hold.
    const Pattern& shape = shapes[panel];
    for (const OpId op : doc.operations(panel)) {
        const SetLength* set = std::get_if<SetLength>(&doc.get(op));
        if (!set || !doc.enabled(op) || !usesAFormula(doc.get(op)) || !shape.contains(set->edge)) continue;
        const std::optional<LengthSetting> inForce = lengthSetBy(doc, shapes, panel, set->edge);
        if (!inForce || !(inForce->operation == op)) continue;
        const Edge& edge = shape.edge(set->edge);
        if (shape.vertices[edge.start].name == drawn || shape.vertices[edge.end].name == drawn)
            return lockedBy(doc, doc.get(op), "this corner is an end of an edge whose length comes from");
    }
    // And a distance that a formula gives to a line it is an end of.
    for (const OpId op : doc.operations(panel)) {
        const SetLineLength* set = std::get_if<SetLineLength>(&doc.get(op));
        if (!set || !doc.enabled(op) || !usesAFormula(doc.get(op)) || !shape.contains(set->line)) continue;
        const InternalLine& line = shape.line(set->line);
        for (const std::optional<CornerRef>& end : {line.startCorner, line.endCorner})
            if (const InnerPoint* point = end ? findBy(shape.points, *end, &InnerPoint::name) : nullptr; point && point->anchor == drawn)
                return lockedBy(doc, doc.get(op), "this corner is an end of a line whose length comes from");
    }
    // So does an adjustment already made to it.
    if (adjustedByAFormula(doc, panel, drawn)) return "Locked: this corner is moved by a formula. Change the formula in its layer.";
    return {};
}

std::string handleLock(const Document& doc, PanelId panel, const EdgeRef& edge, bool endHandle) {
    // On the mirrored side of a symmetric panel, the handle stands for the
    // opposite handle of the original edge.
    const DrawnEdge drawn = drawnSide(doc, panel, edge);
    const bool drawnEnd = drawn.reversed() ? !endHandle : endHandle;
    const std::optional<OpRef<Bezier>> curve = curveOf(doc, panel, drawn.edge);
    if (!curve) return "This curve is shaped in another panel, or by a mirror that is not applied last. Change it there.";
    const Offset& handle = drawnEnd ? doc.get(*curve).endHandle : doc.get(*curve).startHandle;
    if (!asNumber(handle.x) || !asNumber(handle.y))
        return "Locked: this handle comes from a formula. Change the formula in its layer.";
    return {};
}

} // namespace twintailor::session
