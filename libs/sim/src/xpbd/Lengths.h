#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "FlatCloth.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

// Two particles kept `rest` cm apart. A share is how much of a correction each end takes.
struct Link {
    std::uint32_t a = 0, b = 0;
    double rest = 0.0;
    double shareA = 0.0, shareB = 0.0;
};
// `gives` is how easily it gets longer or shorter (XPBD's compliance), `h` a sub-step in seconds.
void shareOut(Link& link, double gives, std::span<const double> lightness, double h);
void solve(std::span<const Link> links, std::span<Vec3> at);

// Keeps the triangles of each panel as they were cut, as far as its fabric does not stretch.
class Lengths {
public:
    explicit Lengths(double sidesGive) : sidesGive_(sidesGive) {}  // Behaviour::stretch

    void add(std::size_t panel, const PanelMesh& mesh, std::uint32_t first, std::span<const Side> sides);
    void shareOut(std::span<const double> lightness, double h);

    // With `byFabric` a panel that stretches gives as its fabric does; else the sides of its triangles keep their
    // lengths. Cloth that is being sewn needs those: the threads pull far harder than anything does on cloth that is
    // worn, and would distort it.
    void keep(std::size_t panel, bool byFabric, std::span<Vec3> at) const;

    std::span<const Link> sides() const { return sides_.all(); }

private:
    // Four triangles with no particle in common, worked out at once. Where 1 cm of warp now leads is the sides from
    // the first corner to the second and to the third, each times its `warp`; and so for the weft. Both stay 1 cm
    // long and square to each other, as far as each `gives`.
    struct Weave {
        static constexpr std::size_t lanes = 4;
        using Four = std::array<float, lanes>;
        std::array<std::array<std::uint32_t, lanes>, 3> particles{};
        std::size_t used = 0;  // the last may hold fewer than four; the rest repeat its first and are not written
        std::array<Four, 2> warp{}, weft{};
        Four warpGives{}, weftGives{}, biasGives{};
        std::array<Four, 3> warpShare{}, weftShare{}, light{};
        Four square{}, sheared{};
    };
    void addWeaves(std::size_t panel, const PanelMesh& mesh, std::uint32_t first);
    static void shareOut(Weave& weave, std::span<const double> lightness, double h);
    static void solve(std::span<const Weave> weaves, std::span<Vec3> at);

    double sidesGive_;
    ByPanel<Link> sides_;
    ByPanel<Weave> weaves_;
};

} // namespace twintailor::sim::xpbd
