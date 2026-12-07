// Cloth against cloth: which pairs of particles could touch during a step.
// ClothStep.cpp keeps them apart.

#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

#include "ClothShared.h"

namespace twintailor::sim {

namespace {

constexpr double neighbourly = 2.1;  // particles closer than this many collision distances (as for a new document's fabric) in the flat pattern do not collide
// cm: in a panel with pleats, particles closer than this with the pleats shut do not collide. Its pleats lie
// side by side and their layers are held in their order (Cloth::keepBehind); kept off one another, their
// particles would crowd and crumple it. Further apart than this it is cloth folded over on itself, which collides.
constexpr double alongsidePleats = 12.0;

} // namespace

void Cloth::findAlone() {
    alone_.assign(at_.size(), 0);
    for (const Thread& thread : threads_)
        if (thread.holds) alone_[thread.a] = alone_[thread.b] = 1;
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]] || hidden_[i]) alone_[i] = 1;
}

// Lists the pairs of particles that could come within `apart_` of each other
// during a step, using a grid of cells to look only nearby.
void Cloth::findClosePairs(double fastestNow) {
    close_.clear();
    if (!behaviour_.collidesWithItself || apart_ <= 0.0 || at_.empty()) return;
    // Two particles approach at most twice the fastest speed; beyond a few cm of slack the search would cost too much.
    const double range = apart_ + std::min(2.0 * fastestNow * stepSeconds, 2.0 * apart_);
    const double cell = range;

    // Particles sorted by cell: the classic counting sort into a hashed table.
    // Its size is a power of two, so that a slot is found with a mask rather
    // than a division (27 of them for every particle), and it is kept from
    // step to step.
    const std::size_t table = std::bit_ceil(at_.size() * 2 + 1);
    const auto slot = [mask = table - 1](std::int64_t x, std::int64_t y, std::int64_t z) {
        std::uint64_t h = static_cast<std::uint64_t>(x) * 92837111ULL ^ static_cast<std::uint64_t>(y) * 689287499ULL ^ static_cast<std::uint64_t>(z) * 283923481ULL;
        h ^= h >> 29;  // the high bits too, which a mask alone would not see
        return static_cast<std::size_t>(h & mask);
    };
    cellOf_.resize(at_.size());
    for (std::size_t i = 0; i < at_.size(); ++i)
        cellOf_[i] = {static_cast<std::int64_t>(std::floor(at_[i].x / cell)), static_cast<std::int64_t>(std::floor(at_[i].y / cell)),
                      static_cast<std::int64_t>(std::floor(at_[i].z / cell))};
    std::vector<uint32_t>& first = slotFirst_;
    first.assign(table + 1, 0);
    bySlot_.resize(at_.size());
    lookedBy_.assign(table, 0);
    for (const auto& [x, y, z] : cellOf_) ++first[slot(x, y, z)];
    for (std::size_t i = 1; i <= table; ++i) first[i] += first[i - 1];
    for (std::size_t i = at_.size(); i-- > 0;) bySlot_[--first[slot(cellOf_[i][0], cellOf_[i][1], cellOf_[i][2])]] = static_cast<uint32_t>(i);
    const std::vector<uint32_t>& sorted = bySlot_;
    const double neighbours = neighbourly * (apart_ - thickerThanHeld());

    for (uint32_t i = 0; i < at_.size(); ++i) {
        if (alone_[i]) continue;
        const auto [cx, cy, cz] = cellOf_[i];
        // Two of the 27 cells around can share a slot of the table: it is
        // looked through once, so that no pair is listed, and pushed apart, twice.
        const uint32_t mark = i + 1;
        for (std::int64_t x = cx - 1; x <= cx + 1; ++x)
            for (std::int64_t y = cy - 1; y <= cy + 1; ++y)
                for (std::int64_t z = cz - 1; z <= cz + 1; ++z) {
                    const std::size_t s = slot(x, y, z);
                    if (lookedBy_[s] == mark) continue;
                    lookedBy_[s] = mark;
                    for (uint32_t n = first[s]; n < first[s + 1]; ++n) {
                        const uint32_t j = sorted[n];
                        if (j <= i || alone_[j]) continue;
                        if (lightness_[i] == 0.0 && lightness_[j] == 0.0) continue;
                        const Vec3 between = at_[j] - at_[i];
                        if (dot(between, between) > range * range) continue;
                        // Particles this close in the flat pattern are neighbours, held
                        // apart by the mesh itself: an edge joins them, or nearly. So are
                        // those this close with the pressed pleats folded, which lie together.
                        // Pieces cut from one pleated panel are one cloth.
                        if (foldsWith_[panelOf_[i]] == foldsWith_[panelOf_[j]]) {
                            const Vec2 flat = flat_[j] - flat_[i], worn = worn_[j] - worn_[i];
                            if (dot(flat, flat) < neighbours * neighbours || dot(worn, worn) < neighbours * neighbours) continue;
                            if (pleated_[panelOf_[i]] != 0 && dot(worn, worn) < alongsidePleats * alongsidePleats) continue;
                        }
                        close_.push_back({i, j});
                    }
                }
    }
    // A slot can also hold a cell further away: its particles are out of range and left out.
}

} // namespace twintailor::sim
