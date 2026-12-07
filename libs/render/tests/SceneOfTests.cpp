// Unit tests of SceneOf.cpp: what of a session the 3D view shows.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "Limb.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/sim/AvatarImport.h"

using namespace twintailor;
using namespace twintailor::render;

namespace {

// A body made in memory: one rounded limb standing on the floor, 160 cm tall.
BodySurface figure() { return tests::limb({0, 10, 0}, {0, 150, 0}, 10, 10); }

// Puts a body made in memory into the session's document, as loading an avatar does.
void putOn(session::Session& session, const BodySurface& body) {
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setAvatar(std::make_shared<const Avatar>(sim::avatarOf(body, "figure.obj"))); },
                                   {.touches = session::Touches::PlacementOnly}));
}

// Where a particle of a panel's surface is drawn: the middle of the cloth, between its two sides.
Point middleOf(const Surface& surface, std::size_t particle) {
    const std::size_t particles = surface.points.size() / surface.sides;
    const Point front = surface.points[particle], back = surface.points[particle + (surface.sides > 1 ? particles : 0)];
    return {(front.x + back.x) / 2, (front.y + back.y) / 2, (front.z + back.z) / 2};
}

struct TwoPanels {
    Document doc;
    PanelId front, copy;
    TwoPanels() {
        front = doc.add(Panel{.name = "front"});
        doc.add(front, Rect{.width = 40_cm, .height = 60_cm});
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 30}});
        copy = doc.add(Panel{.name = "copy"});
        doc.add(copy, Instance{.source = front});
        doc.arrange(copy, Arrangement{.placed = true, .at = {0, 100, -30}});
    }
};

} // namespace

TEST_CASE("the scene has the body, every panel and the floor")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const Scene scene = sceneOf(session, {.selected = start.front, .markInstances = true});
    REQUIRE(scene.surfaces.size() == 3);
    EXPECT((!scene.surfaces[0].shownTriangles().empty() && scene.surfaces[0].shownTriangles().size() == session.bodySurface().triangles.size() * 3),
           "the body first, whole");
    const Surface& front = scene.surfaces[1];
    EXPECT((front.colour.red == 1.0f && front.colour.blue < 0.5f), "the selected panel is amber");
    EXPECT((scene.surfaces[2].colour.blue > scene.surfaces[2].colour.green + 0.1f), "an instance is violet when instances are marked");
    const Scene unmarked = sceneOf(session, {});
    const Scene one = sceneOf(session, {.selected = start.copy});
    EXPECT((unmarked.surfaces[2].colour.red == unmarked.surfaces[1].colour.red && unmarked.surfaces[2].colour.blue == unmarked.surfaces[1].colour.blue),
           "and otherwise has the colour of other cloth");
    EXPECT((one.surfaces[2].colour.red == 1.0f && one.surfaces[2].colour.blue < 0.5f), "selected, it is amber all the same");
    bool level = true;
    for (std::size_t k = 0; k < front.points.size() / front.sides; ++k) level = level && std::abs(middleOf(front, k).z - 30.0f) < 1e-3f;
    EXPECT(level, "a panel stands where it is arranged");
    EXPECT((!scene.lines.empty() && scene.lines[0].points.front().y == 0.0f), "the floor is at y = 0");

    const Scene bare = sceneOf(session, {.body = false, .mesh = true});
    EXPECT((bare.surfaces.size() == 2 && bare.lines.size() == 3), "without the body, and with the mesh's sides as lines");
}

TEST_CASE("a body being chosen is drawn in the avatar's place, also when that is hidden, and is framed")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const BodySurface tall{.points = {{0, 0, 0}, {10, 0, 0}, {0, 400, 0}}, .triangles = {{0, 1, 2}}};
    session.previewBody(std::make_shared<const BodySurface>(tall));
    for (const bool body : {true, false}) {
        const Scene scene = sceneOf(session, {.body = body});
        REQUIRE(scene.surfaces.size() == 3);
        EXPECT((scene.surfaces[0].shownPoints().size() == 3 && scene.surfaces[0].shownPoints()[2].y == 400.0f && !scene.surfaces[0].panel),
               "the one being chosen, whether the avatar's is shown or hidden");
    }
    const auto box = extentOf(session);
    REQUIRE(box);
    EXPECT_NEAR(box->max.y, 400.0, "framing takes it in");
    session.previewBody(nullptr);
    EXPECT(sceneOf(session, {.body = false}).surfaces.size() == 2, "then the avatar's is hidden again");
}

TEST_CASE("a view that keeps the body's shape has it made once, until the body is another")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    for (int i = 0; i < 500 && !session.bodyReady(); ++i) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(session.bodyReady());
    BodyShape kept;
    const Scene first = sceneOf(session, {}, &kept);
    REQUIRE((first.surfaces.size() == 3 && first.surfaces[0].shape));
    const std::shared_ptr<const Shape> shape = first.surfaces[0].shape;
    EXPECT((first.surfaces[0].points.empty() && first.surfaces[0].shownPoints().size() == session.bodySurface().points.size()), "the body is a shape");
    EXPECT((shape->normals.size() == shape->points.size() && !first.surfaces[1].shape), "with its normals; cloth is not one");

    session.simulate(true);
    for (int i = 0; i < 5; ++i) session.update();
    const Scene moved = sceneOf(session, {.seeThroughBody = true}, &kept);
    EXPECT(moved.surfaces[0].shape == shape, "the cloth has moved, however it is looked at: the same shape");
    const auto framed = extentOf(session, &kept), plain = extentOf(session);
    REQUIRE((framed && plain));
    EXPECT((length(framed->min - plain->min) == 0.0 && length(framed->max - plain->max) == 0.0), "and framed as without it");
    EXPECT(sceneOf(session, {.body = false}, &kept).surfaces.size() == 2, "hidden, it is not shown");

    const BodySurface tall{.points = {{0, 0, 0}, {10, 0, 0}, {0, 400, 0}}, .triangles = {{0, 1, 2}}};
    session.previewBody(std::make_shared<const BodySurface>(tall));
    const Scene choosing = sceneOf(session, {}, &kept);
    EXPECT((choosing.surfaces[0].shape != shape && choosing.surfaces[0].shownPoints().size() == 3), "another body, another shape");
    EXPECT_NEAR(extentOf(session, &kept)->max.y, 400.0, "framed with it");
    session.previewBody(nullptr);
    EXPECT_NEAR(extentOf(session, &kept)->max.y, extentOf(session)->max.y, "a shape of another body is not taken for the one shown");
    EXPECT(sceneOf(session, {}, &kept).surfaces[0].shownPoints().size() == session.bodySurface().points.size(), "and the avatar's is made again");
}

TEST_CASE("a see-through body lets light through, its nearest side alone; the cloth stays solid")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const Scene solid = sceneOf(session, {});
    const Scene through = sceneOf(session, {.seeThroughBody = true});
    REQUIRE((solid.surfaces.size() == 3 && through.surfaces.size() == 3));
    EXPECT((solid.surfaces[0].colour.alpha == 1.0f && !solid.surfaces[0].nearestOnly), "the body is solid unless asked");
    const Surface& body = through.surfaces[0];
    EXPECT((body.colour.alpha > 0.2f && body.colour.alpha < 0.5f && body.nearestOnly), "see-through, and one sheet of it");
    EXPECT((body.colour.red == solid.surfaces[0].colour.red && body.shownTriangles() == solid.surfaces[0].shownTriangles()), "the same body otherwise");
    EXPECT((through.surfaces[1].colour.alpha == 1.0f && through.surfaces[2].colour.alpha == 1.0f), "the panels are not");
}

TEST_CASE("every panel has a darker, cooler back; the body has none")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const auto coolerAndDarker = [](const Surface& s) {
        if (!s.back) return false;
        const Colour front = s.colour, back = *s.back;
        return back.red < front.red && back.green < front.green && back.blue < front.blue && back.blue / back.red > front.blue / front.red;
    };
    const Scene plain = sceneOf(session, {});
    REQUIRE(plain.surfaces.size() == 3);
    EXPECT(!plain.surfaces[0].back, "the body is one colour");
    EXPECT(coolerAndDarker(plain.surfaces[1]), "a grey panel");
    EXPECT(coolerAndDarker(plain.surfaces[2]), "an instance");
    const Scene chosen = sceneOf(session, {.selected = start.front});
    EXPECT(coolerAndDarker(chosen.surfaces[1]), "the selected panel");
}

TEST_CASE("a seam being sewn is lined in blue along its first side and green along its second, with threads where they will meet")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(left, Arrangement{.placed = true, .at = {-20, 100, 0}});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(right, Arrangement{.placed = true, .at = {20, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Seam straight = Seam::between({left, leftRect.right()}, {right, rightRect.left()});
    Seam twisted = straight;
    twisted.b.front() = twisted.b.front().turned();

    const auto linesOf = [&](const Seam& seam, const auto& colourIs) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, {.sewing = seam}).lines)
            if (colourIs(lines.colour)) found.push_back(lines);
        return found;
    };
    const auto blue = [](Colour c) { return c.blue > 0.9F && c.red < 0.5F; };
    const auto green = [](Colour c) { return c.green > c.red + 0.3F && c.green > c.blue + 0.2F; };
    const auto thread = [](Colour c) { return c.red == 1.0F && c.green > 0.8F && c.blue < 0.7F; };
    EXPECT(linesOf(straight, blue).size() == 1, "blue along the first side");
    EXPECT(linesOf(straight, green).size() == 1, "green along the second");
    EXPECT((linesOf(straight, blue)[0].points.front().x < 0.0F && linesOf(straight, green)[0].points.front().x > 0.0F),
           "each on its own panel");
    EXPECT(sceneOf(session, {}).lines.size() == sceneOf(session, {.sewing = straight}).lines.size() - 3, "and nothing without one");

    // How long each thread is: all alike when the panels lie side by side and the seam is straight; a twisted one's
    // threads cross, shortest in the middle.
    const auto threadLengths = [&](const Seam& seam) {
        std::vector<double> lengths;
        const std::vector<Lines> threads = linesOf(seam, thread);
        if (threads.size() != 1) return lengths;
        for (std::size_t i = 0; i + 1 < threads[0].points.size(); i += 2) {
            const Point a = threads[0].points[i], b = threads[0].points[i + 1];
            lengths.push_back(std::hypot(a.x - b.x, a.y - b.y, a.z - b.z));
        }
        return lengths;
    };
    const std::vector<double> even = threadLengths(straight), crossed = threadLengths(twisted);
    REQUIRE((even.size() == 17 && crossed.size() == 17));
    EXPECT((std::ranges::max(even) - std::ranges::min(even) < 0.01), "a straight seam's threads are all as long");
    EXPECT((crossed[8] < crossed[0] - 10.0 && crossed[8] < crossed[16] - 10.0), "a twisted seam's cross, shortest in the middle");
}

TEST_CASE("an open seam is lined along both edges; a closed one has no lines unless it is selected")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(left, Arrangement{.placed = true, .at = {-20, 100, 0}});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(right, Arrangement{.placed = true, .at = {20, 100, 0}});
    const SeamId seam = doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    // The lines along the seams' edges: those drawn nearer than they are, and wide.
    const auto seams = [&](const SceneOptions& options) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, options).lines)
            if (lines.lift > 0.0f && lines.width >= 2.0f * static_cast<float>(options.pixel)) found.push_back(lines);
        return found;
    };
    // Whether a line runs along both sewn edges, where the shown particles are.
    const auto alongBothEdges = [&](const Lines& lines) {
        std::vector<Point> expected;
        std::size_t segments = 0;
        std::vector<PanelEdge> sides;
        for (const std::vector<SewnPart>* parts : {&session.editor().shapes()[seam].partsA, &session.editor().shapes()[seam].partsB})
            for (const SewnPart& part : *parts) sides.push_back(part.edge);
        for (const PanelEdge& side : sides) {
            const sim::PanelMesh* panel = session.shownMesh().find(side.panel);
            const auto i = static_cast<std::size_t>(panel - session.shownMesh().panels.data());
            const sim::EdgeParticles* along = panel->along(side.edge);
            segments += along->points.size() - 1;
            for (std::uint32_t point : along->points) {
                const Vec3 p = session.shownPositions()[i][point];
                expected.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)});
            }
        }
        bool all = lines.points.size() == segments * 2;
        for (const Point& e : expected)
            all = all && std::any_of(lines.points.begin(), lines.points.end(), [&](const Point& p) { return p.x == e.x && p.y == e.y && p.z == e.z; });
        return all;
    };

    const std::vector<Lines> flat = seams({});
    REQUIRE(flat.size() == 1);
    EXPECT(alongBothEdges(flat[0]), "along both sewn edges of the arranged panels");
    EXPECT((flat[0].colour.blue > 0.9f && flat[0].colour.red < 0.5f), "in blue");
    EXPECT(flat[0].width > 1.0f, "wider than the floor's lines");

    const std::vector<Lines> chosen = seams({.seams = {seam}});
    REQUIRE(chosen.size() == 1);
    EXPECT((chosen[0].colour.red == 1.0f && chosen[0].colour.blue < 0.5f), "the selected seam is amber");
    EXPECT(chosen[0].width > flat[0].width, "and wider");
    EXPECT((seams({.pixel = 2.0})[0].width == flat[0].width * 2.0f), "as wide on a screen with twice the pixels");

    session.setSeamShown(seam, false);
    EXPECT((seams({}).empty() && seams({.seams = {seam}}).empty()), "a hidden seam has no lines, selected or not");
    session.setSeamShown(seam, true);

    session.simulate(true);
    for (int i = 0; i < 240; ++i) session.update();
    REQUIRE(!session.cloth().sewing);
    EXPECT(seams({}).empty(), "closed, the seam is left undrawn");
    const std::vector<Lines> draped = seams({.seams = {seam}});
    REQUIRE(draped.size() == 1);
    EXPECT(alongBothEdges(draped[0]), "selected, it is lined where the draped cloth is");
    bool moved = false;
    for (std::size_t i = 0; i < draped[0].points.size() && i < flat[0].points.size(); ++i)
        moved = moved || std::abs(draped[0].points[i].y - flat[0].points[i].y) > 1.0f;
    EXPECT(moved, "which is not where the flat panels had it");

    session.simulate(false);
    REQUIRE(session.run(session::SwitchSeam{seam, false}));
    session.update();
    EXPECT(seams({}).empty(), "a seam switched off has no lines");
    const std::vector<Lines> off = seams({.seams = {seam}});
    REQUIRE(off.size() == 1);
    EXPECT((off[0].colour.red == 1.0f && off[0].colour.blue < 0.5f && alongBothEdges(off[0])), "selected, its edges are amber, without threads");

    REQUIRE(tests::change(session, [&](Document& d) { d.remove(seam); }));
    session.update();
    EXPECT(seams({}).empty(), "a seam taken away has no line");
}

TEST_CASE("a seam the cloth could not close is lined in red; selected it stays amber")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(left, Arrangement{.placed = true, .at = {-20, 30, 0}});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(right, Arrangement{.placed = true, .at = {20, 30, 0}});
    const SeamId seam = doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.simulate(true);
    session.update();
    // One stitched point held under the floor, where the one sewn to it cannot follow.
    const sim::Stitch stitch = session.cloth().mesh->stitches.front();
    session.preview(session.begin(), session::PullCloth{session.cloth().mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0}});
    for (int i = 0; i < 600; ++i) session.update();
    REQUIRE(!session.cloth().open.empty());
    const auto seamLines = [&](const SceneOptions& options) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, options).lines)
            if (lines.lift > 0.0f) found.push_back(lines);
        return found;
    };
    const std::vector<Lines> open = seamLines({});
    REQUIRE(!open.empty());
    for (const Lines& lines : open) EXPECT((lines.colour.red > 0.8f && lines.colour.green < 0.35f && lines.colour.blue < 0.3f), "its edges and its threads, in red");
    for (const Lines& lines : seamLines({.seams = {seam}}))
        EXPECT((lines.colour.red == 1.0f && lines.colour.green > 0.6f), "selected, in amber as any seam");
}

TEST_CASE("a hidden panel is not drawn while the cloth still runs; a deactivated one is seen through")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    session.update();
    session.setPanelShown(start.front, false);
    session.simulate(true);
    for (int i = 0; i < 20; ++i) session.update();
    const Scene without = sceneOf(session, {.body = false, .mesh = true});
    REQUIRE(without.surfaces.size() == 1);
    EXPECT(without.surfaces[0].panel == start.copy, "only the panel that is shown");
    std::size_t sides = 0;
    for (const auto& panel : session.shownMesh().panels)
        if (panel.panel == start.copy) sides = panel.triangles.size() * 6;
    EXPECT(without.lines.back().points.size() == sides, "and the mesh's sides of that one alone");
    EXPECT((session.cloth().time > 0.2 && session.shownMesh().panels.size() == 2u), "the hidden panel is still in the cloth, which runs");
    const auto box = extentOf(session);
    REQUIRE(box);
    EXPECT(box->max.z < 0.0, "framing leaves the hidden panel out");

    session.setPanelShown(start.front, true);
    session.setPanelActive(start.front, false);
    const Scene faded = sceneOf(session, {.body = false});
    REQUIRE(faded.surfaces.size() == 2);
    EXPECT((faded.surfaces[0].colour.alpha < 0.5f && faded.surfaces[0].back && faded.surfaces[0].back->alpha < 0.5f), "seen through from both sides");
    EXPECT(faded.surfaces[1].colour.alpha == 1.0f, "the active one is solid");
}

TEST_CASE("the spot of the cloth pressed last has a blue dot where the cloth has it now, seen from either side, paused or playing")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    session.update();
    EXPECT(sceneOf(session, {.body = false}).markers.empty(), "no spot, no dot");

    // A spot halfway between two particles of a triangle of the flat panel.
    const sim::ClothMesh& mesh = session.shownMesh();
    const sim::PanelMesh& flat = *mesh.find(start.front);
    const std::size_t front = static_cast<std::size_t>(&flat - mesh.panels.data());
    const std::array<std::uint32_t, 3> t = flat.triangles.front();
    const session::ClothSpot spot{start.front, (flat.points[t[0]] + flat.points[t[1]]) * 0.5};
    // How far the one dot of a scene is from a place; infinite with no dot or several.
    const auto dotFrom = [&](const Scene& scene, Vec3 place) {
        if (scene.markers.size() != 1) return std::numeric_limits<double>::infinity();
        const Point dot = scene.markers[0].place;
        return length(Vec3{dot.x, dot.y, dot.z} - place);
    };
    const auto between = [&] { return (session.shownPositions()[front][t[0]] + session.shownPositions()[front][t[1]]) * 0.5; };
    const Scene arranged = sceneOf(session, {.body = false, .clothSpot = spot});
    EXPECT((dotFrom(arranged, between()) < 1e-4), "with no cloth yet, the dot is on the panel where it is arranged, between the particles round the spot");
    REQUIRE(arranged.markers.size() == 1);
    EXPECT((!arranged.markers[0].facing), "seen from either side of the cloth");
    EXPECT((arranged.markers[0].colour.blue > arranged.markers[0].colour.red && arranged.markers[0].colour.blue > arranged.markers[0].colour.green), "in blue");
    EXPECT((!arranged.markers[0].rim && arranged.markers[0].radius > Marker{}.radius + 1.5), "a plain dot with no rim, bigger than a tape's end");

    session.simulate(true);
    for (int i = 0; i < 10; ++i) session.update();
    EXPECT((dotFrom(sceneOf(session, {.body = false, .clothSpot = spot}), between()) < 1e-4), "playing, the dot goes where the cloth has the spot now");

    session.setPanelShown(start.front, false);
    EXPECT(sceneOf(session, {.body = false, .clothSpot = spot}).markers.empty(), "a hidden panel shows no dot");
}

TEST_CASE("cloth hidden in a pressed pleat is drawn where the cloth has it, sunk so that the face over it hides it: every triangle, so that no slit shows between the folds")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 2);
    const sim::PanelMesh& mesh = session.shownMesh().panels[0];
    const Surface& face = scene.surfaces[0];
    const Surface& hidden = scene.surfaces[1];
    std::size_t covered = 0;
    for (const auto& t : mesh.triangles) covered += mesh.covered(t) ? 1 : 0;
    std::size_t outline = 0;
    for (const sim::EdgeParticles& edge : mesh.edges) outline += edge.points.size() - 1;
    EXPECT((covered > 0 && hidden.shownTriangles().size() >= covered * 2 * 3 &&
            std::cmp_equal(face.shownTriangles().size() + hidden.shownTriangles().size(), (mesh.triangles.size() + outline) * 2 * 3)),
           "the panel's triangles are all drawn, on both sides: those a pleat hides in a surface of their own");
    EXPECT((face.sunk == 0.0F && hidden.sunk > 0.0F && hidden.sunk < 0.15F), "sunk less than a layer, so that seen from inside they lie over the face");
    EXPECT((hidden.panel == face.panel && hidden.colour.red == face.colour.red && hidden.back.has_value()), "the same cloth, picked as its panel");
    bool where = true;
    for (std::size_t k = 0; k < mesh.points.size(); ++k) {
        const Vec3 expected = session.shownPositions()[0][k];
        const Point drawn = middleOf(hidden, k);  // in float
        where = where && std::abs(drawn.x - expected.x) < 1e-3 && std::abs(drawn.y - expected.y) < 1e-3 && std::abs(drawn.z - expected.z) < 1e-3;
    }
    EXPECT(where, "each hidden point drawn where the cloth has it");
}

TEST_CASE("what a pleat hides is lit by its own triangles, so that the edge of its fold is sharp")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 2);
    const sim::PanelMesh& mesh = session.shownMesh().panels[0];
    const Surface& face = scene.surfaces[0];
    const Surface& hidden = scene.surfaces[1];
    // The panel faces +z. A particle on a visible fold belongs to the face and to what is folded back under it.
    bool flat = true;
    int turnedBack = 0;
    for (const sim::PanelMesh::InTheFold& in : mesh.inTheFolds) flat = flat && face.normals[in.fold[0]].z > 0.99F;
    for (std::size_t i = 0; i < mesh.points.size(); ++i)
        if (mesh.pressedIn[i] && hidden.normals[i].z < -0.9F) ++turnedBack;
    EXPECT(flat, "at a fold the face is lit as flat as it is, not rounded into what is under it");
    EXPECT(turnedBack > 0, "and the layer folded back is lit from the other side");
}

// #307
TEST_CASE("cloth hidden in a pressed pleat is sunk by half the fabric's thickness: deeper in a thick wool, still less than a layer")
{
    Document doc;
    doc.set(Fabric{.thickness = 0.4});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 2);
    EXPECT((std::abs(scene.surfaces[1].sunk - 0.2F) < 1e-6F), "sunk 2 mm, less than a layer of 4 mm as it is shown");
}

// #307, #316
TEST_CASE("at a pressed pleat's fold the cloth turns round, so that its two sides, drawn the fabric's thickness apart, do not cross where it turns back")
{
    Document doc;
    doc.set(Fabric{.thickness = 0.4});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 2);
    const sim::PanelMesh& mesh = session.shownMesh().panels[0];
    const std::vector<Vec3>& at = session.shownPositions()[0];
    const Surface& face = scene.surfaces[0];
    const auto particles = face.points.size() / face.sides;
    const auto place = [&](std::size_t i) { return Vec3{face.points[i].x, face.points[i].y, face.points[i].z}; };
    // At the hem, round each fold's turn: the fold and the rows across the turn, half a circle 4 mm across,
    // as far as the layers are apart, which takes 6.3 mm of the cloth.
    constexpr double turn = 0.63;
    std::size_t steps = 0;
    double apart = 0.0, frontBack = 0.0, backBack = 0.0;  // how far, in cm, the front and the back go back against the way round
    for (std::uint32_t k = 0; k < mesh.pleats.size(); ++k) {
        const PleatLines lines = linesOf(mesh.pleats[k]);
        std::vector<std::pair<double, std::uint32_t>> round;
        for (std::uint32_t i = 0; i < mesh.points.size(); ++i) {
            const double fromFold = std::abs(mesh.points[i].x - lines.fold[2].x);
            if (std::abs(mesh.points[i].y) < 1e-9 && fromFold < turn + 1e-3 && (mesh.pressedIn[i] == k || fromFold < 1e-6)) round.emplace_back(fromFold, i);
        }
        std::ranges::sort(round);
        for (std::size_t n = 1; n < round.size(); ++n) {
            const std::uint32_t a = round[n - 1].second, b = round[n].second;
            const Vec3 middle = at[b] - at[a], front = place(b) - place(a), back = place(b + particles) - place(a + particles);
            ++steps;
            apart = std::max(apart, std::abs(length(place(b) - place(b + particles)) - 0.4));
            frontBack = std::max(frontBack, -dot(front, normalized(middle)));
            backBack = std::max(backBack, -dot(back, normalized(middle)));
        }
    }
    std::printf("      round the folds at the hem: %zu steps, the two sides %.4f cm off 4 mm apart; going back against the way round, the front %.3f cm, the back %.3f cm\n", steps, apart, frontBack, backBack);
    EXPECT(steps >= 6, "each fold turns round over the rows across its turn");
    EXPECT(apart < 1e-3, "the front and the back drawn 4 mm apart");
    EXPECT(frontBack < 1e-6, "the front goes round the outside of the turn");
    EXPECT(backBack < 0.05, "and the back round its inside, where the turn is as tight as the cloth is thick: the two sides do not cross by more than half a millimetre");
}

// #307
TEST_CASE("cloth is drawn as thick as its fabric: two sides the thickness apart, joined by a band along the outline")
{
    const auto drawn = [](double thickness) {
        Document doc;
        doc.set(Fabric{.thickness = thickness});
        const PanelId panel = doc.add(Panel{.name = "front"});
        doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        session::Session session(doc, session::Threading::OneStepPerAdvance);
        session.update();
        const Scene scene = sceneOf(session, {.body = false});
        REQUIRE(scene.surfaces.size() == 1);
        return std::pair(scene.surfaces[0], session.shownMesh().panels[0]);
    };
    for (const double thickness : {0.1, 0.4}) {
        const auto [surface, mesh] = drawn(thickness);
        const std::size_t particles = mesh.points.size();
        REQUIRE((surface.sides == 4 && surface.points.size() == particles * 4));
        bool apart = true;
        for (std::size_t k = 0; k < particles; ++k)
            apart = apart && std::abs(std::abs(surface.points[k].z - surface.points[k + particles].z) - static_cast<float>(thickness)) < 1e-4f;
        EXPECT(apart, "each particle's front and back lie the fabric's thickness apart");
        std::size_t outline = 0;
        for (const sim::EdgeParticles& edge : mesh.edges) outline += edge.points.size() - 1;
        EXPECT(surface.triangles.size() == (mesh.triangles.size() * 2 + outline * 2) * 3, "the triangles of both sides, and two for each piece of the outline");
        // A triangle of the band halfway along the first edge, away from the corners, faces out of the panel.
        const std::size_t first = (mesh.triangles.size() * 2 + (mesh.edges[0].points.size() - 1) / 2 * 2) * 3;
        const auto at = [&](std::size_t i) { const Point p = surface.points[surface.triangles[first + i]]; return Vec3{p.x, p.y, p.z}; };
        const Vec3 facing = cross(at(1) - at(0), at(2) - at(0));
        Vec3 middle{};
        for (const Point& p : surface.points) middle = middle + Vec3{p.x, p.y, p.z} * (1.0 / static_cast<double>(surface.points.size()));
        const Vec3 onTheBand = (at(0) + at(1) + at(2)) * (1.0 / 3.0);
        EXPECT(dot(facing, onTheBand - middle) > 0.0, "the band faces outwards, its front seen from outside the panel");
        const Point lit = surface.normals[surface.triangles[first]];
        EXPECT(dot(Vec3{lit.x, lit.y, lit.z}, facing) > 0.9 * length(facing), "and is lit as facing out, not as the face of the cloth");
    }
}

// #309
TEST_CASE("the hip line of pleats is drawn on the cloth of its selected panel, as wide as the panel is there folded; with no hip line there is none")
{
    const auto skirt = [](double hipDown) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = Expr(hipDown), .hipWidth = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        doc.setParticleDistance(panel, 1.0);  // particles along the sides at the hip line
        return std::pair{doc, panel};
    };
    const auto [doc, panel] = skirt(8.0);
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto hipLines = [](const session::Session& session, const SceneOptions& options) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, options).lines)
            if (lines.colour.green > 0.7F && lines.colour.blue > 0.65F && lines.colour.red < 0.3F) found.push_back(lines);  // teal
        return found;
    };
    EXPECT(hipLines(session, {.body = false}).empty(), "not while its panel is not selected");
    const std::vector<Lines> drawn = hipLines(session, {.selected = panel, .body = false});
    REQUIRE(drawn.size() == 1);
    REQUIRE(!drawn[0].points.empty());
    EXPECT(drawn[0].lift > 0.0F, "drawn a little nearer than the cloth, so that the cloth does not hide it");

    // The panel stands upright, its pleated edge at the top: the hip line runs level, 8 cm below it.
    float top = -1e9F;
    for (const Vec3& p : session.shownPositions()[0]) top = std::max(top, static_cast<float>(p.y));
    bool level = true;
    float left = 1e9F, right = -1e9F;
    for (const Point& p : drawn[0].points) {
        level = level && std::abs(p.y - (top - 8.0F)) < 0.01F;
        left = std::min(left, p.x), right = std::max(right, p.x);
    }
    EXPECT(level, "on the cloth's points along the line, 8 cm below the pleated edge");
    EXPECT((std::abs(right - left - 30.0F) < 0.05F), "across the cloth from side to side, as wide as the panel is there folded");

    const auto [none, same] = skirt(0.0);
    session::Session without(none, session::Threading::OneStepPerAdvance);
    without.update();
    EXPECT(hipLines(without, {.selected = same, .body = false}).empty(), "a hip line 0 cm down is none, and is not drawn");
}

// #228
TEST_CASE("the lines drawn in the selected panel are drawn on its cloth: one trued across pressed pleats lies straight on the folded face, as it was drawn")
{
    // 24 cm wide and 20 cm high, two pleats 3 cm deep at the top fitted to 30 cm 8 cm down, at y = 12: a ribbon's line
    // from 5 cm up on the left to 10 cm up on the right.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.add(panel, LineBetween{.from = rect.topLeft(), .fromOffset = {0_cm, -15_cm}, .to = rect.topRight(), .toOffset = {0_cm, -10_cm}});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto drawnLines = [&](const SceneOptions& options) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, options).lines)
            if (lines.colour.red > 0.3F && lines.colour.red < 0.4F && lines.colour.blue < 0.5F) found.push_back(lines);  // grey
        return found;
    };
    EXPECT(drawnLines({.body = false}).empty(), "not while its panel is not selected");
    const std::vector<Lines> drawn = drawnLines({.selected = panel, .body = false});
    REQUIRE(drawn.size() == 1);
    REQUIRE(drawn[0].points.size() >= 2);
    EXPECT(drawn[0].lift > 0.0F, "drawn a little nearer than the cloth, so that the cloth does not hide it");

    // The panel stands upright with its pleats folded, as it starts: the line is straight along the face, from
    // side to side of the folded cloth, 5 cm higher at one end than at the other.
    Point lowest = drawn[0].points[0], highest = lowest;
    float left = 1e9F, right = -1e9F;
    for (const Point& p : drawn[0].points) {
        if (p.y < lowest.y) lowest = p;
        if (p.y > highest.y) highest = p;
        left = std::min(left, p.x), right = std::max(right, p.x);
    }
    const float run = highest.x - lowest.x, rise = highest.y - lowest.y;
    float off = 0.0F;
    for (const Point& p : drawn[0].points) off = std::max(off, std::abs((p.x - lowest.x) * rise - (p.y - lowest.y) * run) / std::hypot(run, rise));
    EXPECT(off < 0.01F, "every piece lies on one straight line: the layers under the face are folded away, and the face is marked straight");
    EXPECT((std::abs(rise - 5.0F) < 0.01F && std::abs(right - left - 30.0F) < 0.05F), "from side to side, as wide as the panel is folded, rising 5 cm");
}

TEST_CASE("an open seam joins each particle to the one it is sewn to, so that a twisted seam's lines cross")
{
    // Two squares side by side, sewn by the edges that face each other.
    for (const bool twisted : {false, true}) {
        Document doc;
        const PanelId left = doc.add(Panel{.name = "left"});
        const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(left, Arrangement{.placed = true, .at = {-20, 100, 0}});
        const PanelId right = doc.add(Panel{.name = "right"});
        const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(right, Arrangement{.placed = true, .at = {20, 100, 0}});
        doc.add(Seam{.a = {SeamStretch::whole({left, leftRect.right()})}, .b = {SeamStretch::whole({right, rightRect.left()}, twisted)}});
        session::Session session(doc, session::Threading::OneStepPerAdvance);
        session.update();
        std::vector<Lines> threads;
        for (const Lines& lines : sceneOf(session, {}).lines)
            if (lines.lift > 0.0f && lines.width < 2.0f) threads.push_back(lines);
        REQUIRE(threads.size() == 1);
        REQUIRE(threads[0].points.size() == session.shownMesh().stitches.size() * 2);
        bool across = true, level = true, mirrored = true;
        for (std::size_t i = 0; i + 1 < threads[0].points.size(); i += 2) {
            const Point a = threads[0].points[i], b = threads[0].points[i + 1];
            across = across && std::abs(a.x + 10.0f) < 0.01f && std::abs(b.x - 10.0f) < 0.01f;
            level = level && std::abs(a.y - b.y) < 0.01f;
            mirrored = mirrored && std::abs((a.y - 100.0f) + (b.y - 100.0f)) < 0.01f;
        }
        EXPECT(across, "each from the one edge to the other");
        if (twisted) EXPECT((mirrored && !level), "twisted, the bottom goes to the top: the lines cross");
        else EXPECT(level, "sewn straight, each goes straight across");
    }
}

TEST_CASE("a hidden panel's side of a seam has no line")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    // The points of the seam's lines along its edges (wide) or between them (thin).
    const auto seamPoints = [&](bool wide) {
        std::size_t points = 0;
        for (const Lines& lines : sceneOf(session, {}).lines)
            if (lines.lift > 0.0f && (lines.width >= 2.0f) == wide) points += lines.points.size();
        return points;
    };
    const std::size_t both = seamPoints(true);
    REQUIRE(seamPoints(false) > 0);
    session.setPanelShown(left, false);
    EXPECT(seamPoints(true) == both / 2, "only the shown side");
    EXPECT(seamPoints(false) == 0, "and no lines to the hidden one");
    session.setPanelShown(right, false);
    EXPECT(seamPoints(true) == 0, "none");
}

namespace {

// Square panels of 20 cm sewn to one lying flat in the z = 0 plane, to its
// right at 60 degrees, and above it leaning 45 degrees: their sewn edges lie
// where the flat panel's do.
struct Bent {
    Document doc;
    PanelId flat, side, top;
    // `reversed`: the right panel faces the other way, and is sewn start to start.
    // `apart`: cm the right panel stands away from the seam. `lid`: with the one above.
    explicit Bent(bool reversed = false, double apart = 0.0, bool lid = false) {
        flat = doc.add(Panel{.name = "flat"});
        const OpRef<Rect> a = doc.add(flat, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(flat, Arrangement{.placed = true, .at = {-10, 100, 0}});
        side = doc.add(Panel{.name = "side"});
        const OpRef<Rect> b = doc.add(side, Rect{.width = 20_cm, .height = 20_cm});
        // Turned about the upright so that the edge it is sewn by stays at x = 0, z = 0.
        const double half = 5.0, deep = 10.0 * std::sin(60.0 * std::numbers::pi / 180.0);
        doc.arrange(side, Arrangement{.placed = true, .at = {half + apart, 100, -deep}, .turn = reversed ? 240.0 : 60.0});
        doc.add(Seam{.a = {SeamStretch::whole({flat, a.right()})}, .b = {SeamStretch::whole({side, reversed ? b.right() : b.left()}, reversed)}});
        if (!lid) return;
        top = doc.add(Panel{.name = "top"});
        const OpRef<Rect> c = doc.add(top, Rect{.width = 20_cm, .height = 20_cm});
        const double lean = 10.0 * std::sin(45.0 * std::numbers::pi / 180.0);
        doc.arrange(top, Arrangement{.placed = true, .at = {-10, 110 + lean, lean}, .tilt = 45});
        doc.add(Seam::between({flat, a.top()}, {top, c.bottom()}));
    }
};

// The normals the scene shades the two ends of every stitch with.
std::vector<std::pair<Point, Point>> acrossTheSeams(const session::Session& session) {
    const Scene scene = sceneOf(session, {.body = false});
    const auto at = [&](std::uint32_t panel, std::uint32_t point) {
        for (const Surface& surface : scene.surfaces)
            if (surface.panel == session.shownMesh().panels[panel].panel) return surface.normals[point];
        return Point{};
    };
    std::vector<std::pair<Point, Point>> pairs;
    for (const sim::Stitch& s : session.shownMesh().stitches) pairs.push_back({at(s.panelA, s.pointA), at(s.panelB, s.pointB)});
    return pairs;
}

bool same(Point a, Point b, float sign = 1.0f) { return std::abs(a.x - sign * b.x) < 1e-4f && std::abs(a.y - sign * b.y) < 1e-4f && std::abs(a.z - sign * b.z) < 1e-4f; }

} // namespace

TEST_CASE("both sides of a closed seam are shaded with the same normals")
{
    session::Session session(Bent().doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto pairs = acrossTheSeams(session);
    REQUIRE(pairs.size() > 3);
    bool shared = true, between = true;
    for (const auto& [a, b] : pairs) {
        shared = shared && same(a, b);
        between = between && a.z > 0.55f && a.z < 0.99f && a.x > 0.1f;
    }
    EXPECT(shared, "one normal on both sides");
    EXPECT(between, "between the two panels', which stand 60 degrees apart");
}

TEST_CASE("across a reversed seam the other side is shaded with the normal turned round")
{
    session::Session session(Bent(true).doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto pairs = acrossTheSeams(session);
    REQUIRE(pairs.size() > 3);
    bool turned = true, between = true;
    for (const auto& [a, b] : pairs) {
        turned = turned && same(a, b, -1.0f);
        between = between && a.z > 0.55f && a.z < 0.99f && a.x > 0.1f;
    }
    EXPECT(turned, "the same line, seen from the other panel's front");
    EXPECT(between, "between the two, and not cancelled out");
}

TEST_CASE("a seam that has not closed leaves each panel its own normals")
{
    session::Session session(Bent(false, 60.0).doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto pairs = acrossTheSeams(session);
    REQUIRE(!pairs.empty());
    bool own = true;
    for (const auto& [a, b] : pairs) own = own && std::abs(a.z - 1.0f) < 1e-4f && std::abs(b.z - 0.5f) < 1e-4f;
    EXPECT(own, "60 cm apart, each is shaded as it faces");
}

TEST_CASE("where seams meet in a corner all its sides share one normal, also with a panel hidden")
{
    const Bent start(false, 0.0, true);
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    session.update();
    // The normals at the corner the three panels share, of those shown.
    const auto atTheCorner = [&] {
        std::vector<Point> found;
        for (const Surface& surface : sceneOf(session, {.body = false}).surfaces)
            for (std::size_t i = 0; i < surface.points.size() / surface.sides; ++i)
                if (const Point p = middleOf(surface, i); std::abs(p.x) < 0.01f && std::abs(p.y - 110.0f) < 0.01f && std::abs(p.z) < 0.01f)
                    found.push_back(surface.normals[i]);
        return found;
    };
    const std::vector<Point> all = atTheCorner();
    REQUIRE(all.size() == 3);
    EXPECT((same(all[0], all[1]) && same(all[0], all[2])), "one normal, though two of them are not sewn to each other");
    session.setPanelShown(start.side, false);
    const std::vector<Point> left = atTheCorner();
    REQUIRE(left.size() == 2);
    EXPECT((same(left[0], all[0]) && same(left[1], all[0])), "hiding a panel changes nothing in how the others look");
}

TEST_CASE("normals point out of the side a surface is wound towards")
{
    const std::vector<Point> square{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    const std::vector<Point> normals = normalsOf(square, {0, 1, 2, 0, 2, 3});
    bool towardsZ = true;
    for (const Point& n : normals) towardsZ = towardsZ && std::abs(n.z - 1.0f) < 1e-6f;
    EXPECT(towardsZ, "counter-clockwise seen from +z: the normals point at +z");
}

TEST_CASE("the extent holds the body and the cloth")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    session.update();
    const auto cloth = extentOf(session);
    REQUIRE(cloth);
    EXPECT((cloth->min.y > 1.0 && cloth->min.z <= -30.0 && cloth->max.z >= 30.0), "with no body, only the cloth: it does not reach the floor");
    putOn(session, figure());
    session.update();
    const auto box = extentOf(session);
    REQUIRE(box);
    EXPECT((box->min.y < 1.0 && box->max.y > 150.0), "from the floor to the top of the head");
    EXPECT((box->min.z <= -30.0 && box->max.z >= 30.0), "and both panels");
}

// #250
TEST_CASE("a measurement's tape is drawn round the body when asked for, the one pointed at also alone")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const std::size_t without = sceneOf(session, {.measures = true}).lines.size();
    MeasurementId id{};
    REQUIRE(tests::change(session, [&](Document& doc) { id = doc.add(Measurement{.name = "round", .spots = {SurfaceSpot{40, 0.3, 0.3}}, .length = 60.0}); },
                          {.touches = session::Touches::PlacementOnly}));
    session.update();
    BodyShape body;
    const Scene all = sceneOf(session, {.measures = true}, &body);
    EXPECT((all.lines.size() == without + 1 && body.tapes.size() == 1 && !body.tapes.front().round.empty()), "one loop more");
    sceneOf(session, {.measures = true}, &body);
    EXPECT(body.tapes.size() == 1, "worked out once");
    EXPECT(sceneOf(session, {}).lines.size() == without, "none unless asked for");
    EXPECT(sceneOf(session, {.litMeasurement = id}).lines.size() == without + 1, "the one pointed at on its own");
    EXPECT(sceneOf(session, {.body = false, .measures = true}).lines.size() == without, "with no body shown, none");
}

// #251
TEST_CASE("without the floor grid it is not drawn")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene with = sceneOf(session, {});
    const Scene without = sceneOf(session, {.floorGrid = false});
    EXPECT((!with.lines.empty() && with.lines[0].points.front().y == 0.0f), "the floor's grid is the first line");
    EXPECT(without.lines.size() + 2 == with.lines.size(), "the floor's two sets of lines, the tenths of a metre and the metres, are not there");
}

// #250
TEST_CASE("a tape along the skin is drawn as a path that is open, and the spots clicked so far are marked and joined once there are two")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const std::size_t without = sceneOf(session, {.measures = true}).lines.size();
    const SurfaceSpot low{40, 0.3, 0.3}, high{150, 0.3, 0.3};
    MeasurementId id{};
    REQUIRE(tests::change(session, [&](Document& doc) { id = doc.add(Measurement{.name = "along", .lie = TapeLie::Along, .spots = {low, high}, .length = 60.0}); },
                          {.touches = session::Touches::PlacementOnly}));
    session.update();
    BodyShape body;
    const Scene all = sceneOf(session, {.measures = true}, &body);
    REQUIRE((all.lines.size() == without + 1 && body.tapes.size() == 1));
    const BodyShape::Laid& laid = body.tapes.front();
    EXPECT((!laid.closed && laid.round.size() >= 2), "its path is open");
    EXPECT(all.lines.back().points.size() == 2 * (laid.round.size() - 1), "a piece between each point and the next, and none from the last back to the first");

    const Scene waiting = sceneOf(session, {.spotsSoFar = {low}}, &body);
    EXPECT((waiting.lines.size() == without && waiting.markers.size() == 1), "one spot clicked: a dot on it");
    const Scene joined = sceneOf(session, {.spotsSoFar = {low, high}}, &body);
    EXPECT((joined.lines.size() == without + 1 && joined.markers.size() == 2), "two: the dots and the way between them");
    EXPECT((sceneOf(session, {.spotsSoFar = {low, high}}, &body).lines.size() == without + 1 && body.tapes.size() == 1), "worked out once, as the measurement's own");
    EXPECT(all.markers.size() == 2, "a tape along the skin has a dot on each spot it goes through, a loop none");
}

// #283
TEST_CASE("a tape has its length written beside it, white; one along the skin has a dot on each of its spots")
{
    TwoPanels start;
    session::Session session(start.doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    const std::size_t without = sceneOf(session, {.measures = true}).lines.size();
    MeasurementId round{}, along{};
    REQUIRE(tests::change(session, [&](Document& doc) {
        round = doc.add(Measurement{.name = "round", .spots = {SurfaceSpot{40, 0.3, 0.3}}, .length = 62.83});
        along = doc.add(Measurement{.name = "along", .lie = TapeLie::Along, .spots = {SurfaceSpot{40, 0.3, 0.3}, SurfaceSpot{150, 0.3, 0.3}}, .length = 38.14});
    }, {.touches = session::Touches::PlacementOnly}));
    session.update();
    BodyShape body;
    const Scene all = sceneOf(session, {.measures = true}, &body);
    REQUIRE(all.labels.size() == 2);
    EXPECT((all.labels[0].text == "62.8 cm" && all.labels[1].text == "38.1 cm"), "each length, to a millimetre, with its unit");
    EXPECT((all.labels[0].places.size() == body.tapes[0].round.size() && all.labels[0].facing.empty() && all.labels[0].beside == Beside::Below),
           "a loop may be written wherever it is nearest the eye, under the line so that it does not cover it");
    EXPECT((all.labels[1].places.size() == 1 && all.labels[1].facing.size() == 2 && all.labels[1].beside == Beside::Right),
           "a path in its middle, to the right of it, while the body faces the eye there");
    EXPECT((all.labels[0].colour.green == 1.0F && all.labels[1].colour.blue == 1.0F), "in white");
    EXPECT(all.lines.size() == without + 2, "a line for each of the two tapes, no outline under it");
    EXPECT((all.markers.size() == 2 && all.markers[0].facing && all.markers[0].colour.green > all.markers[0].colour.red), "the dots on the path's two spots, in the tape's colour");
    EXPECT(sceneOf(session, {.litMeasurement = along}).labels.front().colour.blue < 0.5F, "the one pointed at has amber words");

    EXPECT((sceneOf(session, {}).labels.empty() && sceneOf(session, {}).markers.empty()), "no tapes asked for, no words and no dots");
    EXPECT(sceneOf(session, {.litMeasurement = along}).labels.size() == 1, "the one pointed at, on its own");
    EXPECT(sceneOf(session, {.body = false, .measures = true}).labels.empty(), "with no body shown, none");
}
