// Unit tests of Labels.cpp: words written on the body in the 3D view.

#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "GizmoHelpers.h"
#include "twintailor/render/Labels.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

namespace {

Point pointOf(Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }

// A label of this text at the middle of the camera's view.
Label saying(std::string text) { return Label{.places = {{0.0F, 100.0F, 0.0F}}, .text = std::move(text), .colour = {0.2F, 0.75F, 0.45F}}; }

std::size_t trianglesOf(const std::vector<Surface>& overlay) {
    std::size_t count = 0;
    for (const Surface& surface : overlay) count += surface.triangles.size() / 3;
    return count;
}

} // namespace

// #283
TEST_CASE("a label is written flat to the screen, around the spot it is at, in its own colour")
{
    std::vector<Surface> overlay;
    const View view = aslant().view(size);
    addLabels(overlay, {saying("38.1 cm")}, view, 1.0);
    REQUIRE(overlay.size() == 2);  // the plate it is written on, and the words
    EXPECT((!overlay[0].lit && !overlay[1].lit), "both drawn without light and shade");
    EXPECT((overlay[1].colour.green == 0.75F), "the words in the label's colour");

    const std::optional<PicturePoint> middle = pictureOf(view, {0.0, 100.0, 0.0});
    REQUIRE(middle);
    double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;
    for (const Point& p : overlay[1].points) {
        const std::optional<PicturePoint> at = pictureOf(view, {p.x, p.y, p.z});
        REQUIRE(at);
        left = std::min(left, at->x), right = std::max(right, at->x), top = std::min(top, at->y), bottom = std::max(bottom, at->y);
    }
    EXPECT((left < middle->x && right > middle->x && top < middle->y && bottom > middle->y), "the words round the spot");
    EXPECT((bottom - top > 8.0 && bottom - top < 30.0), "a line of text, about 14 pixels tall");
    EXPECT((right - left > 40.0 && right - left < 120.0), "and not wider than its words need");
}

TEST_CASE("a label is as wide as its text is long, and the digits, the point and the unit all have a shape")
{
    std::size_t last = 0;
    for (const char* text : {"5", "5 cm", "38.1 cm", "123.4 cm", "0123456789.cm"}) {
        std::vector<Surface> overlay;
        addLabels(overlay, {saying(text)}, aslant().view(size), 1.0);
        REQUIRE(overlay.size() == 2);
        EXPECT(trianglesOf(overlay) > last, "more text, more shapes");
        last = trianglesOf(overlay);
    }
    std::vector<Surface> unknown;
    addLabels(unknown, {saying("?")}, aslant().view(size), 1.0);
    EXPECT(unknown.size() <= 1, "a letter it has no shape for is left blank, without a failure");
}

TEST_CASE("a label is as big on the screen near and far, and bigger on a denser screen")
{
    const auto heightOf = [](double distance, double pixel) {
        OrbitCamera camera = aslant();
        camera.distance = distance;
        std::vector<Surface> overlay;
        const View view = camera.view(size);
        addLabels(overlay, {saying("8")}, view, pixel);
        double top = 1e9, bottom = -1e9;
        for (const Point& p : overlay.back().points) {
            const std::optional<PicturePoint> at = pictureOf(view, {p.x, p.y, p.z});
            top = std::min(top, at->y), bottom = std::max(bottom, at->y);
        }
        return bottom - top;
    };
    EXPECT(std::abs(heightOf(300.0, 1.0) - heightOf(900.0, 1.0)) < 1.5, "the same height at any distance");
    EXPECT(heightOf(300.0, 2.0) > 1.8 * heightOf(300.0, 1.0), "twice as tall on a screen twice as dense");
}

TEST_CASE("a label with several places is written at the one nearest the eye")
{
    OrbitCamera camera = aslant();
    const View view = camera.view(size);
    Label label = saying("8");
    const Vec3 nearer = view.eye + normalized(Vec3{0.0, 100.0, 0.0} - view.eye) * 100.0;  // 100 cm from the eye, on the way to the middle
    label.places = {{0.0F, 100.0F, 0.0F}, pointOf(nearer)};
    std::vector<Surface> overlay;
    addLabels(overlay, {label}, view, 1.0);
    REQUIRE(overlay.size() == 2);
    const std::optional<PicturePoint> there = pictureOf(view, nearer), middle = pictureOf(view, {0.0, 100.0, 0.0});
    REQUIRE((there && middle));
    double sum = 0.0;
    for (const Point& p : overlay[1].points) sum += pictureOf(view, {p.x, p.y, p.z})->x;
    const double at = sum / static_cast<double>(overlay[1].points.size());
    EXPECT(std::abs(at - there->x) < 20.0, "round the nearer place");
}

TEST_CASE("a label is not written where the surface it is on turns from the eye")
{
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

TEST_CASE("a label behind the eye is not written")
{
    const View view = aslant().view(size);
    Label label = saying("1");
    label.places = {pointOf(view.eye - view.forward * 50.0)};
    std::vector<Surface> overlay;
    addLabels(overlay, {label}, view, 1.0);
    EXPECT(overlay.empty(), "nothing");
}
