// Unit tests of Body.cpp: bodies the cloth rests on, made of surfaces read
// from OBJ text. Reading the project's avatar from its file is in
// tests/integration/AvatarTests.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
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

namespace {

// Why an OBJ text is no body; empty if it is one.
std::string whyNot(std::string_view text) {
    const std::expected<BodySurface, std::string> read = readObj(text);
    return read ? std::string() : read.error();
}

} // namespace

TEST_CASE("a surface goes into a document as its avatar, as it is")
{
    const BodySurface surface = tests::limb({0, 10, 0}, {0, 150, 0}, 10, 12);
    const Avatar avatar = avatarOf(surface, "limb.obj");
    EXPECT((avatar.name == "limb.obj" && avatar.surface == surface), "named, with every point and triangle, exactly");
}

TEST_CASE("a surface read from OBJ text is a body")
{
    // A cube as OBJ text, with quads, like a modelling program writes them.
    const auto cube = readObj("# a cube 20 cm across, standing on the floor\nv -10 0 -10\nv 10 0 -10\nv 10 20 -10\nv -10 20 -10\nv -10 0 10\nv 10 0 10\nv 10 20 10\nv -10 20 10\n"
                                       "vn 0 0 1\nf 5//1 6//1 7//1 8//1\nf 2 1 4 3\nf 6/1 2/1 3/1 7/1\nf 1 5 8 4\nf -1 -2 -6 -5\nf 1 2 6 5\n");
    REQUIRE(cube.has_value());
    EXPECT((cube->points.size() == 8 && cube->triangles.size() == 12), "eight corners and six quads become twelve triangles");
    EXPECT((whyNot("v 0 0 0\nv 1 0 0\nf 1 2 3\n").starts_with("line 3")), "a face naming a vertex that is not there is reported, with its line");
    EXPECT((whyNot("v 0 0\n").starts_with("line 1")), "so is a vertex without three numbers");
    EXPECT((!whyNot("v 0 0 0\n").empty()), "and text with no faces");

    EXPECT((distanceTo(Body{}, {0, 0, 0}) > 1e20), "no body is far from everything");
    const Body body = bodyFrom(*cube);
    EXPECT((std::abs(distanceTo(body, {0, 10, 12.5}) - 2.5) < 0.05), "2.5 cm in front of a face is 2.5 cm away");
    EXPECT((std::abs(distanceTo(body, {0, 10, 8}) + 2.0) < 0.05), "2 cm behind it is 2 cm inside");
    EXPECT((distanceTo(body, {0, 10, 0}) < -3.0), "the middle is inside");
    EXPECT((distanceTo(body, {0, 60, 0}) > 3.0 && distanceTo(body, {500, 0, 0}) > 3.0), "far away is outside");
    EXPECT((std::abs(distanceTo(body, {11.5, 21.5, 0}) - std::hypot(1.5, 1.5)) < 0.15), "beyond an edge the distance is to the edge, and outside");
    const Contact front = body.field->contact({0, 10, 11});
    EXPECT((front.outward.z > 0.99), "the way out of a face is square to it");

    // A cloth dropped on it stays on top.
    Document doc;
    PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    double deepest = 1e9;
    for (int i = 0; i < 180; ++i) {
        cloth.step(body);
        for (const Vec3& p : cloth.positions()[0]) deepest = std::min(deepest, distanceTo(body, p));
    }
    double highest = -1e9, lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        highest = std::max(highest, p.y);
        lowest = std::min(lowest, p.y);
    }
    std::printf("      on a cube from a file: y %.1f..%.1f, never closer than %.2f cm\n", lowest, highest, deepest);
    EXPECT((cloth.sound() && deepest > 0.1), "the cloth never goes inside");
    EXPECT((highest > 20.2 && highest < 21.0 && lowest < 15.0), "it lies on top with its edges hanging over");
}

TEST_CASE("an OBJ's lines may end in CR LF or nothing, be set out with tabs and spaces, and sign their numbers")
{
    const auto read = readObj("o body\r\n  v\t+1.5   -2e1 .25  \r\nv 0 0 0 1.0\r\nv 0 1 0 # the third\r\n\r\nvt 0 0\r\nvn 0 0 1\r\nusemtl skin\r\n\tf +1/1/1 2//1 -1");
    REQUIRE(read.has_value());
    REQUIRE((read->points.size() == 3 && read->triangles.size() == 1));
    const Vec3 first = read->points[0];
    EXPECT((first.x == 1.5 && first.y == -20.0 && first.z == 0.25), "the numbers as written");
    EXPECT((read->triangles[0] == std::array<uint32_t, 3>{0, 1, 2}), "the last line is read though nothing ends it");

    EXPECT((whyNot("v 0 0 0\nv nan 0 0\n").starts_with("line 2")), "a vertex that is no number is refused, with its line");
    EXPECT((whyNot("v 0 inf 0\n").starts_with("line 1")), "nor one without end");
    EXPECT((whyNot("v 0 0 1e999\n").starts_with("line 1")), "or too large to hold");
    EXPECT((whyNot("v 0 zero 0\n").starts_with("line 1")), "or a word");
    EXPECT((whyNot("v 0 0\n0 0 0\n").starts_with("line 1")), "a vertex does not go on in the next line");
    const std::string three = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
    EXPECT((whyNot(three + "f 1 2 x\n").starts_with("line 4")), "a corner that is no number");
    EXPECT((whyNot(three + "f 0 1 2\n").starts_with("line 4")), "vertices count from 1");
    EXPECT((whyNot(three + "f 1 2 -4\n").starts_with("line 4")), "or back from the latest, no further than the first");
    EXPECT((whyNot(three + "f 1 2 99999999999999999999\n").starts_with("line 4")), "or far beyond");
    EXPECT((!whyNot("").empty()), "nothing is no body");
}

TEST_CASE("a large OBJ is read in pieces and comes out as written, faces counting back across the pieces")
{
    // Several megabytes: triangle after triangle, each with its three vertices before it.
    constexpr int many = 60000;
    std::string text;
    for (int i = 0; i < many; ++i) {
        const std::string at = std::to_string(i);
        text += "v " + at + " 0 0\nv " + at + " 1 0\n# a comment of some length, to make the file large\nv " + at + " 0 1\n";
        if (i % 2 == 0) text += "f -3 -2 -1\n";
        else text += "f " + std::to_string(3 * i + 1) + " " + std::to_string(3 * i + 2) + " " + std::to_string(3 * i + 3) + "\n";
    }
    REQUIRE(text.size() > 5'000'000);
    const auto read = readObj(text);
    REQUIRE(read.has_value());
    REQUIRE((read->points.size() == 3 * many && read->triangles.size() == many));
    bool right = true;
    for (int i = 0; i < many; ++i) {
        const uint32_t first = static_cast<uint32_t>(3 * i);
        right = right && read->triangles[i] == std::array<uint32_t, 3>{first, first + 1, first + 2};
        right = right && read->points[first].x == i && read->points[first + 1].y == 1.0 && read->points[first + 2].z == 1.0;
    }
    EXPECT(right, "every vertex in its place, every face on its own three");

    // The first thing wrong is named by its line, wherever it is, and so is only the first.
    const std::size_t late = text.size() - 200000, early = text.size() / 3;
    const auto lineAt = [&](std::size_t at) { return 1 + std::count(text.begin(), text.begin() + at, '\n'); };
    const auto spoil = [&](std::string& into, std::size_t near) {
        const std::size_t line = into.find("\nv ", near) + 1;
        into.replace(line, 1, "f");  // a vertex line turned into a face that names nonsense
        return line;
    };
    std::string broken = text;
    const std::size_t at = spoil(broken, late);
    const std::string said = "line " + std::to_string(lineAt(at)) + ":";
    EXPECT(whyNot(broken).starts_with(said), "far into the file");
    const std::size_t sooner = spoil(broken, early);
    EXPECT(whyNot(broken).starts_with("line " + std::to_string(lineAt(sooner)) + ":"), "the earlier of two");
    // A face before the vertices it names, in a later piece, is as wrong as in the first.
    EXPECT(whyNot(text + "f 1 2 " + std::to_string(3 * many + 1) + "\n").starts_with("line " + std::to_string(lineAt(text.size())) + ":"),
           "a vertex that is not there yet");
}

TEST_CASE("a body made while someone watches ends at 1; called off, it is nothing")
{
    const BodySurface surface = tests::limb({0, 10, 0}, {0, 150, 0}, 20, 20, 60);
    Progress watched;
    const Body made = bodyFrom(surface, &watched);
    EXPECT(watched.done == 1.0f, "done");
    EXPECT(distanceTo(made, {0, 80, 0}) < -3.0, "and a body");
    bool same = true;
    const Body plain = bodyFrom(surface);
    for (double x = -23.0; x < 23.0; x += 0.7)
        same = same && distanceTo(made, {x, 80.3, 1.1}) == distanceTo(plain, {x, 80.3, 1.1}) &&
               distanceTo(made, {x, 150.2, x / 2}) == distanceTo(plain, {x, 150.2, x / 2});
    EXPECT(same, "the same body, made on however many threads");

    Progress off;
    off.stop = true;
    const Body nothing = bodyFrom(surface, &off);
    EXPECT(distanceTo(nothing, {0, 80, 0}) > 1e20, "called off: far from everything");
}

TEST_CASE("a field's distances near a surface are the true ones")
{
    // A tetrahedron with faces of very different sizes, and a small one beside it.
    const auto read = readObj("v 0 0 0\nv 30 0 0\nv 0 25 0\nv 0 0 6\nv 33 2 2\nv 34 2 2\nv 33 3 2\nv 33 2 3\n"
                                       "f 1 3 2\nf 1 2 4\nf 1 4 3\nf 2 3 4\nf 5 7 6\nf 5 6 8\nf 5 8 7\nf 6 7 8\n");
    REQUIRE(read.has_value());
    const DistanceField field(*read);
    // The nearest of all the triangles, by looking at points spread finely over each.
    const auto truly = [&](Vec3 p) {
        double nearest = 1e30;
        for (const auto& t : read->triangles) {
            const Vec3 a = read->points[t[0]], b = read->points[t[1]], c = read->points[t[2]];
            for (int i = 0; i <= 150; ++i)
                for (int k = 0; k <= 150 - i; ++k) nearest = std::min(nearest, length(p - (a + (b - a) * (i / 150.0) + (c - a) * (k / 150.0))));
        }
        return nearest;
    };
    // At the field's own grid points, which are a cm apart from its corner (6 cm out from the lowest point).
    double worst = 0.0;
    int asked = 0;
    for (int x = -3; x <= 37; x += 2)
        for (int y = -3; y <= 28; y += 3)
            for (int z = -3; z <= 9; z += 2) {
                const Vec3 p{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)};
                const double away = truly(p);
                if (away > 3.5) continue;
                ++asked;
                worst = std::max(worst, std::abs(std::abs(field.contact(p).distance) - away));
            }
    EXPECT(asked > 200, "enough points near it");
    EXPECT(worst < 0.25, "none of them further out than the sampling is coarse");
}

TEST_CASE("a surface's grid knows how steeply its distance can change: 1 for one closed surface, more where surfaces overlap")
{
    // The cloth skips asking the body while a particle cannot have reached it
    // (Cloth::step): how far it can have come nearer follows from this.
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
    for (const auto& [a, b, c] : arm.triangles) limbs.triangles.push_back({trunk + a, trunk + b, trunk + c});
    const double overlapping = bodyFrom(limbs).field->steepest();
    std::printf("      steepest: %.2f for a cube, %.2f for overlapping limbs\n", clean, overlapping);
    EXPECT((overlapping > 1.5), "overlapping surfaces: the distance jumps where they cross, and the cloth asks the body every time");
}

TEST_CASE("a text that begins with a byte-order mark is read as one without")
{
    const auto read = readObj("\xEF\xBB\xBFv 9 9 9\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    REQUIRE(read.has_value());
    EXPECT((read->points.size() == 4 && read->points[0] == Vec3{9, 9, 9}), "its first vertex is the first");
}

TEST_CASE("a point that is no number is far from every body")
{
    const Body body = bodyFrom(tests::limb({0, 10, 0}, {0, 150, 0}, 20, 20));
    const double nowhere = std::numeric_limits<double>::quiet_NaN();
    EXPECT((distanceTo(body, {nowhere, nowhere, nowhere}) > 1e20), "all of it");
    EXPECT((distanceTo(body, {0, nowhere, 0}) > 1e20), "or one of its numbers");
}

TEST_CASE("a body's grid is laid round its faces: a far point none uses does not count, and a far face does no harm")
{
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
