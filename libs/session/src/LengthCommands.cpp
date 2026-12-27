#include "twintailor/session/LengthCommands.h"

#include <algorithm>
#include <format>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Pattern.h"
#include "LengthSettings.h"
#include "Names.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// What the field that sets a length holds: a number, or a formula.
Expr heldIn(const Document& doc,
            const LengthSetting& setting) {
    return fields(doc.get(setting.operation))[setting.field.index].value;
}

// Which end of an edge stays where it is when the edge is given a length: the
// end on a mirror of a symmetric panel (a fold), else neither, and both ends
// move.
SetLength::Keeping keepingFor(const Document& doc,
                              PanelId panel,
                              const EdgeRef& drawn,
                              const Pattern& shape) {
    if (!shape.contains(drawn)) {
        return SetLength::Keeping::Middle;
    }
    const std::vector<OpId> mirrors = mirrorsOf(doc, panel);
    const auto onFold = [&](uint32_t corner) {
        return std::ranges::any_of(shape.axes, [&](const SymmetryAxis& axis) {
            return std::ranges::contains(mirrors, axis.mirror) &&
                   distanceToSegment(shape.vertices[corner].position, axis.start, axis.end) < 1e-6;
        });
    };
    const Edge& edge = shape.edge(drawn);
    if (onFold(edge.start)) {
        return SetLength::Keeping::Start;
    }
    if (onFold(edge.end)) {
        return SetLength::Keeping::End;
    }
    return SetLength::Keeping::Middle;
}

// Whether the setting gives other edges their length too (a rectangle's width: its top and its bottom). An
// edge's mirror image on a symmetric panel is the same edge.
bool setsOtherEdges(const Document& doc,
                    const Result& shapes,
                    PanelId panel,
                    const EdgeRef& edge,
                    const LengthSetting& setting) {
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    return std::ranges::any_of(shapes[panel].edges, [&](const Edge& other) {
        if (drawnSide(doc, panel, other.name).edge == drawn) {
            return false;
        }
        const std::optional<LengthSetting> by = lengthSetBy(doc, shapes, panel, other.name);
        return by && by->operation == setting.operation && by->field == setting.field;
    });
}

}  // namespace

std::expected<GiveEdgeLength::Done, std::string> GiveEdgeLength::apply(Document& doc,
                                                                       const Result& before) const {
    static_cast<void>(doc.get(panel));  // it is there
    const Pattern& shape = before[panel];
    if (!shape.contains(edge)) {
        return std::unexpected("there is no such edge");
    }
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    return Done{
        doc.add(panel, SetLength{.edge = drawn, .length = Expr(shape.length(edge)), .keeping = keepingFor(doc, panel, drawn, shape)})};
}

std::expected<GiveLineLength::Done, std::string> GiveLineLength::apply(Document& doc,
                                                                       const Result& before) const {
    static_cast<void>(doc.get(panel));  // it is there
    const Pattern& shape = before[panel];
    if (!shape.contains(line)) {
        return std::unexpected("there is no such line");
    }
    const InternalLine& drawn = shape.line(line);
    return Done{doc.add(panel, SetLineLength{.line = line, .length = Expr(length(drawn.end - drawn.start))})};
}

std::expected<Nothing, std::string> RemoveEdgeLength::apply(Document& doc,
                                                            const Result&) const {
    const std::vector<OpId> own = ownLengthsOf(doc, panel, drawnSide(doc, panel, edge).edge);
    if (own.empty()) {
        return std::unexpected("this edge has no length of its own");
    }
    for (const OpId op : own) {
        doc.remove(op);
    }
    // The command runs on a copy: refused here, nothing is taken away.
    if (!lengthSetBy(doc, evaluate(doc), panel, edge)) {
        return std::unexpected("the edge's corners were moved after the shape made it, so the shape's setting no longer gives it a length. "
                               "Keep the edge's own length, or change the corners.");
    }
    return Nothing{};
}

std::expected<NameEdgeLength::Done, std::string> NameEdgeLength::apply(Document& doc,
                                                                       const Result& before) const {
    if (!doc.contains(panel) || !before[panel].contains(edge)) {
        return std::unexpected("This edge is not there.");
    }
    const std::optional<LengthSetting> found = lengthSetBy(doc, before, panel, edge);
    // What set the edge, a number or a formula, goes to the parameter, so that nothing is lost.
    std::optional<Expr> held;
    if (found) {
        held = heldIn(doc, *found);
        if (const std::optional<Param> named = asParameter(*held)) {
            return std::unexpected(std::format("This edge's length is {0} already. Double-click it to change {0}.", doc.get(*named).name));
        }
    }
    // Only this edge is named: one that nothing sets, or whose setting sets other edges too, is given a length of its own.
    LengthSetting setting{};
    if (found && !setsOtherEdges(doc, before, panel, edge, *found)) {
        setting = *found;
    } else {
        const std::expected<GiveEdgeLength::Done, std::string> given = GiveEdgeLength{panel, edge}.apply(doc, before);
        if (!given) {
            return std::unexpected(given.error());
        }
        setting = LengthSetting{given->layer, FieldId{0}};
    }
    const std::string name =
        firstFreeNumbered("length", 1, [&](const std::string& free) { return !nameProblem(doc, free, "parameter").empty(); });
    const Param parameter = doc.add(Parameter{.name = name, .value = held ? *held : heldIn(doc, setting), .unit = Unit::Length});
    doc.set(setting.operation, setting.field, Expr(parameter));
    return Done{parameter};
}

std::expected<Nothing, std::string> SetKeeping::apply(Document& doc,
                                                      const Result&) const {
    if (!doc.contains(layer)) {
        return std::unexpected("there is no such layer");
    }
    if (std::holds_alternative<SetLineLength>(doc.get(layer))) {
        doc.set(OpRef<SetLineLength>(layer), &SetLineLength::keeping, keeping);
    } else {
        doc.set(OpRef<SetLength>(layer), &SetLength::keeping, keeping);
    }
    return Nothing{};
}

}  // namespace twintailor::session
