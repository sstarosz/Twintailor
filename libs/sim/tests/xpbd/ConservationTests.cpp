// What a loose cloth can not do by itself: change how fast its middle goes, start to turn, or gain energy.
//
// Without air, floor and body only weight acts on it, so the right answers are exact and need no other program.
// Plain cloth only: no avatar and no pattern of a sample.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "Expect.h"
#include "twintailor/sim/Body.h"
#include "xpbd/Solver.h"

namespace twintailor::sim::xpbd {

struct SolverParts {
    static const Particles& cloth(const Solver& solver) { return solver.m_cloth; }
};

}  // namespace twintailor::sim::xpbd

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr double side = 12.0;  // of each square sheet, in cm
constexpr double weightPulls = 981.0;
constexpr double inDegrees = 180.0 / std::numbers::pi;
constexpr double stepsASecond = 60.0;

uint32_t alongSide(double particles) { return static_cast<uint32_t>(std::lround(side / particles)); }

// A square sheet with a particle every `particles` cm.
PanelMesh sheet(double particles,
                double weight = 200.0) {
    PanelMesh panel;
    panel.particleDistance = particles;
    panel.weight = weight;
    panel.layerGap = apartWhenTouching(panel.thickness, panel.thickness);
    const uint32_t n = alongSide(particles);
    for (uint32_t row = 0; row <= n; ++row) {
        for (uint32_t column = 0; column <= n; ++column) {
            panel.points.push_back({column * particles, row * particles});
            if (row == n || column == n) {
                continue;
            }
            const uint32_t here = row * (n + 1) + column;
            const uint32_t right = here + 1;
            const uint32_t above = here + n + 1;
            const uint32_t across = above + 1;
            if ((row + column) % 2 == 1) {
                panel.triangles.insert(panel.triangles.end(), {{here, right, across}, {here, across, above}});
            } else {
                panel.triangles.insert(panel.triangles.end(), {{here, right, above}, {right, across, above}});
            }
        }
    }
    return panel;
}

// The same sheet with a crease down its middle.
PanelMesh creased(double particles,
                  double angle) {
    PanelMesh panel = sheet(particles);
    const uint32_t n = alongSide(particles);
    const uint32_t row = n + 1;
    panel.creases.emplace_back();
    panel.creases.back().start = {side / 2.0, 0.0};
    panel.creases.back().end = {side / 2.0, side};
    panel.creases.back().angle = panel.creases.back().endAngle = angle;
    panel.creases.back().hold = 1.0;
    for (uint32_t k = 0; k < n; ++k) {
        panel.hinges.push_back({k * row + n / 2, (k + 1) * row + n / 2, 0});
    }
    return panel;
}

// Puts the next panel where `place` says, going at `speed`.
void put(
    ClothMesh& mesh,
    Drape& drape,
    PanelMesh panel,
    const std::function<Vec3(Vec2)>& place,
    const std::function<Vec3(Vec3)>& speed = [](Vec3) { return Vec3{}; }) {
    drape.at.emplace_back();
    drape.speed.emplace_back();
    for (const Vec2 point : panel.points) {
        drape.at.back().push_back(place(point));
        drape.speed.back().push_back(speed(drape.at.back().back()));
    }
    mesh.panels.push_back(std::move(panel));
}

// How the cloth moves as a whole.
struct Whole {
    Vec3 moving{};         // of its middle, in cm/s
    Vec3 turning{};        // about its middle, in g cm²/s
    double inertia = 0.0;  // in g cm²
    double energy = 0.0;   // of what moves against the middle, in g cm²/s²

    double spin() const { return length(turning) / inertia * inDegrees; }  // in degrees a second
};

Whole whole(const Solver& solver) {
    const Particles& cloth = SolverParts::cloth(solver);
    Whole found;
    Vec3 middle{};
    double mass = 0.0;
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const double its = 1.0 / cloth.own[i];
        mass += its;
        middle = middle + cloth.at[i] * its;
        found.moving = found.moving + cloth.speed[i] * its;
    }
    middle = middle * (1.0 / mass);
    found.moving = found.moving * (1.0 / mass);
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const double its = 1.0 / cloth.own[i];
        const Vec3 from = cloth.at[i] - middle;
        const Vec3 against = cloth.speed[i] - found.moving;
        found.turning = found.turning + cross(from, against) * its;
        found.inertia += its * dot(from, from);
        found.energy += 0.5 * its * dot(against, against);
    }
    return found;
}

Behaviour inEmptySpace() {
    Behaviour behaviour;
    behaviour.airDrag = 0.0;
    return behaviour;
}

Body noBody() {
    Body body;
    body.floor = -1e7;
    return body;
}

// The cloth is sewn already, so that it is not held up to be sewn.
Solver loose(const ClothMesh& mesh,
             Drape drape) {
    for (uint32_t panel = 0; panel < mesh.panels.size(); ++panel) {
        drape.draped.push_back(panel);
    }
    Solver solver(mesh, drape, inEmptySpace());
    solver.countAsSewn();
    return solver;
}

struct Fallen {
    Whole before, after;
    double offSpeed = 0.0;    // how far the middle's speed is from the right one, the most after any step
    double mostEnergy = 0.0;  // after any step
};

Fallen fall(Solver& solver,
            int steps) {
    const Body body = noBody();
    Fallen fallen;
    fallen.before = whole(solver);
    for (int step = 1; step <= steps; ++step) {
        solver.step(body);
        fallen.after = whole(solver);
        const Vec3 right = fallen.before.moving - Vec3{0.0, weightPulls * step / stepsASecond, 0.0};
        fallen.offSpeed = std::max(fallen.offSpeed, length(fallen.after.moving - right));
        fallen.mostEnergy = std::max(fallen.mostEnergy, fallen.after.energy);
    }
    REQUIRE(solver.sound());
    return fallen;
}

// A number between -1/2 and 1/2, the same on every machine.
double shaken(uint32_t of) {
    of = (of ^ (of >> 16U)) * 0x45d9f3bU;
    of = (of ^ (of >> 16U)) * 0x45d9f3bU;
    return static_cast<double>((of ^ (of >> 16U)) % 10007U) / 10007.0 - 0.5;
}

Vec3 anyWay(uint32_t particle,
            double fast) {
    return Vec3{shaken(3 * particle), shaken(3 * particle + 1), shaken(3 * particle + 2)} * fast;
}

// How many pairs of triangles without a common particle go through each other, counted one by one.
std::size_t crossings(const ClothMesh& mesh,
                      const Solver& solver) {
    const std::vector<Vec3>& at = SolverParts::cloth(solver).at;
    std::vector<std::array<uint32_t, 3>> faces;
    uint32_t first = 0;
    for (const PanelMesh& panel : mesh.panels) {
        for (const auto& corners : panel.triangles) {
            faces.push_back({corners[0] + first, corners[1] + first, corners[2] + first});
        }
        first += static_cast<uint32_t>(panel.points.size());
    }
    const auto goesThrough = [&](uint32_t from, uint32_t to, const std::array<uint32_t, 3>& face) {
        const Vec3 a = at[face[0]];
        const Vec3 b = at[face[1]];
        const Vec3 c = at[face[2]];
        const Vec3 out = cross(b - a, c - a);
        const double before = dot(at[from] - a, out);
        const double behind = dot(at[to] - a, out);
        if (before * behind >= 0.0) {
            return false;
        }
        const Vec3 hit = at[from] + (at[to] - at[from]) * (before / (before - behind));
        return dot(cross(b - a, hit - a), out) > 0.0 && dot(cross(c - b, hit - b), out) > 0.0 && dot(cross(a - c, hit - c), out) > 0.0;
    };
    std::size_t found = 0;
    for (std::size_t i = 0; i < faces.size(); ++i) {
        for (std::size_t j = i + 1; j < faces.size(); ++j) {
            if (std::ranges::find_first_of(faces[i], faces[j]) != faces[i].end()) {
                continue;
            }
            bool through = false;
            for (std::size_t k = 0; k < 3; ++k) {
                through = through || goesThrough(faces[i][k], faces[i][(k + 1) % 3], faces[j]) ||
                          goesThrough(faces[j][k], faces[j][(k + 1) % 3], faces[i]);
            }
            found += through ? 1 : 0;
        }
    }
    return found;
}

}  // namespace

TEST_CASE("two loose sheets that meet in the air fall on as one weight") {
    const double particles = GENERATE(2.0, 1.0);
    const Vec3 flying = GENERATE(Vec3{}, Vec3{60, 0, 0});
    ClothMesh mesh;
    Drape drape;
    put(mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x, 300.0, p.y}; }, [&](Vec3) { return flying; });
    // Half beside the lower one, so that it turns the two when it meets it.
    put(
        mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x + side / 2.0, 300.5, p.y + 0.3}; },
        [&](Vec3) { return flying - Vec3{0, 40, 0}; });
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 15);
    const double lost = length(fallen.after.turning - fallen.before.turning) / length(fallen.before.turning);
    std::printf("      met in the air, %g cm: off by %.3f cm/s, %.1f %% of the turn lost\n", particles, fallen.offSpeed, 100.0 * lost);
    EXPECT(fallen.offSpeed < 0.05, "what one gives the other takes: the middle falls as if they had not met");
    EXPECT(lost < 0.02, "and the two turn on as one");
}

TEST_CASE("one loose sheet falls as its weight has it, however fast it flies") {
    const double particles = GENERATE(2.0, 1.0);
    const double flying = GENERATE(0.0, 200.0);
    ClothMesh mesh;
    Drape drape;
    put(mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x, 300.0, p.y}; }, [&](Vec3) { return Vec3{flying, 0, 0}; });
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 15);
    std::printf("      one sheet flying at %g cm/s, %g cm: off by %.3f cm/s\n", flying, particles, fallen.offSpeed);
    EXPECT(fallen.offSpeed < 0.05, "nothing is near it that could slow it");
}

TEST_CASE("a loose sheet that folds onto itself falls no slower for it") {
    const double particles = GENERATE(2.0, 1.0);
    ClothMesh mesh;
    Drape drape;
    // Lying double already, a little open, and pressed shut by its own speed.
    put(
        mesh, drape, sheet(particles),
        [](Vec2 p) {
            return Vec3{side / 2.0 - std::abs(p.x - side / 2.0), 300.0 + (p.x > side / 2.0 ? 0.3 : 0.0) + (p.x == side / 2.0 ? 0.15 : 0.0),
                        p.y};
        },
        [](Vec3 at) { return Vec3{0, at.y > 300.2 ? -30.0 : 0.0, 0}; });
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 15);
    std::printf("      lying double, %g cm: off by %.3f cm/s after 0.25 s\n", particles, fallen.offSpeed);
    EXPECT(fallen.offSpeed < 0.05, "cloth that touches itself falls like any other");
}

TEST_CASE("a crease that shuts in the air does not turn the cloth") {
    const double particles = GENERATE(2.0, 1.0);
    const double angle = GENERATE(90.0, 170.0);
    const double open = GENERATE(0.0, 60.0);
    ClothMesh mesh;
    Drape drape;
    const double half = 0.5 * open / inDegrees;
    put(mesh, drape, creased(particles, angle),
        [&](Vec2 p) { return Vec3{(p.x - side / 2.0) * std::cos(half), 300.0 + std::abs(p.x - side / 2.0) * std::sin(half), p.y}; });
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 15);
    std::printf("      crease of %g from %g degrees, %g cm: turns at %.1f degrees a second, off by %.3f cm/s\n", angle, open, particles,
                fallen.after.spin(), fallen.offSpeed);
    EXPECT(fallen.after.spin() < 1.0, "nothing outside the cloth turns it");
    EXPECT(fallen.offSpeed < 0.05, "nor pushes it");
}

TEST_CASE("a sheet that spins in the air spins on") {
    const double particles = GENERATE(2.0, 1.0);
    const double fast = GENERATE(5.0, 20.0);  // radians a second
    ClothMesh mesh;
    Drape drape;
    put(
        mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x - side / 2.0, 300.0, p.y - side / 2.0}; },
        [&](Vec3 at) { return Vec3{at.z, 0.0, -at.x} * fast; });
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 30);
    const double lost = 1.0 - length(fallen.after.turning) / length(fallen.before.turning);
    std::printf("      spinning at %g radians a second, %g cm: %.1f %% of the turn lost in 0.5 s\n", fast, particles, 100.0 * lost);
    EXPECT(std::abs(lost) < 0.02, "no air slows it");
}

TEST_CASE("sheets drawn together by their seam do not start to turn") {
    const double particles = GENERATE(2.0, 1.0);
    ClothMesh mesh;
    Drape drape;
    put(mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x, 300.0, p.y}; });
    put(mesh, drape, sheet(particles), [](Vec2 p) { return Vec3{p.x + side + 6.0, 303.0, p.y + 4.0}; });
    const uint32_t n = alongSide(particles);
    for (uint32_t k = 0; k <= n; ++k) {
        mesh.stitches.push_back({.panelA = 0, .pointA = k * (n + 1) + n, .panelB = 1, .pointB = k * (n + 1), .seam = {}});
    }
    Solver solver(mesh, drape, inEmptySpace());
    const Body body = noBody();
    for (int step = 0; step < 40; ++step) {
        solver.step(body);
    }
    REQUIRE(solver.sound());
    const double spin = whole(solver).spin();
    std::printf("      sewn together askew, %g cm: turn at %.1f degrees a second\n", particles, spin);
    EXPECT(spin < 1.0, "a thread pulls both its ends as hard");
}

TEST_CASE("shaken cloth never moves more than it was shaken") {
    const double particles = GENERATE(2.0, 1.0);
    const bool sewn = GENERATE(false, true);
    ClothMesh mesh;
    Drape drape;
    uint32_t particle = 0;
    const uint32_t n = alongSide(particles);
    for (uint32_t panel = 0; panel < (sewn ? 2U : 1U); ++panel) {
        put(
            mesh, drape, sheet(particles), [&](Vec2 p) { return Vec3{p.x + side * panel, 300.0, p.y}; },
            [&](Vec3) { return anyWay(particle++, 100.0) + Vec3{0.0, panel == 0 ? 0.0 : 100.0, 0.0}; });
    }
    for (uint32_t k = 0; sewn && k <= n; ++k) {
        mesh.stitches.push_back({.panelA = 0, .pointA = k * (n + 1) + n, .panelB = 1, .pointB = k * (n + 1), .seam = {}});
    }
    Solver solver = loose(mesh, drape);
    const Fallen fallen = fall(solver, 15);
    std::printf("      shaken%s, %g cm: energy %.0f, at most %.0f after a step\n", sewn ? " and swung on a seam" : "", particles,
                fallen.before.energy, fallen.mostEnergy);
    EXPECT(fallen.mostEnergy < 1.001 * fallen.before.energy, "threads, bends and touching cloth only take energy");
}

TEST_CASE("a sheet thrown at a held one does not go through it") {
    const double fast = GENERATE(150.0, 550.0);
    const int place = GENERATE(Catch::Generators::range(0, 4));
    ClothMesh mesh;
    Drape drape;
    put(mesh, drape, sheet(2.0), [](Vec2 p) { return Vec3{p.x, 100.0, p.y}; });
    put(
        mesh, drape, sheet(2.0), [&](Vec2 p) { return Vec3{p.x + 0.37 * place, 102.0 + 0.13 * place, p.y + 0.29 * place}; },
        [&](Vec3) { return Vec3{0, -fast, 0}; });
    Solver solver = loose(mesh, drape);
    for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
        const Vec2 p = mesh.panels[0].points[i];
        if (std::min({p.x, p.y, side - p.x, side - p.y}) < 1e-9) {
            solver.pin(0, i);
        }
    }
    const Body body;
    std::size_t most = 0;
    for (int step = 0; step < 15; ++step) {
        solver.step(body);
        most = std::max(most, crossings(mesh, solver));
    }
    REQUIRE(solver.sound());
    EXPECT(most == 0, "after no step does cloth go through cloth");
}

// Known not to hold (docs/known-limits.md): in 3 of the 12 starts of the wide crease. The tag is to go when it is cured.
TEST_CASE("a crease that shuts on a loose sheet leaves no cloth through cloth",
          "[!mayfail]") {
    const double angle = GENERATE(120.0, 175.0);
    int through = 0;
    constexpr int starts = 12;
    for (int start = 0; start < starts; ++start) {
        ClothMesh mesh;
        Drape drape;
        const double half = (20.0 + 3.0 * start) / inDegrees;
        put(mesh, drape, creased(2.0, angle),
            [&](Vec2 p) { return Vec3{(p.x - side / 2.0) * std::cos(half), 100.0 + std::abs(p.x - side / 2.0) * std::sin(half), p.y}; });
        put(mesh, drape, sheet(2.0, 100.0),
            [&](Vec2 p) { return Vec3{p.x - side / 2.0 + 0.3 * start, 100.6 + side / 2.0 * std::sin(half), p.y + 0.2 * start}; });
        Solver solver = loose(mesh, drape);
        REQUIRE(crossings(mesh, solver) == 0);
        const Body body;
        for (int step = 0; step < 25; ++step) {
            solver.step(body);
        }
        REQUIRE(solver.sound());
        through += crossings(mesh, solver) > 0 ? 1 : 0;
    }
    std::printf("      crease of %g shut on a sheet: cloth through cloth in %d of %d\n", angle, through, starts);
    EXPECT(through == 0, "the crease presses the sheet and does not go through it or itself");
}
