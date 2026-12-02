#include "twintailor/session/Lengths.h"

#include <algorithm>
#include <cmath>

#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// The formula that sets an edge's length, as text; empty when the length was
// typed in as a number, or when a later operation (a cut) has changed it.
std::string formulaSetting(const EdgeRef& edge, const Document& doc, const Result& shapes, PanelId panel) {
    const std::optional<LengthSetting> setting = lengthSetBy(doc, shapes, panel, edge);
    if (!setting) return {};
    const Expr formula = fields(doc.get(setting->operation))[setting->field.index].value;
    return asNumber(formula) ? std::string{} : formatExpr(formula, doc);
}

} // namespace

std::optional<LengthSetting> lengthSetBy(const Document& doc, const Result& shapes, PanelId panel, const EdgeRef& edge) {
    if (!doc.contains(panel)) return std::nullopt;
    const Pattern& shape = shapes[panel];
    if (!shape.contains(edge)) return std::nullopt;
    const double length = shape.length(edge);
    const auto gives = [&](const Expr& value) {
        const std::optional<double> number = valueOf(value, shapes);
        return number && std::abs(*number - length) <= 1e-6;
    };

    // A SetLength is made for the drawn edge; on a symmetric panel the mirrored side has the same length.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    std::optional<OpId> last;
    for (const OpId op : doc.operations(panel))
        if (doc.enabled(op))
            if (const SetLength* set = std::get_if<SetLength>(&doc.get(op)); set && set->edge == drawn) last = op;
    if (last && gives(std::get<SetLength>(doc.get(*last)).length)) return LengthSetting{*last, FieldId{0}};

    if (!doc.contains(edge.op)) return std::nullopt;
    const OpData& operation = doc.get(edge.op);
    for (const Dimension& dimension : dimensions(operation, edge.op)) {
        if (dimension.edge.role != edge.role) continue;  // mirrored copies share the role
        if (gives(fields(operation)[dimension.field.index].value)) return LengthSetting{edge.op, dimension.field};
    }
    return std::nullopt;
}

std::optional<LengthSetting> lineLengthSetBy(const Document& doc, const Result& shapes, PanelId panel, const LineRef& line) {
    if (!doc.contains(panel) || !shapes[panel].contains(line)) return std::nullopt;
    const InternalLine& drawn = shapes[panel].line(line);
    const double length = twintailor::length(drawn.end - drawn.start);
    std::optional<OpId> last;
    for (const OpId op : doc.operations(panel))
        if (doc.enabled(op))
            if (const SetLineLength* set = std::get_if<SetLineLength>(&doc.get(op)); set && set->line == line) last = op;
    if (!last) return std::nullopt;
    const std::optional<double> number = valueOf(std::get<SetLineLength>(doc.get(*last)).length, shapes);
    if (!number || std::abs(*number - length) > 1e-6) return std::nullopt;
    return LengthSetting{*last, FieldId{0}};
}

std::vector<OpId> ownLengthsOf(const Document& doc, PanelId panel, const EdgeRef& drawn) {
    std::vector<OpId> own;
    for (const OpId op : doc.operations(panel))
        if (const SetLength* set = std::get_if<SetLength>(&doc.get(op)); set && set->edge == drawn && doc.enabled(op)) own.push_back(op);
    return own;
}

std::vector<EdgeLength> lengthsOf(const Document& doc, const Result& shapes, PanelId panel) {
    std::vector<EdgeLength> lengths;
    if (!doc.contains(panel)) return lengths;
    const Pattern& pattern = shapes[panel];
    // Only the parameters that measure edges can read one: found once, not for each edge.
    std::vector<const Parameter*> readers;
    for (const Param parameter : doc.parameters())
        if (!doc.get(parameter).measures.empty()) readers.push_back(&doc.get(parameter));
    for (const Edge& edge : pattern.edges) {
        if (edge.seam) continue;
        const double length = pattern.length(edge.name);
        EdgeLength found{edge.name, length, formulaSetting(edge.name, doc, shapes, panel), {}};
        for (const Parameter* reader : readers)
            if (std::ranges::contains(reader->measures, PanelEdge{panel, edge.name})) found.readBy.push_back(reader->name);
        lengths.push_back(std::move(found));
    }
    return lengths;
}

std::vector<LineLength> lineLengthsOf(const Document& doc, const Result& shapes, PanelId panel) {
    std::vector<LineLength> lengths;
    if (!doc.contains(panel)) return lengths;
    for (const InternalLine& line : shapes[panel].lines) {
        if (!line.startCorner) continue;
        std::string formula;
        if (const std::optional<LengthSetting> setting = lineLengthSetBy(doc, shapes, panel, line.name)) {
            const Expr set = fields(doc.get(setting->operation))[setting->field.index].value;
            if (!asNumber(set)) formula = formatExpr(set, doc);
        }
        lengths.push_back({line.name, length(line.end - line.start), formula});
    }
    return lengths;
}

} // namespace twintailor::session
