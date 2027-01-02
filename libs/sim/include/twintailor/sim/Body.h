#pragma once
// The body the cloth is put on: a surface made ready to collide with.
//
//   const auto avatar = sim::loadObj("assets/avatarV1.obj");   // ObjRead.h
//   sim::Body body = sim::bodyFrom(*avatar);
//   sim::distanceTo(body, point)    // negative inside the body
//
// The body stands on the floor (y = 0) at x = 0, z = 0, facing +z. Its surface
// should be closed, with its faces counter-clockwise seen from outside, as
// modelling programs export them.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/Skin.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {

class DistanceField;

// With no field, no body.
struct Body {
    std::shared_ptr<const DistanceField> field{};  // how far the points around its surface are from it
    double leastClothDistance = 0.3_cm;
    friend bool operator==(const Body&,
                           const Body&) = default;
};

// How far a point is from the body's surface; negative inside. Large and
// positive where there is no body.
double distanceTo(const Body& body,
                  Vec3 point);

// How far making a body has got, for whoever waits for it, and a way to call
// it off. The one who makes it writes `done`; any thread may set `stop`.
//
//   sim::Progress progress;
//   auto made = std::async(std::launch::async, [&] { return sim::bodyFrom(surface, &progress); });
//   progress.done          // from 0 to 1
//   progress.stop = true;  // soon over, with a body that is nothing
struct Progress {
    std::atomic<float> done{0.0F};
    std::atomic<bool> stop{false};
};

// How far any point near a surface is from it, worked out once on a grid so
// that asking is quick, and in a narrow gap from either side of it.
// Exact within 4 cm of the surface (further for a body
// so large that its grid is coarse) and all the way inside it; further outside it only says that the
// point is there. Working it out uses all the cores but one, and takes seconds for
// a surface of millions of triangles. Called off (Progress::stop), or for a
// surface larger than 100 km, it holds nothing and every point is far from it.
class DistanceField {
public:
    explicit DistanceField(const BodySurface& surface,
                           Progress* progress = nullptr);
    Contact contact(Vec3 point) const;
    // The same, and exact where the skin is so sharp or so thin that the grid's points do not show it. O(1), and O(log triangles)
    // there.
    Contact nearestSkin(Vec3 point) const;
    // The same, but never outside where the skin is rounder than the grid is fine: slower, for the few places it matters.
    Contact contactOnRounds(Vec3 point) const;
    // How fast the distance it gives can change, at most, along any of the
    // grid's axes: cm per cm. About 1 for a clean closed surface, more where
    // surfaces cross or overlap and the distance jumps. A point that has
    // moved m cm has come at most m times the root of 3 times this nearer.
    double steepest() const { return m_steepest; }
    // cm: outside it says no more of a point that is this far or farther, than that it is.
    double band() const { return m_band; }
    // The box of the surface. Empty, its low corner over its high one, where there is none.
    const Bounds3& box() const { return m_box; }
    // cm: the true distance is no more than this less than the one it gives, outside its gaps: as far as the middle of a cell is
    // from its corners.
    double coarseness() const { return m_cell * std::numbers::sqrt3 / 2.0; }
    const Skin& skin() const { return m_skin; }

private:
    // The distances near the surface; false if it was called off.
    bool measure(const BodySurface& surface,
                 std::vector<uint32_t>& nearest,
                 Progress* progress);
    bool measureDeep(const BodySurface& surface,
                     std::span<const uint32_t> nearest,
                     Progress* progress);  // and those deeper inside
    void measureGaps(const BodySurface& surface,
                     std::span<const uint32_t> nearest);
    void findRounds(const BodySurface& surface);
    void findCoarseCells(const BodySurface& surface);
    std::optional<std::size_t> cellOf(Vec3 point) const;  // by its lowest corner; none outside the grid
    template <class DistanceOf>
    Contact contactBy(Vec3 point,
                      const DistanceOf& distanceOf) const;
    std::size_t indexOf(int x,
                        int y,
                        int z) const {
        return (static_cast<std::size_t>(z) * m_ny + y) * m_nx + x;
    }
    float at(int x,
             int y,
             int z) const {
        return m_distance[indexOf(x, y, z)];
    }

    Bounds3 m_box{.min = {1.0, 1.0, 1.0}, .max = {-1.0, -1.0, -1.0}};
    Vec3 m_origin;
    double m_cell = 0.0, m_band = 0.0;  // between the grid's points; how far from the surface it is exact
    double m_steepest = 0.0;
    Skin m_skin;
    int m_nx = 0, m_ny = 0, m_nz = 0;
    std::vector<float> m_distance;
    // How much nearer the skin is at some of the grid's points, by those points: a bit of each point says whether it is one of
    // them, and beside each 64 of these is how many there are before them.
    std::vector<float> m_rounds;
    std::vector<uint64_t> m_isRound;
    std::vector<uint32_t> m_roundsBefore;
    std::vector<uint64_t> m_isCoarse;  // of each cell, by its lowest corner, a bit: whether the grid's distances are wrong there
    // The cells with a gap in them between two parts of the skin, by their lowest corners, and how far each of the
    // two is from each corner.
    std::vector<std::size_t> m_gapCells;
    std::vector<std::array<std::array<float, 8>, 2>> m_inGaps;
    std::vector<uint64_t> m_isGap;  // of each cell, a bit: whether it is one of them
};

// A body that is the given surface, ready to collide with (see DistanceField).
Body bodyFrom(const BodySurface& surface,
              Progress* progress = nullptr);

}  // namespace twintailor::sim
