#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "GizmoHelpers.h"
#include "twintailor/render/Camera.h"
#include "twintailor/render/Labels.h"
#include "twintailor/render/Scene.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

namespace {

Point pointOf(Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }

// A label of this text at the middle of the camera's view.
Label saying(std::string text,
             Beside beside = Beside::Below) {
    return Label{.places = {{0.0F, 100.0F, 0.0F}}, .facing = {}, .text = std::move(text), .colour = {1.0F, 1.0F, 1.0F}, .beside = beside};
}

std::size_t trianglesOf(const std::vector<Surface>& overlay) {
    std::size_t count = 0;
    for (const Surface& surface : overlay) {
        count += surface.triangles.size() / 3;
    }
    return count;
}

// Where a surface is drawn: the box round its points in the picture.
struct Box {
    double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;
    double width() const { return right - left; }
    double height() const { return bottom - top; }
};
Box drawnBox(const Surface& surface,
             const View& view) {
    Box box;
    for (const Point& p : surface.points) {
        const std::optional<PicturePoint> at = pictureOf(view, {p.x, p.y, p.z});
        REQUIRE(at);
        box.left = std::min(box.left, at->x), box.right = std::max(box.right, at->x), box.top = std::min(box.top, at->y),
        box.bottom = std::max(box.bottom, at->y);
    }
    return box;
}

}  // namespace

// #283
TEST_CASE("a label is written flat to the screen in its colour, on a soft outline, with no plate behind it") {
    std::vector<Surface> overlay;
    const View view = aslant().view(size);
    addLabels(overlay, {saying("38.1 cm")}, view, 1.0);
    REQUIRE(overlay.size() == 2);  // the outline, and the words on it
    EXPECT((!overlay[0].lit && !overlay[1].lit), "both drawn without light and shade");
    EXPECT((overlay[1].colour.red == 1.0F && overlay[1].colour.alpha == 1.0F), "the words in the label's colour, solid");
    EXPECT((overlay[0].colour.alpha < 1.0F && overlay[0].colour.red < 0.3F),
           "the outline dark and soft, so that the words read on any colour");

    const Box words = drawnBox(overlay[1], view);
    const Box outline = drawnBox(overlay[0], view);
    EXPECT((words.height() > 10.0 && words.height() < 24.0), "a line of text, about 14 pixels tall");
    EXPECT((words.width() > 50.0 && words.width() < 130.0), "and not wider than its words need");
    EXPECT((outline.width() < words.width() + 6.0 && outline.height() < words.height() + 6.0),
           "the outline is a thin edge to the strokes, not a box round them");
}

TEST_CASE("a label beside a place does not cover it: below it, or to the right of it") {
    const View view = aslant().view(size);
    const std::optional<PicturePoint> place = pictureOf(view, {0.0, 100.0, 0.0});
    REQUIRE(place);
    std::vector<Surface> below;
    std::vector<Surface> right;
    addLabels(below, {saying("38.1 cm", Beside::Below)}, view, 1.0);
    addLabels(right, {saying("38.1 cm", Beside::Right)}, view, 1.0);
    REQUIRE((below.size() == 2 && right.size() == 2));
    const Box under = drawnBox(below[1], view);
    const Box beside = drawnBox(right[1], view);
    EXPECT((under.top > place->y + 2.0 && under.left < place->x && under.right > place->x), "below: under the place, in the middle of it");
    EXPECT((beside.left > place->x + 2.0 && beside.top < place->y && beside.bottom > place->y),
           "right: to its right, in the middle of its height");
}

TEST_CASE("a label is as wide as its text is long, and the digits, the point and the unit all have a shape") {
    std::size_t last = 0;
    for (const char* text : {"1", "1 cm", "11.1 cm", "111.1 cm", "0123456789.cm 111.111"}) {
        std::vector<Surface> overlay;
        addLabels(overlay, {saying(text)}, aslant().view(size), 1.0);
        REQUIRE(overlay.size() == 2);
        EXPECT(trianglesOf(overlay) > last, "more text, more shapes");
        last = trianglesOf(overlay);
    }
    std::vector<Surface> unknown;
    addLabels(unknown, {saying("?")}, aslant().view(size), 1.0);
    EXPECT(unknown.empty(), "a letter it has no shape for is left blank, without a failure");
}

TEST_CASE("a label is as big on the screen near and far, and bigger on a denser screen") {
    const auto heightOf = [](double distance, double pixel) {
        OrbitCamera camera = aslant();
        camera.distance = distance;
        std::vector<Surface> overlay;
        const View view = camera.view(size);
        addLabels(overlay, {saying("8")}, view, pixel);
        return drawnBox(overlay.back(), view).height();
    };
    EXPECT(std::abs(heightOf(300.0, 1.0) - heightOf(900.0, 1.0)) < 1.5, "the same height at any distance");
    EXPECT(heightOf(300.0, 2.0) > 1.8 * heightOf(300.0, 1.0), "twice as tall on a screen twice as dense");
}

TEST_CASE("a label with several places is written at the one nearest the eye") {
    const View view = aslant().view(size);
    Label label = saying("8");
    const Vec3 nearer = view.eye + normalized(Vec3{0.0, 100.0, 0.0} - view.eye) * 100.0;  // 100 cm from the eye, on the way to the middle
    label.places = {{0.0F, 100.0F, 0.0F}, pointOf(nearer)};
    std::vector<Surface> overlay;
    addLabels(overlay, {label}, view, 1.0);
    REQUIRE(overlay.size() == 2);
    const std::optional<PicturePoint> there = pictureOf(view, nearer);
    REQUIRE(there);
    const Box box = drawnBox(overlay[1], view);
    EXPECT(std::abs((box.left + box.right) / 2.0 - there->x) < 20.0, "round the nearer place");
}

TEST_CASE("a label is not written where the surface it is on turns from the eye") {
    const View view = aslant().view(size);
    Label label = saying("38.1 cm");
    const Vec3 toEye = normalized(view.eye - Vec3{0.0, 100.0, 0.0});
    label.facing = {pointOf(toEye)};
    std::vector<Surface> toward;
    addLabels(toward, {label}, view, 1.0);
    EXPECT(!toward.empty(), "written on a surface that faces the eye");
    label.facing = {pointOf(toEye * -1.0)};
    std::vector<Surface> away;
    addLabels(away, {label}, view, 1.0);
    EXPECT(away.empty(), "left out on one that faces away");
    label.facing = {pointOf(toEye), pointOf(toEye * -1.0)};
    std::vector<Surface> half;
    addLabels(half, {label}, view, 1.0);
    EXPECT(half.empty(), "left out when any of its places faces away");
}

TEST_CASE("a label behind the eye is not written") {
    const View view = aslant().view(size);
    Label label = saying("1");
    label.places = {pointOf(view.eye - view.forward * 50.0)};
    std::vector<Surface> overlay;
    addLabels(overlay, {label}, view, 1.0);
    EXPECT(overlay.empty(), "nothing");
}

// #283
TEST_CASE("a marker is a round dot flat to the screen, a rim round a coloured middle, as big near and far") {
    const auto dotAt = [](double distance, double pixel, std::optional<Point> facing = std::nullopt) {
        OrbitCamera camera = aslant();
        camera.distance = distance;
        std::vector<Surface> overlay;
        addMarkers(overlay, {Marker{.place = {0.0F, 100.0F, 0.0F}, .facing = facing, .colour = {0.2F, 0.9F, 0.55F}}}, camera.view(size),
                   pixel);
        return std::pair{overlay, camera.view(size)};
    };
    const auto [near, nearView] = dotAt(300.0, 1.0);
    REQUIRE(near.size() == 2);
    EXPECT((!near[0].lit && !near[1].lit && near[1].colour.green == 0.9F), "drawn flat, the middle in the marker's colour");
    EXPECT((near[0].colour.red > 0.9F && near[0].colour.green > 0.9F), "with a pale rim, which shows on dark and on pale alike");
    const Box rim = drawnBox(near[0], nearView);
    const Box middle = drawnBox(near[1], nearView);
    const std::optional<PicturePoint> place = pictureOf(nearView, {0.0, 100.0, 0.0});
    REQUIRE(place);
    EXPECT((rim.width() > 9.0 && rim.width() < 16.0 && middle.width() < rim.width() - 1.5),
           "about 12 pixels across, the middle smaller than the rim");
    EXPECT((std::abs((rim.left + rim.right) / 2.0 - place->x) < 1.0 && std::abs((rim.top + rim.bottom) / 2.0 - place->y) < 1.0),
           "centred on the place");
    const auto [far, farView] = dotAt(900.0, 1.0);
    EXPECT(std::abs(drawnBox(far[0], farView).width() - rim.width()) < 1.0, "the same size far off");
    const auto [dense, denseView] = dotAt(300.0, 2.0);
    EXPECT(drawnBox(dense[0], denseView).width() > 1.8 * rim.width(), "twice as big on a screen twice as dense");
}

TEST_CASE("a marker with no rim is its coloured middle alone, as big as it says") {
    const View view = aslant().view(size);
    std::vector<Surface> plain;
    std::vector<Surface> rimmed;
    addMarkers(plain,
               {Marker{.place = {0.0F, 100.0F, 0.0F}, .facing = std::nullopt, .colour = {0.1F, 0.25F, 0.95F}, .radius = 6.6, .rim = false}},
               view, 1.0);
    addMarkers(rimmed, {Marker{.place = {0.0F, 100.0F, 0.0F}, .facing = std::nullopt, .colour = {0.1F, 0.25F, 0.95F}}}, view, 1.0);
    REQUIRE((plain.size() == 1 && rimmed.size() == 2));
    EXPECT((plain[0].colour.blue == 0.95F), "in the marker's colour, with no pale rim");
    EXPECT((std::abs(drawnBox(plain[0], view).width() - 13.2) < 1.0), "13 pixels across, as its radius says");
    EXPECT((drawnBox(plain[0], view).width() > drawnBox(rimmed[1], view).width() + 3.0), "bigger than a middle of the usual size");
}

TEST_CASE("a marker is not drawn where the surface it is on turns from the eye, or behind the eye") {
    const OrbitCamera camera = aslant();
    const View view = camera.view(size);
    const Point toEye = pointOf(normalized(view.eye - Vec3{0.0, 100.0, 0.0}));
    const Point away = {-toEye.x, -toEye.y, -toEye.z};
    std::vector<Surface> facing;
    std::vector<Surface> turned;
    std::vector<Surface> behind;
    addMarkers(facing, {Marker{.place = {0.0F, 100.0F, 0.0F}, .facing = toEye, .colour = {1, 1, 1}}}, view, 1.0);
    addMarkers(turned, {Marker{.place = {0.0F, 100.0F, 0.0F}, .facing = away, .colour = {1, 1, 1}}}, view, 1.0);
    addMarkers(behind, {Marker{.place = pointOf(view.eye - view.forward * 50.0), .facing = std::nullopt, .colour = {1, 1, 1}}}, view, 1.0);
    EXPECT((!facing.empty() && turned.empty() && behind.empty()), "drawn facing the eye, left out turned away or behind it");
}
