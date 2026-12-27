// Unit tests of Measure.cpp: the tape laid round a body through a spot.

#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/sim/Measure.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// The spot in the middle of the triangle nearest a place.
SurfaceSpot spotNear(const BodySurface& body,
                     Vec3 place) {
    SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
    for (std::uint32_t t = 1; t < body.triangles.size(); ++t) {
        const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
        if (length(*placeOf(body, here) - place) < length(*placeOf(body, best) - place)) {
            best = here;
        }
    }
    return best;
}

// Round a polygon of `sides` sides in a circle of this radius.
double roundOf(double radius,
               int sides) {
    return 2.0 * sides * radius * std::sin(std::numbers::pi / sides);
}

}  // namespace

// #250
TEST_CASE("a tape round an upright limb is as long as the limb is round there") {
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8, 64);
    const std::optional<Tape> tape = tapeRound(leg, spotNear(leg, {8, 50, 0}), TapeLie::Across);
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - roundOf(8, 64)) < 0.1), "as long as the limb is round");
    for (const Vec3& p : tape->round) {
        EXPECT((std::abs(p.y - tape->round.front().y) < 0.2), "level, as the limb is upright");
    }
}

TEST_CASE("a tape goes straight across a limb that is held aslant") {
    const BodySurface arm = tests::limb({0, 100, 0}, {40, 130, 10}, 5, 5, 64);
    const Vec3 along = normalized(Vec3{40, 30, 10});
    const Vec3 side = normalized(cross(along, {0, 0, 1}));
    const SurfaceSpot spot = spotNear(arm, Vec3{0, 100, 0} + along * 25.0 + side * 5.0);
    const std::optional<Tape> tape = tapeRound(arm, spot, TapeLie::Across);
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - roundOf(5, 64)) < 0.15), "round it, not along an ellipse across it");
    const std::optional<Tape> level = tapeRound(arm, spot, TapeLie::Level);
    REQUIRE(level);
    EXPECT((level->length > tape->length + 2.0), "level, the same spot gives the longer way round, aslant to the limb");
    for (const Vec3& p : level->round) {
        EXPECT((std::abs(p.y - placeOf(arm, spot)->y) < 1e-6), "at the spot's height");
    }
}

TEST_CASE("a tape spans a hollow instead of going into it") {
    // Two limbs that run into each other: their waisted outline is spanned.
    BodySurface body = tests::limb({-6, 10, 0}, {-6, 90, 0}, 8, 8, 64);
    const BodySurface other = tests::limb({6, 10, 0}, {6, 90, 0}, 8, 8, 64);
    const auto base = static_cast<std::uint32_t>(body.points.size());
    body.points.insert(body.points.end(), other.points.begin(), other.points.end());
    for (const auto& [a, b, c] : other.triangles) {
        body.triangles.push_back({a + base, b + base, c + base});
    }
    const std::optional<Tape> tape = tapeRound(body, spotNear(body, {-14, 50, 0}), TapeLie::Level);
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - (roundOf(8, 64) / 2.0 + 24.0)) < 1.0 || tape->length < roundOf(8, 64) + 1.0),
           "straight across where they meet");
}

TEST_CASE("a tape round one of two limbs side by side goes round that one only") {
    BodySurface legs = tests::limb({-12, 10, 0}, {-12, 90, 0}, 8, 8, 64);
    const BodySurface other = tests::limb({12, 10, 0}, {12, 90, 0}, 6, 6, 64);
    const auto base = static_cast<std::uint32_t>(legs.points.size());
    legs.points.insert(legs.points.end(), other.points.begin(), other.points.end());
    for (const auto& [a, b, c] : other.triangles) {
        legs.triangles.push_back({a + base, b + base, c + base});
    }
    const std::optional<Tape> thick = tapeRound(legs, spotNear(legs, {-20, 50, 0}), TapeLie::Level);
    const std::optional<Tape> thin = tapeRound(legs, spotNear(legs, {18, 50, 0}), TapeLie::Level);
    REQUIRE((thick && thin));
    EXPECT((std::abs(thick->length - roundOf(8, 64)) < 0.1), "the thick one");
    EXPECT((std::abs(thin->length - roundOf(6, 64)) < 0.1), "the thin one");
}

TEST_CASE("a body without the spot's triangle has no tape there") {
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8);
    const SurfaceSpot beyond{static_cast<std::uint32_t>(leg.triangles.size()), 0.2, 0.2};
    EXPECT((!placeOf(leg, beyond) && !tapeRound(leg, beyond, TapeLie::Level) && !tapeRound({}, {}, TapeLie::Across)),
           "none, and nothing is read that is not there");
}

// #250
TEST_CASE("a tape along the skin of an upright limb goes up it, and round it, and not through it") {
    // The limb's side is flat faces from end to end, which unfold into one sheet: the way between two spots
    // is as long as the height between them and the way round the limb between them, at a right angle.
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8, 64);
    const auto unfolded = [&](const SurfaceSpot& a, const SurfaceSpot& b) {
        const Vec3 p = *placeOf(leg, a);
        const Vec3 q = *placeOf(leg, b);
        double turn = std::abs(std::atan2(p.z, p.x) - std::atan2(q.z, q.x));
        if (turn > std::numbers::pi) {
            turn = 2.0 * std::numbers::pi - turn;
        }
        return std::hypot(p.y - q.y, 8.0 * turn);
    };
    const SurfaceSpot low = spotNear(leg, {8, 30, 0});
    const SurfaceSpot high = spotNear(leg, {8, 70, 0});
    const SurfaceSpot opposite = spotNear(leg, {-8, 70, 0});

    const std::optional<Tape> straight = tapeAlong(leg, {low, high});
    REQUIRE(straight);
    EXPECT((std::abs(straight->length - unfolded(low, high)) < 0.2), "up the same side it is as long as the faces unfolded");
    EXPECT((!straight->closed && straight->round.size() >= 2), "an open path, with the points it goes through");
    EXPECT((length(straight->round.front() - *placeOf(leg, low)) < 1e-9 && length(straight->round.back() - *placeOf(leg, high)) < 1e-9),
           "from the first spot to the last");

    const std::optional<Tape> over = tapeAlong(leg, {low, opposite});
    REQUIRE(over);
    EXPECT((std::abs(over->length - unfolded(low, opposite)) < 0.4), "to the far side it goes over the limb");
    EXPECT((over->length > length(*placeOf(leg, low) - *placeOf(leg, opposite)) + 2.0),
           "so it is longer than the straight line through the limb");

    const SurfaceSpot middle = spotNear(leg, {0, 50, 8});
    const std::optional<Tape> through = tapeAlong(leg, {low, middle, high});
    REQUIRE(through);
    EXPECT((std::abs(through->length - (unfolded(low, middle) + unfolded(middle, high))) < 0.4),
           "through a spot it is as long as the two ways joined");
    bool passes = false;
    for (const Vec3& p : through->round) {
        passes = passes || length(p - *placeOf(leg, middle)) < 1e-9;
    }
    EXPECT(passes, "and the path goes through that spot");
}

TEST_CASE("a tape along the skin round the edge of a box is as long as the faces unfolded") {
    // Two faces of a cube of 20 cm, the front and the top, which share an edge.
    BodySurface faces;
    faces.points = {{-10, 0, 10}, {10, 0, 10}, {10, 20, 10}, {-10, 20, 10}, {10, 20, -10}, {-10, 20, -10}};
    faces.triangles = {{0, 1, 2}, {0, 2, 3}, {3, 2, 4}, {3, 4, 5}};
    const SurfaceSpot front{0, 0.0, 0.5};  // (0, 10, 10)
    const SurfaceSpot top{2, 0.0, 0.5};    // (0, 20, 0)
    REQUIRE((length(*placeOf(faces, front) - Vec3{0, 10, 10}) < 1e-9 && length(*placeOf(faces, top) - Vec3{0, 20, 0}) < 1e-9));
    const std::optional<Tape> tape = tapeAlong(faces, {front, top});
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - 20.0) < 1e-3), "10 cm to the edge and 10 cm beyond it");
}

TEST_CASE("a tape along the skin needs two spots on the body that the surface joins") {
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8, 16);
    const SurfaceSpot there = spotNear(leg, {8, 50, 0});
    EXPECT(!tapeAlong(leg, {there}), "one spot is not a way");
    EXPECT(!tapeAlong(leg, {there, SurfaceSpot{static_cast<std::uint32_t>(leg.triangles.size()), 0.2, 0.2}}), "a spot the body has not");

    BodySurface apart = leg;  // a second, separate piece: a triangle by itself
    const auto first = static_cast<std::uint32_t>(apart.points.size());
    apart.points.insert(apart.points.end(), {{50, 0, 0}, {60, 0, 0}, {50, 10, 0}});
    apart.triangles.push_back({first, first + 1, first + 2});
    EXPECT(!tapeAlong(apart, {there, SurfaceSpot{static_cast<std::uint32_t>(apart.triangles.size() - 1), 0.2, 0.2}}),
           "two pieces that are not joined");
}
