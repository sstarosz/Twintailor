// Unit tests of ClothAgainstCloth.cpp: cloth kept from passing through cloth.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("cloth does not pass through cloth")
{
    // Two sheets lying flat, one 10 cm above the other, dropped onto the floor; the upper one is smaller and off-centre.
    Document doc;
    PanelId lower = doc.add(Panel{.name = "lower"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const auto settle = [&](bool collides) {
        Fabric fabric;
        fabric.collidesWithItself = collides;
        Cloth cloth(mesh, arranged(doc, mesh), fabric);
        run(cloth, Body{}, 3.0);
        return cloth;
    };
    const Cloth with = settle(true), without = settle(false);
    const auto closest = [&](const Cloth& cloth) {
        double nearest = 1e9;
        for (const Vec3& a : cloth.positions()[1])
            for (const Vec3& b : cloth.positions()[0]) nearest = std::min(nearest, length(a - b));
        return nearest;
    };
    const auto meanHeight = [](const Cloth& cloth, std::size_t panel) {
        double sum = 0.0;
        for (const Vec3& p : cloth.positions()[panel]) sum += p.y;
        return sum / cloth.positions()[panel].size();
    };
    std::printf("      two sheets: closest particles %.2f cm apart (%.2f without), upper rests %.2f cm above the lower, fastest %.2f cm/s\n", closest(with),
                closest(without), meanHeight(with, 1) - meanHeight(with, 0), with.fastest());
    EXPECT((with.sound() && with.fastest() < 2.0), "both sheets come to rest");
    EXPECT((closest(with) > 1.1), "no particle of one is closer than the cloth's thickness to the other");
    EXPECT((meanHeight(with, 1) - meanHeight(with, 0) > 0.8), "the upper sheet lies on the lower one");
    EXPECT((closest(without) < 0.5), "switched off, the sheets end up in the same place");
    EXPECT((worstStretch(mesh, with.positions()) < 0.03), "and neither is stretched");

    // A sheet folded back on itself by a seam does not collapse into itself.
    Document fold;
    PanelId sheet = fold.add(Panel{.name = "sheet"});
    OpRef<Rect> rect = fold.add(sheet, Rect{.width = 40_cm, .height = 20_cm});
    fold.add(Seam{.a = {SeamStretch::whole({sheet, rect.left()})}, .b = {SeamStretch::whole({sheet, rect.right()})}});  // left edge onto right edge, same way up: a flat loop
    fold.arrange(sheet, Arrangement{.placed = true, .at = {0, 15, 0}, .tilt = 90});
    const ClothMesh loop = meshOf(fold, evaluate(fold), {.particleDistance = 2_cm});
    Cloth folded(loop, arranged(fold, loop));
    run(folded, Body{}, 4.0);
    double tooClose = 0;
    const auto& now = folded.positions()[0];
    const auto& pattern = loop.panels[0].points;
    std::vector<char> sewn(now.size(), 0);
    for (const Stitch& stitch : loop.stitches) sewn[stitch.pointA] = sewn[stitch.pointB] = 1;
    for (std::size_t i = 0; i < now.size(); ++i)
        for (std::size_t j = i + 1; j < now.size(); ++j)
            if (!sewn[i] && !sewn[j] && std::hypot(pattern[i].x - pattern[j].x, pattern[i].y - pattern[j].y) > 3.0 && length(now[i] - now[j]) < 1.0) ++tooClose;
    double widest = 0.0;
    for (const Stitch& stitch : loop.stitches) widest = std::max(widest, length(now[stitch.pointA] - now[stitch.pointB]));
    std::printf("      folded loop: widest stitch %.2f cm, %g pairs of far-apart particles closer than 1 cm\n", widest, tooClose);
    EXPECT((folded.sound() && widest < 0.1), "its seam closes");
    EXPECT((tooClose == 0), "and its two layers stay apart");
}
