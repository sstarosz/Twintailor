#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

#include "Limb.h"
#include "Sheets.h"
#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

// Friction between cloth and cloth as Coulomb has it: no more than the friction of the two fabrics times what presses them
// together, and only as much as it takes while nothing slides. The fabrics' friction is 0.35.
namespace {

constexpr double weight = 981.0_cm_per_s2;
constexpr double friction = 0.35;
constexpr double halfTurn = std::numbers::pi;

Sheets withoutAirAndFloor(const std::vector<Sheet>& sheets) {
    Sheets made(sheets);
    made.environment.ground.enabled = false;
    made.environment.air.density = 0.0;
    made.begin();
    return made;
}

// A piece of cloth as the program meshes it, and where each place of its pattern lies as the run begins.
struct Cut {
    double wide = 0.0_cm, high = 0.0_cm, particleDistance = 1.0_cm;
    Fabric fabric{};
    Mobility mobility = Mobility::Dynamic;
    std::function<Vec3(Vec2)> lies{};
    bool sewnToARing = false;  // its left edge to its right one
};

struct Pieces {
    ClothRestShape restShape;
    Environment environment;
    SimulationWorld world;

    explicit Pieces(const std::vector<Cut>& cuts,
                    const cloth::Air& air = {}) {
        Document document;
        std::vector<PanelId> panels;
        for (const Cut& cut : cuts) {
            panels.push_back(
                document.add(Panel{.name = "cut", .particleDistance = cut.particleDistance, .fabric = document.add(cut.fabric)}));
            const OpRef<Rect> rect = document.add(panels.back(), Rect{.width = Expr(cut.wide), .height = Expr(cut.high)});
            if (cut.sewnToARing) {
                document.add(Seam::between({panels.back(), rect.left()}, {panels.back(), rect.right()}));
            }
        }
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        ClothMotion start{.panels = {}, .seconds = 1.0_s};
        for (std::size_t i = 0; i < cuts.size(); ++i) {
            PanelMesh& panel = mesh.panels[i];
            const Vec2 low{std::ranges::min(panel.points, {}, &Vec2::x).x, std::ranges::min(panel.points, {}, &Vec2::y).y};
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            for (const Vec2 point : panel.points) {
                motion.positions.push_back(cuts[i].lies(point - low));
            }
            motion.velocities.assign(motion.positions.size(), Vec3{});
            restShape.panels.push_back({.id = panel.panel,
                                        .mesh = std::make_shared<const PanelMesh>(std::move(panel)),
                                        .arrangement = {},
                                        .wearOrder = 0,
                                        .mobility = cuts[i].mobility});
        }
        restShape.stitches = mesh.stitches;
        environment.ground.enabled = false;
        environment.air = air;
        Scene scene{std::make_shared<const ClothRestShape>(restShape), environment};
        const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, start);
        world.restore(std::move(scene), from);
    }

    // The world is told of `environment` as it is now. What was pinned is not any more.
    void surround() { world.apply({std::make_shared<const ClothRestShape>(restShape), environment}); }

    double lowestOf(std::size_t piece,
                    const std::function<bool(Vec3)>& of) const {
        const Shared<ClothSnapshot> now = world.snapshot();
        double lowest = std::numeric_limits<double>::infinity();
        for (const Vec3 at : now->motion.panels[piece].positions) {
            lowest = of(at) ? std::min(lowest, at.y) : lowest;
        }
        return lowest;
    }
};

// A sleeve of 10 cm round an arm that is tilted by 20 degrees and then by 45, over the bare arm or over a long sleeve whose
// upper end is held: how far down the arm it goes in 0.2 s of the one, and then in 0.4 s of the other. It is 0.5 mm wider
// all round than what it touches, so it lies on more than the top of it: the cloth of a limp ring presses on a round arm with
// 1.77 times its weight (its lower part hangs in a catenary).
std::pair<double, double> slidesDownTheArm(double particleDistance,
                                           bool overASleeve) {
    constexpr double arm = 4.0_cm, looser = 0.05_cm;
    const double onArm = arm + Collider{}.clearance;
    // It starts wider by `open`, as far as its seam is not shut yet.
    const auto sleeve = [&](double radius, double open, double from, double length, double grips) {
        return Cut{.wide = 2.0 * halfTurn * radius,
                   .high = length,
                   .particleDistance = particleDistance,
                   .fabric = Fabric{.friction = grips},
                   .lies =
                       [=](Vec2 at) {
                           const double angle = at.x / (radius + open);
                           return Vec3{from + at.y, (radius + open) * std::cos(angle), (radius + open) * std::sin(angle)};
                       },
                   .sewnToARing = true};
    };
    std::vector<Cut> cuts;
    if (overASleeve) {
        cuts.push_back(sleeve(onArm, 0.0, -22.0, 46.0, friction));
    }
    cuts.push_back(sleeve(onArm + looser + (overASleeve ? 0.1_cm : 0.0), 0.3_cm, -18.0, 10.0, friction));
    Pieces worn(cuts, cloth::Air{.density = 0.0});
    const sim::Body body = sim::bodyFrom(twintailor::tests::limb({-30, 0, 0}, {60, 0, 0}, arm, arm, 48));
    worn.environment.colliders = {Collider{.geometry = body.field}};
    const auto turnTheArm = [&](double by) {
        worn.environment.gravity = {weight * std::sin(by), -weight * std::cos(by), 0.0};
        worn.surround();
        const std::vector<Vec3> under = worn.world.snapshot()->motion.panels[0].positions;
        for (uint32_t i = 0; overASleeve && i < under.size(); ++i) {
            if (under[i].x < -21.9) {
                worn.world.pin({worn.restShape.panels[0].id, i});
            }
        }
    };
    const auto middle = [&] {
        const Shared<ClothSnapshot> now = worn.world.snapshot();
        double sum = 0.0;
        for (const Vec3& at : now->motion.panels.back().positions) {
            sum += at.x;
        }
        return sum / static_cast<double>(now->motion.panels.back().positions.size());
    };
    const auto slidesIn = [&](int steps) {
        const double before = middle();
        for (int i = 0; i < steps; ++i) {
            worn.world.step({});
        }
        return middle() - before;
    };
    turnTheArm(0.0);
    slidesIn(40);
    turnTheArm(20.0 * halfTurn / 180.0);
    const double atTwenty = slidesIn(12);
    turnTheArm(45.0 * halfTurn / 180.0);
    return {atTwenty, slidesIn(24)};
}

}  // namespace

TEST_CASE("A sheet on cloth that slopes less than friction holds stays where it is",
          "[friction]") {
    // It holds up to the slope whose tangent is the friction: 19.3 degrees. It gives a little before it holds
    // (SolverSettings::gripGives), and once.
    for (const double particleDistance : {1.0_cm, 2.0_cm}) {
        for (const double slope : {5.0, 17.0}) {
            Sheets two = withoutAirAndFloor(
                {{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0, .slope = slope},
                 {.height = 50.1_cm, .side = 10.0_cm, .moved = {15.3, 14.7}, .particleDistance = particleDistance, .slope = slope}});
            const std::vector<Vec3> began = two.at(1);
            two.step(30);
            const std::vector<Vec3> after = two.at(1);
            two.step(90);
            CAPTURE(slope, particleDistance);
            CHECK(two.farthestSideways(1, began) < 0.05_cm);
            CHECK(two.farthestSideways(1, after) < 0.001_cm);
        }
    }
}

TEST_CASE("A sheet on cloth that slopes more than friction holds slides down it with the rest of its weight",
          "[friction]") {
    for (const double slope : {25.0, 35.0}) {
        Sheets two = withoutAirAndFloor({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0, .slope = slope},
                                         {.height = 50.1_cm, .side = 10.0_cm, .moved = {28.3, 14.7}, .slope = slope}});
        two.step(5);
        const Vec3 before = two.velocityOf(1);
        two.step(15);
        const double angle = slope * halfTurn / 180.0;
        const double gained = weight * (std::sin(angle) - friction * std::cos(angle)) * 0.25_s;
        CAPTURE(slope, gained, length(two.velocityOf(1) - before));
        CHECK(length(two.velocityOf(1) - before - Vec3{-std::cos(angle), -std::sin(angle), 0} * gained) < 0.05 * gained);
    }
}

TEST_CASE("A sheet that slides down cloth at more than four metres a second goes on as fast as its weight draws it",
          "[friction]") {
    // In a part of a step it goes over a whole triangle and more.
    const double angle = halfTurn / 4.0;
    const Vec3 down{std::cos(angle), -std::sin(angle), 0}, out{std::sin(angle), std::cos(angle), 0};
    for (const double grips : {0.0, friction}) {
        const Fabric fabric{.friction = grips};
        Pieces sheet({{.wide = 400.0_cm,
                       .high = 20.0_cm,
                       .particleDistance = 2.0_cm,
                       .fabric = fabric,
                       .mobility = Mobility::Frozen,
                       .lies = [&](Vec2 at) { return down * at.x + Vec3{0, 0, at.y}; }},
                      {.wide = 10.0_cm,
                       .high = 10.0_cm,
                       .particleDistance = 2.0_cm,
                       .fabric = fabric,
                       .lies = [&](Vec2 at) { return down * (at.x + 5.3) + out * 0.1 + Vec3{0, 0, at.y + 5.2}; }}},
                     cloth::Air{.density = 0.0});
        const double gained = weight * (std::sin(angle) - grips * std::cos(angle));  // each second
        const double seconds = 450.0 / gained;
        for (int i = 0; i < std::lround(seconds * 60.0); ++i) {
            sheet.world.step({});
        }
        const Shared<ClothSnapshot> now = sheet.world.snapshot();
        double mostOff = 0.0;
        for (const Vec3 velocity : now->motion.panels[1].velocities) {
            mostOff = std::max(mostOff, std::abs(dot(velocity, down) - 450.0));
        }
        CAPTURE(grips, mostOff);
        CHECK(mostOff < 0.05 * 450.0);
    }
}

TEST_CASE("A sheet that slides over a free one gives it its speed until both go the same way",
          "[friction]") {
    // The lower one is nine times as heavy and lies on cloth that grips nothing. Friction takes from the upper one
    // 0.35 x 981 cm/s each second and gives the lower one a ninth of it: after 0.1 s both go with a tenth of 38 cm/s.
    for (const double particleDistance : {1.0_cm, 2.0_cm}) {
        Sheets three = withoutAirAndFloor(
            {{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 60.0, .friction = 0.0},
             {.height = 50.1_cm, .side = 30.0, .moved = {15.0, 15.0}},
             {.height = 50.2_cm, .velocity = {38.0, 0, 0}, .side = 10.0_cm, .moved = {22.3, 24.7}, .particleDistance = particleDistance}});
        const Vec3 began = three.momentum();
        const double slows = friction * weight;
        for (const int steps : {3, 2}) {  // until 0.05 s and until 0.083 s
            three.step(steps);
            const double seconds = (steps == 3 ? 3.0 : 5.0) / 60.0;
            CAPTURE(particleDistance, seconds);
            CHECK(std::abs(three.velocityOf(2).x - (38.0 - slows * seconds)) < 1.5_cm_per_s);
            CHECK(std::abs(three.velocityOf(1).x - slows * seconds / 9.0) < 0.2_cm_per_s);
        }
        three.step(25);
        CHECK(std::abs(three.velocityOf(2).x - 3.8) < 0.1_cm_per_s);
        CHECK(std::abs(three.velocityOf(1).x - 3.8) < 0.1_cm_per_s);
        const Vec3 lost = three.momentum() - began;
        CHECK(std::hypot(lost.x, lost.z) < 0.01 * length(began));
    }
}

TEST_CASE("A sheet that moves in a stack takes along what lies under it and on it",
          "[friction]") {
    // On cloth that grips nothing. Only the lowest of three comes with a speed: friction hands it on until the three go
    // together, each with a third of it.
    Sheets stack = withoutAirAndFloor({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 60.0, .friction = 0.0},
                                       {.height = 50.1_cm, .velocity = {12.0, 0, 0}, .moved = {18.0, 20.0}},
                                       {.height = 50.2_cm, .moved = {18.3, 20.2}},
                                       {.height = 50.3_cm, .moved = {18.1, 20.3}}});
    stack.step(40);
    for (const std::size_t sheet : {1, 2, 3}) {
        CAPTURE(sheet);
        CHECK(std::abs(stack.velocityOf(sheet).x - 4.0) < 0.1_cm_per_s);
        CHECK(std::abs(stack.velocityOf(sheet).z) < 0.1_cm_per_s);
    }
}

TEST_CASE("A strip that hangs over round cloth holds with as much more on one side as friction bears",
          "[friction]") {
    // The rope over a post (Euler and Eytelwein), with the weight of what lies on the post: along it the pull grows by
    // friction x (pull / radius + weight x cosine), and by what the weight itself draws along.
    constexpr double radius = 4.1_cm;  // of the strip on a bar of 4 cm, both fabrics 1 mm thick
    constexpr double shorter = 5.0_cm;
    double longest = shorter;
    constexpr int parts = 2000;
    for (int i = 0; i < parts; ++i) {
        const double angle = -halfTurn / 2.0 + halfTurn * (i + 0.5) / parts;
        longest += halfTurn * radius / parts * (friction * (longest / radius + std::cos(angle)) - std::sin(angle));
    }
    for (const double part : {0.9, 1.1}) {
        constexpr double onBar = halfTurn * radius;
        const auto around = [](double along, double of) { return Vec3{of * std::sin(along / of), 50.0_cm + of * std::cos(along / of), 0}; };
        Pieces strip({{.wide = 1.96 * halfTurn * 4.0_cm,
                       .high = 6.0_cm,
                       .particleDistance = 0.5_cm,
                       .mobility = Mobility::Frozen,
                       .lies = [&](Vec2 at) { return around(at.x - 0.98 * halfTurn * 4.0_cm, 4.0_cm) + Vec3{0, 0, at.y - 3.0}; }},
                      {.wide = shorter + onBar + part * longest, .high = 3.0_cm, .lies = [&](Vec2 at) {
                           const double along = at.x - shorter - onBar / 2.0;
                           const Vec3 place = std::abs(along) < onBar / 2.0
                                                  ? around(along, radius)
                                                  : Vec3{std::copysign(radius, along), 50.0_cm - std::abs(along) + onBar / 2.0, 0};
                           return place + Vec3{0, 0, at.y - 1.5};
                       }}});
        const auto onTheLongSide = [](Vec3 at) { return at.x > 0.0; };
        const double began = strip.lowestOf(1, onTheLongSide);
        for (int i = 0; i < 60; ++i) {
            strip.world.step({});
        }
        const double sank = began - strip.lowestOf(1, onTheLongSide);
        CAPTURE(part, longest, sank);
        if (part < 1.0) {
            CHECK(sank < 0.1_cm);
        } else {
            CHECK(sank > 2.0_cm);
        }
    }
}

TEST_CASE("A waistband that is tight enough holds by friction, and one that is not slides down",
          "[friction]") {
    // A ring that is stretched by a part of its length presses on the post in it with its pull over the radius. Friction
    // times that bears its weight where it is stretched by weight x radius / (friction x stiffness) at least: 1.1 %.
    constexpr double post = 4.0_cm, radius = post + 0.1_cm;
    constexpr double gramsPerCm2 = 0.2;
    constexpr double stretchInPercent = 50.0;                                 // with 100 gf for each cm
    constexpr double stiffness = 100.0 * 981.0 / (stretchInPercent / 100.0);  // dyn/cm
    constexpr double least = gramsPerCm2 * weight * radius / (friction * stiffness);
    for (const double times : {0.6, 2.0}) {
        const double cut = 2.0 * halfTurn * radius / (1.0 + times * least);
        const auto around = [](double turn, double of, double high) { return Vec3{of * std::sin(turn), high, of * std::cos(turn)}; };
        Pieces band(
            {{.wide = 1.99 * halfTurn * post,
              .high = 20.0_cm,
              .particleDistance = 0.5_cm,
              .mobility = Mobility::Frozen,
              .lies = [&](Vec2 at) { return around(at.x / post, post, at.y); }},
             {.wide = cut,
              .high = 4.0_cm,
              .particleDistance = 0.5_cm,
              .fabric =
                  Fabric{
                      .weight = gramsPerCm2 * 1e4, .stretchWarp = stretchInPercent, .stretchWeft = stretchInPercent, .stretchBias = 10.0},
              .lies = [&](Vec2 at) { return around(2.0 * halfTurn * at.x / cut + 0.3, radius, 14.0_cm + at.y); },
              .sewnToARing = true}});
        const auto all = [](Vec3) { return true; };
        const double began = band.lowestOf(1, all);
        for (int i = 0; i < 30; ++i) {
            band.world.step({});
        }
        const double sank = began - band.lowestOf(1, all);
        // Sliding, 0.6 of its weight is borne: 0.4 x 981 cm/s² are left, which is 49 cm in 0.5 s.
        CAPTURE(times, least, sank);
        if (times > 1.0) {
            CHECK(sank < 0.1_cm);
        } else {
            CHECK(sank > 5.0_cm);
        }
    }
}

TEST_CASE("A sleeve slides down a sleeve as it slides down the bare arm",
          "[friction]") {
    const double right = 0.5 * weight * (1.0 - 1.77 * friction) * std::sqrt(0.5) * 0.4 * 0.4;
    // Cloth of 1 cm between its particles is a ring of flat pieces, each as far from round as the two sleeves are apart:
    // it brakes. docs/known-limits.md.
    for (const auto& [overASleeve, size, least] :
         {std::tuple{false, 1.0_cm, 0.9}, std::tuple{true, 1.0_cm, 0.5}, std::tuple{true, 0.7_cm, 0.85}}) {
        const auto [atTwenty, atFortyFive] = slidesDownTheArm(size, overASleeve);
        CAPTURE(overASleeve, size, right);
        CHECK(std::abs(atTwenty) < 0.1_cm);
        CHECK(atFortyFive > least * right);
        CHECK(atFortyFive < 1.1 * right);
    }
}

namespace {

// 20 cm of cloth, 12 of them over the edge of a flat sheet that does not move, let go from rest. 60 where it is never off.
int stepsUntilOffTheEdge(double grips,
                         double size,
                         Meshed meshed) {
    Sheets two =
        withoutAirAndFloor({{.height = 50.0_cm, .mobility = Mobility::Frozen, .friction = grips},
                            {.height = 50.1_cm, .moved = {12.0, 0}, .particleDistance = size, .meshed = meshed, .friction = grips}});
    int steps = 0;
    while (steps < 60 && std::ranges::any_of(two.at(1), [](Vec3 each) { return each.y > 49.9_cm; })) {
        two.step(1);
        ++steps;
    }
    return steps;
}

}  // namespace

TEST_CASE("A sheet with more than half of it over a sharp edge slides off against friction",
          "[friction]") {
    // 12 cm hang over the edge and 8 cm lie on it. Friction bears 0.35 x 8 cm of them, and round the edge 1.7 times that
    // (a quarter of a turn: e^(0.35 pi / 2)). It is off after 14 steps, and after 12 without friction: from
    // tests/rating/answers/strip_over_an_edge.py. The solver lets go of it later against friction (docs/known-limits.md).
    for (const auto& [grips, last] : {std::pair{0.0, 15}, std::pair{0.35, 55}}) {
        for (const auto& [size, meshed] :
             {std::pair{2.0_cm, Meshed::Evenly}, std::pair{2.0_cm, Meshed::InRows}, std::pair{1.0_cm, Meshed::Evenly},
              std::pair{1.0_cm, Meshed::InRows}, std::pair{0.5_cm, Meshed::InRows}}) {
            CAPTURE(grips, size, meshed);
            const int steps = stepsUntilOffTheEdge(grips, size, meshed);
            CHECK((steps >= 11 && steps <= last));
        }
    }
}

TEST_CASE("A sheet leaves a sharp edge against friction at most 2.3 times as late as it does by the equation",
          "[friction]") {
    constexpr double byTheEquation = 13.4;  // steps: tests/rating/answers/strip_over_an_edge.py 0.35 0.25 960
    for (const auto& [size, meshed] :
         {std::pair{2.0_cm, Meshed::Evenly}, std::pair{2.0_cm, Meshed::InRows}, std::pair{1.0_cm, Meshed::Evenly},
          std::pair{1.0_cm, Meshed::InRows}, std::pair{0.5_cm, Meshed::InRows}}) {
        const int steps = stepsUntilOffTheEdge(friction, size, meshed);
        CAPTURE(size, meshed, steps / byTheEquation);
        CHECK(steps > 0.9 * byTheEquation);
        CHECK(steps < 2.3 * byTheEquation);
    }
}

TEST_CASE("A sheet with less than a quarter of it over a sharp edge stays there by friction",
          "[friction]") {
    // 4 cm hang, and 16 cm lie: friction bears 0.35 x 16 cm of them on the flat alone.
    Sheets two = withoutAirAndFloor({{.height = 50.0_cm, .mobility = Mobility::Frozen},
                                     {.height = 50.1_cm, .moved = {4.0, 0}, .particleDistance = 1.0_cm, .meshed = Meshed::InRows}});
    const auto back = [&] { return std::ranges::min(two.at(1), {}, &Vec3::x).x; };
    const double began = back();
    // It slips a little while the end swings down, and then not at all.
    two.step(60);
    const double swung = back();
    CHECK(swung - began < 0.3_cm);
    two.step(120);
    CHECK(std::abs(back() - swung) < 0.001_cm);
}
