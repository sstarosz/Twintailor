#pragma once
// Ids are unique in a document and never reused.

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

namespace twintailor {

struct Param {
    uint32_t value = 0;
    friend bool operator==(Param,
                           Param) = default;
};

struct PanelId {
    uint32_t value = 0;
    friend bool operator==(PanelId,
                           PanelId) = default;
};

struct OpId {
    uint32_t value = 0;
    friend bool operator==(OpId,
                           OpId) = default;
};

struct SeamId {
    uint32_t value = 0;
    friend bool operator==(SeamId,
                           SeamId) = default;
};

struct MeasurementId {
    uint32_t value = 0;
    friend bool operator==(MeasurementId,
                           MeasurementId) = default;
};

// 0 is the fabric a new document has; the others count with the rest.
struct FabricId {
    uint32_t value = 0;
    friend bool operator==(FabricId,
                           FabricId) = default;
};

// A named edge or corner: the operation that created it plus that
// operation's own role enum (Rect::Edge::Top, ...), stored as a number.
// Later operations and queries refer to these, never to indices or strings.
//
// `via` is empty for the original. A mirror adds its own id, so the mirrored
// copy of rect.top() is a different name: mirror.image(rect.top()).
struct EdgeRef {
    OpId op;
    uint16_t role = 0;
    std::vector<OpId> via{};
    friend bool operator==(const EdgeRef&,
                           const EdgeRef&) = default;
};

struct CornerRef {
    OpId op;
    uint16_t role = 0;
    std::vector<OpId> via{};
    friend bool operator==(const CornerRef&,
                           const CornerRef&) = default;
};

// The edge, or corner, an operation makes in a role of its Edge or Corner enum.
template <class Role>
EdgeRef edgeOf(OpId op,
               Role role) {
    return {op, std::to_underlying(role)};
}
template <class Role>
CornerRef cornerOf(OpId op,
                   Role role) {
    return {op, std::to_underlying(role)};
}

// What a name is called once its edge or corner has passed through `op`: the
// image a mirror makes of it, or the further piece a cut or an added point does.
template <class Name>
Name passedThrough(Name name,
                   OpId op) {
    name.via.push_back(op);
    return name;
}

// A named line inside a panel: the one a Line operation draws, or, of a Pleats
// operation that makes many, its fold number `fold` (Pleats::Names counts them).
struct LineRef {
    OpId op;
    uint16_t fold = 0;
    friend bool operator==(LineRef,
                           LineRef) = default;
};

// An OpId that remembers its operation type. It inherits the operation's
// Names, so an OpRef<Rect> has .top(), .left(), .topLeft() ... and nothing
// a rectangle doesn't have.
template <class T>
struct OpRef : T::Names {
    OpRef() = default;
    explicit OpRef(OpId i) { this->id = i; }
    operator OpId() const { return this->id; }
};

// ---- The slots of an operation (Fields.h lists them) ----

// Which formula field of an operation: its position in fields().
struct FieldId {
    std::size_t index = 0;
    friend bool operator==(FieldId,
                           FieldId) = default;
};

// What an operation works on.
// An edge of a panel. The panel is named too, because an instance shows its
// source's edges under the same names.
struct PanelEdge {
    PanelId panel;
    EdgeRef edge;
    friend bool operator==(const PanelEdge&,
                           const PanelEdge&) = default;
};
// A line inside a panel, a pleat's fold too, with its panel, as an edge is named.
struct PanelLine {
    PanelId panel;
    LineRef line;
    friend bool operator==(const PanelLine&,
                           const PanelLine&) = default;
};

using Reference = std::variant<EdgeRef, CornerRef, LineRef, PanelId>;

// Whether something has been chosen for a reference: an operation added from a
// list has none until then. What was chosen may have been removed since.
constexpr bool isChosen(const Reference& reference) {
    return std::visit(
        [](const auto& named) {
            if constexpr (requires { named.op; }) {
                return !(named.op == OpId{});
            } else {
                return !(named == PanelId{});
            }
        },
        reference);
}

// Which reference of an operation: its position in references().
struct ReferenceId {
    std::size_t index = 0;
    friend bool operator==(ReferenceId,
                           ReferenceId) = default;
};

}  // namespace twintailor
