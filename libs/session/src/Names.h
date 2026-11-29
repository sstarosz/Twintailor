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

#include "twintailor/core/Document.h"

namespace twintailor::session {

// Whether the document has a panel of this name.
inline bool panelNamed(const Document& doc, std::string_view name) {
    return std::ranges::any_of(doc.panels(), [&](PanelId panel) { return doc.get(panel).name == name; });
}

// `base` with the first number from `first` on that gives a name that is not `taken`.
template <std::predicate<const std::string&> Taken>
std::string firstFreeNumbered(std::string_view base, int first, const Taken& taken) {
    for (int number = first;; ++number)
        if (std::string name = std::format("{}{}", base, number); !taken(name)) return name;
}

} // namespace twintailor::session
