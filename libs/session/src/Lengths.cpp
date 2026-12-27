#include "twintailor/session/Lengths.h"

#include <cmath>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Editor.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// Writes the formula that sets a length beside it, as text: none when the length was typed in as a number.
template <class Length>
void sayFormula(Length& found,
                const LengthSetting& setting,
                const Document& doc) {
    const Expr formula = fields(doc.get(setting.operation))[setting.field.index].value;
    if (!asNumber(formula)) {
        found.formula = formatExpr(formula, doc);
    }
    if (const std::optional<Param> named = asParameter(formula); named && doc.contains(*named)) {
        found.named = doc.get(*named).name;
    }
}

// The length of an edge. It has no formula when a later operation (a cut) has changed it.
EdgeLength lengthOf(const Edge& edge,
                    const Pattern& pattern,
                    const Document& doc,
                    const Result& shapes,
                    PanelId panel) {
    EdgeLength found{.edge = edge.name, .length = pattern.length(edge.name), .formula = {}};
    if (const std::optional<LengthSetting> setting = lengthSetBy(doc, shapes, panel, edge.name)) {
        sayFormula(found, *setting, doc);
    }
    return found;
}

}  // namespace

std::optional<LengthSetting> lengthSetBy(const Document& doc,
                                         const Result& shapes,
                                         PanelId panel,
                                         const EdgeRef& edge) {
    if (!doc.contains(panel)) {
        return std::nullopt;
    }
    const Pattern& shape = shapes[panel];
    if (!shape.contains(edge)) {
        return std::nullopt;
    }
    const double length = shape.length(edge);
    const auto gives = [&](const Expr& value) {
        const std::optional<double> number = valueOf(value, shapes);
        return number && std::abs(*number - length) <= 1e-6;
    };

    // A SetLength is made for the drawn edge; on a symmetric panel the mirrored side has the same length.
    const EdgeRef drawn = drawnSide(doc, panel, edge).edge;
    std::optional<OpId> last;
    for (const OpId op : doc.operations(panel)) {
        if (doc.enabled(op)) {
            if (const SetLength* set = std::get_if<SetLength>(&doc.get(op)); set && set->edge == drawn) {
                last = op;
            }
        }
    }
    if (last && gives(std::get<SetLength>(doc.get(*last)).length)) {
        return LengthSetting{*last, FieldId{0}};
    }

    if (!doc.contains(edge.op)) {
        return std::nullopt;
    }
    const OpData& operation = doc.get(edge.op);
    for (const Dimension& dimension : dimensions(operation, edge.op)) {
        if (dimension.edge.role != edge.role) {
            continue;  // mirrored copies share the role
        }
        if (gives(fields(operation)[dimension.field.index].value)) {
            return LengthSetting{edge.op, dimension.field};
        }
    }
    return std::nullopt;
}

std::optional<LengthSetting> lineLengthSetBy(const Document& doc,
                                             const Result& shapes,
                                             PanelId panel,
                                             const LineRef& line) {
    if (!doc.contains(panel) || !shapes[panel].contains(line)) {
        return std::nullopt;
    }
    const InternalLine& drawn = shapes[panel].line(line);
    const double length = twintailor::length(drawn.end - drawn.start);
    std::optional<OpId> last;
    for (const OpId op : doc.operations(panel)) {
        if (doc.enabled(op)) {
            if (const SetLineLength* set = std::get_if<SetLineLength>(&doc.get(op)); set && set->line == line) {
                last = op;
            }
        }
    }
    if (!last) {
        return std::nullopt;
    }
    const std::optional<double> number = valueOf(std::get<SetLineLength>(doc.get(*last)).length, shapes);
    if (!number || std::abs(*number - length) > 1e-6) {
        return std::nullopt;
    }
    return LengthSetting{*last, FieldId{0}};
}

std::vector<OpId> ownLengthsOf(const Document& doc,
                               PanelId panel,
                               const EdgeRef& drawn) {
    std::vector<OpId> own;
    for (const OpId op : doc.operations(panel)) {
        if (const SetLength* set = std::get_if<SetLength>(&doc.get(op)); set && set->edge == drawn && doc.enabled(op)) {
            own.push_back(op);
        }
    }
    return own;
}

std::vector<EdgeLength> lengthsOf(const Document& doc,
                                  const Result& shapes,
                                  PanelId panel) {
    std::vector<EdgeLength> lengths;
    if (!doc.contains(panel)) {
        return lengths;
    }
    const Pattern& pattern = shapes[panel];
    for (const Edge& edge : pattern.edges) {
        // A leg of a dart follows from the dart's width and depth, which are written by the dart.
        const bool legOfADart = doc.contains(edge.name.op) && std::holds_alternative<Dart>(doc.get(edge.name.op));
        if (!edge.seam && !legOfADart) {
            lengths.push_back(lengthOf(edge, pattern, doc, shapes, panel));
        }
    }
    return lengths;
}

std::vector<LineLength> lineLengthsOf(const Document& doc,
                                      const Result& shapes,
                                      PanelId panel) {
    std::vector<LineLength> lengths;
    if (!doc.contains(panel)) {
        return lengths;
    }
    for (const InternalLine& line : shapes[panel].lines) {
        if (!line.startCorner) {
            continue;
        }
        LineLength found{.line = line.name, .length = length(line.end - line.start), .formula = {}};
        if (const std::optional<LengthSetting> setting = lineLengthSetBy(doc, shapes, panel, line.name)) {
            sayFormula(found, *setting, doc);
        }
        lengths.push_back(std::move(found));
    }
    return lengths;
}

}  // namespace twintailor::session
