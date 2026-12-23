// Unit tests of Renderer.cpp: pictures drawn off screen and read back. They use
// whatever Vulkan the machine has (a software one such as lavapipe is enough)
// and are skipped where there is none.

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "HiddenWindow.h"
#include "Limb.h"
#include "twintailor/render/Camera.h"
#include "twintailor/render/Renderer.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/sim/AvatarImport.h"

namespace twintailor::tests {

using namespace twintailor::render;

// One renderer for all the tests: starting Vulkan takes a moment.
inline Renderer* renderer() {
    static std::expected<std::unique_ptr<Renderer>, std::string> made = Renderer::create({});
    return made ? made->get() : nullptr;
}

inline std::string whyNoVulkan() {
    const auto made = Renderer::create({});
    return made ? std::string() : made.error();
}

// A square facing the camera, `size` cm across, at depth z.
inline Surface square(float size, float z, Colour colour) {
    const float h = size / 2.0f;
    return {.points = {{-h, 100.0f - h, z}, {h, 100.0f - h, z}, {h, 100.0f + h, z}, {-h, 100.0f + h, z}},
            .normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
            .triangles = {0, 1, 2, 0, 2, 3},
            .colour = colour};
}

// A camera level with what it looks at, in front of it, and its picture of
// this size, lit from straight ahead.
inline View facing(int width, int height) {
    OrbitCamera camera;
    camera.pitch = 0.0;
    View view = camera.view({width, height});
    view.toLight = {0.0, 0.0, 1.0};
    return view;
}

inline std::expected<Picture, std::string> draw(const Scene& scene, const View& view, const std::vector<Surface>& overlay = {}) {
    return renderer()->draw(std::make_shared<const Scene>(scene), view, overlay);
}
inline std::expected<Picture, std::string> draw(const Scene& scene, int width, int height) { return draw(scene, facing(width, height)); }

} // namespace twintailor::tests

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

namespace {

// A body made in memory: one rounded limb standing on the floor, 160 cm tall.
BodySurface figure() { return tests::limb({0, 10, 0}, {0, 150, 0}, 10, 10); }

// Puts a body made in memory into the session's document, as loading an avatar does.
void putOn(session::Session& session, const BodySurface& body) {
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setAvatar(std::make_shared<const Avatar>(sim::avatarOf(body, "figure.obj"))); },
                                   {.touches = session::Touches::PlacementOnly}));
}

bool near(Colour a, Colour b) { return std::abs(a.red - b.red) < 0.02f && std::abs(a.green - b.green) < 0.02f && std::abs(a.blue - b.blue) < 0.02f; }

} // namespace

TEST_CASE("an empty scene is the background")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    const auto picture = draw(scene, 64, 48);
    REQUIRE(picture);
    EXPECT((picture->width == 64 && picture->pixels.size() == 64u * 48u * 4u), "a picture of the size asked for");
    EXPECT((near(picture->at(0, 0), scene.background) && near(picture->at(63, 47), scene.background)), "all of it the background");
}

TEST_CASE("a surface facing the light is drawn in its colour, the nearer in front")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    scene.surfaces.push_back(square(60.0f, 0.0f, {1.0f, 0.0f, 0.0f}));  // about 29 pixels across, 400 cm away
    scene.surfaces.push_back(square(20.0f, 20.0f, {0.0f, 1.0f, 0.0f}));  // nearer the camera, drawn second
    const auto picture = draw(scene, 160, 120);
    REQUIRE(picture);
    EXPECT((near(picture->at(80, 60), {0.0f, 1.0f, 0.0f})), "the near square covers the middle");
    EXPECT((near(picture->at(80 + 10, 60), {1.0f, 0.0f, 0.0f})), "the far one shows around it, fully lit");
    EXPECT((near(picture->at(2, 2), scene.background)), "and the corners are empty");

    std::swap(scene.surfaces[0], scene.surfaces[1]);
    const auto reordered = draw(scene, 160, 120);
    REQUIRE(reordered);
    EXPECT((near(reordered->at(80, 60), {0.0f, 1.0f, 0.0f})), "whatever order they are drawn in");
}

TEST_CASE("the back of a surface is lit too, a little darker")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface back = square(60.0f, 0.0f, {1.0f, 1.0f, 1.0f});
    for (Point& n : back.normals) n.z = -1.0f;
    scene.surfaces.push_back(back);
    const auto picture = draw(scene, 80, 60);
    REQUIRE(picture);
    const Colour seen = picture->at(40, 30);
    EXPECT((seen.red > 0.7f && seen.red < 0.95f), "lit from behind: 0.28 + 0.72 * 0.8");
}

TEST_CASE("a surface with a back colour shows it only from behind, the side it is wound clockwise on")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface sheet = square(60.0f, 0.0f, {1.0f, 0.0f, 0.0f});
    sheet.back = Colour{0.0f, 1.0f, 0.0f};
    sheet.lit = false;
    scene.surfaces.push_back(sheet);
    const auto front = draw(scene, 160, 120);
    REQUIRE(front);
    EXPECT((near(front->at(80 + 10, 60), {1.0f, 0.0f, 0.0f})), "counter-clockwise towards the camera: the front colour");
    scene.surfaces[0].triangles = {0, 2, 1, 0, 3, 2};  // the same square, wound the other way
    const auto back = draw(scene, 160, 120);
    REQUIRE(back);
    EXPECT((near(back->at(80 + 10, 60), {0.0f, 1.0f, 0.0f})), "seen from behind: the back colour");
}

TEST_CASE("a flat panel looks different from behind than from the front")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    doc.add(panel, Rect{.width = 60_cm, .height = 60_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    session.update();
    // A spot on the panel, looking level at it from `yaw` degrees round it.
    const auto seen = [&](double yaw) {
        OrbitCamera camera;
        camera.pitch = 0.0;
        camera.yaw = yaw;
        const auto picture = draw(sceneOf(session, {.body = false}), camera.view({160, 120}));
        REQUIRE(picture);
        return picture->at(80 + 5, 60 - 5);
    };
    const Colour front = seen(0.0), back = seen(180.0);
    EXPECT((front.red > 0.7f), "from +z, where the body faces: the front, in the cloth's grey");
    EXPECT((back.red < front.red * 0.65f), "from behind: much darker");
    EXPECT((back.blue / back.red > front.blue / front.red + 0.2f), "and cooler, not only shaded");
}

TEST_CASE("a surface that is not lit keeps its colour flat, in the overlay too, whichever way it faces")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface flat = square(60.0f, 0.0f, {0.3f, 0.6f, 0.9f});
    for (Point& n : flat.normals) n = {1.0f, 0.0f, 0.0f};  // side on to the light: lit, it would be dark
    flat.lit = false;
    scene.surfaces.push_back(flat);
    Surface gizmo = square(10.0f, -50.0f, {1.0f, 0.2f, 0.2f});  // behind the square, but in the overlay
    for (Point& n : gizmo.normals) n = {0.0f, 1.0f, 0.0f};
    gizmo.lit = false;
    const auto picture = draw(scene, facing(160, 120), {gizmo});
    REQUIRE(picture);
    EXPECT((near(picture->at(80 + 10, 60), {0.3f, 0.6f, 0.9f})), "the surface is its colour exactly, without shade");
    EXPECT((near(picture->at(80, 60), {1.0f, 0.2f, 0.2f})), "and so is the overlay, in front of it");
}

TEST_CASE("lines are drawn over the background and pictures may change size")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    scene.lines.push_back({{{-100.0f, 100.0f, 0.0f}, {100.0f, 100.0f, 0.0f}}, {1.0f, 1.0f, 0.0f}});
    const auto picture = draw(scene, 101, 75);
    REQUIRE(picture);
    bool found = false;
    for (int y = 34; y <= 40; ++y) found = found || near(picture->at(50, y), {1.0f, 1.0f, 0.0f});
    EXPECT(found, "a line across the middle");
    const auto bigger = draw(scene, 300, 200);
    EXPECT((bigger && bigger->width == 300 && bigger->height == 200), "a picture of another size");
}

TEST_CASE("a lifted line shows on a surface it lies just behind, but not through one well in front of it")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const Colour yellow{1.0f, 1.0f, 0.0f};
    // Whether the line across the middle of a grey square shows.
    const auto shows = [&](float depth, float lift) {
        Scene scene;
        Surface sheet = square(60.0f, 0.0f, {0.5f, 0.5f, 0.5f});
        sheet.lit = false;
        scene.surfaces.push_back(sheet);
        scene.lines.push_back({.points = {{-20.0f, 100.0f, depth}, {20.0f, 100.0f, depth}}, .colour = yellow, .lift = lift});
        const auto picture = draw(scene, 160, 120);
        REQUIRE(picture);
        bool found = false;
        for (int y = 56; y <= 64; ++y) found = found || near(picture->at(86, y), yellow);
        return found;
    };
    EXPECT(!shows(-0.2f, 0.0f), "just behind the surface, a line is hidden");
    EXPECT(shows(-0.2f, 0.5f), "lifted, it shows");
    EXPECT(!shows(-5.0f, 0.5f), "what is well behind stays hidden");
}

// #332
TEST_CASE("a tape behind a panel is drawn with the faint style, and the body hides it whole")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const Colour yellow{1.0f, 1.0f, 0.0f}, grey{0.5f, 0.5f, 0.5f};
    // The strongest yellow (its red over its blue) across the middle of the picture: 1 for the line whole, 0 for none of it.
    const auto shows = [&](std::optional<PanelId> panel, float depth, float behind, float alpha = 1.0f) {
        Scene scene;
        Surface sheet = square(60.0f, 0.0f, {grey.red, grey.green, grey.blue, alpha});
        sheet.lit = false;
        sheet.panel = panel;
        scene.surfaces.push_back(sheet);
        scene.lines.push_back({.points = {{-20.0f, 100.0f, depth}, {20.0f, 100.0f, depth}}, .colour = yellow, .behind = behind});
        const auto picture = draw(scene, 160, 120);
        REQUIRE(picture);
        float most = 0.0f;
        for (int y = 56; y <= 64; ++y) most = std::max(most, picture->at(86, y).red - picture->at(86, y).blue);
        return most;
    };
    const PanelId panel{1};
    EXPECT_NEAR(std::round(shows(panel, -5.0f, 0.4f) * 50.0f) / 50.0f, 0.4f, "behind a panel, as much of it as it says");
    EXPECT(shows(panel, -5.0f, 0.0f) < 0.02f, "none, unless it says so");
    EXPECT(shows(panel, 5.0f, 0.4f) > 0.98f, "in front of the panel it is whole");
    EXPECT(shows(std::nullopt, -5.0f, 0.4f) < 0.02f, "the body hides it whole");
    EXPECT(shows(std::nullopt, 5.0f, 0.4f) > 0.98f, "and shows it whole in front");
}

TEST_CASE("a wider line covers more of the picture, where the card draws wider lines")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    if (renderer()->widestLine() < 5.0f) SKIP("This card draws no wider lines.");
    const Colour yellow{1.0f, 1.0f, 0.0f};
    const auto rows = [&](float width) {
        Scene scene;
        scene.lines.push_back({.points = {{-100.0f, 100.0f, 0.0f}, {100.0f, 100.0f, 0.0f}}, .colour = yellow, .width = width});
        const auto picture = draw(scene, 101, 75);
        REQUIRE(picture);
        int covered = 0;
        for (int y = 0; y < 75; ++y) covered += near(picture->at(50, y), yellow);
        return covered;
    };
    EXPECT(rows(1.0f) <= 2, "one pixel wide as it was");
    EXPECT(rows(5.0f) >= 4, "five wide");
}

TEST_CASE("outlined surfaces have one line round what is seen of them, beside it, and keep their own colour")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const Colour amber{1.0f, 0.75f, 0.25f}, blue{0.0f, 0.0f, 1.0f}, green{0.0f, 1.0f, 0.0f};
    const View view = facing(200, 160);
    // Two squares beside each other with a hair's gap between them, and a third in front of a corner of the right one.
    const auto flat = [](float left, float right, float bottom, float top, float z, Colour colour) {
        Surface surface = square(1.0f, z, colour);
        const float middle = surface.points[0].y + 0.5f * (surface.points[2].y - surface.points[0].y);
        surface.points = {{left, middle + bottom, z}, {right, middle + bottom, z}, {right, middle + top, z}, {left, middle + top, z}};
        surface.lit = false;
        return surface;
    };
    Scene scene;
    scene.outline = {.colour = amber, .width = 4.0f};
    scene.surfaces = {flat(-40.0f, -0.8f, -30.0f, 30.0f, 0.0f, blue), flat(0.8f, 40.0f, -30.0f, 30.0f, 0.0f, blue), flat(15.0f, 60.0f, 0.0f, 50.0f, 10.0f, green)};
    const auto plain = draw(scene, view);
    scene.surfaces[0].outlined = scene.surfaces[1].outlined = true;
    const auto drawn = draw(scene, view);
    REQUIRE((plain && drawn));
    // Every pixel that changed became amber, and all of them are a line's width from the blue that is seen.
    int line = 0, wrong = 0, far = 0;
    for (int y = 0; y < 160; ++y)
        for (int x = 0; x < 200; ++x) {
            const Colour now = drawn->at(x, y);
            if (near(now, plain->at(x, y))) continue;
            ++line;
            wrong += near(plain->at(x, y), blue);
            bool beside = false;
            for (int v = std::max(y - 5, 0); v <= std::min(y + 5, 159); ++v)
                for (int u = std::max(x - 5, 0); u <= std::min(x + 5, 199); ++u) beside = beside || near(plain->at(u, v), blue);
            far += !beside;
        }
    EXPECT(line > 300, "there is a line");
    EXPECT(wrong == 0, "no pixel of the surfaces themselves changes colour");
    EXPECT(far == 0, "and what is hidden behind another surface has no line and no fill over it");
    int gap = 0, between = 0, over = 0;
    for (int y = 0; y < 160; ++y)
        for (int x = 3; x < 197; ++x) {
            const bool inGap = !near(plain->at(x, y), blue) && near(plain->at(x - 3, y), blue) && near(plain->at(x + 3, y), blue);
            gap += inGap;
            between += inGap && near(drawn->at(x, y), amber);
            over += near(plain->at(x, y), green) && near(drawn->at(x, y), amber);
        }
    EXPECT(gap > 20, "the gap is seen");
    EXPECT(between == 0, "and has no line");
    EXPECT(over > 20, "the line runs along the edge of what hides them");
}

TEST_CASE("a surface that lets light through shows what is behind it, whatever order they are given in")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface glass = square(60.0f, 0.0f, {0.0f, 0.0f, 1.0f, 0.5f});
    glass.lit = false;
    Surface behind = square(60.0f, -20.0f, {1.0f, 0.0f, 0.0f});
    behind.lit = false;
    scene.surfaces = {glass, behind};  // the one in front given first
    scene.lines.push_back({.points = {{-20.0f, 100.0f, -5.0f}, {20.0f, 100.0f, -5.0f}}, .colour = {0.0f, 1.0f, 0.0f}});
    const auto picture = draw(scene, 160, 120);
    REQUIRE(picture);
    EXPECT((near(picture->at(80, 52), {0.5f, 0.0f, 0.5f})), "half the surface behind, half its own colour");
    bool line = false;
    for (int y = 56; y <= 64; ++y) line = line || near(picture->at(86, y), {0.0f, 0.5f, 0.5f});
    EXPECT(line, "a line behind it shows through too");
}

TEST_CASE("a see-through surface hides nothing behind it, not even another that lets light through")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface inFront = square(60.0f, 0.0f, {0.0f, 0.0f, 1.0f, 0.5f});
    Surface further = square(60.0f, -20.0f, {1.0f, 0.0f, 0.0f, 0.5f});
    inFront.lit = further.lit = false;
    scene.surfaces = {inFront, further};  // the one in front given first
    const auto picture = draw(scene, 160, 120);
    REQUIRE(picture);
    EXPECT((picture->at(80, 52).red > 0.3f), "the far one is blended in too");
}

TEST_CASE("of a see-through surface drawn nearest only, one layer is blended in, whatever order its triangles are in")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    // A closed shape seen from the front: two squares of one surface, one behind the other.
    const auto picture = [&](bool farFirst) {
        Scene scene;
        Surface shape = square(60.0f, 0.0f, {0.0f, 0.0f, 1.0f, 0.5f});
        const Surface behind = square(60.0f, -20.0f, {});
        shape.points.insert(farFirst ? shape.points.begin() : shape.points.end(), behind.points.begin(), behind.points.end());
        shape.normals.insert(shape.normals.end(), behind.normals.begin(), behind.normals.end());
        shape.triangles = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
        shape.lit = false;
        shape.nearestOnly = true;
        scene.surfaces = {shape};
        // Behind both its layers, a solid square, given after it.
        Surface cloth = square(60.0f, -40.0f, {1.0f, 0.0f, 0.0f});
        cloth.lit = false;
        scene.surfaces.push_back(cloth);
        return draw(scene, 160, 120);
    };
    for (const bool farFirst : {false, true}) {
        const auto drawn = picture(farFirst);
        REQUIRE(drawn);
        EXPECT((near(drawn->at(80, 52), {0.5f, 0.0f, 0.5f})), "half of what is behind, half of one layer of it");
    }
}

TEST_CASE("cloth inside a see-through body shows through it, and a deactivated panel before it does not hide it")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    // A panel standing inside the limb, as cloth that has gone into the body.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "inside"});
    doc.add(panel, Rect{.width = 14_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    OrbitCamera camera;
    camera.target = {0.0, 80.0, 0.0};
    camera.pitch = 0.0;
    camera.yaw = 0.0;
    const auto middle = [&](bool seeThrough) {
        const auto picture = draw(sceneOf(session, {.seeThroughBody = seeThrough}), camera.view({160, 120}));
        REQUIRE(picture);
        return picture->at(80 + 1, 60);
    };
    const Colour solid = middle(false), through = middle(true);
    const auto bare = draw(sceneOf(session, {.body = false}), camera.view({160, 120}));
    REQUIRE(bare);
    const Colour cloth = bare->at(80 + 1, 60);
    EXPECT((cloth.red - solid.red > 0.15f), "the solid body hides the panel");
    EXPECT((through.red > solid.red + 0.1f && through.red < cloth.red - 0.02f), "see-through, it is the panel's colour tinted by the body's");

    // A deactivated panel (see-through itself) in front of the body: the body still shows through it.
    const PanelId front = session.editor().document().panels().front();
    REQUIRE(tests::change(session, [&](Document& d) { d.arrange(front, Arrangement{.placed = true, .at = {0, 80, 20}}); },
                                   {.touches = session::Touches::PlacementOnly}));
    session.setPanelActive(front, false);
    session.update();
    const Colour faded = middle(true);
    const auto without = draw(sceneOf(session, {.body = false, .seeThroughBody = true}), camera.view({160, 120}));
    REQUIRE(without);
    EXPECT((std::abs(faded.red - without->at(80 + 1, 60).red) > 0.03f), "the body is seen where a deactivated panel is in front of it");
}

TEST_CASE("the wire of a surface is drawn along the sides of its triangles")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    Scene scene;
    Surface square;
    square.points = {{-10, -10, 0}, {10, -10, 0}, {10, 10, 0}, {-10, 10, 0}};
    square.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    square.triangles = {0, 1, 2, 0, 2, 3};
    square.colour = {1, 1, 1};
    square.lit = false;
    scene.surfaces.push_back(square);
    OrbitCamera camera;
    camera.target = {0.0, 0.0, 0.0};
    camera.pitch = 0.0;
    camera.yaw = 0.0;
    camera.distance = 60.0;
    // How many of the picture's points are dark on the way across the square's middle, over its diagonal.
    const auto darkOnes = [&] {
        const auto picture = draw(scene, camera.view({200, 200}));
        REQUIRE(picture);
        int dark = 0;
        for (int x = 90; x < 110; ++x) dark += picture->at(x, 100).red < 0.5F ? 1 : 0;
        return dark;
    };
    EXPECT(darkOnes() == 0, "a plain square is white all over");
    scene.surfaces[0].wire = Colour{0, 0, 0};
    const int dark = darkOnes();
    EXPECT((dark >= 1 && dark <= 3), "with its wire, the diagonal between its triangles is a thin dark line");
}

TEST_CASE("the body is in the picture of a session")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    session::Session session({}, session::Threading::OneStepPerAdvance);
    putOn(session, figure());
    session.update();
    OrbitCamera camera;
    const auto box = extentOf(session);
    REQUIRE(box);
    camera.frame(*box, {120, 120});
    const Scene scene = sceneOf(session, {});
    const auto picture = draw(scene, camera.view({120, 120}));
    REQUIRE(picture);
    EXPECT((!near(picture->at(60, 60), scene.background)), "the body fills the middle");
    EXPECT((near(picture->at(2, 2), scene.background)), "with room around it");
}

//----------------------------------------------------------------------------
// What the graphics card is handed, and that
// it keeps it. Skipped where there is no Vulkan.

TEST_CASE("a surface with a shared shape is drawn as one with its own points, picture after picture, and another takes its place")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const auto shapeOfSquare = [](float size, float z, Colour colour) {
        const Surface own = square(size, z, colour);
        Surface shared{.points = {}, .normals = {}, .triangles = {}, .colour = colour};
        shared.shape = std::make_shared<const Shape>(Shape{.points = own.points, .normals = own.normals, .triangles = own.triangles});
        return shared;
    };
    const Colour red{1.0f, 0.0f, 0.0f}, green{0.0f, 1.0f, 0.0f};
    const Lines line{{{-40, 100, 40}, {40, 100, 40}}, {0.0f, 0.0f, 1.0f, 1.0f}};
    const auto pictureOf = [&](std::vector<Surface> surfaces) {
        Scene scene;
        scene.surfaces = std::move(surfaces);
        scene.lines = {line};
        const auto picture = draw(scene, 96, 72);
        REQUIRE(picture);
        return picture->pixels;
    };
    const auto plain = pictureOf({square(60.0f, 0.0f, red), square(20.0f, 20.0f, green)});
    {
        // A shape behind, a surface of its own in front, and a line: each from its own buffer.
        const Surface behind = shapeOfSquare(60.0f, 0.0f, red);
        EXPECT(pictureOf({behind, square(20.0f, 20.0f, green)}) == plain, "the same picture");
        EXPECT(pictureOf({behind, square(20.0f, 20.0f, green)}) == plain, "and again, from the card");
        const Surface front = shapeOfSquare(20.0f, 20.0f, green);
        EXPECT(pictureOf({behind, front}) == plain, "two shapes");
        Surface again = behind;
        again.colour = green;
        again.back = std::nullopt;
        EXPECT(pictureOf({again}) == pictureOf({square(60.0f, 0.0f, green)}), "a shape takes the colour it is drawn in");
    }
    // Those are gone; others are made, which may take their places in memory.
    for (const float size : {40.0f, 10.0f, 50.0f}) {
        const Surface next = shapeOfSquare(size, 0.0f, red);
        EXPECT(pictureOf({next}) == pictureOf({square(size, 0.0f, red)}), "the new shape, not what was there before");
    }
    EXPECT(pictureOf({square(60.0f, 0.0f, red), square(20.0f, 20.0f, green)}) == plain, "and without any, as at first");
}

TEST_CASE("a scene is handed to the card once: it is drawn from wherever it is seen, with whatever is in front of it, until another is drawn")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const Colour red{1.0f, 0.0f, 0.0f}, green{0.0f, 1.0f, 0.0f}, blue{0.0f, 0.0f, 1.0f};
    Scene made;
    made.surfaces.push_back(square(60.0f, 0.0f, red));
    made.lines.push_back({.points = {{-40, 100, 40}, {40, 100, 40}}, .colour = blue, .lift = 0.5f});
    Surface inFront = square(10.0f, 30.0f, green);
    inFront.lit = false;
    OrbitCamera camera;
    camera.yaw = 30.0;
    const View ahead = facing(96, 72), aside = camera.view({96, 72});

    const auto kept = std::make_shared<Scene>(made);
    const auto straight = renderer()->draw(kept, ahead);
    REQUIRE(straight);
    // The same scene, kept, against one that is handed over afresh.
    const auto again = [&](const View& view, const std::vector<Surface>& overlay) {
        const auto picture = renderer()->draw(kept, view, overlay);
        REQUIRE(picture);
        return picture->pixels;
    };
    const auto fromAside = again(aside, {});
    const auto covered = again(ahead, {inFront});
    const auto uncovered = again(ahead, {});
    EXPECT((fromAside == draw(made, aside)->pixels), "from another side, as a fresh one");
    EXPECT((covered == draw(made, ahead, {inFront})->pixels && covered != straight->pixels), "with something in front");
    EXPECT((uncovered == straight->pixels), "and without it again");

    // A scene is not changed once drawn: what is changed in it all the same is not sent to the card.
    REQUIRE(renderer()->draw(kept, ahead));  // `draw` above has drawn others since
    kept->surfaces[0].colour = green;
    EXPECT((again(ahead, {}) == straight->pixels), "it is the one the card holds");
    const auto changed = renderer()->draw(std::make_shared<const Scene>(*kept), ahead);
    REQUIRE(changed);
    EXPECT(changed->pixels != straight->pixels, "another scene is drawn as it is");
}

//----------------------------------------------------------------------------
// Drawing into a window, one that is never
// shown (Windows only). Skipped where there is no Vulkan.

#ifdef _WIN32
TEST_CASE("a window is drawn into, picture after picture, also when it changes size")
{
    auto made = Renderer::create({.forWindows = true});
    if (!made) SKIP("No Vulkan on this machine: " << made.error());
    Renderer& drawing = **made;
    const tests::HiddenWindow window(drawing.instance(), 400, 300);  // goes after the swapchain, before the renderer
    auto chain = drawing.swapchainFor(window.surface());
    REQUIRE(chain);
    Scene first;
    first.surfaces.push_back(square(60.0f, 0.0f, {1.0f, 0.0f, 0.0f}));
    first.lines.push_back({.points = {{-40, 100, 40}, {40, 100, 40}}, .colour = {0.0f, 0.0f, 1.0f}});
    const auto scene = std::make_shared<const Scene>(first);
    const std::vector<Surface> overlay{square(10.0f, 30.0f, {0.0f, 1.0f, 0.0f})};
    const auto shown = [&](int width, int height) {
        const std::expected<void, std::string> presented = (*chain)->present(scene, facing(width, height), overlay);
        INFO((presented ? std::string() : presented.error()));
        return presented.has_value();
    };
    for (int i = 0; i < 5; ++i) EXPECT(shown(400, 300), "picture after picture");
    for (int i = 0; i < 3; ++i) EXPECT(shown(401, 300), "also asked for a size the window does not quite have");
    window.resize(500, 300);
    for (int i = 0; i < 3; ++i) EXPECT(shown(500, 300), "a window of a new size");
    window.resize(0, 0);
    EXPECT(shown(0, 0), "one with no size has nothing to show");
    EXPECT(shown(400, 300), "even if it is asked for a picture");
    window.resize(400, 300);
    EXPECT(shown(400, 300), "and shows again");
    EXPECT(drawing.draw(scene, facing(64, 48)), "the same renderer still draws off screen");
}
#endif

TEST_CASE("a renderer not made to draw into windows says so when asked for one")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const auto chain = renderer()->swapchainFor(nullptr);  // refused before the window is looked at
    EXPECT((!chain && chain.error().find("window") != std::string::npos), "words, not a crash");
}
