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
#include "Lines.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/session/Simulation.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Mesh.h"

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
    const std::size_t particles = surface.particles();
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
    const Scene both = sceneOf(session, {.selected = start.copy, .others = {start.front}});
    EXPECT((both.surfaces[1].colour.red == 1.0f && both.surfaces[1].colour.blue < 0.5f && both.surfaces[2].colour.red == 1.0f && both.surfaces[2].colour.blue < 0.5f),
           "a panel selected with it is amber too");
    bool level = true;
    for (std::size_t k = 0; k < front.particles(); ++k) level = level && std::abs(middleOf(front, k).z - 30.0f) < 1e-3f;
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

TEST_CASE("an open seam is lined along both edges; a closed one has only one thin grey line, smooth along its first side, as a sewn seam shows on cloth, unless it is selected")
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

    // The thin lines of closed seams: those lifted more than an open seam's.
    // The particles along one side of the seam, where the cloth has them.
    const auto particlesOf = [&](bool first) {
        const SewnPart& part = (first ? session.editor().shapes()[seam].partsA : session.editor().shapes()[seam].partsB).front();
        const sim::PanelMesh* panel = session.shownMesh().find(part.edge.panel);
        const auto i = static_cast<std::size_t>(panel - session.shownMesh().panels.data());
        std::vector<Vec3> places;
        for (std::uint32_t point : panel->along(part.edge.edge)->points) places.push_back(session.shownPositions()[i][point]);
        return places;
    };
    // How far a point of a line is from the nearest of some places, in cm.
    const auto farthestFrom = [](const Lines& lines, const std::vector<Vec3>& places) {
        double farthest = 0.0;
        for (const Point& p : lines.points) {
            double nearest = 1e9;
            for (const Vec3& place : places) nearest = std::min(nearest, length(Vec3{p.x, p.y, p.z} - place));
            farthest = std::max(farthest, nearest);
        }
        return farthest;
    };
    // The sharpest turn between two pieces of a line that follow each other, in degrees.
    const auto sharpestTurn = [](const std::vector<Vec3>& along) {
        double sharpest = 0.0;
        for (std::size_t k = 1; k + 1 < along.size(); ++k) {
            const Vec3 in = along[k] - along[k - 1], out = along[k + 1] - along[k];
            if (length(in) > 1e-9 && length(out) > 1e-9) sharpest = std::max(sharpest, degrees(std::acos(std::clamp(dot(in, out) / (length(in) * length(out)), -1.0, 1.0))));
        }
        return sharpest;
    };
    const auto stitched = [&](const SceneOptions& options) {
        std::vector<Lines> found;
        for (const Lines& lines : sceneOf(session, options).lines)
            if (lines.lift > 0.55f) found.push_back(lines);
        return found;
    };

    const std::vector<Lines> flat = seams({});
    REQUIRE(flat.size() == 1);
    EXPECT(stitched({}).empty(), "an open seam has no thin grey line");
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
    EXPECT(seams({}).empty(), "closed, the seam has no wide line");
    const std::vector<Lines> thin = stitched({});
    REQUIRE(thin.size() == 1);
    const std::vector<Vec3> firstSide = particlesOf(true);
    EXPECT((thin[0].points.size() == 2 * (2 * firstSide.size() - 3)), "but one line, along its first side only: two pieces for each particle between the ends and one at each end");
    EXPECT((farthestFrom(thin[0], firstSide) < 1.5), "no point of it more than 1.5 cm from a particle of that side, where the draped cloth is");
    const Point from = thin[0].points.front(), to = thin[0].points.back();
    EXPECT((length(Vec3{from.x, from.y, from.z} - firstSide.front()) < 1e-4 && length(Vec3{to.x, to.y, to.z} - firstSide.back()) < 1e-4), "from the side's first particle to its last");
    std::vector<Vec3> drawn{Vec3{from.x, from.y, from.z}};
    for (std::size_t k = 1; k < thin[0].points.size(); k += 2) drawn.push_back({thin[0].points[k].x, thin[0].points[k].y, thin[0].points[k].z});
    EXPECT((sharpestTurn(drawn) <= sharpestTurn(firstSide) * 0.75 + 0.01), "smooth: its sharpest turn is no more than three quarters of the sharpest between the particles");
    EXPECT((thin[0].width == 1.5f && stitched({.pixel = 2.0})[0].width == 3.0f), "a pixel and a half of the screen's own scale wide");
    EXPECT((thin[0].colour.red < 0.5f && thin[0].colour.blue < 0.55f && thin[0].colour.blue - thin[0].colour.red < 0.1f && thin[0].colour.alpha == 1.0f), "in grey");
    EXPECT(stitched({.seams = {seam}}).empty(), "selected, the seam has its amber line and no grey one");
    session.setSeamShown(seam, false);
    EXPECT(stitched({}).empty(), "a hidden closed seam has no thin line");
    session.setSeamShown(seam, true);
    session.setPanelShown(left, false);
    EXPECT((stitched({}).size() == 1 && farthestFrom(stitched({})[0], particlesOf(false)) < 1.5), "with the first side's panel hidden, the line is along the second side");
    session.setPanelShown(left, true);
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
    EXPECT((seams({}).empty() && stitched({}).empty()), "a seam switched off has no lines");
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

namespace {

// A sheet 30 cm square with a crease down its middle, as it is arranged, and how it is drawn.
struct CreasedSheet {
    Surface surface;
    sim::PanelMesh mesh;
    Vec3 at(std::uint32_t i) const { return {surface.points[i].x, surface.points[i].y, surface.points[i].z}; }
    Vec3 lit(std::uint32_t i) const { return {surface.normals[i].x, surface.normals[i].y, surface.normals[i].z}; }
    // The points beside the crease are after the layers: the first of them.
    std::uint32_t firstBeside() const { return static_cast<std::uint32_t>(surface.points.size() - surface.between.size()); }
    // Where a point beside the crease lies on the flat panel.
    Vec2 flat(const Surface::Between& point) const { return mesh.points[point.from] + (mesh.points[point.to] - mesh.points[point.from]) * static_cast<double>(point.share); }
};

CreasedSheet creasedSheet(Crease crease, double thickness = Fabric{}.thickness) {
    Document doc;
    doc.set(Fabric{.thickness = thickness});
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    const LineOnEdges down = lineOnEdges(doc, panel, {rect.top(), 0.5}, {rect.bottom(), 0.5});
    crease.line = down.line.line();
    doc.add(panel, crease);
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 1);
    return {scene.surfaces[0], session.shownMesh().panels[0]};
}

} // namespace

TEST_CASE("a crease is drawn round in 3D, not as a sharp line: the light turns from one side to the other in a narrow band along it")
{
    // Creased by 90 degrees, as it is arranged: two flat halves square to each other.
    const CreasedSheet sheet = creasedSheet({.angle = 90_deg});
    const Surface& surface = sheet.surface;
    const auto particles = static_cast<std::uint32_t>(sheet.mesh.points.size());
    REQUIRE((surface.sides == 4 && surface.particles() == particles && !sheet.mesh.hinges.empty() && !surface.between.empty()));
    std::vector<char> onTheCrease(particles, 0);
    for (const sim::Hinge& hinge : sheet.mesh.hinges) onTheCrease[hinge.a] = onTheCrease[hinge.b] = 1;

    bool narrow = true, fromTheCrease = true;
    for (const Surface::Between& point : surface.between) {
        const double off = std::abs(sheet.flat(point).x - 15.0);
        narrow = narrow && off > 0.05 && off < 0.3 + 1e-6;
        fromTheCrease = fromTheCrease && onTheCrease[point.from] && !onTheCrease[point.to];
    }
    EXPECT(fromTheCrease, "a triangle that touches the crease has points of its own between the crease's particle and the next");
    EXPECT(narrow, "they lie 3 mm from the crease's line or nearer");

    // The front's triangles: each is followed by its back's.
    bool asItLies = true;
    std::size_t touching = 0;
    for (std::size_t n = 0; n + 5 < surface.triangles.size(); n += 6) {
        const std::array<std::uint32_t, 3> t{surface.triangles[n], surface.triangles[n + 1], surface.triangles[n + 2]};
        const bool sheetOfTheCloth = std::ranges::all_of(t, [&](std::uint32_t i) { return i < particles || i >= sheet.firstBeside(); });
        if (!sheetOfTheCloth) continue;  // the band along the outline
        const Vec3 face = normalized(cross(sheet.at(t[1]) - sheet.at(t[0]), sheet.at(t[2]) - sheet.at(t[0])));
        const bool touches = std::ranges::any_of(t, [&](std::uint32_t i) { return i < particles && onTheCrease[i]; });
        touching += touches ? 1 : 0;
        for (const std::uint32_t corner : t) {
            if (!touches) asItLies = asItLies && dot(sheet.lit(corner), face) > 0.95;
        }
    }
    EXPECT(touching > 0, "pieces of triangles touch the crease");
    EXPECT(asItLies, "away from the crease's line every corner of every piece is lit as the cloth lies there");

    // Halfway between two sides square to each other is 45 degrees from each: the cosine is 0.71.
    bool halfway = true;
    for (std::uint32_t i = 0; i < particles; ++i) {
        if (!onTheCrease[i]) continue;
        for (std::uint32_t far = 0; far < particles; ++far)
            if (std::abs(sheet.mesh.points[far].x - 15.0) > 5.0) halfway = halfway && std::abs(dot(sheet.lit(i), sheet.lit(far)) - 0.707) < 0.05;
    }
    EXPECT(halfway, "on the crease the cloth is lit halfway between its two sides: no particle is lit two ways");

    bool besideAsItsSide = true;
    for (std::size_t k = 0; k < surface.between.size(); ++k) {
        // The half of the sheet it is on faces one way everywhere: as a particle far from the crease is lit.
        const std::uint32_t point = sheet.firstBeside() + static_cast<std::uint32_t>(k);
        std::uint32_t far = 0;
        for (std::uint32_t i = 0; i < particles; ++i) {
            const double side = sheet.flat(surface.between[k]).x - 15.0;
            if ((sheet.mesh.points[i].x - 15.0) * side > 0.0 && std::abs(sheet.mesh.points[i].x - 15.0) > 5.0) far = i;
        }
        besideAsItsSide = besideAsItsSide && dot(sheet.lit(point), sheet.lit(far)) > 0.95;
    }
    EXPECT(besideAsItsSide, "a point beside the crease is lit as the cloth on its side of the crease lies");
}

TEST_CASE("a fold of thick cloth has a round nose: across the line the drawn cloth turns a little at a time, not at one edge")
{
    // 4 mm cloth creased by 90 degrees, as it is arranged.
    const CreasedSheet sheet = creasedSheet({.angle = 90_deg}, 0.4);
    const Surface& surface = sheet.surface;
    const auto particles = static_cast<std::uint32_t>(sheet.mesh.points.size());
    // Halfway through the cloth's thickness: between a point's front and back.
    const auto middle = [&](std::uint32_t front, std::uint32_t back) { return (sheet.at(front) + sheet.at(back)) * 0.5; };
    std::uint32_t k = 0;
    for (std::uint32_t i = 0; i < particles; ++i)
        if (std::abs(sheet.mesh.points[i].x - 15.0) < 1e-6 && std::abs(sheet.mesh.points[i].y - 15.0) < std::abs(sheet.mesh.points[k].y - 15.0) + (sheet.mesh.points[k].x == 15.0 ? 0.0 : 100.0)) k = i;

    // From one side of the line to the other: the points towards one particle on each side, the farther first on
    // the left, the crease's own, then the nearer first on the right.
    std::array<std::vector<Vec3>, 2> sides;
    std::array<std::uint32_t, 2> towards{particles, particles};
    for (std::size_t n = 0; n + 1 < surface.between.size(); n += 2) {  // a point's front, then its back
        const Surface::Between& point = surface.between[n];
        if (point.from != k) continue;
        const std::size_t side = sheet.mesh.points[point.to].x < 15.0 ? 0 : 1;
        if (towards[side] == particles) towards[side] = point.to;
        const auto front = sheet.firstBeside() + static_cast<std::uint32_t>(n);
        if (towards[side] == point.to) sides[side].push_back(middle(front, front + 1));
    }
    REQUIRE((!sides[0].empty() && !sides[1].empty()));
    // And a particle far out on each side, where the cloth lies flat.
    std::array<Vec3, 2> far{};
    for (std::uint32_t i = 0; i < particles; ++i)
        if (const double off = sheet.mesh.points[i].x - 15.0; std::abs(off) > 5.0) far[off < 0.0 ? 0 : 1] = middle(i, i + particles);
    for (Vec3& point : far) point.y = sheet.at(k).y;
    std::vector<Vec3> across{far[0]};
    across.insert(across.end(), sides[0].rbegin(), sides[0].rend());
    across.push_back(middle(k, k + particles));
    across.insert(across.end(), sides[1].begin(), sides[1].end());
    across.push_back(far[1]);
    // Seen along the crease, which stands upright.
    double sharpest = 0.0, whole = 0.0;
    for (std::size_t i = 1; i + 1 < across.size(); ++i) {
        const Vec3 in = across[i] - across[i - 1], out = across[i + 1] - across[i];
        const double turn = std::abs(std::atan2(in.x * out.z - in.z * out.x, in.x * out.x + in.z * out.z)) * 180.0 / std::numbers::pi;
        sharpest = std::max(sharpest, turn), whole += turn;
    }
    EXPECT((std::abs(whole - 90.0) < 10.0), "from one flat side to the other the cloth turns the whole fold");
    EXPECT((sharpest < 30.0), "no edge in the nose is sharper than a third of the fold");
}

TEST_CASE("a closed seam with a fold is drawn round as a crease is: both sides lit one way on the seam, and each as it lies 3 mm from it; a seam with no fold, as a dart's, is lit as cloth inside a panel")
{
    // Two squares of 20 cm sewn side by side, the right one turned 120 degrees about the seam, behind the left.
    Document doc;
    const PanelId flat = doc.add(Panel{.name = "flat"});
    const OpRef<Rect> a = doc.add(flat, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(flat, Arrangement{.placed = true, .at = {-10, 100, 0}});
    const PanelId side = doc.add(Panel{.name = "side"});
    const OpRef<Rect> b = doc.add(side, Rect{.width = 20_cm, .height = 20_cm});
    const double turn = 120.0 * std::numbers::pi / 180.0;
    doc.arrange(side, Arrangement{.placed = true, .at = {10.0 * std::cos(turn), 100, -10.0 * std::sin(turn)}, .turn = 120.0});
    Seam folded = Seam::between({flat, a.right()}, {side, b.left()});
    folded.fold = -120.0;
    Document plain = doc;
    plain.add(Seam::between({flat, a.right()}, {side, b.left()}));
    doc.add(folded);
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    const Scene scene = sceneOf(session, {.body = false});
    REQUIRE(scene.surfaces.size() == 2);
    const Surface& surface = scene.surfaces[0];
    const sim::PanelMesh& mesh = session.shownMesh().panels[0];
    const auto lit = [&](std::size_t i) { return Vec3{surface.normals[i].x, surface.normals[i].y, surface.normals[i].z}; };
    REQUIRE(!surface.between.empty());
    const std::size_t firstBeside = surface.points.size() - surface.between.size();
    bool fromTheSeam = true, asItLies = true, turnedOnTheSeam = true;
    for (std::size_t k = 0; k < surface.between.size(); ++k) {
        const std::uint32_t on = surface.between[k].from;
        fromTheSeam = fromTheSeam && std::abs(mesh.points[on].x - 20.0) < 1e-6;
        asItLies = asItLies && lit(firstBeside + k).z > 0.99;  // the left square faces the viewer
        turnedOnTheSeam = turnedOnTheSeam && lit(on).z < 0.8 && lit(on).x > 0.5;
    }
    EXPECT(fromTheSeam, "the triangles that touch the seam have points of their own beside it");
    EXPECT(asItLies, "which are lit as the panel lies");
    EXPECT(turnedOnTheSeam, "while on the seam the cloth is lit out of the fold, as the other side is");

    // With no fold the seam is no line: its sides share their normals and nothing is put beside it, so the
    // cloth is lit across it as it is inside a panel, and a dart shows no edge.
    session::Session unfolded(plain, session::Threading::OneStepPerAdvance);
    unfolded.update();
    const Scene smooth = sceneOf(unfolded, {.body = false});
    REQUIRE(smooth.surfaces.size() == 2);
    EXPECT(smooth.surfaces[0].between.empty(), "a seam with no fold has no points of its own beside it");
}

TEST_CASE("a crease that opens to nothing is drawn round where it is turned and as plain cloth where it is not")
{
    // Turned 90 degrees at the top, not at all at the bottom.
    const CreasedSheet sheet = creasedSheet({.angle = 90_deg, .opens = 90_deg});
    REQUIRE(!sheet.surface.between.empty());
    // How alike the points beside a particle of the crease are lit and the particle itself: 1 the same way.
    double atTheTop = 1.0, atTheBottom = 1.0;
    for (std::size_t k = 0; k < sheet.surface.between.size(); ++k) {
        const std::uint32_t on = sheet.surface.between[k].from;
        const double alike = dot(sheet.lit(sheet.firstBeside() + static_cast<std::uint32_t>(k)), sheet.lit(on));
        if (sheet.mesh.points[on].y > 30.0 - 1e-6) atTheTop = std::min(atTheTop, alike);
        if (sheet.mesh.points[on].y < 1e-6) atTheBottom = std::min(atTheBottom, alike);
    }
    EXPECT((atTheTop < 0.9), "where it is turned 90 degrees the cloth beside it is lit apart from the crease");
    EXPECT((atTheBottom > 0.999), "where it is not turned the cloth is lit as with no crease");
}

// #309
TEST_CASE("the hip line of pleats is drawn on the cloth of its selected panel, as wide as the panel is there folded; with no hip line there is none")
{
    const auto skirt = [](double hipDown) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = Expr(hipDown), .hipWidth = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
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
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down, at y = 12: a ribbon's line
    // from 5 cm up on the left to 10 cm up on the right.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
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
            for (std::size_t i = 0; i < surface.particles(); ++i)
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
