#pragma once
// TODO(refactor/solver): the new solver's inputs, beside the old ones (ClothMesh, sim::Environment) until it has taken over.
// The design is scratch/solver-design-v4.h. A field arrives with the part of the solver that reads it.

#include <cstdint>
#include <memory>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {
class DistanceField;
}  // namespace twintailor::sim

namespace twintailor::cloth {

template <class T>
using Shared = std::shared_ptr<const T>;

struct Triangle {
    std::uint32_t a = 0, b = 0, c = 0;
};

// Its indices are its own: a panel that did not change is the same object in the next model.
struct PanelMesh {
    std::vector<Vec2> restPositions;
    std::vector<Triangle> triangles;
};

enum class Mobility : std::uint8_t { Dynamic, Frozen, Excluded };

struct Panel {
    PanelId id;
    Shared<PanelMesh> mesh;
    FabricId material;
    double grain = 0.0_deg;
    Arrangement arrangement;
    Mobility mobility = Mobility::Dynamic;
};

struct Endpoint {
    PanelId panel;
    std::uint32_t localPoint = 0;
};

struct Stitch {
    Endpoint a, b;
    SeamId seam;
};

struct Material {
    FabricId id;
    Fabric physics;
};

struct ClothModel {
    std::vector<Panel> panels;
    std::vector<Stitch> stitches;
    std::vector<Material> materials;
};

struct Ground {
    bool enabled = true;
    double height = 0.0_cm;
    double friction = 0.5;
    double clearance = 0.3_cm;
};

struct Collider {
    std::uint64_t id = 0;
    Shared<sim::DistanceField> geometry;
    double friction = 0.5;
    double clearance = 0.3_cm;
};

struct Environment {
    Ground ground;
    Vec3 gravity{0.0, -981.0_cm_per_s2, 0.0};
    double airDragPerSecond = 1.5;
    std::vector<Collider> colliders;
};

struct Scene {
    Shared<ClothModel> model = std::make_shared<const ClothModel>();
    Environment environment;
};

}  // namespace twintailor::cloth
