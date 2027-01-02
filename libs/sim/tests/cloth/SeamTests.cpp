#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

#include "Expect.h"
#include "Limb.h"
#include "Memory.h"
#include "Sheets.h"
#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::cloth;

namespace {

std::atomic<long> asked = 0;  // times this program asked for memory

}  // namespace

void* operator new(std::size_t size) {
    ++asked;
    if (void* made = std::malloc(size ? size : 1)) {
        return made;
    }
    throw std::bad_alloc();
}
// NOLINTBEGIN(readability-inconsistent-declaration-parameter-name): what is freed is named _Block by Windows
void operator delete(void* made) noexcept { giveBack(made); }
void operator delete(void* made,
                     std::size_t) noexcept {
    giveBack(made);
}
// NOLINTEND(readability-inconsistent-declaration-parameter-name)

namespace {

// Two upright pieces, 12 cm wide and 10 cm high, the lower edge of the first sewn to the upper edge of the second, which
// begins `gap` cm below.
struct TwoPieces {
    Document document;
    PanelId upper, lower;
    ClothRestShape restShape;
    Environment environment;
    ClothMotion start{.panels = {}, .seconds = 1.0_s};  // as cloth that is on its way: no arrangement puts it elsewhere
    SimulationWorld world;

    explicit TwoPieces(double gap,
                       const Fabric& ofUpper = {},
                       const Fabric& ofLower = {},
                       double fold = 0.0) {
        environment.ground.enabled = false;
        upper = document.add(Panel{.name = "upper", .particleDistance = 1_cm, .fabric = document.add(ofUpper)});
        lower = document.add(Panel{.name = "lower", .particleDistance = 1_cm, .fabric = document.add(ofLower)});
        const OpRef<Rect> above = document.add(upper, Rect{.width = 12_cm, .height = 10_cm});
        const OpRef<Rect> below = document.add(lower, Rect{.width = 12_cm, .height = 10_cm});
        Seam seam = Seam::between({upper, above.bottom()}, {lower, below.top()});
        seam.fold = fold;
        document.add(seam);
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        for (PanelMesh& panel : mesh.panels) {
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            const double top = std::ranges::max(panel.points, {}, &Vec2::y).y;
            const double middle = std::ranges::max(panel.points, {}, &Vec2::x).x - 6_cm;
            for (const Vec2 point : panel.points) {
                motion.positions.push_back({point.x - middle, point.y - top + (panel.panel == upper ? 10_cm : -gap), 0});
            }
            motion.velocities.assign(motion.positions.size(), Vec3{});
            restShape.panels.push_back({.id = panel.panel, .mesh = std::make_shared<const PanelMesh>(std::move(panel)), .arrangement = {}});
        }
        restShape.stitches = mesh.stitches;
        restore(start);
    }

    Scene scene() const { return {std::make_shared<const ClothRestShape>(restShape), environment}; }
    void restore(const ClothMotion& motion) {
        Scene next = scene();
        const auto from = std::make_shared<const ClothSnapshot>(next.restShape, motion);
        world.restore(std::move(next), from);
    }
    std::vector<Vec3> at(std::size_t panel) const { return world.snapshot()->motion.panels[panel].positions; }
    double widestStitch() const {
        const ClothMotion now = world.snapshot()->motion;
        double widest = 0.0;
        for (const Stitch& stitch : restShape.stitches) {
            widest = std::max(
                widest, length(now.panels[stitch.panelA].positions[stitch.pointA] - now.panels[stitch.panelB].positions[stitch.pointB]));
        }
        return widest;
    }
    // A third piece that lies flat at a height, its middle under the point halfway along the seam, or beside it by `aside`.
    // The world is not told of it yet.
    PanelId layFlat(double width,
                    double height,
                    const Fabric& fabric,
                    double aside = 0.0) {
        const PanelId id = document.add(Panel{.name = "between", .particleDistance = 1_cm, .fabric = document.add(fabric)});
        document.add(id, Rect{.width = width, .height = 6_cm});
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        PanelMesh& flat = *std::ranges::find(mesh.panels, id, &PanelMesh::panel);
        PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = id, .positions = {}, .velocities = {}});
        for (const Vec2 point : flat.points) {
            motion.positions.push_back({point.x - width / 2.0 + aside, height, point.y - 3_cm});
        }
        motion.velocities.assign(motion.positions.size(), Vec3{});
        restShape.panels.push_back({.id = id, .mesh = std::make_shared<const PanelMesh>(std::move(flat)), .arrangement = {}});
        return id;
    }
    // The upper edge of the first piece stays where it is.
    void pinTheTop() {
        for (uint32_t i = 0; i < start.panels[0].positions.size(); ++i) {
            if (start.panels[0].positions[i].y > 9.99_cm) {
                world.pin({upper, i});
            }
        }
    }
    void pinAll(PanelId panel) {
        for (uint32_t i = 0; i < restShape.find(panel)->mesh->points.size(); ++i) {
            world.pin({panel, i});
        }
    }
    Diagnostics stepUntilShut(int most = 240) {
        Diagnostics last;
        for (int i = 0; i < most; ++i) {
            last = world.step({});
            if (last.stitchesClosing == 0) {
                break;
            }
        }
        return last;
    }
};

// What each piece weighs times where its cloth is, over what all weighs.
Vec3 middleByWeight(const TwoPieces& cloth) {
    const ClothMotion now = cloth.world.snapshot()->motion;
    Vec3 sum;
    double all = 0.0;
    for (std::size_t p = 0; p < now.panels.size(); ++p) {
        const PanelMesh& mesh = *cloth.restShape.panels[p].mesh;
        for (const auto& [a, b, c] : mesh.triangles) {
            const double weighs = std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) * mesh.weight;
            const std::vector<Vec3>& at = now.panels[p].positions;
            sum = sum + (at[a] + at[b] + at[c]) * (weighs / 3.0);
            all += weighs;
        }
    }
    return sum * (1.0 / all);
}

}  // namespace

TEST_CASE("a seam closes by itself, and then its two particles are one") {
    TwoPieces cloth(5_cm);
    cloth.pinTheTop();
    const Diagnostics first = cloth.world.step({});
    REQUIRE(first.stitchesClosing == cloth.restShape.stitches.size());
    REQUIRE(first.stitchesShut == 0);
    const Diagnostics last = cloth.stepUntilShut();
    REQUIRE(last.stitchesClosing == 0);
    REQUIRE(last.stitchesWaiting == 0);
    REQUIRE(last.stitchesShut == cloth.restShape.stitches.size());
    // Each stitch leaves one particle less to simulate, and its two points are at one place to the last digit.
    REQUIRE(cloth.world.step({}).particles == first.particles - cloth.restShape.stitches.size());
    REQUIRE(cloth.widestStitch() == 0.0);
}

TEST_CASE("no pull opens a seam that is shut: the cloth gets longer") {
    TwoPieces cloth(0_cm);
    cloth.pinTheTop();
    cloth.world.step({});
    const std::vector<Vec3> lower = cloth.at(1);
    const auto lowest = static_cast<std::size_t>(std::ranges::min_element(lower, {}, &Vec3::y) - lower.begin());
    cloth.world.beginGrab({.panel = cloth.lower,
                           .materialPoint = cloth.restShape.panels[1].mesh->points[lowest],
                           .target = lower[lowest] - Vec3{0, 60_cm, 0}});
    for (int i = 0; i < 60; ++i) {
        cloth.world.step({});
        REQUIRE(cloth.widestStitch() == 0.0);
    }
    REQUIRE(cloth.at(1)[lowest].y < lower[lowest].y - 59_cm);
}

TEST_CASE("the hand can hold a particle of the seam itself, while it closes and when it is shut") {
    TwoPieces cloth(5_cm);
    cloth.pinTheTop();
    const Stitch stitch = cloth.restShape.stitches[cloth.restShape.stitches.size() / 2];
    const Vec3 there = cloth.at(0)[stitch.pointA] + Vec3{0, 0, 3_cm};
    cloth.world.beginGrab({.panel = cloth.lower, .materialPoint = cloth.restShape.panels[1].mesh->points[stitch.pointB], .target = there});
    REQUIRE(cloth.stepUntilShut().stitchesClosing == 0);
    REQUIRE(length(cloth.at(0)[stitch.pointA] - there) == 0.0);
    cloth.world.endGrab();
    for (int i = 0; i < 120; ++i) {
        cloth.world.step({});
    }
    REQUIRE(cloth.at(0)[stitch.pointA].z < 1_cm);
    REQUIRE(cloth.widestStitch() == 0.0);
}

TEST_CASE("a seam between pieces that nothing moves waits, and closes when one of them is let go") {
    TwoPieces cloth(5_cm);
    const auto hold = [&](Mobility ofUpper, Mobility ofLower) {
        cloth.restShape.panels[0].mobility = ofUpper;
        cloth.restShape.panels[1].mobility = ofLower;
        cloth.world.apply(cloth.scene());
    };
    SECTION("pinned") {
        cloth.pinAll(cloth.upper);
        cloth.pinAll(cloth.lower);
        const Diagnostics held = cloth.world.step({});
        REQUIRE(held.stitchesClosing == 0);
        REQUIRE(held.stitchesWaiting == cloth.restShape.stitches.size());
        REQUIRE(cloth.at(0) == cloth.start.panels[0].positions);
        REQUIRE(cloth.at(1) == cloth.start.panels[1].positions);
        REQUIRE(cloth.world.snapshot()->motion.panels[1].sewing[cloth.restShape.stitches[0].pointB] == Sewing::Waiting);
    }
    SECTION("frozen") {
        hold(Mobility::Frozen, Mobility::Frozen);
        const Diagnostics held = cloth.world.step({});
        REQUIRE(held.particles == 0);
        REQUIRE(held.stitchesWaiting == cloth.restShape.stitches.size());
        REQUIRE(waitingSeams(*cloth.world.snapshot()).size() == 1);
        REQUIRE(cloth.at(1) == cloth.start.panels[1].positions);
        hold(Mobility::Frozen, Mobility::Dynamic);
        REQUIRE(cloth.stepUntilShut().stitchesShut == cloth.restShape.stitches.size());
        REQUIRE(cloth.at(0) == cloth.start.panels[0].positions);
        REQUIRE(cloth.widestStitch() == 0.0);
        REQUIRE(waitingSeams(*cloth.world.snapshot()).empty());
        REQUIRE(cloth.world.snapshot()->motion.panels[0].sewing[cloth.restShape.stitches[0].pointA] == Sewing::Shut);
        hold(Mobility::Frozen, Mobility::Frozen);
        REQUIRE(cloth.world.step({}).stitchesShut == cloth.restShape.stitches.size());
    }
}

TEST_CASE("a seam that starts through an arm comes round it") {
    TwoPieces cloth(0_cm);
    constexpr double radius = 4.0_cm;
    const sim::Body arm = sim::bodyFrom(twintailor::tests::limb({-10, 0, 0}, {10, 0, 0}, radius, radius, 48));
    cloth.environment.colliders = {Collider{.geometry = arm.field}};
    // The held piece is in front of the arm, the free one behind it, and the way from edge to edge goes through its middle.
    ClothMotion start = cloth.start;
    for (Vec3& at : start.panels[0].positions) {
        at = at + Vec3{0, 0.5_cm, radius + 4_mm};
    }
    for (Vec3& at : start.panels[1].positions) {
        at = at - Vec3{0, 2_cm, radius + 4_mm};
    }
    cloth.restore(start);
    cloth.pinAll(cloth.upper);
    REQUIRE(cloth.stepUntilShut(120).stitchesClosing == 0);
    REQUIRE(cloth.widestStitch() == 0.0);
}

TEST_CASE("a point sewn to others of its own piece, as in a pleat and a dart, is shut with them soon and for good") {
    // To the two beside it, where the cloth between them would stand as a strut, and to one a little farther off, where the
    // cloth has to fold and the ends could swing past each other.
    for (const std::vector<std::size_t>& others : {std::vector<std::size_t>{1, 2}, std::vector<std::size_t>{5}}) {
        for (uint32_t point = 0; point < 40; point += 3) {
            CAPTURE(point, others);
            TwoPieces cloth(5_cm);
            const PanelMesh& mesh = *cloth.restShape.panels[1].mesh;
            std::vector<uint32_t> nearest(mesh.points.size());
            std::ranges::iota(nearest, 0U);
            std::ranges::sort(nearest, {}, [&](uint32_t other) { return length(mesh.points[other] - mesh.points[point]); });
            for (const std::size_t other : others) {
                cloth.restShape.stitches.push_back(Stitch{1, point, 1, nearest[other], {}});
            }
            cloth.restore(cloth.start);
            cloth.pinTheTop();
            REQUIRE(cloth.stepUntilShut(30).stitchesClosing == 0);
            REQUIRE(cloth.widestStitch() == 0.0);
        }
    }
}

TEST_CASE("a point sewn to others of its own piece is shut where the cloth is not flat too") {
    // As the test before, with cloth that is a little wavy: it can fold where it is sewn to itself, and need not go through
    // itself in its own plane.
    for (const std::vector<std::size_t>& others : {std::vector<std::size_t>{1, 2}, std::vector<std::size_t>{5}}) {
        for (const uint32_t point : {3U, 24U, 33U}) {
            CAPTURE(point, others);
            TwoPieces cloth(5_cm);
            const PanelMesh& mesh = *cloth.restShape.panels[1].mesh;
            std::vector<uint32_t> nearest(mesh.points.size());
            std::ranges::iota(nearest, 0U);
            std::ranges::sort(nearest, {}, [&](uint32_t other) { return length(mesh.points[other] - mesh.points[point]); });
            for (const std::size_t other : others) {
                cloth.restShape.stitches.push_back(Stitch{1, point, 1, nearest[other], {}});
            }
            ClothMotion wavy = cloth.start;
            for (PanelMotion& panel : wavy.panels) {
                for (Vec3& at : panel.positions) {
                    at.z = 0.05_cm * std::sin(1.3 * at.x + 0.7 * at.y);
                }
            }
            cloth.restore(wavy);
            cloth.pinTheTop();
            REQUIRE(cloth.stepUntilShut(30).stitchesClosing == 0);
            REQUIRE(cloth.widestStitch() == 0.0);
        }
    }
}

TEST_CASE("a seam does not shut through cloth that lies between its two edges") {
    // A third piece lies flat across the gap of 2 cm, halfway, wider than the seam is long, and is held.
    constexpr double heightBetween = -1_cm;
    TwoPieces cloth(2_cm);
    const PanelId between = cloth.layFlat(16_cm, heightBetween, {});
    cloth.restore(cloth.start);
    cloth.pinTheTop();
    cloth.pinAll(between);
    for (int step = 0; step < 20; ++step) {
        CAPTURE(step);
        const Diagnostics taken = cloth.world.step({});
        REQUIRE(taken.stitchesShut == 0);
        REQUIRE(std::ranges::all_of(cloth.at(0), [&](Vec3 at) { return at.y > heightBetween; }));
        REQUIRE(std::ranges::all_of(cloth.at(1), [&](Vec3 at) { return at.y < heightBetween; }));
    }
    // And the thread has drawn the edges as near as the cloth between lets them.
    REQUIRE(cloth.widestStitch() < 0.5_cm);
    // It carries them by its pressure, each as far from it as the two fabrics are thick, and there they rest.
    const double thickness = Fabric{}.thickness;
    REQUIRE(std::abs(cloth.widestStitch() - 2.0 * thickness) < 0.01_cm);
    const Diagnostics atRest = cloth.world.step({});
    REQUIRE(atRest.shortened.particlesPushed == 0);
    REQUIRE(atRest.shortened.particlesShortened == 0);
    REQUIRE(atRest.largestMove < 0.001_cm);
    // It is still a seam that wants to shut, and does once that cloth is taken away.
    REQUIRE(atRest.stitchesClosing == cloth.restShape.stitches.size());
    cloth.restShape.panels.pop_back();
    cloth.world.apply(cloth.scene());
    cloth.pinTheTop();
    REQUIRE(cloth.stepUntilShut(60).stitchesClosing == 0);
}

TEST_CASE("cloth between two edges that begin nearer than a seam needs to shut is not sewn through") {
    // The edges begin 0.4 mm apart, nearer than the 0.5 mm at which a stitch shuts, with a third piece halfway.
    constexpr double heightBetween = -0.02_cm;
    const Fabric thin{.thickness = 0.01_cm};
    TwoPieces cloth(0.04_cm, thin, thin);
    // Wider than the seam is long, and a strip so narrow that it lies between two stitches: no straight way from one end
    // of a stitch to the other meets it, but the cloth beside them does as they become one.
    double width = 16_cm, aside = 0.0;
    std::vector<double> acrossThePiece{-6_cm, -5_cm, -4_cm, -3_cm, -2_cm, -1_cm, 0_cm, 1_cm, 2_cm, 3_cm, 4_cm, 5_cm, 6_cm};  // each stitch
    SECTION("across the whole seam") {}
    SECTION("a strip between two stitches") {
        width = 0.4_cm, aside = 0.5_cm;
        acrossThePiece = {0.3_cm, 0.5_cm, 0.7_cm};
    }
    const PanelId between = cloth.layFlat(width, heightBetween, thin, aside);
    const std::size_t stitchesThere = width > 1_cm ? cloth.restShape.stitches.size() : 1;
    cloth.restore(cloth.start);
    const auto open = [&] {
        const ClothMotion now = cloth.world.snapshot()->motion;
        return std::ranges::count_if(cloth.restShape.stitches, [&](const Stitch& stitch) {
            return length(now.panels[stitch.panelA].positions[stitch.pointA] - now.panels[stitch.panelB].positions[stitch.pointB]) > 0.0;
        });
    };
    // Where an edge of the seam is at x, straight from one stitch to the next.
    const auto edgeAt = [&](PanelId panel, double x) {
        std::vector<Vec3> edge;
        for (const Stitch& stitch : cloth.restShape.stitches) {
            const bool first = cloth.restShape.panels[stitch.panelA].id == panel;
            edge.push_back(cloth.at(first ? stitch.panelA : stitch.panelB)[first ? stitch.pointA : stitch.pointB]);
        }
        std::ranges::sort(edge, {}, &Vec3::x);
        const auto last = std::clamp(std::ranges::lower_bound(edge, x, {}, &Vec3::x), edge.begin() + 1, edge.end() - 1);
        const Vec3 from = *(last - 1), to = *last;
        return from + (to - from) * ((x - from.x) / (to.x - from.x));
    };
    EXPECT((open() >= std::ssize(cloth.restShape.stitches)), "restoring sews nothing that was not sewn");
    cloth.pinTheTop();
    cloth.pinAll(between);
    for (int step = 0; step < 10; ++step) {
        CAPTURE(step);
        const Diagnostics taken = cloth.world.step({});
        REQUIRE(open() >= static_cast<std::ptrdiff_t>(stitchesThere));
        for (const double x : acrossThePiece) {
            CAPTURE(x);
            const Vec3 above = edgeAt(cloth.upper, x), below = edgeAt(cloth.lower, x);
            EXPECT((above.y > heightBetween && below.y < heightBetween), "the piece is between the two edges");
            EXPECT((std::abs(above.z) < 3_cm && std::abs(below.z) < 3_cm), "and neither went round it");
        }
        // An end that slid along the piece is farther from the other than a stitch needs to shut: it is not counted then.
        CHECK((taken.stitchesWithClothBetween > 0 && std::cmp_less_equal(taken.stitchesWithClothBetween, open())));
    }
}

namespace {

// Two sheets lie on a third, on the floor, and are to be sewn together along their edges 2 cm from each other. Between
// those stands a fold of the third.
struct SewnOverAFold {
    static constexpr double high = 3.0_cm;
    static constexpr double gramsPerArea = cloth::tests::Sheet{}.weight / 1e4;  // g/cm²
    cloth::tests::Sheets sheets{{cloth::tests::Sheet{.side = 14.0_cm, .particleDistance = 1.0_cm, .meshed = cloth::tests::Meshed::InRows},
                                 cloth::tests::Sheet{.side = 8.0_cm, .particleDistance = 1.0_cm, .meshed = cloth::tests::Meshed::InRows},
                                 cloth::tests::Sheet{.side = 8.0_cm, .particleDistance = 1.0_cm, .meshed = cloth::tests::Meshed::InRows}},
                                cloth::tests::Laid::Exactly};

    SewnOverAFold() {
        sheets.environment.ground.enabled = true;
        for (Vec3& at : sheets.start.panels[0].positions) {
            // From its middle 3 cm down on both sides, and then out along the floor.
            const double fromMiddle = at.x - 7.0_cm, side = fromMiddle < 0.0 ? -1.0 : 1.0, down = std::min(std::abs(fromMiddle), high);
            at = {side * (std::min(down, 0.1_cm) + std::abs(fromMiddle) - down), 0.1_cm + high - down, at.z - 7.0_cm};
        }
        for (const std::size_t sheet : {1U, 2U}) {
            for (Vec3& at : sheets.start.panels[sheet].positions) {
                at = {sheet == 1 ? at.x - 9.0_cm : at.x + 1.0_cm, 0.3_cm, at.z - 4.0_cm};
            }
        }
        for (uint32_t a = 0; a < sheets.start.panels[1].positions.size(); ++a) {
            for (uint32_t b = 0; b < sheets.start.panels[2].positions.size(); ++b) {
                if (std::abs(length(sheets.start.panels[1].positions[a] - sheets.start.panels[2].positions[b]) - 2.0_cm) < 1e-6) {
                    sheets.restShape.stitches.push_back({1, a, 2, b, {}});
                }
            }
        }
        sheets.begin();
    }
};

}  // namespace

TEST_CASE("a seam that closes over a fold of other cloth presses it down and shuts over it, and all lies still") {
    SewnOverAFold over;
    REQUIRE(over.sheets.restShape.stitches.size() == 9);
    CHECK(over.sheets.step(1).threadsOverCloth == 9);
    const Diagnostics last = over.sheets.step(119);
    CHECK(last.stitchesShut == 9);
    CHECK(last.crossingLines == 0);
    CHECK(last.threadsOverCloth == 0);
    CHECK(last.largestMove < 0.01_cm);
    // The fold is under the two sheets that are sewn: nothing of it stands between their edges any more.
    const ClothMotion now = over.sheets.world.snapshot()->motion;
    for (const Stitch& stitch : over.sheets.restShape.stitches) {
        const Vec3 sewn = now.panels[1].positions[stitch.pointA];
        for (const Vec3 each : now.panels[0].positions) {
            CHECK((std::hypot(each.x - sewn.x, each.z - sewn.z) > 0.5_cm || each.y < sewn.y));
        }
    }
}

TEST_CASE("a seam over a fold that nothing moves lifts its edges over it") {
    SewnOverAFold over;
    over.sheets.restShape.panels[0].mobility = Mobility::Frozen;
    over.sheets.begin();
    const Diagnostics last = over.sheets.step(120);
    CHECK(last.stitchesShut == 9);
    CHECK(last.crossingLines == 0);
    CHECK(last.largestMove < 0.01_cm);
    const ClothMotion now = over.sheets.world.snapshot()->motion;
    for (const Stitch& stitch : over.sheets.restShape.stitches) {
        CHECK(now.panels[1].positions[stitch.pointA].y > SewnOverAFold::high - 0.5_cm);
    }
}

// Each edge goes half the way of its thread, up over the fold, and is drawn no harder than seamGathers and its weight take its
// sheet along. So the seam gives the two no more than that work. One that squeezes its edges against the fold's sides gives
// them far more, and they fly off it.
TEST_CASE("a seam over a fold gives its cloth no more than the work of closing, however it starts") {
    for (const Mobility ofFold : {Mobility::Dynamic, Mobility::Frozen}) {
        for (const int start : {0, 1, 2, 3}) {
            CAPTURE(ofFold == Mobility::Frozen, start);
            SewnOverAFold over;
            over.sheets.restShape.panels[0].mobility = ofFold;
            double weighTogether = 0.0;  // g, the two sheets that are sewn
            for (const std::size_t sheet : {1U, 2U}) {
                std::vector<Vec3>& positions = over.sheets.start.panels[sheet].positions;
                for (std::size_t i = 0; i < positions.size(); ++i) {
                    positions[i].y += 1e-4_cm * std::sin(static_cast<double>(start) * static_cast<double>(7 * i + sheet));
                }
                weighTogether += std::reduce(over.sheets.areas[sheet].begin(), over.sheets.areas[sheet].end()) * over.gramsPerArea;
            }
            over.sheets.begin();
            const double gravity = length(over.sheets.environment.gravity);
            const auto energy = [&] {
                double sum = 0.0;  // erg
                const ClothMotion now = over.sheets.world.snapshot()->motion;
                for (std::size_t sheet = 0; sheet < now.panels.size(); ++sheet) {
                    for (std::size_t i = 0; i < now.panels[sheet].positions.size(); ++i) {
                        const Vec3 velocity = now.panels[sheet].velocities[i];
                        sum += over.sheets.areas[sheet][i] * over.gramsPerArea *
                               (dot(velocity, velocity) / 2.0 + gravity * now.panels[sheet].positions[i].y);
                    }
                }
                return sum;
            };
            const double atFirst = energy();
            const double wayOfAnEdge = std::hypot(SewnOverAFold::high, 1.0_cm);
            const double most = weighTogether * (gravity + SolverSettings{}.seamGathers) * wayOfAnEdge;
            double highest = 0.0;
            for (int step = 0; step < 40; ++step) {
                over.sheets.step(1);
                highest = std::max(highest, energy() - atFirst);
            }
            CHECK(highest < most);
        }
    }
}

TEST_CASE("a seam that can't reach over a fold goes through nothing, and shuts once it can") {
    // Of the two sheets only the 1 cm beside the seam is free: half as long again, it ends far below the crest.
    SewnOverAFold over;
    over.sheets.restShape.panels[0].mobility = Mobility::Frozen;
    over.sheets.begin();
    for (const std::size_t sheet : {1U, 2U}) {
        for (uint32_t i = 0; i < over.sheets.start.panels[sheet].positions.size(); ++i) {
            if (std::abs(over.sheets.start.panels[sheet].positions[i].x) > 1.9_cm) {
                over.sheets.world.pin({over.sheets.start.panels[sheet].id, i});
            }
        }
    }
    const Diagnostics held = over.sheets.step(120);
    CHECK(held.stitchesShut == 0);
    CHECK(held.crossingLines == 0);
    over.sheets.start = over.sheets.world.snapshot()->motion;
    over.sheets.begin();
    const Diagnostics last = over.sheets.step(120);
    CHECK(last.stitchesShut == 9);
    CHECK(last.crossingLines == 0);
    CHECK(last.largestMove < 0.01_cm);
}

// Two held sheets lie edge to edge, sewn to each other, their edges one place but for rounding. A third hangs beside them and is
// sewn to both, its middle point to the two corners that meet there.
TEST_CASE("a stitch shuts at the corner of two held sheets that touch but for rounding, and all lies still") {
    using cloth::tests::Sheet;
    const auto sheet = [](double side) { return Sheet{.side = side, .particleDistance = 1.0_cm, .meshed = cloth::tests::Meshed::InRows}; };
    for (const double apart : {0.0_cm, 2e-15_cm, 5e-15_cm}) {
        CAPTURE(apart);
        cloth::tests::Sheets sheets{{sheet(4.0_cm), sheet(4.0_cm), sheet(8.0_cm)}, cloth::tests::Laid::Exactly};
        constexpr double height = 20.0_cm;
        for (Vec3& at : sheets.start.panels[0].positions) {
            at = {at.x - 4.0_cm, height, at.z};
        }
        for (Vec3& at : sheets.start.panels[1].positions) {
            at = {at.x + apart, height, at.z};
        }
        for (Vec3& at : sheets.start.panels[2].positions) {
            at = {at.x - 4.0_cm, height - at.z, -1.0_cm};
        }
        const auto sew = [&](uint32_t a, uint32_t b, double wide) {
            const std::vector<Vec3>&ofA = sheets.start.panels[a].positions, &ofB = sheets.start.panels[b].positions;
            for (uint32_t i = 0; i < ofA.size(); ++i) {
                for (uint32_t j = 0; j < ofB.size(); ++j) {
                    if (std::abs(length(ofA[i] - ofB[j]) - wide) < 1e-6_cm) {
                        sheets.restShape.stitches.push_back({a, i, b, j, {}});
                    }
                }
            }
        };
        sew(0, 1, 0.0_cm);
        const std::size_t ofHeld = sheets.restShape.stitches.size();
        sew(0, 2, 1.0_cm);
        sew(1, 2, 1.0_cm);
        REQUIRE(sheets.restShape.stitches.size() == ofHeld + 10);
        sheets.begin();
        for (const std::size_t held : {0U, 1U}) {
            for (uint32_t i = 0; i < sheets.start.panels[held].positions.size(); ++i) {
                sheets.world.pin({sheets.start.panels[held].id, i});
            }
        }
        CHECK(sheets.step(30).stitchesClosing == 0);
        const ClothMotion now = sheets.world.snapshot()->motion;
        for (std::size_t i = ofHeld; i < sheets.restShape.stitches.size(); ++i) {
            const Stitch& stitch = sheets.restShape.stitches[i];
            CHECK(length(now.panels[stitch.panelA].positions[stitch.pointA] - now.panels[stitch.panelB].positions[stitch.pointB]) <
                  1e-9_cm);
        }
    }
}

TEST_CASE("a seam's fold turns the cloth to its side before the seam is shut") {
    double lowerGoes = 0.0;
    for (const double fold : {90.0, -90.0}) {
        TwoPieces cloth(8_mm, {}, {}, fold);
        cloth.pinAll(cloth.upper);
        while (cloth.world.step({}).stitchesShut == 0) {
        }
        const std::vector<Vec3> lower = cloth.at(1);
        const double goes = std::ranges::max(lower, {}, [](Vec3 at) { return std::abs(at.z); }).z;
        REQUIRE(std::abs(goes) > 0.2_mm);
        REQUIRE(goes * lowerGoes <= 0.0);
        lowerGoes = goes;
    }
}

TEST_CASE("sewing pushes the cloth nowhere: its middle by weight stays") {
    TwoPieces cloth(5_cm, Fabric{.weight = 100.0}, Fabric{.weight = 400.0});
    cloth.environment.gravity = {};
    cloth.environment.air = {.density = 0.0, .dragOnFace = 0.0, .dragAlongCloth = 0.0};
    cloth.restore(cloth.start);
    const Vec3 before = middleByWeight(cloth);
    REQUIRE(cloth.stepUntilShut().stitchesClosing == 0);
    for (int i = 0; i < 30; ++i) {
        cloth.world.step({});
    }
    // Of 5 cm. A solve that stops at its limit of iterations leaves a little of the seam's pull unanswered.
    REQUIRE(length(middleByWeight(cloth) - before) < 2_mm);
}

namespace {

// A waistband, 12 cm by 3 cm, and a strip of cotton that is longer, its upper edge gathered onto the band's lower one.
enum class AirAround : std::uint8_t { Still, None };
struct Waistband {
    Document document;
    ClothRestShape restShape;  // the band first
    Environment environment;
    SimulationWorld world;

    Waistband(const Fabric& ofBand,
              double stripLength,
              double particleDistance,
              AirAround air = AirAround::Still,
              const Fabric& ofStrip = {}) {
        const PanelId band = document.add(Panel{.name = "band", .particleDistance = particleDistance, .fabric = document.add(ofBand)});
        const PanelId strip = document.add(Panel{.name = "strip", .particleDistance = particleDistance, .fabric = document.add(ofStrip)});
        const OpRef<Rect> above = document.add(band, Rect{.width = 12_cm, .height = 3_cm});
        const OpRef<Rect> below = document.add(strip, Rect{.width = Expr(stripLength), .height = 8_cm});
        document.add(Seam::between({band, above.bottom()}, {strip, below.top()}));
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        ClothMotion start{.panels = {}, .seconds = 1.0_s};
        for (PanelMesh& panel : mesh.panels) {
            const auto [left, right] = std::ranges::minmax(panel.points, {}, &Vec2::x);
            const auto [low, high] = std::ranges::minmax(panel.points, {}, &Vec2::y);
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            for (const Vec2 point : panel.points) {
                const double x = point.x - (left.x + right.x) / 2.0;
                const double y = panel.panel == band ? point.y - low.y + 1_cm : point.y - high.y;
                motion.positions.push_back({x, y, 0.01_cm * std::sin(1.3 * x)});
            }
            motion.velocities.assign(motion.positions.size(), Vec3{});
            restShape.panels.push_back({.id = panel.panel, .mesh = std::make_shared<const PanelMesh>(std::move(panel)), .arrangement = {}});
        }
        restShape.stitches = mesh.stitches;
        environment.ground.enabled = false;
        environment.gravity = {};
        if (air == AirAround::None) {
            environment.air.density = 0.0;
        }
        restore(start);
    }

    void restore(const ClothMotion& motion) {
        Scene scene{std::make_shared<const ClothRestShape>(restShape), environment};
        const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, motion);
        world.restore(std::move(scene), from);
    }

    // Both fabrics weigh the same: each triangle counts by its area as cut, a third of it at each corner.
    Vec3 middleByWeight() const {
        const ClothMotion now = world.snapshot()->motion;
        Vec3 sum;
        double area = 0.0;
        for (std::size_t p = 0; p < restShape.panels.size(); ++p) {
            const PanelMesh& mesh = *restShape.panels[p].mesh;
            for (const auto& [a, b, c] : mesh.triangles) {
                const double its = std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 2.0;
                const std::vector<Vec3>& at = now.panels[p].positions;
                sum = sum + (at[a] + at[b] + at[c]) * (its / 3.0);
                area += its;
            }
        }
        return sum * (1.0 / area);
    }

    struct SewnEdge {
        double length = 0.0_cm, asCut = 0.0_cm;
    };
    SewnEdge lowerEdgeOfStrip() const {
        const std::vector<Vec3> now = world.snapshot()->motion.panels[1].positions;
        const std::vector<Vec2>& flat = restShape.panels[1].mesh->points;
        const double low = std::ranges::min(flat, {}, &Vec2::y).y;
        std::vector<std::pair<double, std::size_t>> along;
        for (std::size_t i = 0; i < flat.size(); ++i) {
            if (flat[i].y < low + 1e-6) {
                along.emplace_back(flat[i].x, i);
            }
        }
        std::ranges::sort(along);
        SewnEdge edge;
        for (std::size_t i = 1; i < along.size(); ++i) {
            edge.length += length(now[along[i].second] - now[along[i - 1].second]);
            edge.asCut += along[i].first - along[i - 1].first;
        }
        return edge;
    }
    double longestSide() const {  // over its length as cut
        const ClothMotion now = world.snapshot()->motion;
        double longest = 0.0;
        for (std::size_t p = 0; p < restShape.panels.size(); ++p) {
            const PanelMesh& mesh = *restShape.panels[p].mesh;
            for (const auto& corners : mesh.triangles) {
                for (std::size_t i = 0; i < 3; ++i) {
                    const uint32_t a = corners[i], b = corners[(i + 1) % 3];
                    longest = std::max(longest, length(now.panels[p].positions[a] - now.panels[p].positions[b]) /
                                                    length(mesh.points[a] - mesh.points[b]));
                }
            }
        }
        return longest;
    }
    SewnEdge sewnEdgeOfBand() const {
        const std::vector<Vec3> now = world.snapshot()->motion.panels[0].positions;
        const std::vector<Vec2>& flat = restShape.panels[0].mesh->points;
        SewnEdge edge;
        for (std::size_t i = 1; i < restShape.stitches.size(); ++i) {
            const uint32_t from = restShape.stitches[i - 1].pointA, to = restShape.stitches[i].pointA;
            edge.length += length(now[to] - now[from]);
            edge.asCut += length(flat[to] - flat[from]);
        }
        return edge;
    }
};

}  // namespace

TEST_CASE("a strip that is gathered onto a waistband that hardly gives leaves it as long as it was cut") {
    for (const double particleDistance : {2_cm, 1_cm}) {
        for (const double stripLength : {18_cm, 24_cm}) {
            CAPTURE(particleDistance, stripLength);
            Waistband cloth({.stretchWarp = 0.01, .stretchWeft = 0.02, .stretchBias = 0.012}, stripLength, particleDistance);
            Diagnostics last;
            for (int step = 0; step < 60; ++step) {
                last = cloth.world.step({});
            }
            REQUIRE(last.stitchesClosing == 0);
            const Waistband::SewnEdge edge = cloth.sewnEdgeOfBand();
            REQUIRE(std::abs(edge.asCut - 12_cm) < 1e-6);
            REQUIRE(std::abs(edge.length / edge.asCut - 1.0) < 0.01);
        }
    }
}

TEST_CASE("sewing moves no cloth as a whole: nothing outside it pulls") {
    // No weight, no air, no floor, nothing held: the middle of all of it by weight stays where it is (Newton's third law).
    for (const double stretch : {0.0, 0.01}) {
        CAPTURE(stretch);
        Fabric ofBand;
        if (stretch > 0.0) {
            ofBand.stretchWarp = ofBand.stretchWeft = ofBand.stretchBias = stretch;
        }
        Waistband cloth(ofBand, 18_cm, 1_cm, AirAround::None);
        const Vec3 before = cloth.middleByWeight();
        for (int step = 0; step < 60; ++step) {
            cloth.world.step({});
        }
        REQUIRE(cloth.sewnEdgeOfBand().length > 11_cm);
        REQUIRE(length(cloth.middleByWeight() - before) < 0.05_cm);
    }
}

TEST_CASE("a strip that is gathered onto a waistband of cotton leaves it as long as it was cut") {
    struct Case {
        double strip, particleDistance;
    };
    for (const auto& [strip, particleDistance] : {Case{15_cm, 1_cm}, Case{18_cm, 1_cm}, Case{24_cm, 1_cm}, Case{18_cm, 2_cm}}) {
        CAPTURE(strip, particleDistance);
        Waistband cloth({}, strip, particleDistance);
        Diagnostics last;
        for (int step = 0; step < 60; ++step) {
            last = cloth.world.step({});
        }
        REQUIRE(last.stitchesClosing == 0);
        const Waistband::SewnEdge edge = cloth.sewnEdgeOfBand();
        REQUIRE(std::abs(edge.length / edge.asCut - 1.0) < 0.02);
        // Away from the seam all of the strip's cloth is still there: its lower edge is as long as it was cut.
        REQUIRE(std::abs(cloth.lowerEdgeOfStrip().length / strip - 1.0) < 0.02);
        // And no cloth is pulled longer than a twentieth anywhere for it.
        REQUIRE(cloth.longestSide() < 1.05);
    }
}

// To lay canvas in folds of a centimetre takes (2 pi / 1 cm)² times its bending stiffness, 40 N on each metre: 0.8 N on the
// 2 cm beside the seam. To stretch the whole band by 8 % takes 0.5 N. So the band gives, as an elastic does that a hand
// draws out to a stiff piece while it is sewn, and the canvas stays as long as it was.
TEST_CASE("stiff cloth that is sewn to a shorter stretchy band stays as long as it was cut, and the band gives") {
    const Fabric stretchy{.stiffnessWarp = 2, .stiffnessWeft = 2, .stretchWarp = 50, .stretchWeft = 50, .stretchBias = 20};
    const Fabric canvas{
        .weight = 400, .stiffnessWarp = 100, .stiffnessWeft = 100, .stretchWarp = 0.3, .stretchWeft = 0.5, .stretchBias = 0.4};
    constexpr double strip = 13_cm;
    for (const double particleDistance : {2_cm, 1_cm, 0.5_cm}) {
        CAPTURE(particleDistance);
        Waistband cloth(stretchy, strip, particleDistance, AirAround::Still, canvas);
        Diagnostics last;
        for (int step = 0; step < 90; ++step) {
            last = cloth.world.step({});
        }
        REQUIRE(last.stitchesClosing == 0);
        // Both edges are one line: the band's is as long as the canvas was cut.
        REQUIRE(std::abs(cloth.sewnEdgeOfBand().length / strip - 1.0) < 0.01);
    }
}

// Two pieces that lie flat once they are sewn were cut so that nothing is strained: a round piece in the hole it was cut
// from, whose edges are curved and as long as each other.
TEST_CASE("a round piece that is sewn into its own hole lies flat, and none of its cloth is squeezed or pulled") {
    for (const double particleDistance : {2_cm, 1_cm}) {
        CAPTURE(particleDistance);
        constexpr double radius = 5_cm, sweep = 120.0_deg;
        Document document;
        const PanelId ring = document.add(Panel{.name = "ring", .particleDistance = particleDistance});
        const PanelId piece = document.add(Panel{.name = "piece", .particleDistance = particleDistance});
        const OpRef<RingSector> hole =
            document.add(ring, RingSector{.innerLength = Expr(radius * radians(sweep)), .sweep = Expr(sweep), .depth = 6_cm});
        const OpRef<Circle> round = document.add(piece, Circle{.radius = Expr(radius), .sweep = Expr(sweep)});
        document.add(Seam::between({ring, hole.inner()}, {piece, round.arc()}));
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        ClothRestShape restShape;
        ClothMotion start{.panels = {}, .seconds = 1.0_s};
        for (PanelMesh& panel : mesh.panels) {
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            for (const Vec2 point : panel.points) {
                motion.positions.push_back({point.x, point.y - (panel.panel == ring ? 1_cm : 0_cm), 0.01_cm * std::sin(1.3 * point.x)});
            }
            motion.velocities.assign(motion.positions.size(), Vec3{});
            restShape.panels.push_back({.id = panel.panel, .mesh = std::make_shared<const PanelMesh>(std::move(panel)), .arrangement = {}});
        }
        restShape.stitches = mesh.stitches;
        Environment environment;
        environment.ground.enabled = false;
        environment.gravity = {};
        Scene scene{std::make_shared<const ClothRestShape>(restShape), environment};
        const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, start);
        SimulationWorld world;
        world.restore(std::move(scene), from);
        Diagnostics last;
        for (int step = 0; step < 120; ++step) {
            last = world.step({});
        }
        REQUIRE(last.stitchesClosing == 0);
        const ClothMotion now = world.snapshot()->motion;
        double shortest = 1.0, longest = 1.0;  // of any side of a triangle, over its length as cut
        for (std::size_t p = 0; p < restShape.panels.size(); ++p) {
            const PanelMesh& cut = *restShape.panels[p].mesh;
            for (const auto& corners : cut.triangles) {
                for (std::size_t i = 0; i < 3; ++i) {
                    const uint32_t a = corners[i], b = corners[(i + 1) % 3];
                    const double is =
                        length(now.panels[p].positions[a] - now.panels[p].positions[b]) / length(cut.points[a] - cut.points[b]);
                    shortest = std::min(shortest, is), longest = std::max(longest, is);
                }
            }
        }
        CHECK(shortest > 0.995);
        CHECK(longest < 1.005);
    }
}

// The folds right at the seam lie close beside each other, and nothing but their weight moves them. Now and then one of them
// snaps over, for a part of a second and at up to 5 cm/s: in 9 of 16 starts that differ by a fiftieth of a millimetre, at any
// time within the first 6 seconds. So one step says nothing, and the middle one of half a second of steps has to be slow.
TEST_CASE("a strip that is gathered onto a waistband comes to rest") {
    struct Case {
        double strip, particleDistance;
    };
    for (const auto& [strip, particleDistance] : {Case{18_cm, 1_cm}, Case{24_cm, 1_cm}, Case{24_cm, 0.5_cm}}) {
        CAPTURE(strip, particleDistance);
        Waistband cloth({}, strip, particleDistance);
        for (int step = 0; step < 240; ++step) {
            cloth.world.step({});
        }
        std::array<double, 31> fastest{};  // cm/s, in each step
        ClothMotion before = cloth.world.snapshot()->motion;
        for (double& inThisStep : fastest) {
            cloth.world.step({});
            ClothMotion after = cloth.world.snapshot()->motion;
            for (std::size_t p = 0; p < after.panels.size(); ++p) {
                for (std::size_t i = 0; i < after.panels[p].positions.size(); ++i) {
                    inThisStep = std::max(inThisStep, length(after.panels[p].positions[i] - before.panels[p].positions[i]) * 60.0);
                }
            }
            before = std::move(after);
        }
        std::ranges::nth_element(fastest, fastest.begin() + fastest.size() / 2);
        CHECK(fastest[fastest.size() / 2] < 1.0);
    }
}

TEST_CASE("cloth that was gathered and is taken up again lies as it lay") {
    Waistband cloth({}, 18_cm, 1_cm);
    for (int step = 0; step < 240; ++step) {
        cloth.world.step({});
    }
    const Shared<ClothSnapshot> kept = cloth.world.snapshot();
    Waistband again({}, 18_cm, 1_cm);
    again.restore(kept->motion);
    for (int step = 0; step < 5; ++step) {
        cloth.world.step({});
        again.world.step({});
    }
    const ClothMotion one = cloth.world.snapshot()->motion, other = again.world.snapshot()->motion;
    for (std::size_t p = 0; p < 2; ++p) {
        for (std::size_t i = 0; i < one.panels[p].positions.size(); ++i) {
            REQUIRE(length(one.panels[p].positions[i] - other.panels[p].positions[i]) < 0.05_cm);
        }
    }
}

TEST_CASE("a drape that was sewn is sewn when it is taken up again, and goes on as it would have") {
    TwoPieces cloth(5_cm);
    cloth.pinTheTop();
    cloth.stepUntilShut();
    const Shared<ClothSnapshot> kept = cloth.world.snapshot();
    TwoPieces again(5_cm);
    again.restore(kept->motion);
    again.pinTheTop();
    REQUIRE(again.world.step({}).stitchesShut == cloth.restShape.stitches.size());
    cloth.world.step({});
    double apart = 0.0;
    for (std::size_t p = 0; p < 2; ++p) {
        const std::vector<Vec3> one = cloth.at(p);
        const std::vector<Vec3> other = again.at(p);
        for (std::size_t i = 0; i < one.size(); ++i) {
            apart = std::max(apart, length(one[i] - other[i]));
        }
    }
    REQUIRE(apart < 0.01_cm);
}

TEST_CASE("a panel that is laid anew is open again, and its seam closes again") {
    TwoPieces cloth(0_cm);
    cloth.pinTheTop();
    REQUIRE(cloth.world.step({}).stitchesShut == cloth.restShape.stitches.size());
    cloth.restShape.panels[1].arrangement = {.placed = true, .at = {0, -20_cm, 0}};
    cloth.world.apply(cloth.scene());
    const PanelId lower = cloth.lower;
    cloth.world.resetPanels(std::span(&lower, 1));
    REQUIRE(cloth.widestStitch() > 1_cm);
    REQUIRE(cloth.world.step({}).stitchesShut < cloth.restShape.stitches.size());
}

TEST_CASE("a step asks for no memory, while seams close and when they are shut") {
    TwoPieces cloth(5_cm);
    cloth.pinTheTop();
    cloth.world.step({});  // the first one after a pin was added may
    const long before = asked;
    const Diagnostics last = cloth.stepUntilShut();
    for (int i = 0; i < 10; ++i) {
        cloth.world.step({});
    }
    const long after = asked;
    REQUIRE(last.stitchesShut == cloth.restShape.stitches.size());
    REQUIRE(after == before);
}

TEST_CASE("a step asks for no memory while threads press a fold of other cloth down") {
    // The second time nothing is more than it was before.
    SewnOverAFold over;
    over.sheets.step(6);
    over.sheets.begin();
    over.sheets.step(1);
    const long before = asked;
    const Diagnostics taken = over.sheets.step(1);
    over.sheets.step(3);
    const long after = asked;
    CHECK(taken.threadsOverCloth > 0);
    CHECK(after == before);
}

TEST_CASE("a step asks for no memory while cloth lies on cloth, on the floor or under it") {
    using cloth::tests::Sheet;
    const auto sheet = [](double height, Mobility mobility = Mobility::Dynamic, double aside = 0.0_cm) {
        return Sheet{.height = height, .mobility = mobility, .side = 10.0_cm, .moved = {aside, 0.0_cm}};
    };
    const auto frozen = Mobility::Frozen;
    enum class Floor : std::uint8_t { None, There };
    struct Lying {
        const char* what;
        std::vector<Sheet> sheets;
        Floor floor = Floor::None;
        bool keepsPressure = true;
    };
    const std::vector<Lying> all{
        {"one sheet on a frozen one", {sheet(50.0_cm, frozen), sheet(53.0_cm)}},
        {"the same, each step from no pressure", {sheet(50.0_cm, frozen), sheet(53.0_cm)}, Floor::None, false},
        {"two that move on a frozen one", {sheet(50.0_cm, frozen), sheet(51.0_cm), sheet(52.0_cm)}},
        {"two piles apart, each with sheets of both halves of the list",
         {sheet(50.0_cm, frozen), sheet(50.0_cm, frozen, 40.0_cm), sheet(51.0_cm), sheet(51.0_cm, Mobility::Dynamic, 40.0_cm),
          sheet(52.0_cm), sheet(52.0_cm, Mobility::Dynamic, 40.0_cm)}},
        {"on the floor", {sheet(1.0_cm), sheet(2.0_cm)}, Floor::There},
    };
    for (const Lying& lying : all) {
        CAPTURE(lying.what);
        cloth::tests::Sheets sheets(lying.sheets);
        sheets.environment.ground.enabled = lying.floor == Floor::There;
        sheets.environment.air.density = 0.0;
        sheets.begin();
        SolverSettings settings;
        settings.pressureBegins = lying.keepsPressure ? settings.pressureBegins : SolverSettings::PressureBegins::AtNothing;
        sheets.step(55, settings);
        const long before = asked;
        const Diagnostics last = sheets.step(12, settings);
        const long after = asked;
        CHECK(last.pairsNear > 0);
        CHECK(after == before);
    }
    {
        CAPTURE("on the sharp edges of a body");
        // A tent of two slopes, its ridge along z.
        BodySurface tent{.points = {{5, 50, -5}, {5, 50, 15}, {-1, 40, -5}, {-1, 40, 15}, {11, 40, -5}, {11, 40, 15}},
                         .triangles = {{0, 2, 1}, {1, 2, 3}, {0, 1, 4}, {1, 5, 4}, {0, 4, 2}, {1, 3, 5}, {2, 4, 3}, {3, 4, 5}}};
        cloth::tests::Sheets on({sheet(51.0_cm)});
        on.environment.ground.enabled = false;
        on.environment.colliders = {{.geometry = sim::bodyFrom(tent).field}};
        on.begin();
        on.step(55);
        const long before = asked;
        const Diagnostics last = on.step(12);
        const long after = asked;
        CHECK(last.contactsPressing > 0);
        CHECK(after == before);
    }
    CAPTURE("under the floor, brought out a little each step");
    cloth::tests::Sheets under({sheet(-20.0_cm)});
    under.environment.ground.enabled = true;
    under.begin();
    under.step(1);
    const long before = asked;
    const Diagnostics last = under.step(5);
    const long after = asked;
    CHECK(last.broughtOut > 0);
    CHECK(after == before);
}

TEST_CASE("a fabric with less stretch on the bias than its threads alone make there does not fly apart") {
    const Fabric odd{.weight = 2000.0, .stretchWarp = 100.0, .stretchWeft = 100.0, .stretchBias = 1.2};
    TwoPieces cloth(1_cm, odd, odd);
    cloth.pinTheTop();
    for (int i = 0; i < 120; ++i) {
        REQUIRE(cloth.world.step({}).largestMove < 5_cm);
    }
}
