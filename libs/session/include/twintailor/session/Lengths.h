#pragma once
// The lengths of a panel's edges, as the table labels them: the number, and
// the formula that sets it when one does (shown in the formula colour). A
// length typed as a plain number, or changed by a later operation (a cut),
// has no formula.
//
//   for (const session::EdgeLength& l : session::lengthsOf(doc, shapes, panel))
//       label(l.edge, l.length, l.formula);

#include <string>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::session {

struct EdgeLength {
    EdgeRef edge;
    double length = 0.0;  // cm
    std::string formula;  // empty: not set by a formula
    std::vector<std::string> readBy;  // the parameters that measure this edge, by name
    friend bool operator==(const EdgeLength&, const EdgeLength&) = default;
};

// Every edge of the panel's outline, except a ring's closing slit, with the parameters that read it.
std::vector<EdgeLength> lengthsOf(const Document& doc, const Result& shapes, PanelId panel);

// The distance between the two ends of an internal line, with the formula that sets it, if one does.
struct LineLength {
    LineRef line;
    double length = 0.0;  // cm
    std::string formula;  // empty: not set by a formula
    friend bool operator==(const LineLength&, const LineLength&) = default;
};

// Every line of the panel that was drawn between two points (the Line tool's).
std::vector<LineLength> lineLengthsOf(const Document& doc, const Result& shapes, PanelId panel);

} // namespace twintailor::session
