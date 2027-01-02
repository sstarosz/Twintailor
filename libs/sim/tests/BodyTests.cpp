// Unit tests of Body.cpp: bodies the cloth rests on, made of surfaces.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/ObjRead.h"

using namespace twintailor;
using namespace twintailor::sim;

TEST_CASE("a body made while someone watches ends at 1; called off, it is nothing") {
    const BodySurface surface = tests::limb({0, 10, 0}, {0, 150, 0}, 20, 20, 60);
    Progress watched;
    const Body made = bodyFrom(surface, &watched);
    EXPECT(watched.done == 1.0F, "done");
    EXPECT(distanceTo(made, {0, 80, 0}) < -3.0, "and a body");
    bool same = true;
    const Body plain = bodyFrom(surface);
    for (double x = -23.0; x < 23.0; x += 0.7) {
        same = same && distanceTo(made, {x, 80.3, 1.1}) == distanceTo(plain, {x, 80.3, 1.1}) &&
               distanceTo(made, {x, 150.2, x / 2}) == distanceTo(plain, {x, 150.2, x / 2});
    }
    EXPECT(same, "the same body, made on however many threads");

    Progress off;
    off.stop = true;
    const Body nothing = bodyFrom(surface, &off);
    EXPECT(distanceTo(nothing, {0, 80, 0}) > 1e20, "called off: far from everything");
}

TEST_CASE("under a round narrower than the grid is fine, contactOnRounds does not say that a point is outside") {
    const Vec3 tip{0.37, 30.0, 0.21};
    const BodySurface post = tests::limb(tip - Vec3{0, 20, 0}, tip, 4.0, 0.6, 24);
    const DistanceField field(post);
    double grid = -1e9;
    double rounds = -1e9;
    for (const Vec3& corner : post.points) {
        grid = std::max(grid, field.contact(corner).distance);
        rounds = std::max(rounds, field.contactOnRounds(corner).distance);
    }
    EXPECT(grid > 0.1, "the grid alone says that the tip's skin is outside");
    EXPECT(rounds < 0.02, "the rounds put it back");
    EXPECT(std::abs(field.contactOnRounds({10, 20, 0}).distance - field.contact({10, 20, 0}).distance) < 1e-9, "a wide side is as it was");
}

TEST_CASE("a thin rod with corners at its ends alone is a round all along") {
    const DistanceField field(tests::limb({0, 100, -15}, {0, 100, 15}, 0.5, 0.5, 32));
    for (const double z : {-10.0, 3.2, 7.0}) {
        EXPECT(field.contactOnRounds({0, 100.5, z}).distance < 0.02, "its skin is not outside it");
    }
}

TEST_CASE("the middle of a gap narrower than the grid is fine is outside, as far from both sides") {
    for (const double gap : {0.4, 0.6, 0.8, 1.2}) {
        const double out = 4.0 + gap / 2.0;
        BodySurface arms = tests::limb({-15, 100, out}, {15, 100, out}, 4, 4, 48);
        const BodySurface other = tests::limb({-15, 100, -out}, {15, 100, -out}, 4, 4, 48);
        const auto first = static_cast<uint32_t>(arms.points.size());
        arms.points.insert(arms.points.end(), other.points.begin(), other.points.end());
        for (const auto& [a, b, c] : other.triangles) {
            arms.triangles.push_back({first + a, first + b, first + c});
        }
        const DistanceField field(arms);
        for (const double x : {-7.3, 0.2, 5.0}) {
            EXPECT(std::abs(field.contact({x, 100, 0}).distance - gap / 2.0) < 0.13,
                   "half the gap from both, but for half the way between two known places");
            EXPECT(field.contact({x, 100, gap / 2.0 + 0.3}).distance < -0.2, "under the skin of the one");
            EXPECT(field.contact({x, 100, -gap / 2.0 - 0.3}).distance < -0.2, "and of the other");
        }
    }
}

TEST_CASE("the distance to a finger beside an arm runs on without a jump, from the gap between them all round") {
    BodySurface hand = tests::limb({-6, 100, 0}, {6, 100, 0}, 4, 4, 48);
    const BodySurface finger = tests::limb({-6, 100, 5.1}, {6, 100, 5.1}, 0.7, 0.7, 48);
    const auto first = static_cast<uint32_t>(hand.points.size());
    hand.points.insert(hand.points.end(), finger.points.begin(), finger.points.end());
    for (const auto& [a, b, c] : finger.triangles) {
        hand.triangles.push_back({first + a, first + b, first + c});
    }
    const DistanceField field(hand);
    constexpr double step = 0.01;
    double most = 0.0;
    for (int line = 0; line < 400; ++line) {
        const Vec3 from{-4.0 + 0.4 * std::floor(line / 20.0), 98.0 + 0.2 * (line % 20), 3.0};
        for (const Vec3 way : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
            // Along the arm and across it, through the gap too.
            const Vec3 start = way.z > 0.0 ? from : from + Vec3{0, 0, 0.09 * (line % 37)};
            double before = field.contact(start).distance;
            for (int n = 1; n < 400; ++n) {
                const double now = field.contact(start + way * (n * step)).distance;
                most = std::max(most, std::abs(now - before)), before = now;
            }
        }
    }
    std::printf("      moved by 0.1 mm the distance changes by %.2f mm at most\n", 10.0 * most);
    EXPECT(most < 2.0 * step, "it changes hardly more than the point moves");
}

TEST_CASE("a field's distances near a surface are the true ones") {
    // A tetrahedron with faces of very different sizes, and a small one beside it.
    const auto read = readObj("v 0 0 0\nv 30 0 0\nv 0 25 0\nv 0 0 6\nv 33 2 2\nv 34 2 2\nv 33 3 2\nv 33 2 3\n"
                              "f 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\nf 5 7 6\nf 5 6 8\nf 5 8 7\nf 6 7 8\n");
    REQUIRE(read.has_value());
    const DistanceField field(*read);
    // The nearest of all the triangles, by looking at points spread finely over each.
    const auto truly = [&](Vec3 p) {
        double nearest = 1e30;
        for (const auto& t : read->triangles) {
            const Vec3 a = read->points[t[0]];
            const Vec3 b = read->points[t[1]];
            const Vec3 c = read->points[t[2]];
            for (int i = 0; i <= 150; ++i) {
                for (int k = 0; k <= 150 - i; ++k) {
                    nearest = std::min(nearest, length(p - (a + (b - a) * (i / 150.0) + (c - a) * (k / 150.0))));
                }
            }
        }
        return nearest;
    };
    // At the field's own grid points, which are a cm apart from its corner (6 cm out from the lowest point).
    double worst = 0.0;
    int asked = 0;
    for (int x = -3; x <= 37; x += 2) {
        for (int y = -3; y <= 28; y += 3) {
            for (int z = -3; z <= 9; z += 2) {
                const Vec3 p{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)};
                const double away = truly(p);
                if (away > 3.5) {
                    continue;
                }
                ++asked;
                worst = std::max(worst, std::abs(std::abs(field.contact(p).distance) - away));
            }
        }
    }
    EXPECT(asked > 200, "enough points near it");
    EXPECT(worst < 0.25, "none of them further out than the sampling is coarse");
}

TEST_CASE("a surface's grid knows how steeply its distance can change: 1 for one closed surface, more where surfaces overlap") {
    // The cloth skips asking the body while a particle cannot have reached it
    // (Simulator::step): how far it can have come nearer follows from this.
    const auto cube = readObj("v -10 0 -10\nv 10 0 -10\nv 10 20 -10\nv -10 20 -10\nv -10 0 10\nv 10 0 10\nv 10 20 10\nv -10 20 10\n"
                              "f 5 6 7 8\nf 2 1 4 3\nf 6 2 3 7\nf 1 5 8 4\nf 8 7 3 4\nf 1 2 6 5\n");
    REQUIRE(cube.has_value());
    const double clean = bodyFrom(*cube).field->steepest();
    EXPECT((clean > 0.9 && clean < 1.0 + 1e-6), "one closed surface: the distance changes no faster than a point moves");

    // A trunk and an arm, each closed, the arm's end inside the trunk: inside
    // the trunk, the arm's surface is nearer and says "outside".
    BodySurface limbs = tests::limb({0, 80, 0}, {0, 120, 0}, 15, 12);
    const BodySurface arm = tests::limb({0, 115, 0}, {40, 100, 0}, 5, 4);
    const auto trunk = static_cast<uint32_t>(limbs.points.size());
    limbs.points.insert(limbs.points.end(), arm.points.begin(), arm.points.end());
    for (const auto& [a, b, c] : arm.triangles) {
        limbs.triangles.push_back({trunk + a, trunk + b, trunk + c});
    }
    const double overlapping = bodyFrom(limbs).field->steepest();
    std::printf("      steepest: %.2f for a cube, %.2f for overlapping limbs\n", clean, overlapping);
    EXPECT((overlapping > 1.5), "overlapping surfaces: the distance jumps where they cross, and the cloth asks the body every time");
}

TEST_CASE("deep inside a body the nearest way out is known, as near its skin") {
    // An upright trunk 24 cm thick: 4 cm in from the skin and deeper, the way out was thought to be up.
    const DistanceField field(tests::limb({0, 40, 0}, {0, 160, 0}, 12, 12, 96));
    for (const double from : {11.0, 9.0, 7.0, 5.0, 3.0, 1.5}) {
        for (int k = 0; k < 12; ++k) {
            const double angle = 2.0 * pi * k / 12 + 0.1;
            const Vec3 aside{std::cos(angle), 0, std::sin(angle)};
            const Contact contact = field.contact(Vec3{0, 100.3, 0} + aside * from);
            EXPECT(std::abs(contact.distance + (12.0 - from)) < 0.25, "how deep it is");
            EXPECT(dot(contact.outward, aside) > 0.95, "and out is aside, not up");
        }
    }
    EXPECT(field.steepest() < 1.1, "and nowhere does the distance jump");
}

TEST_CASE("a large surface that is inside out has a grid too, and one called off at any time is nothing") {
    BodySurface ball = tests::limb({0, 40, 0}, {0, 40, 0}, 40, 40, 48);
    const Vec3 middle{0, 40, 0};
    const auto begun = std::chrono::steady_clock::now();
    const double whole = DistanceField(ball).contact(middle).distance;
    const auto takes = std::chrono::steady_clock::now() - begun;
    EXPECT((whole < -38.0 && whole > -40.0), "the middle is as deep as the ball is round");
    // From at once until after it is done, however fast the machine is.
    for (int stops = 0; stops < 16; ++stops) {
        Progress progress;
        const std::jthread later([&] { std::this_thread::sleep_for(takes * stops / 12), progress.stop = true; });
        const double said = DistanceField(ball, &progress).contact(middle).distance;
        EXPECT((said > 1e6 || said == whole), "all of it or nothing");
    }
    for (std::array<uint32_t, 3>& t : ball.triangles) {
        std::swap(t[1], t[2]);
    }
    EXPECT(DistanceField(ball).contact(middle).distance < -3.0, "its middle is inside all the same");
}

TEST_CASE("a point that is no number is far from every body") {
    const Body body = bodyFrom(tests::limb({0, 10, 0}, {0, 150, 0}, 20, 20));
    const double nowhere = std::numeric_limits<double>::quiet_NaN();
    EXPECT((distanceTo(body, {nowhere, nowhere, nowhere}) > 1e20), "all of it");
    EXPECT((distanceTo(body, {0, nowhere, 0}) > 1e20), "or one of its numbers");
}

TEST_CASE("a body's grid is laid round its faces: a far point none uses does not count, and a far face does no harm") {
    const BodySurface limb = tests::limb({0, 10, 0}, {0, 150, 0}, 20, 20, 48);
    BodySurface stray = limb;
    stray.points.push_back({100000, 100000, 100000});
    const Body body = bodyFrom(stray);
    EXPECT((std::abs(distanceTo(body, {0, 80, 22.5}) - 2.5) < 0.1), "2.5 cm in front of it is 2.5 cm away");

    for (const double far : {1e7, 1e10, 1e200}) {
        INFO(far << " cm");
        BodySurface spoilt = stray;
        spoilt.points.back() = {far, far, far};
        spoilt.triangles.push_back({0, 1, static_cast<uint32_t>(spoilt.points.size() - 1)});
        CHECK_NOTHROW(bodyFrom(spoilt));
    }
}
