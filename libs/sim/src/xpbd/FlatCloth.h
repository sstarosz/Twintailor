#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

inline constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

// Things of each panel, side by side in memory, panel by panel. They are added in the order of the panels.
template <class One>
class ByPanel {
public:
    One& add(std::size_t panel, One one) {
        ends_.resize(std::max(ends_.size(), panel + 1), all_.size());
        all_.push_back(std::move(one));
        ends_[panel] = all_.size();
        return all_.back();
    }
    std::span<One> of(std::size_t panel) { return std::span(all_).subspan(startOf(panel), sizeOf(panel)); }
    std::span<const One> of(std::size_t panel) const { return std::span(all_).subspan(startOf(panel), sizeOf(panel)); }
    std::span<One> all() { return all_; }
    std::span<const One> all() const { return all_; }

private:
    std::size_t startOf(std::size_t panel) const { return panel == 0 || ends_.empty() ? 0 : ends_[std::min(panel, ends_.size()) - 1]; }
    std::size_t sizeOf(std::size_t panel) const { return panel < ends_.size() ? ends_[panel] - startOf(panel) : 0; }
    std::vector<One> all_;
    std::vector<std::size_t> ends_;
};

// The particles of one panel: from the first up to the last.
struct Particles {
    std::size_t first = 0, last = 0;
};

// Which particles each panel has, and where they are in its flat pattern. A panel has none when it has no triangles,
// or no place for each of them in `start`.
struct FlatCloth {
    std::vector<std::uint32_t> firstOf;  // by panel: its first particle, or none
    std::vector<std::uint32_t> panels;   // those that have particles
    std::vector<std::uint32_t> panelOf;  // by particle
    std::vector<Vec2> flat;              // by particle

    FlatCloth(const ClothMesh& mesh, const Placement& start);
    bool has(std::size_t panel) const { return panel < firstOf.size() && firstOf[panel] != none; }
    Particles of(std::size_t panel) const { return {firstOf[panel], firstOf[panel] + sizes_[panel]}; }
    std::size_t size() const { return flat.size(); }

private:
    std::vector<std::size_t> sizes_;
};

// A side of a triangle: its two ends in the triangle's order, and the triangle's far corner.
struct Side {
    std::uint32_t from = 0, to = 0, far = 0;
    friend bool operator==(const Side&, const Side&) = default;
};
// A side that two triangles share, as each of them has it.
struct SharedSide {
    Side one, other;
};
struct Sides {
    std::vector<Side> all;            // each once, as the first triangle that has it does
    std::vector<SharedSide> shared;
    std::vector<Side> outline;        // those of one triangle only
};
Sides sidesOf(std::span<const std::array<std::uint32_t, 3>> triangles);

} // namespace twintailor::sim::xpbd
