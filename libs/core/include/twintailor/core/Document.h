#pragma once
// Verbs throw std::out_of_range when given a handle the document doesn't
// hold. They never compute geometry.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "twintailor/core/Expr.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Operations.h"
#include "twintailor/core/Units.h"

namespace twintailor {

struct Avatar;

// A named dimension. New properties (unit, description, limits, presets ...)
// are added here.
struct Parameter {
    std::string name;  // display label
    Expr value;
    Unit unit = Unit::Length;  // what it measures; most are lengths
};

// Where a panel is in space before it is simulated: around the body, ready
// to be sewn. Placement only; it does not affect the panel's shape.
struct Arrangement {
    bool placed = false;    // false: no place of its own yet; it stands in front of the body, where the 2D table has it.
                            // session::Editor gives every panel its place once, so in the window this is short-lived
    Vec3 at{};              // the centre of the panel in space, in cm; the floor is y = 0,
                            // y points up, and the body faces +z
    double turn = 0.0_deg;  // about the vertical axis
    double tilt = 0.0_deg;  // about the panel's own horizontal axis
    double roll = 0.0_deg;  // in the panel's own plane
    double wrap = 0.0_deg;  // how far the panel is bent around a vertical axis behind it; 0 is flat
    // The spot of the panel, in its own flat coordinates, that `at` places
    // and that it turns and bends about. None: the middle of its outline's box.
    // When the outline changes, session::Editor moves it with the panel's sewn
    // edges, so that a panel grows away from its seams (a skirt at the hem).
    std::optional<Vec2> anchor{};
    friend bool operator==(const Arrangement&,
                           const Arrangement&) = default;
};

// Frozen: it stands still, and other cloth rests on it and hangs from its seams. Deactivated: it stands still too, nothing
// touches it and its seams hold nothing.
enum class SimulationMode : std::uint8_t { Active, Frozen, Deactivated };

// A pattern piece. Its operations are added with Document::add(panel, op).
struct Panel {
    std::string name;           // display label
    bool construction = false;  // true: only a base for instances, not a piece to cut
    Vec2 at{};                  // where the panel's own origin sits on the table, in cm;
                                // placement only, it does not affect the shape
    double angle = 0.0;         // how far the panel is turned about its origin on the table, in degrees
                                // counter-clockwise; placement only, it does not affect the shape
    Arrangement arrangement{};  // where it is in space
    // Roughly how far apart this panel's cloth particles are, in cm; smaller
    // is finer and slower. None: the default, 2 cm. Where a seam joins panels
    // of different distances, the finer one sets the seam's particles.
    std::optional<double> particleDistance{};
    // Which cloth it is worn over: 0 is worn next to the body, 1 over cloth of
    // 0 (a jacket over a shirt), and so on. A panel starts outside the cloth of
    // every lower wear order (sim::arranged); panels of one garment share one.
    int wearOrder = 0;
    SimulationMode simulationMode = SimulationMode::Active;
    // What it is cut from; none: what the panel it follows or was split from is cut from, else the document's
    // first fabric (Document::fabricOf).
    std::optional<FabricId> fabric{};
    // Degrees counter-clockwise from straight up in the flat panel: the way its fabric's warp runs. None: as in
    // the panel it follows (mirrored with it) or was split from, else straight up (Document::grainOf).
    std::optional<double> grain{};
};

// What a panel's wear order may be.
inline constexpr int outermostWearOrder = 9;

// What a panel's particle distance may be, in cm.
inline constexpr double defaultParticleDistance = 2.0;
inline constexpr double finestParticleDistance = 0.5;
inline constexpr double coarsestParticleDistance = 5.0;

struct FabricColour {
    uint8_t red = 209, green = 212, blue = 219;
    friend bool operator==(FabricColour,
                           FabricColour) = default;
};

// A cloth panels are cut from.
struct Fabric {
    std::string name = "Cotton Poplin";
    double thickness = 0.1_cm;
    double weight = 200.0;  // g/m²
    // µN·m: how hard it is to bend (its bending rigidity) so that its warp threads curve, and so that its weft's do.
    double stiffnessWarp = 5.0, stiffnessWeft = 5.0;
    double friction = 0.35;  // against the body, the floor and other cloth: 0 slides freely
    // How much longer it gets, in %, pulled along its warp, along its weft, and on the bias between them (which
    // shears it): with 100 gf for each cm of width along the threads and 5 gf on the bias, as the FAST
    // laboratory tests do (E100 and EB5). 0: not at all.
    double stretchWarp = 1.0, stretchWeft = 2.0, stretchBias = 1.2;
    // How much of what bends it is lost to the friction of its threads, in %, swinging once a second (its loss
    // factor there). 0: it swings until the air stops it.
    double damping = 30.0;
    FabricColour front{};
    std::optional<FabricColour> back{};  // none: a darker shade of the front
    friend bool operator==(const Fabric&,
                           const Fabric&) = default;
};

// A number of a fabric's physics: its unit, and what it may be.
struct FabricNumber {
    using Of = double Fabric::*;
    Of number;
    std::string_view name, unit;
    double least, most;
    // No for what is no number.
    constexpr bool allows(double value) const { return value >= least && value <= most; }
};
inline constexpr std::array<FabricNumber, 9> fabricNumbers{{
    {&Fabric::thickness, "thickness", "cm", 0.01, 1.0},
    {&Fabric::weight, "weight", "g/m²", 10.0, 2000.0},
    {&Fabric::stiffnessWarp, "stiffness along the warp", "µN·m", 0.01, 1000.0},
    {&Fabric::stiffnessWeft, "stiffness along the weft", "µN·m", 0.01, 1000.0},
    {&Fabric::friction, "friction", "", 0.0, 1.0},
    {&Fabric::stretchWarp, "stretch along the warp", "%", 0.0, 200.0},
    {&Fabric::stretchWeft, "stretch along the weft", "%", 0.0, 200.0},
    {&Fabric::stretchBias, "bias stretch", "%", 0.0, 50.0},
    {&Fabric::damping, "damping", "%", 0.0, 200.0},
}};

// A place on a panel's outline: an edge, and how far along it by length (0 at
// its start, 1 at its end). It moves with the edge when the panel changes.
struct OnEdge {
    EdgeRef edge;
    double at = 0.0;
    friend bool operator==(const OnEdge&,
                           const OnEdge&) = default;
};

// A stretch of one panel's outline, walked from `from` to `to`: the way the
// outline runs (counter-clockwise) when `forwards`, else against it. It may pass
// corners; a whole edge is from its start to its end.
struct SeamStretch {
    PanelId panel;
    OnEdge from;
    OnEdge to;
    bool forwards = true;

    // A whole edge, from its start to its end, or from its end to its start.
    static SeamStretch whole(const PanelEdge& edge,
                             bool forwards = true) {
        return forwards ? SeamStretch{edge.panel, {edge.edge, 0.0}, {edge.edge, 1.0}, true}
                        : SeamStretch{edge.panel, {edge.edge, 1.0}, {edge.edge, 0.0}, false};
    }
    // The same stretch walked the other way.
    SeamStretch turned() const { return {panel, to, from, !forwards}; }
    friend bool operator==(const SeamStretch&,
                           const SeamStretch&) = default;
};

// Stretches of outline sewn to stretches: each side is walked stretch after
// stretch, in the order of its list, and the start of one side meets the start
// of the other, the end meets the end. Where a stretch ends on one side, the
// other side has its place for it, by length. The two sides need not be the
// same length (the longer one is eased or gathered onto the shorter).
//
// The edges are named, so the seam follows them through every later change of
// shape. A seam follows its edge across a split too: a stretch over a whole edge
// (also one that points divide, from the start of its first part to the end of
// its last) sews the parts of it a split gave to another piece, unless a seam
// names them.
// Outlines run counter-clockwise, so two pieces laid side by side meet
// with their edges running opposite ways: `between` walks the second edge
// backwards.
//
// A seam that is off holds nothing: the cloth has no stitches of it. It is a
// seam all the same, which a panel grows away from and an instance gets.
struct Seam {
    std::vector<SeamStretch> a;  // at least one each
    std::vector<SeamStretch> b{};
    bool on = true;
    // Degrees the cloth is turned at the seam, as a Crease turns it at its line: 180 is one side folded flat
    // onto the other, 0 no fold. Positive turns the two sides towards their fronts, negative towards their backs;
    // sewn start to start, where the two fronts face opposite ways, towards the front and the back of side `a`.
    double fold = 0.0;
    // As a Crease's: degrees less the cloth is turned at the seam's lower end than `fold` says at its upper
    // end, never past 0 (a fold that opens towards a hem), and how firmly the fold is kept, from 0 to 1.
    double opens = 0.0;
    double hold = 1.0;

    // One whole edge to another, as two pieces laid side by side meet: the start
    // of `a` to the end of `b`.
    static Seam between(const PanelEdge& a,
                        const PanelEdge& b) {
        return Seam{.a = {SeamStretch::whole(a)}, .b = {SeamStretch::whole(b, false)}};
    }
    // The seam walked from its other end: both sides backwards, which sews the
    // same places together.
    Seam turned() const {
        Seam other = *this;
        for (std::vector<SeamStretch>* side : {&other.a, &other.b}) {
            std::ranges::reverse(*side);
            for (SeamStretch& stretch : *side) {
                stretch = stretch.turned();
            }
        }
        return other;
    }
    // Whether it sews the same places together as `other`: either side first,
    // walked either way. Whether they are on does not count.
    bool sewsAs(const Seam& other) const {
        const auto same = [](const Seam& x, const Seam& y) { return (x.a == y.a && x.b == y.b) || (x.a == y.b && x.b == y.a); };
        return same(*this, other) || same(turned(), other);
    }
    // Whether a stretch of it is on the panel.
    bool sews(PanelId panel) const {
        const auto there = [&](const SeamStretch& s) { return s.panel == panel; };
        return std::ranges::any_of(a, there) || std::ranges::any_of(b, there);
    }
    friend bool operator==(const Seam&,
                           const Seam&) = default;
};

// What Document::copy returns: the new panel, the panel it copies, plus where
// each original operation went. skirt[bandRect] is bandRect's copy inside skirt.
class PanelCopy {
public:
    PanelCopy(PanelId source,
              PanelId panel,
              std::vector<std::pair<OpId, OpId>> operations);

    PanelId source() const { return m_source; }
    PanelId panel() const { return m_panel; }
    operator PanelId() const { return m_panel; }

    OpId operator[](OpId original) const;  // throws std::out_of_range if not part of the copy
    template <OperationType T>
    OpRef<T> operator[](OpRef<T> original) const {
        return OpRef<T>((*this)[OpId(original)]);
    }

private:
    friend class Document;  // remaps a seam's edges into the copy, where an edge of another panel stays
    PanelId m_source;
    PanelId m_panel;
    std::vector<std::pair<OpId, OpId>> m_operations;  // original -> copy
};

// What Document::sewAsSource did: the seams it added, and how many of the source's seams it left out because
// the instance's edge is sewn to something else already.
struct SewnAsSource {
    std::vector<SeamId> added;
    std::size_t left = 0;
};

// The ground the cloth falls on.
struct Ground {
    bool on = true;
    double height = 0.0_cm;
    double leastClothDistance = 0.3_cm;  // not saved

    static constexpr double lowestHeight = -500.0_cm, highestHeight = 500.0_cm;
    // Where falling cloth stops. With the ground off that is far below, so that it does not fall for ever.
    double stopsAt() const { return on ? height : -1000.0_cm; }
    friend bool operator==(const Ground&,
                           const Ground&) = default;
};

class Document {
public:
    // ---- Parameters --------------------------------------------------------
    Param add(Parameter parameter);
    void set(Param parameter,
             Expr value);
    void rename(Param parameter,
                std::string name);
    void remove(Param parameter);

    // ---- Panels ------------------------------------------------------------
    PanelId add(Panel panel);
    // Duplicates a panel's operations into a new panel. Expressions are kept
    // as they are, so a field that refers to waist stays linked to waist.
    // References between the copied operations point into the copy.
    PanelCopy copy(PanelId source,
                   Panel description);
    void rename(PanelId panel,
                std::string name);
    // Moves the panel on the table.
    void place(PanelId panel,
               Vec2 at);
    // Turns the panel on the table, about its origin, to `degrees`.
    void turn(PanelId panel,
              double degrees);
    // Places the panel in space.
    void arrange(PanelId panel,
                 Arrangement arrangement);
    // Whether the panel is only a base for instances, not a piece to cut.
    void setConstruction(PanelId panel,
                         bool construction);
    // How fine the panel's cloth is meshed; none for the default.
    void setParticleDistance(PanelId panel,
                             std::optional<double> cm);
    // Which cloth the panel is worn over (Panel::wearOrder).
    void setWearOrder(PanelId panel,
                      int order);
    void setSimulationMode(PanelId panel,
                           SimulationMode simulationMode);
    // What the panel is cut from; none: see Panel::fabric.
    void setFabric(PanelId panel,
                   std::optional<FabricId> fabric);
    void setGrain(PanelId panel,
                  std::optional<double> grain);  // Panel::grain
    void remove(PanelId panel);

    // ---- Operations --------------------------------------------------------
    // Appends an operation to a panel.
    template <OperationType T>
    OpRef<T> add(PanelId panel,
                 T operation) {
        return OpRef<T>(append(panel, OpData(std::in_place_type<T>, std::move(operation))));
    }
    // Changes one field: doc.set(rect, &Rect::height, 60_cm);
    template <OperationType T, class Field>
    void set(OpRef<T> operation,
             Field T::* field,
             std::type_identity_t<Field> value) {
        std::get<T>(entry(operation).data).*field = std::move(value);
    }
    // The same without knowing the operation's type, for the window:
    // `field` comes from fields(doc.get(operation)).
    void set(OpId operation,
             FieldId field,
             Expr value);
    // `reference` comes from references(doc.get(operation)). Throws
    // std::invalid_argument if `value` is the wrong kind of thing for it,
    // such as a corner where an edge is needed.
    void set(OpId operation,
             ReferenceId reference,
             const Reference& value);
    void remove(OpId operation);
    // Switches an operation off or on. One that is off stays in the list but
    // is skipped when the panel is built.
    void setEnabled(OpId operation,
                    bool enabled);
    // Names an operation for what it is for ("Neck point"); empty: it is called by its kind.
    void rename(OpId operation,
                std::string name);
    // Moves an operation to position `index` within its own panel.
    void move(OpId operation,
              std::size_t index);

    // ---- Seams -------------------------------------------------------------
    // Sews stretches to stretches. Throws std::invalid_argument for a seam with
    // a side of no stretch. Removing a panel takes its stretches out of its
    // seams, and a seam left with an empty side with them; a seam whose edge
    // has gone (cut away, say) stays and is reported as broken by evaluate(),
    // so that undoing the change brings it back to life.
    SeamId add(Seam seam);
    void set(SeamId seam,
             Seam value);
    void remove(SeamId seam);
    // Sews an instance as its source is sewn. A seam within the source is added
    // within the instance. A seam from the source to another panel is added from
    // the instance to that panel's newest instance of the same kind (plain, or
    // mirrored) that has no copy of it yet; with none, nothing is added, and the
    // seam comes when this is called for that instance. A copy that is there
    // already is not added again, and an instance's edge sewn to something its
    // source's edge is not sewn to is left as it is (counted in `left`). The copies are ordinary seams: a later change
    // of the source's seams does not change them. A seam over more than two
    // panels is not followed. Adds nothing if the panel is not an instance.
    SewnAsSource sewAsSource(PanelId instance);
    // Sews copies of panels as their originals are sewn to each other: a seam
    // all of whose stretches are on originals of `copies` (within one panel too,
    // as a dart's legs) is added again on the copies, its edges named as the
    // copies name them. A seam to a panel that was not copied is not followed.
    std::vector<SeamId> sewAsOriginals(std::span<const PanelCopy> copies);

    // ---- Fabrics -----------------------------------------------------------
    FabricId add(Fabric fabric);
    void set(FabricId fabric,
             Fabric value);
    // Panels cut from it have no choice of their own afterwards. Throws
    // std::invalid_argument for the only fabric: a document always has one.
    void remove(FabricId fabric);

    // ---- The avatar --------------------------------------------------------
    // The body the garment is made on; none: no body. It is never changed once
    // made, only replaced, and shared: a copy of the document costs a pointer
    // however many triangles it has. Putting on a body with other triangles in
    // place of one leaves every measurement to be placed again.
    void setAvatar(std::shared_ptr<const Avatar> avatar);
    // A hidden body is out of the simulation too.
    void hideBody() { m_bodyHidden = true; }
    void showBody() { m_bodyHidden = false; }
    void setGround(const Ground& ground) { m_ground = ground; }

    // ---- Measurements ------------------------------------------------------
    // Lengths measured on the body and kept (Measurement.h).
    MeasurementId add(Measurement measurement);
    void set(MeasurementId measurement,
             Measurement value);
    void remove(MeasurementId measurement);

    // ---- Reading -----------------------------------------------------------
    const std::shared_ptr<const Avatar>& avatar() const { return m_avatar; }
    bool bodyHidden() const { return m_bodyHidden; }
    const Ground& ground() const { return m_ground; }
    std::vector<Param> parameters() const;
    std::vector<PanelId> panels() const;
    std::vector<PanelId> panels(SimulationMode that) const;
    std::vector<OpId> operations(PanelId panel) const;  // in order
    std::vector<SeamId> seams() const;
    std::vector<MeasurementId> measurements() const;
    std::vector<FabricId> fabrics() const;  // at least one
    FabricId fabricOf(PanelId panel) const;
    double grainOf(PanelId panel) const;  // Panel::grain, its own or what it follows; from -180 to 180
    PanelId panelOf(OpId operation) const;
    bool enabled(OpId operation) const;
    const std::string& name(OpId operation) const;  // empty: none of its own
    // What the panel follows: its first operation that is switched on, if that is
    // an Instance. None: the panel has a shape of its own.
    std::optional<Instance> instanceOf(PanelId panel) const;
    // The panel a piece was cut from (its first operation an Offcut), at the start of a chain of them; the
    // panel itself if it is not a piece. The pieces of one panel lie in its flat coordinates, and share its
    // edges' names.
    PanelId wholeOf(PanelId panel) const;
    // The panel whose fabric this one has while none is chosen for it: an instance's source, or the panel a
    // piece was split from. None: the document's first fabric.
    std::optional<PanelId> cutAs(PanelId panel) const;

    bool contains(Param parameter) const;
    bool contains(PanelId panel) const;
    bool contains(OpId operation) const;
    bool contains(SeamId seam) const;
    bool contains(MeasurementId measurement) const;
    bool contains(FabricId fabric) const;

    const Parameter& get(Param parameter) const;
    const Panel& get(PanelId panel) const;
    const OpData& get(OpId operation) const;
    const Seam& get(SeamId seam) const;
    const Measurement& get(MeasurementId measurement) const;
    const Fabric& get(FabricId fabric) const;
    template <OperationType T>
    const T& get(OpRef<T> operation) const {
        return std::get<T>(get(OpId(operation)));
    }

private:
    friend struct DocumentAccess;  // core/internal: restoring a document from a file

    struct ParameterEntry {
        Param id;
        Parameter parameter;
    };
    struct OperationEntry {
        OpId id;
        OpData data;
        bool enabled = true;
        std::string name{};
    };
    struct PanelEntry {
        PanelId id;
        Panel panel;
        std::vector<OperationEntry> operations;
    };

    struct SeamEntry {
        SeamId id;
        Seam seam;
    };
    struct MeasurementEntry {
        MeasurementId id;
        Measurement measurement;
    };
    struct FabricEntry {
        FabricId id;
        Fabric fabric;
    };

    std::optional<PanelId> splitFrom(PanelId panel) const;
    // These throw std::out_of_range for a handle the document doesn't hold.
    OpId append(PanelId panel,
                OpData data);
    ParameterEntry& entry(Param parameter);
    PanelEntry& entry(PanelId panel);
    OperationEntry& entry(OpId operation);

    std::vector<ParameterEntry> m_parameters;
    std::vector<PanelEntry> m_panels;
    std::vector<SeamEntry> m_seams;
    std::vector<MeasurementEntry> m_measurements;
    std::shared_ptr<const Avatar> m_avatar;
    bool m_bodyHidden = false;
    Ground m_ground;
    std::vector<FabricEntry> m_fabrics{FabricEntry{}};
    uint32_t m_nextId = 1;
};

}  // namespace twintailor
