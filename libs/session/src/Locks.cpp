#include "twintailor/session/Locks.h"

#include <algorithm>

#include "twintailor/core/Fields.h"
#include "Corners.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

bool usesAFormula(const OpData& operation) {
    return std::ranges::any_of(fields(operation), [](const Field& field) { return !asNumber(field.value); });
}

} // namespace

std::string cornerLock(const Document& doc, const Result& shapes, PanelId panel, const CornerRef& corner) {
    const CornerRef drawn = drawnSide(doc, panel, corner).corner;
    // The operation that made the corner decides where it is.
    if (doc.contains(drawn.op) && usesAFormula(doc.get(drawn.op)))
        return "Locked: this corner's position comes from a formula. Change the formula in its layer.";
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
            return "Locked: this corner is an end of an edge whose length comes from a formula. Change the formula in its layer.";
    }
    // So does any adjustment already made to it.
    for (const PanelId anyPanel : doc.panels())
        for (const OpId op : doc.operations(anyPanel))
            if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&doc.get(op)))
                if (adjust->corner == drawn && usesAFormula(doc.get(op)))
                    return "Locked: this corner is moved by a formula. Change the formula in its layer.";
    return {};
}

std::optional<OpRef<Bezier>> curveOf(const Document& doc, PanelId panel, const EdgeRef& edge) {
    std::optional<OpRef<Bezier>> found;
    for (const OpId op : doc.operations(panel))
        if (const Bezier* bezier = std::get_if<Bezier>(&doc.get(op)))
            if (bezier->edge == edge && doc.enabled(op)) found = OpRef<Bezier>(op);  // the last one wins, as it does when evaluated
    return found;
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
