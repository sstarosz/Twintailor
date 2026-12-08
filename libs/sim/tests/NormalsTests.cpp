// Unit tests of Normals.cpp: which way the cloth faces at each particle. How
// the normals look across the seams of a garment is tested where they are
// drawn, in render's SceneOfTests.

#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/sim/Normals.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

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

bool same(Vec3 a, Vec3 b) { return length(a - b) < 1e-9; }

} // namespace

TEST_CASE("two panels sewn closed have equal normals on the two sides of the seam")
{
    const Document doc = bent();
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const Placement positions = arranged(doc, mesh);
    const auto normals = clothNormals(mesh, positions);
    REQUIRE(normals.size() == 2);
    REQUIRE(normals[0].size() == mesh.panels[0].points.size());
    REQUIRE(normals[1].size() == mesh.panels[1].points.size());
    REQUIRE(mesh.stitches.size() > 3);
    bool shared = true, between = true;
    for (const Stitch& s : mesh.stitches) {
        const Vec3 a = normals[s.panelA][s.pointA], b = normals[s.panelB][s.pointB];
        shared = shared && same(a, b);
        between = between && a.z > 0.55 && a.z < 0.99 && a.x > 0.1 && std::abs(length(a) - 1.0) < 1e-9;
    }
    EXPECT(shared, "one normal on both sides");
    EXPECT(between, "of length 1, between the two panels', which stand 60 degrees apart");
    std::vector<bool> sewn(mesh.panels[0].points.size(), false);
    for (const Stitch& s : mesh.stitches) sewn[s.pointA] = true;  // panelA is the flat one
    bool asItStands = true;
    for (std::size_t k = 0; k < sewn.size(); ++k) asItStands = asItStands && (sewn[k] || same(normals[0][k], {0, 0, 1}));
    EXPECT(asItStands, "away from the seam a flat panel faces as it stands");
}

TEST_CASE("a seam that is open leaves each side its own normals")
{
    const Document doc = bent(60.0);
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const auto normals = clothNormals(mesh, arranged(doc, mesh));
    REQUIRE(!mesh.stitches.empty());
    bool own = true;
    for (const Stitch& s : mesh.stitches)
        own = own && same(normals[s.panelA][s.pointA], {0, 0, 1}) && std::abs(normals[s.panelB][s.pointB].z - 0.5) < 1e-9;
    EXPECT(own, "60 cm apart, each faces as its panel does");
}

TEST_CASE("a panel the positions do not fit has no normals, and the others theirs")
{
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

TEST_CASE("the layers of a pressed pleat leave the normals as the face has them: at a pleat's fold the cloth faces as its face does")
{
    // Two pleats fitted by a hip line, pressed as the arrangement lays them: at each visible fold the face
    // turns back on itself, and the layers under it, facing the other way, would cancel the face's normal there.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const std::vector<std::vector<Vec3>> normals = clothNormals(mesh, arranged(doc, mesh));
    const PanelMesh& flat = mesh.panels[0];
    REQUIRE(normals[0].size() == flat.points.size());
    // The face's way: a corner of the panel, far from any pleat.
    uint32_t corner = 0;
    for (uint32_t i = 0; i < flat.points.size(); ++i)
        if (flat.points[i].x + flat.points[i].y < flat.points[corner].x + flat.points[corner].y) corner = i;
    bool alike = true;
    for (uint32_t i = 0; i < flat.points.size(); ++i)
        if (!pleatOf(flat, i)) alike = alike && dot(normals[0][i], normals[0][corner]) > 0.9;
    EXPECT(alike, "every particle that is seen faces as the face does, those on the folds too");
}

TEST_CASE("a triangle on the other side of a fold right back has the folded-back normal there: neither side of a fold is lit with the other's")
{
    // Two pleats as the arrangement lays them: their layers fold right back at each fold line.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const Placement positions = arranged(doc, mesh);
    const std::vector<std::vector<Vec3>> normals = clothNormals(mesh, positions);
    const std::vector<std::vector<Vec3>> foldedBack = foldedBackNormals(mesh, positions, normals);
    const PanelMesh& flat = mesh.panels[0];
    REQUIRE(foldedBack.size() == 1);
    REQUIRE(foldedBack[0].size() == flat.points.size());
    // A corner of the panel, far from any pleat.
    uint32_t corner = 0;
    for (uint32_t i = 0; i < flat.points.size(); ++i)
        if (flat.points[i].x + flat.points[i].y < flat.points[corner].x + flat.points[corner].y) corner = i;
    std::size_t folded = 0;
    bool whole = true;
    for (uint32_t i = 0; i < flat.points.size(); ++i) {
        const double size = length(foldedBack[0][i]);
        if (size == 0.0) continue;
        ++folded;
        whole = whole && std::abs(size - 1.0) < 1e-9;
    }
    EXPECT(folded > 0, "there is one at the particles the pleats fold at");
    EXPECT(whole, "of length 1");
    EXPECT((folded < flat.points.size() / 2 && length(foldedBack[0][corner]) == 0.0), "and none where the cloth lies flat");
    bool faced = true;
    for (const auto& t : flat.triangles) {
        const Vec3 face = cross(positions[0][t[1]] - positions[0][t[0]], positions[0][t[2]] - positions[0][t[0]]);
        for (const uint32_t at : t)
            if (dot(face, normals[0][at]) < 0.0) faced = faced && dot(face, foldedBack[0][at]) > 0.0;
    }
    EXPECT(faced, "every triangle that faces away from a corner's normal faces the way the folded-back one does");
    EXPECT(foldedBackNormals(mesh, {}, normals)[0].empty(), "with no positions, none");
}
