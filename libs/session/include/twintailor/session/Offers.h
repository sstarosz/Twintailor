#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"

namespace twintailor {
class Document;
}  // namespace twintailor

namespace twintailor::session {

enum class Offer : uint8_t {
    Rectangle,
    Circle,
    RingSector,
    Instance,  // shapes: for an empty panel
    Curve,
    FreeCurve,
    Line,
    AngledLine,
    Cut,
    Mirror,
    AdjustPoint,
    AddPoint,
    Scale,
    SetLength,
    Pleats,
    Crease,
    Dart,  // changes to a shape
};

struct Offered {
    Offer offer;
    const char* name;
    const char* hint;
    bool starting;  // makes the outline, so it is offered for an empty panel only
};

// What the list offers for this panel now: shapes when it has no operation yet, else changes.
std::vector<Offered> offersFor(const Document& doc,
                               PanelId panel);

struct Added {
    OpId operation;
    std::optional<ReferenceId> toChoose;  // an edge, corner or line it needs and has not got yet
};
}  // namespace twintailor::session
