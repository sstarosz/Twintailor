#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Bends.h"
#include "Lengths.h"
#include "FlatCloth.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

struct Creased;

// Turns the cloth at its creases and at seams that fold it.
class Creases {
public:
    void shareOut(std::span<const double> lightness, double h);

    std::vector<char> onACrease(std::size_t particles) const;  // 1 for each particle of a crease's line

    void turn(std::size_t panel, std::span<const double> lightness, std::span<Vec3> at) const;
    // The seams', which join panels: of those in `leftOut`, by panel, none.
    void turnSeams(std::span<const double> lightness, std::span<const char> leftOut, std::span<Vec3> at) const;
    // Where a seam's fold has faded out the cloth resists bending across the seam as it does inside a panel.
    void flattenSeams(std::span<const char> leftOut, std::span<Vec3> at) const;
    bool flattensSeams() const { return !faded_.empty(); }

private:
    // The two triangles that share the side a-b, whose far corners are `left` and `right` looking from a to b, are
    // turned `turn` radians, positive towards the front.
    struct Hinge {
        std::uint32_t a = 0, b = 0, left = 0, right = 0;
        double turn = 0.0;
        double gives = 0.0;
        bool beside = false;  // of a round fold: a side beside its line, which turns a share of the fold
    };
    // The triangle on the left is one panel's, the one on the right the other's, whose particles `sewnA` and `sewnB`
    // are sewn to a and b.
    struct SeamHinge {
        Hinge hinge;
        std::uint32_t sewnA = 0, sewnB = 0;
        std::array<std::uint32_t, 2> panels{};
    };
    // Across a seam whose fold has faded out, between two neighbouring stitches.
    struct Faded {
        Bend bend;
        BendFabric fabric;
        Link farCorners;
        double gives = 0.0;                   // of farCorners
        std::array<std::uint32_t, 4> sewn{};  // one side's particle and the one it is sewn to, twice
        std::array<std::uint32_t, 2> panels{};
        double faded = 1.0;                   // 0 to 1
    };
    // The seams, once every panel's creases are there.
    void addSeams(const ClothMesh& mesh, const FlatCloth& cut, std::span<const Stiffness> stiffness, std::span<const Sides> sides, double bend, double h);
    friend Creased creasesOf(const ClothMesh& mesh, const FlatCloth& cut, std::span<const Stiffness> stiffness, std::span<const Sides> sides, double bend, double h, int substeps);

    // How far the hinge's four particles go, in the order a, b, left, right; none when it has nothing to turn.
    std::optional<std::array<Vec3, 4>> push(const Hinge& hinge, const std::array<double, 4>& light, double shut, std::span<const Vec3> at) const;

    double mostTurn_ = 0.0;  // radians, in one correction
    ByPanel<Hinge> hinges_;
    std::vector<SeamHinge> seamHinges_;
    std::vector<Faded> faded_;
};

// The creases of a cloth, and of each panel the shared sides that no crease turns.
struct Creased {
    Creases creases;
    std::vector<std::vector<SharedSide>> plain;
};
// `stiffness` and `sides` are by panel, the sides by the panel's own points. A sub-step is `h` seconds, `substeps` of
// them a step; `bend` is Behaviour::bend.
Creased creasesOf(const ClothMesh& mesh, const FlatCloth& cut, std::span<const Stiffness> stiffness, std::span<const Sides> sides, double bend, double h, int substeps);

} // namespace twintailor::sim::xpbd
