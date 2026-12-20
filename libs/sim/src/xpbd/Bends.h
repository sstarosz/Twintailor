#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "Lengths.h"
#include "FlatCloth.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

// How hard a panel's fabric is to bend, in g cm2/s2.
struct Stiffness {
    double middle = 0.0;  // halfway between its warp's and its weft's
    double lean = 0.0;    // how much more its warp's is than that
    Vec2 warp{};          // the way its warp runs in the flat pattern

    explicit Stiffness(const PanelMesh& panel);
    double along(Vec2 way) const;  // of cloth that curves this way
};
double acrossSeam(const Stiffness& one, const Stiffness& other);  // of the two fabrics in a row
// How easily cloth this stiff folds sharply, for `bend` of the default fabric (Behaviour::bend).
double foldsBy(double bend, double stiffness);

// Two triangles beside a side, brought back into one plane. The sum of the four places, each by its `curve`, is
// nothing while they lie flat, however stretched or turned, and points out of the bend when they do not.
struct Bend {
    std::array<std::uint32_t, 4> particles{};  // the side's two ends and the two far corners
    std::array<double, 4> curve{};
    std::array<double, 4> share{};             // how much of a correction each particle takes
};
// What its shares are worked out from.
struct BendFabric {
    double area = 0.0;       // cm2, of the two triangles
    double stiffness = 0.0;
};
// `left` is the side's two ends and the far corner of one triangle as they were cut, `right` those of the other,
// each in its own panel's flat pattern.
struct BendAsCut {
    Bend bend;
    BendFabric fabric;
};
BendAsCut bendOf(const std::array<std::uint32_t, 4>& particles, const std::array<Vec2, 3>& left, const std::array<Vec2, 3>& right, double stiffness);
void shareOut(Bend& bend, const BendFabric& fabric, std::span<const double> lightness, double h);

// Resists bending inside the panels, twice over: every two triangles are brought back into one plane, as hard as the
// fabric is stiff, and their far corners are kept apart. The first is true to the fabric and weak where the cloth is
// folded right back; the second is strong there and nothing near flat.
class Bends {
public:
    explicit Bends(double bend) : bend_(bend) {}  // Behaviour::bend

    // `side` is one that is no crease.
    void add(std::size_t panel, const PanelMesh& mesh, const Stiffness& stiffness, std::uint32_t first, const SharedSide& side);
    void shareOut(std::span<const double> lightness, double h);

    void flatten(std::size_t panel, std::span<Vec3> at) const;
    void keepFarCornersApart(std::size_t panel, std::span<Vec3> at) const;

    // Takes from the speed of a panel's particles, `of`, what the friction of its threads takes as it bends
    // (Fabric::damping).
    void slow(std::size_t panel, Particles of, std::span<const Vec3> at, std::span<Vec3> speed);

private:
    // A Bend made small: it is gone through in every sub-step. `share` is how much of the speed it bends with each
    // particle loses.
    struct Slowed {
        std::array<std::uint32_t, 4> particles{};
        std::array<float, 4> curve{}, share{};
    };
    void findSlowed(std::span<const double> lightness, double h);

    double bend_;
    ByPanel<Bend> bends_;
    std::vector<BendFabric> fabrics_;   // of each of bends_
    std::vector<double> slownesses_;    // of each of bends_, in seconds: bending at one a second it pushes back as if bent by this much
    std::vector<std::uint32_t> panels_; // of each of bends_
    ByPanel<Link> farCorners_;          // of the same sides
    std::vector<std::vector<Slowed>> slowed_;  // by panel
    using Row = std::array<float, 4>;          // a place or a speed, and a zero
    std::vector<Row> places_, speeds_;         // slow()'s own, kept so that it makes no new ones in every sub-step
};

} // namespace twintailor::sim::xpbd
