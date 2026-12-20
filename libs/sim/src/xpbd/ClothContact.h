#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Hand.h"
#include "FlatCloth.h"
#include "Stitches.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

// How far apart layers of cloth lie on each other, and how near cloth comes to cloth, in cm.
constexpr double layersApart(double thickness) {
    constexpr double touchingBeyond = 0.1;
    return thickness + touchingBeyond;
}

// Keeps cloth from passing through cloth, triangle against triangle. Two triangles are nearest at a corner of one and
// the face of the other, or at a side of each: those pairs are pushed apart. And no particle moves further than part of
// the way to the nearest cloth, its room, before that is measured again, so that cloth which is not through cloth does
// not go through it. A list of places is the whole cloth's.
class ClothContact {
public:
    // `touching`: how near cloth comes to cloth.
    ClothContact(const ClothMesh& mesh, const FlatCloth& cut, double touching);

    // Every few sub-steps, the three in this order.
    // Lists anew what is near what, when something could have come near that is not listed. It looks `beyond` cm
    // further than it always does: as far as the cloth can come nearer in a step.
    void search(double beyond, std::span<const Vec3> at, const FlatCloth& cut, std::span<const char> leftOut, std::span<const Thread> threads);
    // Moves cloth that goes through cloth back out of it, a little.
    void untangle(bool sewing, const Hand* hand, std::span<const double> lightness, std::span<Vec3> at);
    // How far each particle may go for now, and which pairs could touch.
    void findRoom(bool sewing, const Hand* hand, std::span<const Vec3> at);

    void keepInRoom(std::span<Vec3> at) const;
    // `before` is where the particles were as the sub-step began; how far each is pushed is added to `pushed`.
    void pushApart(const Hand* hand, std::span<const double> lightness, std::span<const double> friction, std::span<const Vec3> before, std::span<Vec3> at, std::span<Vec3> pushed) const;

    void moveRoom(std::size_t particle, Vec3 by) { roomFrom_[particle] = roomFrom_[particle] + by; }
    void searchAnew() { searchedAt_.clear(); }
    void letGo() { eagerness_ = 1.0; }  // what a hand left through other cloth is moved out at full strength

    std::span<const std::array<std::uint32_t, 4>> near() const { return near_; }  // the pairs listed
    std::span<const char> tangled() const { return tangled_; }  // by particle: 1 where its cloth goes through other cloth

private:
    struct Through {
        std::uint32_t a = 0, b = 0, face = 0;  // the side a-b goes through the triangle
        friend auto operator<=>(const Through&, const Through&) = default;
    };
    const std::array<std::uint32_t, 2>& facesOf(std::uint32_t a, std::uint32_t b) const;
    std::optional<Vec3> goesThrough(std::uint32_t a, std::uint32_t b, std::uint32_t face, std::span<const Vec3> at) const;  // where, if it does
    std::vector<Through> findThrough(std::span<const Vec3> at) const;
    bool movedIntoCloth(std::span<const Vec3> at) const;  // since untangle() last looked; true when it may have
    Vec3 wayOut(const Through& one, std::span<const Vec3> at) const;

    double touching_;
    std::vector<std::array<std::uint32_t, 3>> faces_;      // every triangle, by its particles
    std::vector<std::array<std::uint32_t, 2>> sides_;      // every side of a triangle, the lower particle first, in order
    std::vector<std::array<std::uint32_t, 2>> sideFaces_;  // of each side, the one or two triangles it is a side of
    double typicalSide_ = 0.0;                             // cm in the pattern, on average

    // Of the latest search. A pair is a particle and a triangle, or two sides.
    std::vector<std::array<std::uint32_t, 4>> near_;
    std::vector<char> nearSides_;                          // 1: two sides
    std::vector<std::array<std::uint32_t, 4>> nearFaces_;  // of two sides, the triangles of the first and of the second
    std::vector<double> nearTouching_;                     // how near each may come: no nearer than the cloth, or than the pair is in the flat pattern
    std::vector<Vec3> searchedAt_;
    double searchedWithin_ = 0.0;
    double unlistedBeyond_ = 0.0;                          // cm: what is not listed is at least this far apart now

    std::vector<char> tangled_;
    double eagerness_ = 1.0;                               // how much of its way out tangled cloth is moved
    std::vector<Vec3> untangledAt_;                        // where the particles were when untangle() last looked; empty once the pairs are new

    // Of the latest findRoom().
    std::vector<double> room_;
    std::vector<Vec3> roomFrom_;
    std::vector<double> apart_;                            // of each pair: how far apart; less than 0: not measured
    std::vector<std::array<double, 4>> nearest_;           // and where each is nearest (Touching.h)
    struct Touching {
        std::array<std::uint32_t, 4> who{};
        std::array<double, 4> share{};  // where it is nearest
        double least = 0.0;             // how near it may come
    };
    std::vector<Touching> couldTouch_;
};

} // namespace twintailor::sim::xpbd
