// Unit tests of ObjRead.cpp: surfaces read from OBJ text. Reading the
// project's avatar from its file is in tests/integration/garments/GarmentTests.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// Why an OBJ text is no body; empty if it is one.
std::string whyNot(std::string_view text) {
    const std::expected<BodySurface, std::string> read = readObj(text);
    return read ? std::string() : read.error();
}

}  // namespace

TEST_CASE("a surface read from OBJ text is a body") {
    // A cube as OBJ text, with quads, like a modelling program writes them.
    const auto cube = readObj(
        "# a cube 20 cm across, standing on the floor\nv -10 0 -10\nv 10 0 -10\nv 10 20 -10\nv -10 20 -10\nv -10 0 10\nv 10 0 10\nv 10 20 10\nv -10 20 10\n"
        "vn 0 0 1\nf 5//1 6//1 7//1 8//1\nf 2 1 4 3\nf 6/1 2/1 3/1 7/1\nf 1 5 8 4\nf -1 -2 -6 -5\nf 1 2 6 5\n");
    REQUIRE(cube.has_value());
    EXPECT((cube->points.size() == 8 && cube->triangles.size() == 12), "eight corners and six quads become twelve triangles");
    EXPECT((whyNot("v 0 0 0\nv 1 0 0\nf 1 2 3\n").starts_with("line 3")),
           "a face naming a vertex that is not there is reported, with its line");
    EXPECT((whyNot("v 0 0\n").starts_with("line 1")), "so is a vertex without three numbers");
    EXPECT((!whyNot("v 0 0 0\n").empty()), "and text with no faces");

    EXPECT((distanceTo(Body{}, {0, 0, 0}) > 1e20), "no body is far from everything");
    const Body body = bodyFrom(*cube);
    EXPECT((std::abs(distanceTo(body, {0, 10, 12.5}) - 2.5) < 0.05), "2.5 cm in front of a face is 2.5 cm away");
    EXPECT((std::abs(distanceTo(body, {0, 10, 8}) + 2.0) < 0.05), "2 cm behind it is 2 cm inside");
    EXPECT((distanceTo(body, {0, 10, 0}) < -3.0), "the middle is inside");
    EXPECT((distanceTo(body, {0, 60, 0}) > 3.0 && distanceTo(body, {500, 0, 0}) > 3.0), "far away is outside");
    EXPECT((std::abs(distanceTo(body, {11.5, 21.5, 0}) - std::hypot(1.5, 1.5)) < 0.15),
           "beyond an edge the distance is to the edge, and outside");
    const Contact front = body.field->contact({0, 10, 11});
    EXPECT((front.outward.z > 0.99), "the way out of a face is square to it");

    // A cloth dropped on it stays on top.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    double deepest = 1e9;
    for (int i = 0; i < 180; ++i) {
        cloth.step(body);
        for (const Vec3& p : cloth.positions()[0]) {
            deepest = std::min(deepest, distanceTo(body, p));
        }
    }
    double highest = -1e9;
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        highest = std::max(highest, p.y);
        lowest = std::min(lowest, p.y);
    }
    std::printf("      on a cube from a file: y %.1f..%.1f, never closer than %.2f cm\n", lowest, highest, deepest);
    EXPECT((cloth.sound() && deepest > 0.1), "the cloth never goes inside");
    // Where the overhang folds at the cube's corners, its layers stand on each other a little above the top.
    EXPECT((highest > 20.2 && highest < 21.5 && lowest < 15.0), "it lies on top with its edges hanging over");
}

TEST_CASE("an OBJ's lines may end in CR LF or nothing, be set out with tabs and spaces, and sign their numbers") {
    const auto read = readObj(
        "o body\r\n  v\t+1.5   -2e1 .25  \r\nv 0 0 0 1.0\r\nv 0 1 0 # the third\r\n\r\nvt 0 0\r\nvn 0 0 1\r\nusemtl skin\r\n\tf +1/1/1 2//1 -1");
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

TEST_CASE("a large OBJ is read in pieces and comes out as written, faces counting back across the pieces") {
    // Several megabytes: triangle after triangle, each with its three vertices before it.
    constexpr int many = 60000;
    std::string text;
    for (int i = 0; i < many; ++i) {
        const std::string at = std::to_string(i);
        text += "v " + at + " 0 0\nv " + at + " 1 0\n# a comment of some length, to make the file large\nv " + at + " 0 1\n";
        if (i % 2 == 0) {
            text += "f -3 -2 -1\n";
        } else {
            text += "f " + std::to_string(3 * i + 1) + " " + std::to_string(3 * i + 2) + " " + std::to_string(3 * i + 3) + "\n";
        }
    }
    REQUIRE(text.size() > 5'000'000);
    const auto read = readObj(text);
    REQUIRE(read.has_value());
    REQUIRE((read->points.size() == 3 * many && read->triangles.size() == many));
    bool right = true;
    for (int i = 0; i < many; ++i) {
        const auto first = static_cast<uint32_t>(3 * i);
        right = right && read->triangles[i] == std::array<uint32_t, 3>{first, first + 1, first + 2};
        right = right && read->points[first].x == i && read->points[first + 1].y == 1.0 && read->points[first + 2].z == 1.0;
    }
    EXPECT(right, "every vertex in its place, every face on its own three");

    // The first thing wrong is named by its line, wherever it is, and so is only the first.
    const std::size_t late = text.size() - 200000;
    const std::size_t early = text.size() / 3;
    const auto lineAt = [&](std::size_t at) { return 1 + std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n'); };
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

TEST_CASE("a text that begins with a byte-order mark is read as one without") {
    const auto read = readObj("\xEF\xBB\xBFv 9 9 9\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    REQUIRE(read.has_value());
    EXPECT((read->points.size() == 4 && read->points[0] == Vec3{9, 9, 9}), "its first vertex is the first");
}
