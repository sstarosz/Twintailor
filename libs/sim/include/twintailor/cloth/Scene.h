#pragma once
// TODO(refactor/solver): the new solver's inputs, beside the old ones (ClothMesh, sim::Environment) until it has taken over.
// A field arrives with the part of the solver that reads it.

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "twintailor/core/ClothMesh.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Units.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor::sim {
class DistanceField;
}  // namespace twintailor::sim

namespace twintailor::cloth {

template <class T>
using Shared = std::shared_ptr<const T>;

enum class Mobility : std::uint8_t { Dynamic, Frozen, Excluded };

struct PanelRestShape {
    PanelId id;
    Shared<PanelMesh> mesh;  // a panel that did not change is the same object in the next rest shape
    Arrangement arrangement{};
    int wearOrder = 0;
    Mobility mobility = Mobility::Dynamic;

    friend bool operator==(const PanelRestShape&,
                           const PanelRestShape&) = default;
};

struct ClothRestShape {
    std::vector<PanelRestShape> panels{};
    std::vector<Stitch> stitches{};  // Stitch::panelA and panelB index `panels`

    const PanelRestShape* find(PanelId id) const;
    friend bool operator==(const ClothRestShape&,
                           const ClothRestShape&) = default;
};

// Friction between cloth and a surface is the root of the fabric's times the surface's, as between two fabrics
// (ClothContact::friction): on a surface as rough as the fabric itself it is the fabric's own number.
inline constexpr double usualFriction = Fabric{}.friction;

struct Ground {
    bool enabled = true;
    double height = 0.0_cm;
    double friction = usualFriction;
    double clearance = 0.3_cm;
};

// A turn about the origin, as a unit quaternion.
struct Turn {
    double cosOfHalf = 1.0;
    Vec3 axisTimesSinOfHalf{};

    static Turn about(Vec3 axis,
                      double angle) {
        return {std::cos(angle / 2.0), normalized(axis) * std::sin(angle / 2.0)};
    }
    Vec3 operator()(Vec3 point) const {
        const Vec3 across = cross(axisTimesSinOfHalf, point) * 2.0;
        return point + across * cosOfHalf + cross(axisTimesSinOfHalf, across);
    }
    Turn back() const { return {cosOfHalf, axisTimesSinOfHalf * -1.0}; }
    Turn after(const Turn& first) const {
        const Vec3 a = axisTimesSinOfHalf, b = first.axisTimesSinOfHalf;
        return {cosOfHalf * first.cosOfHalf - dot(a, b), b * cosOfHalf + a * first.cosOfHalf + cross(a, b)};
    }
    friend bool operator==(const Turn&,
                           const Turn&) = default;
};

// Where a body that keeps its shape stands: each of its points is turned first, and then moved.
struct Pose {
    Turn turn{};
    Vec3 origin{};

    Vec3 operator()(Vec3 point) const { return turn(point) + origin; }
    Pose back() const { return {turn.back(), turn.back()(origin) * -1.0}; }
    Pose after(const Pose& first) const { return {turn.after(first.turn), turn(first.origin) + origin}; }
    friend bool operator==(const Pose&,
                           const Pose&) = default;
};

// `share` of the way from one to the other, the shorter way round.
Pose between(const Pose& from,
             const Pose& to,
             double share);

// One that comes with another pose and the same geometry goes there evenly in the next step, and cloth that lies on it is taken along
// by its friction. With another geometry nobody knows which point of the one is which of the other: then the cloth is only kept out
// of it.
struct Collider {
    Shared<sim::DistanceField> geometry;
    Pose pose{};
    bool enabled = true;
    double friction = usualFriction;
    double clearance = 0.3_cm;
};

// Still air. It pushes back on cloth by the square of the speed the cloth meets it with.
struct Air {
    double density = 0.001225_g_per_cm3;
    double dragOnFace = 1.28;      // the drag coefficient of a flat plate that meets the air with its face
    double dragAlongCloth = 0.02;  // and of air that runs along the cloth, over both its sides
    friend bool operator==(const Air&,
                           const Air&) = default;
};

struct Environment {
    Ground ground;
    Vec3 gravity{0.0, -981.0_cm_per_s2, 0.0};
    Air air;
    std::vector<Collider> colliders;
};

struct Scene {
    Shared<ClothRestShape> restShape = std::make_shared<const ClothRestShape>();
    Environment environment;
};

}  // namespace twintailor::cloth
