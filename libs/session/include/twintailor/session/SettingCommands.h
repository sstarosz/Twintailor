#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Expr.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Units.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor {
struct Avatar;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// A formula field of an operation.
struct OperationField {
    OpId operation;
    FieldId field;
};

// The numbers of a panel's place on the table, and of its place in space
// (Arrangement).
enum class TableField : uint8_t { X, Y, Angle };
enum class SpaceField : uint8_t { X, Y, Z, Turn, Tilt, Roll, Wrap };
struct PanelField {
    PanelId panel;
    std::variant<TableField, SpaceField> field;
};

// A parameter's value, a field of an operation, or a number of a panel's place,
// set to a number or a formula. A place keeps plain numbers: a formula for it is
// worked out once. Setting a number in space gives the panel a place there.
struct SetField {
    static constexpr std::string_view logName = "SetField";

    std::variant<Param, OperationField, PanelField> field;
    Expr value;
    Grows grows = Grows::AwayFromSeams;  // how the panels it reshapes grow
    // A number pulled in a field: past a limit that the field of an operation takes, it is that limit.
    bool pulled = false;

    ChangeRules rules() const {
        if (std::holds_alternative<PanelField>(field)) {
            return {.touches = Touches::PlacementOnly};
        }
        return {.grows = grows};
    }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A name of spaces only is refused.
struct RenamePanel {
    static constexpr std::string_view logName = "RenamePanel";

    PanelId panel;
    std::string name;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// Whether a panel is only a base for instances, not a piece cut from cloth.
struct SetConstruction {
    static constexpr std::string_view logName = "SetConstruction";

    PanelId panel;
    bool construction{};

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// How fine the panels' cloth is meshed: a plain number from finestParticleDistance
// to coarsestParticleDistance, in cm.
struct SetParticleDistance {
    static constexpr std::string_view logName = "SetParticleDistance";

    std::vector<PanelId> panels;
    Expr distance;

    static constexpr ChangeRules rules() { return {.touches = Touches::MeshOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// Which cloth the panels are worn over (Panel::wearOrder): a whole number from 0,
// next to the body, to outermostWearOrder. A garment's panels are given one
// together: a jacket's over a shirt's.
struct SetWearOrder {
    static constexpr std::string_view logName = "SetWearOrder";

    std::vector<PanelId> panels;
    Expr order;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

struct SetSimulationMode {
    static constexpr std::string_view logName = "SetSimulationMode";

    std::vector<PanelId> panels;
    SimulationMode simulationMode = SimulationMode::Active;

    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A fabric, its name numbered if it is taken. No panel is cut from it yet.
struct AddFabric {
    static constexpr std::string_view logName = "AddFabric";

    Fabric fabric;

    struct Done {
        FabricId fabric;
    };
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A name of spaces only is refused.
struct RenameFabric {
    static constexpr std::string_view logName = "RenameFabric";

    FabricId fabric;
    std::string name;

    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// The only fabric is refused.
struct RemoveFabric {
    static constexpr std::string_view logName = "RemoveFabric";

    FabricId fabric;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// What the panels are cut from; none: what they follow is cut from (Panel::fabric).
struct SetPanelFabric {
    static constexpr std::string_view logName = "SetPanelFabric";

    std::vector<PanelId> panels;
    std::optional<FabricId> fabric;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// The way the warp runs in the panels (Panel::grain), in degrees from -180 to 180. A panel that follows another
// of them, or was split from it, takes it from that one, mirrored where it is.
struct SetGrain {
    static constexpr std::string_view logName = "SetGrain";

    std::vector<PanelId> panels;
    double degrees = 0.0;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

struct ColourFabric {
    static constexpr std::string_view logName = "ColourFabric";

    FabricId fabric;
    FabricColour front;
    std::optional<FabricColour> back;

    // The outlines stay, so the cloth is not made again.
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// One of fabricNumbers, within its limits. The cloth carries on with it, its drape kept.
struct SetFabricNumber {
    static constexpr std::string_view logName = "SetFabricNumber";

    FabricId fabric;
    FabricNumber::Of number = &Fabric::thickness;
    double value = 0.0;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A new parameter. With no name it gets the first free of "p1", "p2" ...; a
// name must be one that formulas can use and that no other parameter has. A
// copy of one has its formula and its kind, and its name with "_copy",
// numbered if that is taken; what else is asked for is not looked at.
struct AddParameter {
    static constexpr std::string_view logName = "AddParameter";

    std::string name{};
    Expr value = 10_cm;
    Unit unit = Unit::Length;
    std::optional<Param> copyOf{};

    struct Done {
        Param parameter;
    };
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A parameter renamed, by the rules of AddParameter; formulas follow it.
struct RenameParameter {
    static constexpr std::string_view logName = "RenameParameter";

    Param parameter;
    std::string name;

    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A parameter removed. What used it shows a problem.
struct RemoveParameter {
    static constexpr std::string_view logName = "RemoveParameter";

    Param parameter;

    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

struct HideBody {
    static constexpr std::string_view logName = "HideBody";
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

struct ShowBody {
    static constexpr std::string_view logName = "ShowBody";
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

struct SetGround {
    static constexpr std::string_view logName = "SetGround";

    Ground ground;

    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// The body the pattern is for (Document::setAvatar); none takes it off. The
// measurements are measured again on a body with the same triangles; on another
// they keep their length and are to be placed again.
struct SetAvatar {
    static constexpr std::string_view logName = "SetAvatar";

    std::shared_ptr<const Avatar> avatar;

    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow, .touches = Touches::Measurements}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

}  // namespace twintailor::session
