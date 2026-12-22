#pragma once
// Document in, geometry out. Recomputes everything on every call:
// no cache, no dirty flags, no threads.
//
//   Result shapes = evaluate(doc);
//   shapes[skirt].length(skirtRect.top());   // a panel's outline
//   shapes[waist];                           // a parameter's value

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Pattern.h"

namespace twintailor {

class Document;
class Expr;
struct SeamStretch;

// Something that could not be computed, and where: a parameter (bad or
// circular formula) or an operation.
struct Error {
    std::variant<Param, OpId> where;
    std::string message;
};

struct ParameterValue {
    Param parameter;
    double value = 0.0;
};

// A measurement's length as the formulas saw it. `used` says that a formula
// reached it, so that a change to a measurement nothing uses leaves the outlines
// as they are.
struct MeasurementValue {
    MeasurementId measurement;
    double length = 0.0;  // cm
    bool used = false;
};

struct PanelResult {
    PanelId panel;
    Pattern pattern;  // result of the last operation that succeeded
};

// A piece of one edge that a seam sews: walked from `from` to `to`, fractions
// of the edge by length (0 at its start, 1 at its end), backwards when `from`
// is the greater.
struct SewnPart {
    PanelEdge edge;
    double from = 0.0;
    double to = 1.0;
    double length = 0.0;  // cm
    std::size_t stretch = 0;  // which of its side's stretches it is a piece of, counted from 0
    bool backwards() const { return to < from; }
    friend bool operator==(const SewnPart&, const SewnPart&) = default;
};

// A seam as it stands now: each side's stretches as the pieces of edges they
// pass, in the order they are walked. A seam is broken, not an error, when
// one of its edges no longer exists: the shapes are all still fine, and the
// seam comes back when the edge does.
struct SeamResult {
    SeamId seam;
    std::string problem{}; // empty when every edge exists
    double lengthA = 0.0;  // each side's length, all its parts together, when it is sewn
    double lengthB = 0.0;
    std::vector<SewnPart> partsA{};  // none while it is broken
    std::vector<SewnPart> partsB{};

    bool sewn() const { return problem.empty(); }
    // Whether its two sides differ in length by half a millimetre or more: one side is gathered onto the other.
    bool uneven() const { return sewn() && std::abs(lengthA - lengthB) >= 0.05; }
    // Whether a part of it is on the edge.
    bool sews(const PanelEdge& edge) const {
        const auto there = [&](const SewnPart& part) { return part.edge == edge; };
        return std::ranges::any_of(partsA, there) || std::ranges::any_of(partsB, there);
    }
};

struct Result {
    std::vector<ParameterValue> values;  // parameters that have a value
    std::vector<MeasurementValue> measurements;  // every measurement, in document order
    std::vector<PanelResult> panels;     // every panel, in document order
    std::vector<Error> errors;
    std::vector<SeamResult> seams;       // every seam, in document order
    // There was not enough memory to work it out: there are no outlines, only
    // the one error that says so.
    bool outOfMemory = false;

    bool ok() const { return errors.empty(); }
    bool failed(Param parameter) const;
    bool failed(OpId operation) const;

    double operator[](Param parameter) const;        // throws std::out_of_range if it has no value
    const Pattern& operator[](PanelId panel) const;  // throws std::out_of_range if unknown
    const SeamResult& operator[](SeamId seam) const;  // throws std::out_of_range if unknown
};

// Never throws: problems are reported in Result::errors, running out of memory
// in Result::outOfMemory too.
Result evaluate(const Document& doc);

// The pieces of edges a stretch passes on its panel's outline, in the order it
// walks them; pieces of no length are left out unless there is nothing else.
// An end on a piece of an edge that is gone moves to what is left of that edge,
// so a seam sews what is left of an edge a cut made shorter. Empty if nothing of
// an end's edge is on the outline. The Sew tool shows a stretch with it before
// there is a seam.
std::vector<SewnPart> partsOf(const Pattern& pattern, const SeamStretch& stretch);

// A panel's outline as it is just before one of its operations runs: what
// that operation gets to work on. A view uses it to offer the edges and
// corners the operation could refer to. Empty if the operation is unknown.
Pattern outlineBefore(const Document& doc, OpId operation);

// The whole document as it was after one operation: the operations below
// `last` in its panel count as switched off, except mirrors that are applied
// last. A view uses it to step back through how a panel was made.
Result evaluateUpTo(const Document& doc, OpId last);

// What a formula comes to, given a result's parameter values and measured
// lengths. Empty if it uses a parameter that has no value or a measurement that
// is gone, or divides by zero.
std::optional<double> valueOf(const Expr& expr, const Result& result);

// Replaces every formula in a panel's operations with the number it comes to
// now, so the panel no longer depends on any parameter. Returns how many
// fields were replaced. A formula that has no value (an error) is left alone.
std::size_t bake(Document& doc, PanelId panel);

} // namespace twintailor
