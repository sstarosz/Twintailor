#include "twintailor/session/LengthCommands.h"

#include <algorithm>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// Which end of an edge stays where it is when the edge is given a length: the
// end on a mirror of a symmetric panel (a fold), else neither, and both ends
// move.
SetLength::Keeping keepingFor(const Document& doc, PanelId panel, const EdgeRef& drawn, const Pattern& shape) {
    if (!shape.contains(drawn)) return SetLength::Keeping::Middle;
    const std::vector<OpId> mirrors = mirrorsOf(doc, panel);
    const auto onFold = [&](uint32_t corner) {
        return std::ranges::any_of(shape.axes, [&](const SymmetryAxis& axis) {
            return std::ranges::contains(mirrors, axis.mirror) && distanceToSegment(shape.vertices[corner].position, axis.start, axis.end) < 1e-6;
        });
    };
    const Edge& edge = shape.edge(drawn);
    if (onFold(edge.start)) return SetLength::Keeping::Start;
    if (onFold(edge.end)) return SetLength::Keeping::End;
    return SetLength::Keeping::Middle;
}

} // namespace

std::expected<GiveEdgeLength::Done, std::string> GiveEdgeLength::apply(Document& doc, const Result& before) const {
    static_cast<void>(doc.get(panel));  // it is there
    const Pattern& shape = before[panel];
    if (!shape.contains(edge)) return std::unexpected("there is no such edge");
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    return Done{doc.add(panel, SetLength{.edge = drawn, .length = Expr(shape.length(edge)), .keeping = keepingFor(doc, panel, drawn, shape)})};
}

std::expected<GiveLineLength::Done, std::string> GiveLineLength::apply(Document& doc, const Result& before) const {
    static_cast<void>(doc.get(panel));  // it is there
    const Pattern& shape = before[panel];
    if (!shape.contains(line)) return std::unexpected("there is no such line");
    const InternalLine& drawn = shape.line(line);
    return Done{doc.add(panel, SetLineLength{.line = line, .length = Expr(length(drawn.end - drawn.start))})};
}

std::expected<Nothing, std::string> RemoveEdgeLength::apply(Document& doc, const Result&) const {
    const std::vector<OpId> own = ownLengthsOf(doc, panel, drawnSide(doc, panel, edge).edge);
    if (own.empty()) return std::unexpected("this edge has no length of its own");
    for (const OpId op : own) doc.remove(op);
    // The command runs on a copy: refused here, nothing is taken away.
    if (!lengthSetBy(doc, evaluate(doc), panel, edge))
        return std::unexpected("the edge's corners were moved after the shape made it, so the shape's setting no longer gives it a length. "
                               "Keep the edge's own length, or change the corners.");
    return Nothing{};
}

std::expected<Nothing, std::string> LetParameterSetEdge::apply(Document& doc, const Result& before) const {
    const std::vector<PanelEdge> measured = doc.get(parameter).measures;
    if (measured.empty()) return std::unexpected("This parameter does not measure an edge.");
    if (measured.size() > 1)
        return std::unexpected("This parameter adds up several edges, so it cannot say which one to change. Measure one edge to let it set that edge.");
    const auto [panel, edge] = measured.front();
    if (!doc.contains(panel) || !before[panel].contains(edge)) return std::unexpected("The edge this parameter measures is not there.");
    std::optional<LengthSetting> setting = lengthSetBy(doc, before, panel, edge);
    if (!setting) {
        const std::expected<GiveEdgeLength::Done, std::string> given = GiveEdgeLength{panel, edge}.apply(doc, before);
        if (!given) return std::unexpected(given.error());
        setting = LengthSetting{given->layer, FieldId{0}};
    }
    const Expr was = fields(doc.get(setting->operation))[setting->field.index].value;
    doc.set(parameter, was);  // a formula of its own: it no longer measures
    doc.set(setting->operation, setting->field, Expr(parameter));
    return Nothing{};
}

std::expected<Nothing, std::string> SetKeeping::apply(Document& doc, const Result&) const {
    if (!doc.contains(layer)) return std::unexpected("there is no such layer");
    if (std::holds_alternative<SetLineLength>(doc.get(layer))) doc.set(OpRef<SetLineLength>(layer), &SetLineLength::keeping, keeping);
    else doc.set(OpRef<SetLength>(layer), &SetLength::keeping, keeping);
    return Nothing{};
}

} // namespace twintailor::session
