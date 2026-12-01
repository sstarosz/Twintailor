// Unit tests of Measure.cpp: the tape laid round a body through a spot.

#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "twintailor/sim/Measure.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// The spot in the middle of the triangle nearest a place.
SurfaceSpot spotNear(const BodySurface& body, Vec3 place) {
    SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
    for (std::uint32_t t = 1; t < body.triangles.size(); ++t) {
        const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
        if (length(*placeOf(body, here) - place) < length(*placeOf(body, best) - place)) best = here;
    }
    return best;
}

// Round a polygon of `sides` sides in a circle of this radius.
double roundOf(double radius, int sides) { return 2.0 * sides * radius * std::sin(std::numbers::pi / sides); }

} // namespace

// #250
TEST_CASE("a tape round an upright limb is as long as the limb is round there")
{
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8, 64);
    const std::optional<Tape> tape = tapeRound(leg, spotNear(leg, {8, 50, 0}), TapeLie::Across);
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - roundOf(8, 64)) < 0.1), "as long as the limb is round");
    for (const Vec3& p : tape->round) EXPECT((std::abs(p.y - tape->round.front().y) < 0.2), "level, as the limb is upright");
}

TEST_CASE("a tape goes straight across a limb that is held aslant")
{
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
    for (const Vec3& p : level->round) EXPECT((std::abs(p.y - placeOf(arm, spot)->y) < 1e-6), "at the spot's height");
}

TEST_CASE("a tape spans a hollow instead of going into it")
{
    // Two limbs that run into each other: their waisted outline is spanned.
    BodySurface body = tests::limb({-6, 10, 0}, {-6, 90, 0}, 8, 8, 64);
    const BodySurface other = tests::limb({6, 10, 0}, {6, 90, 0}, 8, 8, 64);
    const auto base = static_cast<std::uint32_t>(body.points.size());
    body.points.insert(body.points.end(), other.points.begin(), other.points.end());
    for (const auto& [a, b, c] : other.triangles) body.triangles.push_back({a + base, b + base, c + base});
    const std::optional<Tape> tape = tapeRound(body, spotNear(body, {-14, 50, 0}), TapeLie::Level);
    REQUIRE(tape);
    EXPECT((std::abs(tape->length - (roundOf(8, 64) / 2.0 + 24.0)) < 1.0 || tape->length < roundOf(8, 64) + 1.0), "straight across where they meet");
}

TEST_CASE("a tape round one of two limbs side by side goes round that one only")
{
    BodySurface legs = tests::limb({-12, 10, 0}, {-12, 90, 0}, 8, 8, 64);
    const BodySurface other = tests::limb({12, 10, 0}, {12, 90, 0}, 6, 6, 64);
    const auto base = static_cast<std::uint32_t>(legs.points.size());
    legs.points.insert(legs.points.end(), other.points.begin(), other.points.end());
    for (const auto& [a, b, c] : other.triangles) legs.triangles.push_back({a + base, b + base, c + base});
    const std::optional<Tape> thick = tapeRound(legs, spotNear(legs, {-20, 50, 0}), TapeLie::Level), thin = tapeRound(legs, spotNear(legs, {18, 50, 0}), TapeLie::Level);
    REQUIRE((thick && thin));
    EXPECT((std::abs(thick->length - roundOf(8, 64)) < 0.1), "the thick one");
    EXPECT((std::abs(thin->length - roundOf(6, 64)) < 0.1), "the thin one");
}

TEST_CASE("a body without the spot's triangle has no tape there")
{
    const BodySurface leg = tests::limb({0, 10, 0}, {0, 90, 0}, 8, 8);
    const SurfaceSpot beyond{static_cast<std::uint32_t>(leg.triangles.size()), 0.2, 0.2};
    EXPECT((!placeOf(leg, beyond) && !tapeRound(leg, beyond, TapeLie::Level) && !tapeRound({}, {}, TapeLie::Across)), "none, and nothing is read that is not there");
}
