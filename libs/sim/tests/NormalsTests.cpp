// Unit tests of Normals.cpp: which way the cloth faces at each particle. How
// the normals look across the seams of a garment is tested where they are
// drawn, in render's SceneOfTests.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Normals.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// Two squares of 20 cm sewn along x = 0: one flat in the z = 0 plane, to the
// left of the seam; the other to its right, turned 60 degrees about the
// upright. `apart`: cm the right one stands away from the seam.
Document bent(double apart = 0.0) {
    Document doc;
    const PanelId flat = doc.add(Panel{.name = "flat"});
    const OpRef<Rect> a = doc.add(flat, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(flat, Arrangement{.placed = true, .at = {-10, 100, 0}});
    const PanelId side = doc.add(Panel{.name = "side"});
    const OpRef<Rect> b = doc.add(side, Rect{.width = 20_cm, .height = 20_cm});
    const double deep = 10.0 * std::sin(60.0 * std::numbers::pi / 180.0);
    doc.arrange(side, Arrangement{.placed = true, .at = {5.0 + apart, 100, -deep}, .turn = 60.0});
    doc.add(Seam::between({flat, a.right()}, {side, b.left()}));
    return doc;
}

bool same(Vec3 a,
          Vec3 b) {
    return length(a - b) < 1e-9;
}

}  // namespace

TEST_CASE("two panels sewn closed have equal normals on the two sides of the seam") {
    const Document doc = bent();
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const Placement positions = arranged(doc, mesh);
    const auto normals = clothNormals(mesh, positions);
    REQUIRE(normals.size() == 2);
    REQUIRE(normals[0].size() == mesh.panels[0].points.size());
    REQUIRE(normals[1].size() == mesh.panels[1].points.size());
    REQUIRE(mesh.stitches.size() > 3);
    bool shared = true;
    bool between = true;
    for (const Stitch& s : mesh.stitches) {
        const Vec3 a = normals[s.panelA][s.pointA];
        const Vec3 b = normals[s.panelB][s.pointB];
        shared = shared && same(a, b);
        between = between && a.z > 0.55 && a.z < 0.99 && a.x > 0.1 && std::abs(length(a) - 1.0) < 1e-9;
    }
    EXPECT(shared, "one normal on both sides");
    EXPECT(between, "of length 1, between the two panels', which stand 60 degrees apart");
    std::vector<bool> sewn(mesh.panels[0].points.size(), false);
    for (const Stitch& s : mesh.stitches) {
        sewn[s.pointA] = true;  // panelA is the flat one
    }
    bool asItStands = true;
    for (std::size_t k = 0; k < sewn.size(); ++k) {
        asItStands = asItStands && (sewn[k] || same(normals[0][k], {0, 0, 1}));
    }
    EXPECT(asItStands, "away from the seam a flat panel faces as it stands");
}

TEST_CASE("a seam that is open leaves each side its own normals") {
    const Document doc = bent(60.0);
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const auto normals = clothNormals(mesh, arranged(doc, mesh));
    REQUIRE(!mesh.stitches.empty());
    bool own = true;
    for (const Stitch& s : mesh.stitches) {
        own = own && same(normals[s.panelA][s.pointA], {0, 0, 1}) && std::abs(normals[s.panelB][s.pointB].z - 0.5) < 1e-9;
    }
    EXPECT(own, "60 cm apart, each faces as its panel does");
}

TEST_CASE("a panel the positions do not fit has no normals, and the others theirs") {
    const Document doc = bent();
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    Placement positions = arranged(doc, mesh);
    positions[1].pop_back();
    const auto normals = clothNormals(mesh, positions);
    REQUIRE(normals.size() == 2);
    EXPECT(normals[1].empty(), "none for the one that does not fit");
    EXPECT(normals[0].size() == mesh.panels[0].points.size(), "the other has them all");
    EXPECT(clothNormals(mesh, {})[0].empty(), "with no positions at all, nothing");
}

TEST_CASE(
    "at a fold right back the cloth faces out of the fold, and its front into a fold turned towards the front; beside the fold it faces as its side does") {
    for (const double angle : {-180.0, 180.0}) {
        // A sheet of 30 cm creased across its middle and laid folded: its upper half lies on its lower half.
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
        const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
        doc.add(panel, Crease{.line = across.line.line(), .angle = Expr(angle), .hold = 1.0});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Placement positions = arranged(doc, mesh);
        const auto normals = clothNormals(mesh, positions);
        const PanelMesh& flat = mesh.panels[0];
        REQUIRE((normals[0].size() == flat.points.size() && !flat.hinges.empty()));
        std::vector<char> onTheFold(flat.points.size(), 0);
        for (const Hinge& hinge : flat.hinges) {
            onTheFold[hinge.a] = onTheFold[hinge.b] = 1;
        }
        Vec3 middle{};
        for (const Vec3& at : positions[0]) {
            middle = middle + at * (1.0 / static_cast<double>(positions[0].size()));
        }
        bool outOfTheFold = true;
        bool asTheSides = true;
        bool whole = true;
        for (std::size_t k = 0; k < flat.points.size(); ++k) {
            const Vec3 n = normals[0][k];
            whole = whole && std::abs(length(n) - 1.0) < 1e-9;
            // The fold runs level: out of it is up or down, away from the middle of the cloth.
            const double out = positions[0][k].y > middle.y ? n.y : -n.y;
            if (onTheFold[k]) {
                outOfTheFold = outOfTheFold && (angle < 0.0 ? out > 0.9 : out < -0.9);
            } else if (std::abs(flat.points[k].y - 15.0) > 4.0) {
                asTheSides = asTheSides && std::abs(n.z) > 0.99;
            }
        }
        EXPECT(whole, "every normal is of length 1");
        EXPECT(
            outOfTheFold,
            "folded towards the back, the cloth on the fold faces out of the fold; folded towards the front, its front faces into the fold");
        EXPECT(asTheSides, "away from the fold each half faces as it lies");
    }
}

TEST_CASE(
    "cloth folded along a seam, its two sides more than 90 degrees apart, faces out of the fold on both sides alike: the seam is no sharp line") {
    // As bent(), the right square turned 150 degrees about the seam: folded back behind the left one.
    Document doc;
    const PanelId flat = doc.add(Panel{.name = "flat"});
    const OpRef<Rect> a = doc.add(flat, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(flat, Arrangement{.placed = true, .at = {-10, 100, 0}});
    const PanelId side = doc.add(Panel{.name = "side"});
    const OpRef<Rect> b = doc.add(side, Rect{.width = 20_cm, .height = 20_cm});
    const double turn = 150.0 * std::numbers::pi / 180.0;
    doc.arrange(side, Arrangement{.placed = true, .at = {10.0 * std::cos(turn), 100, -10.0 * std::sin(turn)}, .turn = 150.0});
    doc.add(Seam::between({flat, a.right()}, {side, b.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const Placement positions = arranged(doc, mesh);
    const auto normals = clothNormals(mesh, positions);
    REQUIRE(mesh.stitches.size() > 3);
    bool closed = true;
    bool alike = true;
    bool outOfTheFold = true;
    for (const Stitch& s : mesh.stitches) {
        closed = closed && length(positions[s.panelA][s.pointA] - positions[s.panelB][s.pointB]) < joinedWithin;
        alike = alike && same(normals[s.panelA][s.pointA], normals[s.panelB][s.pointB]);
        // The left square lies to the left of the seam and the right one behind it: out of the fold is to the
        // right, at the seam's two ends also a little up or down, out of the corner.
        outOfTheFold = outOfTheFold && normals[s.panelA][s.pointA].x > 0.75;
    }
    EXPECT(closed, "the seam is closed");
    EXPECT(alike, "the two sides of the seam have one normal");
    EXPECT(outOfTheFold, "and it faces out of the fold, away from both squares");
}

TEST_CASE("a stitch that holds a pleat down shares no normal: each of the two layers faces as it lies") {
    const Document doc = bent();
    ClothMesh mesh = meshOf(doc, evaluate(doc));
    for (Stitch& stitch : mesh.stitches) {
        stitch.seam = SeamId{};  // as a pleat's stitches are: no seam's
    }
    const auto normals = clothNormals(mesh, arranged(doc, mesh));
    REQUIRE(mesh.stitches.size() > 3);
    EXPECT((std::ranges::all_of(mesh.stitches, [&](const Stitch& s) { return same(normals[s.panelA][s.pointA], {0.0, 0.0, 1.0}); })),
           "the flat square faces straight ahead up to the stitches");
}

TEST_CASE("a stitch through the layers of a pleat shares no normal: the layer under the cloth that shows faces as it lies") {
    const Document doc = bent();
    ClothMesh mesh = meshOf(doc, evaluate(doc));
    for (Stitch& stitch : mesh.stitches) {
        stitch.under = 0.1;  // as a seam through a pleat holds a layer: a thickness under
    }
    const auto normals = clothNormals(mesh, arranged(doc, mesh));
    REQUIRE(mesh.stitches.size() > 3);
    EXPECT((std::ranges::all_of(mesh.stitches, [&](const Stitch& s) { return same(normals[s.panelA][s.pointA], {0.0, 0.0, 1.0}); })),
           "the flat square faces straight ahead up to the stitches");
}
