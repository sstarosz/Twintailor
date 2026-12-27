#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <numeric>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

// #315
TEST_CASE("a stiffer fabric bends less easily: hung over a bar, a stiff wool 5 mm thick folds round over a wider curve than a cotton") {
    // A strip 6 cm wide and 60 cm long laid across a bar 2 cm thick, 100 cm up, its middle on the bar.
    const auto hung = [](double thickness) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId panel = doc.add(Panel{.name = "strip"});
        doc.add(panel, Rect{.width = 6_cm, .height = 60_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 102, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Body bar = bodyFrom(tests::limb({-15, 100, 0}, {15, 100, 0}, 1, 1, 24));
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, bar, 12.0);  // a stiff cloth swings a while before it hangs still
        // How far apart its two sides hang, 10 cm under the bar.
        double front = 0.0;
        double back = 0.0;
        int inFront = 0;
        int behind = 0;
        for (const Vec3& p : cloth.positions()[0]) {
            if (std::abs(p.y - 90.0) > 1.0) {
                continue;
            }
            if (p.z > 0.0) {
                front += p.z, ++inFront;
            } else {
                back += p.z, ++behind;
            }
        }
        const double apart = inFront > 0 && behind > 0 ? front / inFront - back / behind : 0.0;
        std::printf("      %.0f mm cloth over a bar: its sides %.2f cm apart 10 cm under it, fastest %.2f cm/s\n", 10 * thickness, apart,
                    cloth.fastest());
        return std::pair{apart, cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto [cotton, cottonStill] = hung(0.1_cm);
    const auto [wool, woolStill] = hung(0.5_cm);
    EXPECT((cottonStill && woolStill), "both come to rest over the bar");
    EXPECT(cotton > 1.0, "the cloth hangs round the bar, on both sides of it");
    EXPECT(
        wool > cotton + 2.0,
        "the stiffer cloth folds round over a wider curve: its sides hang further apart than the thinner one's, by more than its thickness");
}

// A flap held at one end sags as a beam does: its free end drops by w L^4 / (8 B) for a small drop, w its
// weight over each square cm, L its length, B how hard it is to bend. It is how a fabric's stiffness is
// measured.
TEST_CASE(
    "a flap of cloth held at one end sags as a beam of its fabric's stiffness does, and somewhat further where the particles are far apart") {
    static constexpr double overhang = 4.0;  // cm past the held part
    const auto drop = [](double thickness, double particleDistance) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId panel = doc.add(Panel{.name = "flap"});
        doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        double held = 0.0;
        double free = 0.0;
        int heldCount = 0;
        int freeCount = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                held += cloth.positions()[0][point].y, ++heldCount;
            }
            if (flat.points[point].y < 1e-6) {
                free += cloth.positions()[0][point].y, ++freeCount;
            }
        }
        return held / heldCount - free / freeCount;
    };
    constexpr double weight = 0.02 * 981.0;  // over each square cm
    const double beam =
        weight * std::pow(overhang, 4) / (8.0 * 50.0 * 16.0);  // 50 g cm2/s2 is a cotton's 5 µN·m, and the 4 mm cloth is 16 times as stiff
    const double fine = drop(0.4_cm, 1_cm);
    const double coarse = drop(0.4_cm, 2_cm);
    const double thin = drop(0.1_cm, 1_cm);
    std::printf("      a 4 cm flap drops %.2f cm (1 cm mesh) and %.2f cm (2 cm) in 4 mm cloth, a beam %.2f cm; in 1 mm cloth %.2f cm\n",
                fine, coarse, beam, thin);
    EXPECT((fine > 0.6 * beam && fine < 1.5 * beam), "it sags about as far as a beam of its stiffness does");
    // The row of particles that is held cannot bend, so the bend at its line is only half resisted: two rows past it, that shows.
    EXPECT((coarse > 0.6 * beam && coarse < 1.8 * beam), "and somewhat further where the particles are far apart");
    EXPECT(thin > 3.0 * fine, "softer cloth is much easier to bend");
}

// A strip droops as a beam does: its end drops by w L^4 / (8 B) for a small drop, w its weight over each square cm, L
// its length, B how hard it is to bend. It is held along its middle line and not at an end, so that the bend at the line is
// whole however coarse the triangles are.
TEST_CASE("a strip held along its middle droops on both sides as a beam of its fabric's stiffness does, whatever the particles' distance") {
    static constexpr double side = 8.0;  // cm on each side of the line
    const auto drop = [](double stiffness, double particleDistance) {
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = stiffness, .stiffnessWeft = stiffness});
        const PanelId panel = doc.add(Panel{.name = "strip"});
        doc.add(panel, Rect{.width = 8_cm, .height = 16_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (std::abs(flat.points[point].y - side) < 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 6.0);
        double all = 0.0;
        int ends = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (std::abs(flat.points[point].y - side) > side - 1e-6) {
                all += 100.0 - cloth.positions()[0][point].y, ++ends;
            }
        }
        return all / ends;
    };
    const double beam = 0.02 * 981.0 * std::pow(side, 4) / (8.0 * 500.0 * 10.0);  // 10 g cm2/s2 is 1 µN·m
    const double fine = drop(500.0, 1_cm);
    const double coarse = drop(500.0, 2_cm);
    const double soft = drop(100.0, 1_cm);
    std::printf(
        "      a strip held along its middle droops %.2f cm (1 cm mesh) and %.2f cm (2 cm), a beam %.2f cm; five times as soft %.2f cm\n",
        fine, coarse, beam, soft);
    EXPECT((std::abs(fine / beam - 1.0) < 0.15), "it droops as far as a beam of its stiffness does");
    EXPECT((std::abs(coarse / beam - 1.0) < 0.25), "and about as far whatever the particles' distance");
    EXPECT(soft > 2.0 * fine, "softer cloth is much easier to bend");
}

TEST_CASE("a flap sags as a beam of its warp's stiffness where its warp hangs over, and of its weft's where its weft does") {
    static constexpr double overhang = 4.0;  // cm past the held part
    // How stiff a beam would be that sags as far.
    const auto measured = [](double warp, double weft, double grain) {
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = warp, .stiffnessWeft = weft});
        const PanelId panel = doc.add(Panel{.name = "flap", .grain = grain});
        doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        double free = 0.0;
        int count = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y < 1e-6) {
                free += cloth.positions()[0][point].y, ++count;
            }
        }
        return 0.02 * 981.0 * std::pow(overhang, 4) / (8.0 * (100.0 - free / std::max(count, 1))) / 10.0;  // in µN·m
    };
    const double even = measured(120.0, 120.0, 0.0);
    const double warp = measured(160.0, 80.0, 0.0);
    const double weft = measured(160.0, 80.0, 90.0);
    const double bias = measured(160.0, 80.0, 45.0);
    std::printf(
        "      a flap of 160 along its warp and 80 along its weft is as stiff as %.0f, %.0f and %.0f on the bias; one of 120 both ways as %.0f\n",
        warp, weft, bias, even);
    const double stiffer = measured(192.0, 48.0, 0.0);
    const double softer = measured(192.0, 48.0, 90.0);
    std::printf("      and one of 192 and 48 as %.0f and %.0f\n", stiffer, softer);
    EXPECT((even > 0.75 * 120.0), "beside the held part, which cannot bend, it does not give way");
    EXPECT((std::abs(warp / even - 160.0 / 120.0) < 0.1), "a third stiffer along the warp than halfway");
    EXPECT((std::abs(weft / even - 80.0 / 120.0) < 0.1), "a third softer along the weft");
    EXPECT((std::abs(bias / even - 1.0) < 0.1), "and halfway on the bias");
    EXPECT((stiffer > 2.5 * softer), "four times as stiff one way as the other, it is much stiffer that way");
}

TEST_CASE("cloth ten times as stiff along its warp as along its weft hangs as far over an edge as each says") {
    // How far down from the edge the end of a strip points that hangs 8 cm over it, in degrees.
    const auto hangs = [](double grain) {
        constexpr double over = 8.0;
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = 200.0, .stiffnessWeft = 20.0});
        const PanelId panel = doc.add(Panel{.name = "strip", .grain = grain});
        doc.add(panel, Rect{.width = 8_cm, .height = 14_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        Vec3 edge{};
        Vec3 end{};
        int edges = 0;
        int ends = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > over - 1e-6) {
                cloth.pin(0, point);
            }
            if (std::abs(flat.points[point].y - 14.0) < 1e-6) {
                edge = edge + cloth.positions()[0][point], ++edges;
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 5.0);
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y < 1e-6) {
                end = end + cloth.positions()[0][point], ++ends;
            }
        }
        const Vec3 way = end * (1.0 / ends) - edge * (1.0 / edges);
        return std::atan2(-way.y, std::hypot(way.x, way.z) - (14.0 - over)) * 180.0 / std::numbers::pi;
    };
    // A thin strip of 200 g/m² bent by its own weight, worked out without a limit to how far it bends.
    const double warp = hangs(0.0);
    const double weft = hangs(90.0);
    std::printf("      strips of 200 and 20 hang %.1f degrees down along the warp (right: 30.5) and %.1f along the weft (right: 74.9)\n",
                warp, weft);
    EXPECT((std::abs(warp - 30.5) < 5.0), "the strip along the warp hangs as one that stiff does");
    EXPECT((std::abs(weft - 74.9) < 5.0), "and the soft one along the weft is not held up by the stiff warp");
}

namespace {

// How far the free end of a flap cut from `fabric`, held for 4 cm and 4 cm long past that, hangs below the held
// one, beside a panel of a much heavier and stiffer cloth.
double droopOf(const Fabric& fabric) {
    Document doc;
    const PanelId beside = doc.add(Panel{
        .name = "beside", .fabric = doc.add(Fabric{.name = "other", .weight = 900.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
    doc.add(beside, Rect{.width = 12_cm, .height = 8_cm});
    doc.arrange(beside, Arrangement{.placed = true, .at = {50, 100, 0}, .tilt = 90});
    const PanelId panel = doc.add(Panel{.name = "flap", .fabric = doc.add(fabric)});
    doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const PanelMesh& flat = mesh.panels[1];
    double free = 0.0;
    int count = 0;
    for (uint32_t point = 0; point < flat.points.size(); ++point) {
        if (flat.points[point].y > 4.0 - 1e-6) {
            cloth.pin(1, point);
        }
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 4.0);
    for (uint32_t point = 0; point < flat.points.size(); ++point) {
        if (flat.points[point].y < 1e-6) {
            free += cloth.positions()[1][point].y, ++count;
        }
    }
    return 100.0 - free / count;
}

}  // namespace

TEST_CASE("each panel bends as its own fabric does, whatever the others are cut from: a heavier one sags more, a stiffer one less") {
    const double usual = droopOf({.weight = 200.0, .stiffnessWarp = 40.0, .stiffnessWeft = 40.0});
    const double heavy = droopOf({.weight = 400.0, .stiffnessWarp = 40.0, .stiffnessWeft = 40.0});
    const double stiff = droopOf({.weight = 200.0, .stiffnessWarp = 160.0, .stiffnessWeft = 160.0});
    const double both = droopOf({.weight = 400.0, .stiffnessWarp = 80.0, .stiffnessWeft = 80.0});
    std::printf("      a 4 cm flap drops %.2f cm in a canvas, %.2f cm twice as heavy, %.2f cm four times as stiff, %.2f cm twice both\n",
                usual, heavy, stiff, both);
    EXPECT((heavy > 1.15 * usual), "twice as heavy it sags more");
    EXPECT((stiff < 0.6 * usual), "four times as stiff it sags less");
    EXPECT((std::abs(both - usual) < 0.05 * usual), "twice as heavy and twice as stiff it sags as far: its own numbers alone count");
}

namespace {

// How much longer a strip 40 cm long and 8 cm wide gets hanging from its upper end, in %.
double longerOf(const Fabric& fabric,
                double grain,
                double particles = 2_cm) {
    Document doc;
    doc.set(FabricId{}, fabric);
    const PanelId strip = doc.add(Panel{.name = "strip", .grain = grain});
    doc.add(strip, Rect{.width = 8_cm, .height = 40_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 150, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
    Cloth cloth(mesh, arranged(doc, mesh));
    const std::vector<Vec2>& flat = mesh.panels[0].points;
    double top = -1e9;
    double low = 1e9;
    for (const Vec2 p : flat) {
        top = std::max(top, p.y);
    }
    for (uint32_t i = 0; i < flat.size(); ++i) {
        if (flat[i].y > top - 1e-6) {
            cloth.pin(0, i);
        }
    }
    run(cloth, Body{}, 6.0);
    double high = -1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        high = std::max(high, p.y), low = std::min(low, p.y);
    }
    return (high - low - 40.0) / 40.0 * 100.0;
}

}  // namespace

TEST_CASE("a strip stretches along its warp, its weft and its bias by as much as its fabric was measured to") {
    // It carries half its own weight of 2 kg/m2, 3.92 N for each metre of its width: a 25th of the 98.07 N/m
    // the threads are measured with, and 0.8 of the 4.9 N/m the bias is.
    const Fabric knit{.weight = 2000.0, .stretchWarp = 50.0, .stretchWeft = 100.0, .stretchBias = 0.0};
    const Fabric woven{.weight = 2000.0, .stretchWarp = 0.0, .stretchWeft = 0.0, .stretchBias = 5.0};
    const double warp = longerOf(knit, 0.0);
    const double weft = longerOf(knit, 90.0);
    const double straight = longerOf(woven, 0.0);
    const double bias = longerOf(woven, 45.0);
    const double other = longerOf(woven, -45.0);
    const double fine = longerOf(knit, 90.0, 1_cm);
    std::printf(
        "      a strip gets %.2f%% longer along the warp, %.2f%% along the weft (%.2f%% at 1 cm), %.2f%% on the straight, %.2f%% and %.2f%% on the bias\n",
        warp, weft, fine, straight, bias, other);
    EXPECT((std::abs(warp - 2.0) < 0.4), "along the warp, a 25th of 50%");
    EXPECT((std::abs(weft - 4.0) < 0.6), "turned a quarter, a 25th of the weft's 100%");
    EXPECT((std::abs(fine - 4.0) < 0.6), "with finer particles as much");
    EXPECT((straight < 0.5), "a woven cloth that gives on the bias alone does not give along its threads");
    EXPECT(
        (bias > 2.4 && bias < 4.2),
        "on the bias, near 0.8 of its 5%: less, as its pinned end cannot narrow and flat triangles whose threads do not give are stiffer than cloth");
    EXPECT((std::abs(other - bias) < 0.3), "on either bias alike");
}

TEST_CASE("cloth pulled far askew does not fly apart, however far") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Body nothing;
    nothing.floor = noGround;
    for (const double askew : {-8.0, -4.0, -2.0, -1.0, 1.0, 2.0, 4.0, 8.0}) {  // cm sideways for each cm up
        Placement start = arranged(doc, mesh);
        for (Vec3& p : start[0]) {
            p.x += askew * (p.y - 100.0);
        }
        Cloth cloth(mesh, start);
        run(cloth, nothing, 2.0);
        INFO("askew by " << askew);
        EXPECT((cloth.sound()), "every position is still a number");
    }
}

TEST_CASE("cloth pulled many times its length comes back whole, whatever its size and particle distance") {
    // The hand can pull a corner this far in a step or two. Eight sheets, each with its particles a little off
    // their places: one start alone can be lucky.
    for (const Vec3& longer : {Vec3{1, 12, 1}, Vec3{12, 12, 1}}) {
        int whole = 0;
        double fastest = 0.0;
        for (const double particleDistance : {1.5, 2.0}) {
            for (const double width : {16.0, 16.1, 16.2, 16.3}) {
                Document doc;
                const PanelId panel = doc.add(Panel{.name = "cloth"});
                doc.add(panel, Rect{.width = width, .height = 16_cm});
                doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
                const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
                Placement start = arranged(doc, mesh);
                for (std::size_t i = 0; i < start[0].size(); ++i) {
                    Vec3& p = start[0][i];
                    p = {p.x * longer.x, 100.0 + (p.y - 100.0) * longer.y, p.z};
                    p = p + Vec3{0.3 * std::sin(2.1 * static_cast<double>(i)), 0.0, 0.3 * std::cos(1.3 * static_cast<double>(i))};
                }
                Cloth cloth(mesh, start);
                Body nothing;
                nothing.floor = noGround;
                run(cloth, nothing, 0.7);
                const std::vector<Vec3> was = cloth.positions()[0];
                cloth.step(nothing);
                whole += static_cast<int>(cloth.sound());
                // Beside the fall of the whole sheet, which nothing holds.
                std::vector<Vec3> went;
                for (std::size_t i = 0; i < was.size(); ++i) {
                    went.push_back(cloth.positions()[0][i] - was[i]);
                }
                const Vec3 fall = std::accumulate(went.begin(), went.end(), Vec3{}) * (1.0 / static_cast<double>(went.size()));
                for (const Vec3& of : went) {
                    fastest = std::max(fastest, 60.0 * length(of - fall));
                }
            }
        }
        std::printf("      pulled %.0f times as wide and %.0f times as high: %d of 8 whole, the fastest goes %.0f cm/s beside the sheet\n",
                    longer.x, longer.y, whole, fastest);
        EXPECT(whole == 8, "every position of every sheet is still a number");
        EXPECT(fastest < 600.0, "and none is thrown away");
    }
}

TEST_CASE("a stiff flap let go from level stops swinging sooner the more its fabric damps, and sags the same in the end") {
    // How far its free end goes up and down in its second second, and how far it hangs below the held one after eight.
    struct Swung {
        double wide = 0.0, sags = 0.0;
    };
    const auto swing = [](double damping) {
        Document doc;
        doc.set(FabricId{}, Fabric{.weight = 350.0, .stiffnessWarp = 80.0, .stiffnessWeft = 80.0, .damping = damping});
        const PanelId panel = doc.add(Panel{.name = "flap"});
        doc.add(panel, Rect{.width = 12_cm, .height = 12_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > 8.0 - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        const auto freeEnd = [&] {
            double sum = 0.0;
            int count = 0;
            for (uint32_t point = 0; point < flat.points.size(); ++point) {
                if (flat.points[point].y < 1e-6) {
                    sum += cloth.positions()[0][point].y, ++count;
                }
            }
            return sum / std::max(count, 1);
        };
        run(cloth, nothing, 1.0);
        double low = 1e9;
        double high = -1e9;
        for (int step = 0; step < 60; ++step) {
            cloth.step(nothing);
            low = std::min(low, freeEnd()), high = std::max(high, freeEnd());
        }
        run(cloth, nothing, 6.0);
        return Swung{.wide = high - low, .sags = 100.0 - freeEnd()};
    };
    const Swung loose = swing(0.0);
    const Swung some = swing(40.0);
    const Swung much = swing(200.0);
    std::printf(
        "      in its second second a flap swings %.3f cm with no damping, %.3f cm with 40%%, %.3f cm with 200%%; it sags %.3f, %.3f and %.3f cm\n",
        loose.wide, some.wide, much.wide, loose.sags, some.sags, much.sags);
    EXPECT((some.wide < 0.8 * loose.wide && much.wide < some.wide), "each swings less than the one before");
    EXPECT((std::abs(some.sags - loose.sags) < 0.02 * loose.sags && std::abs(much.sags - loose.sags) < 0.02 * loose.sags),
           "and all sag as far");
}

TEST_CASE("cloth falls as fast as its weight and the air let it, alone and with other cloth close to it") {
    for (const int sheets : {1, 3}) {
        Document doc;
        const FabricId fabric = doc.add(Fabric{});
        for (int i = 0; i < sheets; ++i) {
            const PanelId sheet = doc.add(Panel{.name = "sheet", .fabric = fabric});
            doc.add(sheet, Rect{.width = 14_cm, .height = 14_cm});
            doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 400.0 + 0.5 * i, 0}, .tilt = 90});
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Placement start = arranged(doc, mesh);
        Cloth cloth(mesh, start);
        run(cloth, Body{}, 0.75);
        const double drag = Behaviour{}.airDrag;
        const double seconds = 0.75;
        const double right = 981.0 / drag * (seconds - (1.0 - std::exp(-drag * seconds)) / drag);
        for (int i = 0; i < sheets; ++i) {
            const double fallen = start[i].front().y - cloth.positions()[i].front().y;
            std::printf("      sheet %d of %d fell %.1f cm in %.2f s, %.1f is right\n", i + 1, sheets, fallen, seconds, right);
            EXPECT((std::abs(fallen - right) < 0.03 * right), "as far as anything falls in that time");
        }
        EXPECT((crossings(mesh, cloth.positions()) == 0), "and none goes through another");
    }
}

TEST_CASE("finer cloth stretches as little as coarser cloth under its own weight") {
    // A strip hanging from its top: with as many sub-steps at every particle distance, cloth at 0.5 cm hung
    // several times further past its length than cloth at 2 cm, and trousers at 0.5 cm slid off the body.
    const auto hangsBeyond = [](double distance) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "strip"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 6_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const EdgeParticles* top = mesh.panels[0].along(rect.top());
        for (const uint32_t point : top->points) {
            cloth.pin(0, point);
        }
        run(cloth, Body{}, 1.0);
        const double pinned = cloth.positions()[0][top->points.front()].y;
        double lowest = pinned;
        for (const Vec3& p : cloth.positions()[0]) {
            lowest = std::min(lowest, p.y);
        }
        return pinned - lowest - 30.0;
    };
    const double coarse = hangsBeyond(2_cm);
    const double fine = hangsBeyond(0.5_cm);
    std::printf("      hangs beyond its 30 cm: %.2f cm at 2 cm, %.2f cm at 0.5 cm\n", coarse, fine);
    EXPECT((fine < 1.5 * coarse + 0.1), "at 0.5 cm it hangs about as far past its length as at 2 cm");
}
