#pragma once
// Private to the library: names for new panels and parameters that no other has.
//
//   const auto taken = [&](const std::string& name) { return panelNamed(doc, name); };
//   const std::string name = firstFreeNumbered("panel", 1, taken);  // "panel1", else "panel2" ...

#include <algorithm>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Text.h"

namespace twintailor::session {

// Whether the document has a panel of this name.
inline bool panelNamed(const Document& doc, std::string_view name) {
    return std::ranges::any_of(doc.panels(), [&](PanelId panel) { return doc.get(panel).name == name; });
}

// Why `name` can't be the name of a parameter or of a measurement, which formulas
// both use by name; empty if it can. `self` is the one being renamed, if any.
inline std::string nameProblem(const Document& doc, const std::string& name, std::string_view what,
                               std::variant<std::monostate, Param, MeasurementId> self = {}) {
    if (!canBeTypedInFormulas(name))
        return std::format("'{}' can't be a {} name. Use letters, digits and underscores, starting with a letter; "
                           "not pi, min, max, abs, clamp, cm, mm or deg.", name, what);
    for (const Param other : doc.parameters()) {
        const Param* me = std::get_if<Param>(&self);
        if (!(me && *me == other) && doc.get(other).name == name)
            return std::format("There is already a parameter named '{}'. Choose another name.", name);
    }
    for (const MeasurementId other : doc.measurements()) {
        const MeasurementId* me = std::get_if<MeasurementId>(&self);
        if (!(me && *me == other) && doc.get(other).name == name)
            return std::format("There is already a measurement named '{}'. Choose another name.", name);
    }
    return {};
}

// `base` with the first number from `first` on that gives a name that is not `taken`.
template <std::predicate<const std::string&> Taken>
std::string firstFreeNumbered(std::string_view base, int first, const Taken& taken) {
    for (int number = first;; ++number)
        if (std::string name = std::format("{}{}", base, number); !taken(name)) return name;
}

} // namespace twintailor::session
