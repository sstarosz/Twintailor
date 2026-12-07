// Integration tests on the project's avatar (assets/avatarV1.obj): it is
// read from its file, and garments are draped on it by the solver and in a
// session. The unit tests beside each library use bodies made in memory;
// these are the tests that read the project's files.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Avatar.h"
#include "Change.h"
#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Measure.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

namespace {

void frames(session::Session& session, int count) {
    for (int i = 0; i < count; ++i) session.update();
}

// Puts the project's avatar in the session and waits until it can be collided with.
void onTheAvatar(session::Session& session) {
    const auto loaded = loadObj(project::avatarPath());
    REQUIRE(loaded.has_value());
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setAvatar(std::make_shared<const Avatar>(avatarOf(*loaded, "avatarV1.obj"))); },
                                   {.touches = session::Touches::PlacementOnly}));
    for (int i = 0; i < 1000 && !session.bodyReady(); ++i) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(session.bodyReady());
}

} // namespace

TEST_CASE("the project's avatar is a body")
{
    const auto loaded = loadObj(project::avatarPath());
    REQUIRE(loaded.has_value());
    EXPECT((!loadObj(project::avatarPath() + ".missing")), "a file that is not there is reported");
    EXPECT((loaded->triangles.size() > 10000), "it is read whole");
    const Body& body = project::avatar();
    EXPECT((distanceTo(body, {0, project::avatarWaist, 0}) < -3.0), "the middle of the waist is well inside");
    EXPECT((distanceTo(body, {0, project::avatarWaist, 40}) > 20.0), "a point in front is outside");
    EXPECT((distanceTo(body, {0, 200, 0}) > 0.0), "so is one above the head");
    EXPECT((distanceTo(body, {0, 145, 0}) < 0.0 && distanceTo(body, {0, 165, 0}) > 0.0), "it is about 158 cm tall");
}

TEST_CASE("a sewn tube stays on the hips")
{
    // A band: one rectangle wrapped all the way round at the waist and sewn into a tube.
    // 80 cm around: loose at the avatar's waist (about 65) and too narrow to pass its hips (about 98).
    Document doc;
    PanelId band = doc.add(Panel{.name = "band"});
    OpRef<Rect> rect = doc.add(band, Rect{.width = 80_cm, .height = 6_cm});
    doc.add(Seam::between({band, rect.left()}, {band, rect.right()}));
    const Body& body = project::avatar();
    const double waistLine = project::avatarWaist, hipLine = project::avatarHips;
    doc.arrange(band, Arrangement{.placed = true, .at = {0, waistLine + 2, 80.0 / (2 * pi)}, .wrap = 358});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, body, 5.0);
    double lowest = 1e9, highest = -1e9, deepest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
        deepest = std::min(deepest, distanceTo(body, p));
    }
    std::printf("      band: y %.1f..%.1f (waist %.1f, hips %.1f), nearest to the body %.2f cm, fastest %.2f cm/s, stretch %.1f%%\n", lowest, highest, waistLine, hipLine,
                deepest, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((deepest > 0.15), "no particle is inside the body");
    EXPECT((highest < waistLine + 5 - 1.0), "it has slipped down from where it was put");
    EXPECT((lowest > hipLine - 4.0), "and is caught by the hips");
    // Where it is wedged on the hips single triangle sides give a little; around, it keeps its length.
    double around = 0.0;
    const EdgeParticles* hem = mesh.panels[0].along(rect.bottom());
    for (std::size_t i = 1; i < hem->points.size(); ++i) around += length(cloth.positions()[0][hem->points[i]] - cloth.positions()[0][hem->points[i - 1]]);
    std::printf("      its lower edge is now %.1f cm around (cut 80)\n", around);
    EXPECT((around < 80.0 * 1.04 && around > 80.0 * 0.97), "its lower edge is still 80 cm around, within 4%");
    EXPECT((cloth.fastest() < 10.0), "and it has settled");

    // The same every time.
    Cloth again(mesh, arranged(doc, mesh));
    run(again, body, 5.0);
    EXPECT((length(again.positions()[0][7] - cloth.positions()[0][7]) == 0.0), "the same input gives exactly the same motion");
}

TEST_CASE("a band sewn shut, with a skirt sewn to it, closes every seam on a body")
{
    // The waistband-and-skirt of the owner's picture: the band's own seam and the
    // skirt's seam meet at one corner. Body friction used to hold that corner
    // 3 cm open while the seams pulled in; now nothing rubs until they are closed.
    for (const double skirtWidth : {100.0, 105.0}) {  // no narrower than the avatar's hips, which it must pass
        Document doc;
        const PanelId band = doc.add(Panel{.name = "band"});
        const OpRef<Rect> b = doc.add(band, Rect{.width = 72_cm, .height = 6_cm});
        const PanelId skirt = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> s = doc.add(skirt, Rect{.width = Expr(skirtWidth), .height = 50_cm});
        doc.add(Seam::between({band, b.left()}, {band, b.right()}));
        doc.add(Seam{.a = {SeamStretch::whole({band, b.bottom()})}, .b = {SeamStretch::whole({skirt, s.top()})}});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 108, 72.0 / (2 * pi)}, .wrap = 350});
        doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 80, skirtWidth / (2 * pi) + 3}, .wrap = 340});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, project::avatar(), 6.0);
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches)
            widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        std::printf("      skirt %.0f cm wide: widest stitch %.2f cm\n", skirtWidth, widest);
        INFO("skirt " << skirtWidth << " cm wide");
        EXPECT((cloth.sound()), "every position is still a number");
        EXPECT((!cloth.sewing()), "the sewing is over");
        // Where the band's own seam meets the skirt, four particles are sewn
        // into one point and pull against each other: that corner stays up to
        // about 0.8 cm open (docs/known-limits.md). Every other stitch closes.
        EXPECT((widest < 1.0), "no stitch is left open, but for a little at the corner where three seams meet");
    }
}

TEST_CASE("a T-shirt body shaped with added points sews shut on a body")
{
    // As examples/06_tshirt_body.cpp: halves with a neck point and an
    // underarm point, shoulders sloped, mirrored; sewn at sides and shoulders,
    // each a drawn edge to a mirrored one, which runs the other way.
    Document doc;
    const auto half = [&](const char* name, double neckDrop) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> body = doc.add(panel, Rect{.width = 26_cm, .height = 66_cm});
        const OpRef<AddPoint> neck = doc.add(panel, AddPoint{.at = {body.top(), Expr(18.0 / 26.0)}});
        const OpRef<AddPoint> underarm = doc.add(panel, AddPoint{.at = {body.right(), Expr(44.0 / 66.0)}});
        doc.add(panel, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -4_cm});
        doc.add(panel, Curve{.edge = underarm.after(body.right()), .bulge = -2_cm});
        doc.add(panel, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = Expr(-neckDrop)});
        doc.add(panel, Bezier{.edge = neck.after(body.top()), .startHandle = {0_cm, Expr(-neckDrop * 0.6)}, .endHandle = {4_cm, 0_cm}});
        const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = body.left()});
        return std::tuple{panel, body, fold};
    };
    const auto [front, frontBody, frontFold] = half("front", 8.0);
    const auto [back, backBody, backFold] = half("back", 2.0);
    const auto sew = [&](EdgeRef a, EdgeRef b) { doc.add(Seam::between({front, a}, {back, b})); };
    sew(frontBody.right(), backFold.image(backBody.right()));
    sew(frontFold.image(frontBody.right()), backBody.right());
    sew(frontBody.top(), backFold.image(backBody.top()));
    sew(frontFold.image(frontBody.top()), backBody.top());
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 104, 14}, .wrap = 165});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 104, -14}, .turn = 180, .wrap = 165});

    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0, deepest = 1e9, lowest = 1e9;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (const auto& panel : cloth.positions())
        for (const Vec3& p : panel) deepest = std::min(deepest, distanceTo(body, p)), lowest = std::min(lowest, p.y);
    std::printf("      T-shirt: widest stitch %.2f cm, nearest to the body %.2f cm, hem down to %.1f cm, stretch %.1f%%, fastest %.1f cm/s\n", widest, deepest,
                lowest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.6), "every stitch is closed");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((lowest > 70.0), "it hangs from the shoulders, not lower");
    // The avatar's armpits pinch the cloth at the underarm points: a few
    // edges there stretch up to about 30% (docs/known-limits.md).
    std::size_t stretched = 0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        for (const auto& t : mesh.panels[p].triangles)
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]], b = mesh.panels[p].points[t[(i + 1) % 3]];
                const double now = length(cloth.positions()[p][t[(i + 1) % 3]] - cloth.positions()[p][t[i]]);
                if (now > 1.15 * std::hypot(b.x - a.x, b.y - a.y)) ++stretched;
            }
    std::printf("      %zu edges stretched more than 15%%\n", stretched);
    EXPECT((cloth.fastest() < 5.0), "it has settled");
    EXPECT((stretched < 20 && worstStretch(mesh, cloth.positions()) < 0.4), "nowhere stretched much, but for a few edges at the underarm");
}

namespace {

// Four panels of trousers, a front and a back for each leg, draped: they sew
// shut and hang from the waist.
void expectTrousersToHang(const Document& doc) {
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 4);
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0, deepest = 1e9, lowest = 1e9, waist = 0.0;
    std::size_t waistPoints = 0;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const Vec3& at : cloth.positions()[p]) deepest = std::min(deepest, distanceTo(body, at)), lowest = std::min(lowest, at.y);
        // A panel's waist is the top of the rectangle it starts with: its source's, for an instance.
        const PanelId panel = mesh.panels[p].panel;
        const PanelId drawn = doc.instanceOf(panel) ? doc.instanceOf(panel)->source : panel;
        const EdgeRef top = OpRef<Rect>(doc.operations(drawn).front()).top();
        for (const uint32_t i : mesh.panels[p].along(top)->points) waist += cloth.positions()[p][i].y, ++waistPoints;
    }
    waist /= static_cast<double>(waistPoints);
    std::printf("      trousers: widest stitch %.2f cm, nearest to the body %.2f cm, waist at %.1f cm, hem down to %.1f cm, stretch %.1f%%, fastest %.1f cm/s\n",
                widest, deepest, waist, lowest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed, also at the crotch, where four corners are sewn into one point");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((waist > project::avatarHips + 10.0), "it hangs from the waist, well above the hips");
    EXPECT((lowest > 0.0), "and the hem is above the floor");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.25), "nowhere stretched much: the waist and the crotch are loose enough");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
}

} // namespace

TEST_CASE("the trousers sample sews shut on the avatar and hangs from the waist")
{
    // The sample as the window opens it (examples/07_trousers.cpp): a front and
    // a back for each leg, the left leg a mirrored instance of the right one.
    expectTrousersToHang(session::samples()[6].build());
}

TEST_CASE("the T-shirt and trousers sample sews shut on the avatar, the shirt over the trousers")
{
    const Document doc = session::samples()[7].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 6);  // the shirt's two, then the trousers' four
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0, hem = 1e9, waistband = 0.0;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (std::size_t p = 0; p < 2; ++p)
        for (const Vec3& at : cloth.positions()[p]) hem = std::min(hem, at.y);
    for (std::size_t p = 2; p < 6; ++p)
        for (const Vec3& at : cloth.positions()[p]) waistband = std::max(waistband, at.y);
    // Where the two lie on each other: is the shirt's particle further from the body than the trousers' nearest one?
    std::size_t over = 0, under = 0;
    for (std::size_t p = 0; p < 2; ++p)
        for (const Vec3& at : cloth.positions()[p]) {
            const Vec3* nearest = nullptr;
            for (std::size_t q = 2; q < 6; ++q)
                for (const Vec3& other : cloth.positions()[q])
                    if (!nearest || length(other - at) < length(*nearest - at)) nearest = &other;
            if (length(*nearest - at) < 3.0) ++(distanceTo(body, at) > distanceTo(body, *nearest) ? over : under);
        }
    std::printf("      outfit: widest stitch %.2f cm, shirt hem at %.1f cm, trousers' top at %.1f cm, over %zu, under %zu, stretch %.1f%%, fastest %.1f cm/s\n", widest, hem,
                waistband, over, under, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed");
    EXPECT((hem < waistband), "the shirt reaches down over the trousers: no skin shows between them");
    EXPECT((over > 9 * under && over > 50), "the shirt lies over the trousers");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
    EXPECT((waistband > project::avatarHips + 10.0), "the trousers hang from the waist");
}

TEST_CASE("the thigh-high stockings sample sews shut round the legs and stays up")
{
    const Document doc = session::samples()[9].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 2);  // a stocking for each leg
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto heights = [&] {
        double low = 1e9, high = -1e9;
        for (const auto& panel : cloth.positions())
            for (const Vec3& at : panel) low = std::min(low, at.y), high = std::max(high, at.y);
        return std::pair{low, high};
    };
    const double topAtFirst = heights().second;
    run(cloth, body, 8.0);
    double widest = 0.0, deepest = 1e9;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (const auto& panel : cloth.positions())
        for (const Vec3& at : panel) deepest = std::min(deepest, distanceTo(body, at));
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        double low = 1e9, high = -1e9, sx = 0, sz = 0, worst = 0;
        for (const Vec3& at : cloth.positions()[p]) low = std::min(low, at.y), high = std::max(high, at.y), sx += at.x, sz += at.z;
        const double n = static_cast<double>(cloth.positions()[p].size());
        for (const auto& t : mesh.panels[p].triangles)
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]], b = mesh.panels[p].points[t[(i + 1) % 3]];
                worst = std::max(worst, length(cloth.positions()[p][t[(i + 1) % 3]] - cloth.positions()[p][t[i]]) / std::hypot(b.x - a.x, b.y - a.y) - 1.0);
            }
        std::printf("        panel %zu: y %.1f..%.1f, centre x %.1f z %.1f, worst stretch %.0f%%\n", p, low, high, sx / n, sz / n, 100 * worst);
    }
    std::printf("      stockings: widest stitch %.2f cm, nearest to the body %.2f cm, hem at %.1f cm, top %.1f cm (from %.1f), stretch %.0f%%, fastest %.1f cm/s\n", widest, deepest,
                heights().first, heights().second, topAtFirst, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((heights().first > 0.0), "the hem is above the floor");
    EXPECT((heights().second > topAtFirst - 6.0), "the top has not slid down more than a hand's width: the stocking stays up on a 3 % negative ease");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
}

namespace {

// A stocking with a foot, drafted as the flat outline of a leg and a foot in one piece, with the measurements the sample takes from
// the avatar: the heel and the toe are corners cut off along curved lines, the sides and the instep are arcs. Two pieces make a
// stocking, sewn to each other all round but at the top; both legs are instances of the one pattern, which is not a piece of its own.
struct Footed {
    Document doc;
    PanelId pattern;
    OpRef<Rect> body;
    std::array<PanelId, 4> pieces;  // right outer, right inner, left outer, left inner
};

Footed footedStocking() {
    Footed made;
    Document& doc = made.doc;
    const auto girth = [&](const char* name, double cm) { return doc.add(Measurement{.name = name, .length = cm, .ease = -3.0, .easeInPercent = true}); };
    const auto distance = [&](const char* name, double cm) { return doc.add(Measurement{.name = name, .lie = TapeLie::Along, .length = cm}); };
    const Expr ankle = girth("ankle", 21.0), calf = girth("calf", 36.2), knee = girth("knee", 35.8), thigh = girth("thigh", 47.5), foot = girth("foot", 20.7);
    const Expr toCalf = distance("ankle_to_calf", 25.6), toKnee = distance("ankle_to_knee", 34.3), toThigh = distance("ankle_to_thigh", 52.0);
    const Expr footLength = distance("foot_length", 19.7);

    const Expr footHeight = foot / 2;           // half a girth is how wide the flat stocking is there
    const Expr toeHeight = footHeight * 0.85;   // the toe is a little lower than the foot at the ankle
    const Expr height = footHeight + toThigh;
    const Expr calfAt = footHeight + toCalf, kneeAt = footHeight + toKnee;
    const Expr toeRound = 3_cm, heelRound = 4_cm;  // how much of the corner is cut off

    made.pattern = doc.add(Panel{.name = "stocking pattern", .construction = true});
    const PanelId piece = made.pattern;
    made.body = doc.add(piece, Rect{.width = footLength, .height = height});
    const OpRef<Rect> body = made.body;
    struct Split {
        std::vector<OpRef<AddPoint>> points;
        std::vector<EdgeRef> pieces;
    };
    const auto split = [&](const EdgeRef& edge, const std::vector<Expr>& distances) {
        Split done;
        done.points.resize(distances.size());
        for (std::size_t i = distances.size(); i-- > 0;)
            done.points[i] = doc.add(piece, AddPoint{.at = {edge, i + 1 == distances.size() ? distances[i] : distances[i] / distances[i + 1]}});
        done.pieces.push_back(edge);
        for (const OpRef<AddPoint>& point : done.points) done.pieces.push_back(point.after(edge));
        return done;
    };
    const Split right = split(body.right(), {toeRound / height, (toeHeight - toeRound) / height, toeHeight / height, footHeight / height, calfAt / height, kneeAt / height});
    const Split left = split(body.left(), {(height - kneeAt) / height, (height - calfAt) / height, (height - footHeight) / height, (height - heelRound) / height});
    const Split bottom = split(body.bottom(), {heelRound / footLength, (footLength - toeRound) / footLength});
    const auto width = [&](const OpRef<AddPoint>& back, const OpRef<AddPoint>& front, const Expr& across) {
        const OpRef<LineBetween> line = doc.add(piece, LineBetween{.from = back.corner(), .to = front.corner()});
        doc.add(piece, SetLineLength{.line = line.line(), .length = across / 2, .keeping = SetLength::Keeping::Start});
    };
    width(left.points[2], right.points[3], ankle);
    width(left.points[1], right.points[4], calf);
    width(left.points[0], right.points[5], knee);
    doc.add(piece, SetLength{.edge = body.top(), .length = thigh / 2, .keeping = SetLength::Keeping::End});
    const auto bend = [&](const EdgeRef& edge, double cm) { doc.add(piece, Curve{.edge = edge, .bulge = Expr(cm)}); };
    bend(right.pieces[3], 0.8);
    bend(right.pieces[4], -0.2);
    bend(right.pieces[5], 0.4);
    bend(left.pieces[0], 0.4);
    bend(left.pieces[1], -0.2);
    bend(left.pieces[2], 0.8);
    const auto roundOff = [&](const OpRef<AddPoint>& from, const OpRef<AddPoint>& to, double bulge) {
        const OpRef<LineBetween> line = doc.add(piece, LineBetween{.from = from.corner(), .to = to.corner(), .bulge = Expr(bulge)});
        doc.add(piece, Cut{.along = line.line(), .keep = Cut::Side::Left});
    };
    roundOff(left.points[3], bottom.points[0], 1.0);
    roundOff(bottom.points[1], right.points[0], 0.8);
    const OpRef<AddPoint> instepEnd = doc.add(piece, AddPoint{.at = {right.pieces[3], 0.3}});
    roundOff(right.points[1], instepEnd, 0.8);
    bend(instepEnd.after(right.pieces[3]), 0.5);

    const auto instance = [&](const char* name, bool mirrored) {
        const PanelId each = doc.add(Panel{.name = name});
        doc.add(each, Instance{.source = piece, .mirrored = mirrored});
        return each;
    };
    made.pieces = {instance("right stocking, outer", true), instance("right stocking, inner", false), instance("left stocking, outer", false),
                   instance("left stocking, inner", true)};
    const Result shapes = evaluate(doc);
    for (std::size_t pair = 0; pair < 4; pair += 2)
        for (const Edge& edge : shapes[piece].edges)
            if (!(edge.name == body.top())) doc.add(Seam::between({made.pieces[pair], edge.name}, {made.pieces[pair + 1], edge.name}));
    // Flat at the sides of each leg with the foot toward +z; a mirrored piece is turned the other way.
    const double sole = 0.4;
    doc.arrange(made.pieces[0], Arrangement{.placed = true, .at = {-19.0, sole + 31.2, 1.0}, .turn = -90});
    doc.arrange(made.pieces[1], Arrangement{.placed = true, .at = {-1.3, sole + 31.2, 1.0}, .turn = 90});
    doc.arrange(made.pieces[2], Arrangement{.placed = true, .at = {19.0, sole + 31.2, 1.0}, .turn = 90});
    doc.arrange(made.pieces[3], Arrangement{.placed = true, .at = {1.3, sole + 31.2, 1.0}, .turn = -90});
    return made;
}

} // namespace

TEST_CASE("a stocking with a foot is drafted with curves: a heel, a toe and an instep; its pieces face out, with the foot forward, at the start")
{
    const Footed made = footedStocking();
    const Result shapes = evaluate(made.doc);
    REQUIRE(shapes.ok());
    const Pattern& shape = shapes[made.pattern];
    std::size_t arcs = 0;
    for (const Edge& edge : shape.edges) arcs += edge.arc.has_value();
    EXPECT((arcs >= 8), "the heel, the toe and the instep are arcs, and so are the sides of the leg");
    double toe = -1e9, heel = 1e9;
    for (const Vertex& vertex : shape.vertices)
        if (vertex.position.y < 10.0) toe = std::max(toe, vertex.position.x), heel = std::min(heel, vertex.position.x);
    EXPECT((toe - heel > 19.0 && toe - heel < 20.5), "the foot is as long as the foot measured along the sole");
    EXPECT((made.doc.seams().size() == 2 * (shape.edges.size() - 1)), "every edge but the top is sewn to the other piece's, for each leg");

    const ClothMesh mesh = meshOf(made.doc, shapes, {.particleDistance = 2_cm});
    REQUIRE((mesh.panels.size() == 4 && !mesh.stitches.empty()));
    const Cloth cloth(mesh, arranged(made.doc, mesh));
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto& at = cloth.positions()[p];
        Vec3 normal{}, centre{};
        for (const auto& t : mesh.panels[p].triangles) normal = normal + cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
        for (const Vec3& v : at) centre = centre + v;
        centre = centre * (1.0 / static_cast<double>(at.size()));
        double front = -1e9, back = 1e9;
        for (const Vec3& v : at)
            if (v.y < 10.0) front = std::max(front, v.z), back = std::min(back, v.z);
        const double legX = centre.x < 0 ? -10.4 : 10.4;
        INFO("piece " << p);
        EXPECT((dot(normal, Vec3{centre.x - legX, 0.0, 0.0}) > 0.0), "it faces away from the leg, so that its outside is the stocking's outside");
        EXPECT((front - back > 15.0), "the foot is laid out along the leg's forward direction");
    }
}

TEST_CASE("the T-shirt sample sews shut on the avatar, a sleeve round each arm")
{
    const Document doc = session::samples()[8].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 4);  // front, back, left sleeve, right sleeve
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0, deepest = 1e9;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (const auto& panel : cloth.positions())
        for (const Vec3& p : panel) deepest = std::min(deepest, distanceTo(body, p));
    std::printf("      sleeved T-shirt: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%, fastest %.1f cm/s\n", widest, deepest,
                100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    // An arm goes through a sleeve if the middle of the sleeve's particles is
    // inside the body.
    for (std::size_t p = 2; p < 4; ++p) {
        const double side = p == 2 ? 1.0 : -1.0;  // the left arm is at +x
        Vec3 sum{}, low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        for (const Vec3& at : cloth.positions()[p]) {
            sum = sum + at;
            low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
            high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
        }
        const Vec3 middle = sum * (1.0 / static_cast<double>(cloth.positions()[p].size()));
        std::printf("      sleeve: x %.1f..%.1f, y %.1f..%.1f, z %.1f..%.1f, its middle %.2f cm from the skin\n", low.x, high.x, low.y, high.y, low.z, high.z,
                    distanceTo(body, middle));
        INFO((side > 0 ? "left" : "right") << " sleeve");
        EXPECT((side * middle.x > 15.0), "it is on its own side");
        EXPECT((distanceTo(body, middle) < 0.0), "the arm goes through it");
    }
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.6), "every stitch is closed");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
}

TEST_CASE("trousers with only the right leg arranged, the left made as mirrored instances, hang as well")
{
    // The sample without its left leg, which is then made as in the window:
    // nothing of it is placed or sewn by hand but the two centre seams.
    Document right = session::samples()[6].build();
    std::vector<PanelId> legs = right.panels();
    REQUIRE(legs.size() == 4);
    const PanelId front = legs[0], back = legs[1];
    const EdgeRef frontRise = right.get(right.seams()[right.seams().size() - 2]).a.front().from.edge, backRise = right.get(right.seams().back()).a.front().from.edge;
    right.remove(legs[2]);
    right.remove(legs[3]);
    REQUIRE((right.panels().size() == 2 && right.seams().size() == 3));

    session::Session table(right, session::Threading::OneStepPerAdvance);
    session::Drafting drafting;
    drafting.handle(table, session::SelectPanels{{front, back}, session::Pick::Replace});
    drafting.handle(table, session::DuplicateSelection{session::Follow::MirroredInstance});
    const std::vector<PanelId> made = drafting.selection.panels();
    REQUIRE(made.size() == 2);
    drafting.handle(table, session::SewEdges{{front, frontRise}, {made[0], frontRise}});
    drafting.handle(table, session::SewEdges{{back, backRise}, {made[1], backRise}});
    REQUIRE(table.document().seams().size() == 8);
    expectTrousersToHang(table.document());
}

TEST_CASE("a draped skirt made longer keeps its waist and grows at the hem")
{
    // A band closed round the waist, and a skirt hanging from it.
    Document doc;
    const Param length = doc.add(Parameter{.name = "length", .value = 50});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 72_cm, .height = 6_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 105_cm, .height = length});
    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})}, .b = {SeamStretch::whole({skirt, rect.top()})}});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 108, 72.0 / (2 * pi)}, .wrap = 350});
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 80, 105.0 / (2 * pi) + 3}, .wrap = 340});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    onTheAvatar(session);
    session.simulate(true);
    // Until it is sewn and has hung under its own weight for a while: a skirt
    // still falling into place would move its waist by itself, whatever the change.
    frames(session, 2);
    for (int frame = 0; frame < 900 && session.cloth().sewing; ++frame) session.update();
    REQUIRE(!session.cloth().sewing);
    frames(session, 180);
    const auto waistAndHem = [&] {
        const sim::PanelMesh& panel = *session.cloth().mesh->find(skirt);
        const auto& at = session.cloth().positions[static_cast<std::size_t>(&panel - session.cloth().mesh->panels.data())];
        double waist = 0.0, hem = 0.0;
        for (uint32_t i : panel.along(rect.top())->points) waist += at[i].y / static_cast<double>(panel.along(rect.top())->points.size());
        for (uint32_t i : panel.along(rect.bottom())->points) hem += at[i].y / static_cast<double>(panel.along(rect.bottom())->points.size());
        return std::pair{waist, hem};
    };
    const auto [waist, hem] = waistAndHem();
    REQUIRE(tests::change(session, [&](Document& d) { d.set(length, Expr(60)); }));
    session.update();
    const auto [waistNow, hemNow] = waistAndHem();
    std::printf("      waist %.1f -> %.1f, hem %.1f -> %.1f\n", waist, waistNow, hem, hemNow);
    EXPECT((std::abs(waistNow - waist) < 1.5), "the waist stays where it hung (it took one step since)");
    EXPECT((hemNow < hem - 8.0), "the new 10 cm are at the hem");
}

// #258
TEST_CASE("a tapered stocking sews shut round a leg with no particle left through it")
{
    // 60 cm round at the thigh and 28 at the ankle, sewn to itself down one side, about the
    // avatar's left leg, which is some 56 cm round at the top of it and 22 at the bottom.
    Document doc;
    const PanelId stocking = doc.add(Panel{.name = "stocking"});
    const OpRef<Rect> rect = doc.add(stocking, Rect{.width = 60_cm, .height = 56_cm});
    doc.add(stocking, AdjustPoint{.corner = rect.bottomLeft(), .dx = 16_cm, .dy = 0_cm});
    doc.add(stocking, AdjustPoint{.corner = rect.bottomRight(), .dx = -16_cm, .dy = 0_cm});
    doc.add(Seam::between({stocking, rect.left()}, {stocking, rect.right()}));
    doc.arrange(stocking, Arrangement{.placed = true, .at = {10.4, 42, 6.8}, .tilt = 7, .wrap = 350});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches)
            widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        return widest;
    };
    // How many eighths of a turn, seen from the middle of the leg at three heights, have no cloth.
    const auto open = [&] {
        int eighths = 0;
        for (const Vec3 leg : {Vec3{10.7, 20, -5.1}, Vec3{10.6, 33, -4.9}, Vec3{9.3, 45, -2.0}}) {
            std::array<bool, 8> there{};
            for (const Vec3& p : cloth.positions()[0])
                if (std::abs(p.y - leg.y) < 4.0) there[static_cast<std::size_t>((std::atan2(p.z - leg.z, p.x - leg.x) + pi) / (2 * pi) * 7.999)] = true;
            eighths += static_cast<int>(std::ranges::count(there, false));
        }
        return eighths;
    };
    const double apart = widestStitch();
    const int openAsPlaced = open();
    EXPECT((apart < 3.0 && openAsPlaced == 0), "placed, it goes round the leg all the way down, its sides all but meeting");
    run(cloth, body, 5.0);
    const double widest = widestStitch();
    double deepest = 1e9, lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) deepest = std::min(deepest, distanceTo(body, p)), lowest = std::min(lowest, p.y);
    std::printf("      placed: widest stitch %.2f cm, open %d; draped down to y %.1f\n", apart, openAsPlaced, lowest);
    std::printf("      stocking: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%\n", widest, deepest, 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 0.5, "every stitch closes");
    EXPECT(deepest > 0.15, "no particle is inside the body");
    EXPECT(open() == 0, "and the leg is inside the stocking all the way down");  // it slides down some way: nothing holds it
}

// #250
TEST_CASE("on the project's avatar the way along the front of the thigh from the hip to the knee is a little longer than the straight line")
{
    const auto loaded = loadObj(project::avatarPath());
    REQUIRE(loaded.has_value());
    const BodySurface body = avatarOf(*loaded, "avatarV1.obj").surface;
    const auto nearTo = [&](Vec3 place) {
        SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
        double least = 1e30;
        for (std::uint32_t t = 0; t < body.triangles.size(); ++t) {
            const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
            const double off = length(*placeOf(body, here) - place);
            if (off < least) least = off, best = here;
        }
        return best;
    };
    const SurfaceSpot hip = nearTo({10, 85, 8}), knee = nearTo({9.5, 48, 6}), ankle = nearTo({9.0, 8, 0});
    const double straight = length(*placeOf(body, hip) - *placeOf(body, knee));
    const std::optional<Tape> along = tapeAlong(body, {hip, knee});
    REQUIRE(along);
    EXPECT((along->length > straight && along->length < straight * 1.1), "a little longer than the straight line, as the thigh is round");
    EXPECT((along->length > 36.0 && along->length < 42.0), "about 38 cm, as a thigh is long between the hip and the knee");
    bool front = true;
    for (const Vec3& p : along->round) front = front && p.z > 2.0;
    EXPECT(front, "along the front of the leg");
    const std::optional<Tape> down = tapeAlong(body, {hip, knee, ankle});
    REQUIRE(down);
    EXPECT(down->length > along->length + 30.0, "on through the knee to the ankle it is longer by the shin");
}

// #232, #304
TEST_CASE("the pleated skirt sample sews shut on the avatar and hangs pressed: every pleat shut from the waist to the hem, and still")
{
    const Document doc = session::samples()[10].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);  // at the particle distance the window has
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches)
            widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        return widest;
    };
    const auto deepest = [&] {
        double nearest = 1e9;
        for (const auto& panel : cloth.positions())
            for (const Vec3& p : panel) nearest = std::min(nearest, distanceTo(body, p));
        return nearest;
    };
    run(cloth, body, 6.0);
    double hem = 1e9;
    for (std::size_t panel = 1; panel < cloth.positions().size(); ++panel)
        for (const Vec3& p : cloth.positions()[panel]) hem = std::min(hem, p.y);
    std::printf("      pleated skirt sample: widest stitch %.2f cm, nearest to the body %.2f cm, hem at y %.1f, stretch %.1f%%, fastest %.2f cm/s\n", widestStitch(), deepest(),
                hem, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    // How many pleats are shut at the waist, at the hip line and at the hem: each visible fold lies on the
    // line it is laid on, the two layers under it between them. Open, the two are a pleat's cloth apart.
    // A pleat a split goes through has its fold in one piece and the line it is laid on in another: each is
    // counted where its fold is.
    std::size_t pleats = 0;
    std::array<std::size_t, 3> shut{};
    std::vector<Vec2> round;  // the hem seen from above: the lowest 8 cm, as the hem is 5 cm higher at the wearer's right side than at the left
    const auto nearest = [&](std::size_t panel, Vec2 at) {
        const PanelMesh& flat = mesh.panels[panel];
        std::size_t found = 0;
        for (std::size_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return cloth.positions()[panel][found];
    };
    const auto laidOnIn = [&](std::size_t panel, const Pleat& pleat) -> std::optional<std::size_t> {
        if (linesOf(pleat).inPanel[2]) return panel;
        for (std::size_t other = 1; other < mesh.panels.size(); ++other)
            for (const Pleat& same : mesh.panels[other].pleats)
                if (other != panel && same.layer == pleat.layer && length(same.start - pleat.start) < 1e-6 && linesOf(same).inPanel[2]) return other;
        return std::nullopt;
    };
    for (std::size_t panel = 1; panel < mesh.panels.size(); ++panel) {
        for (const Pleat& pleat : mesh.panels[panel].pleats) {
            const PleatLines lines = linesOf(pleat);
            if (!lines.inPanel[0]) continue;
            const std::optional<std::size_t> laidIn = laidOnIn(panel, pleat);
            REQUIRE(laidIn.has_value());
            ++pleats;
            for (std::size_t k = 0; k < 3; ++k)
                if (length(nearest(panel, lines.fold[k]) - nearest(*laidIn, lines.laidOn[k])) < 1.0) ++shut[k];
        }
        for (const Vec3& p : cloth.positions()[panel])
            if (p.y < hem + 8.0) round.push_back({p.x, p.z});
    }
    // How far round the hem is: the outline of what it covers seen from above.
    std::ranges::sort(round, [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    std::vector<Vec2> hull;
    for (int pass = 0; pass < 2; ++pass) {
        const std::size_t start = hull.size();
        for (const Vec2 p : round) {
            while (hull.size() >= start + 2 && cross(hull.back() - hull[hull.size() - 2], p - hull.back()) <= 0.0) hull.pop_back();
            hull.push_back(p);
        }
        hull.pop_back();
        std::ranges::reverse(round);
    }
    double girth = 0.0;
    for (std::size_t i = 0; i < hull.size(); ++i) girth += length(hull[(i + 1) % hull.size()] - hull[i]);
    std::printf("      shut at the waist %zu, at the hip line %zu, at the hem %zu of %zu pleats; the hem goes %.0f cm round\n", shut[0], shut[1], shut[2], pleats, girth);
    // The front's top left corner, where the band's ends meet.
    const PanelId front = doc.panels()[1];
    const Vec2 bandEnds = shapes[front].position(OpRef<Rect>(doc.operations(front)[0]).topLeft());
    std::size_t corner = 0;
    for (std::size_t i = 0; i < mesh.panels[1].points.size(); ++i)
        if (length(mesh.panels[1].points[i] - bandEnds) < length(mesh.panels[1].points[corner] - bandEnds)) corner = i;
    const Vec3 closing = cloth.positions()[1][corner];
    EXPECT((closing.x < -10.0 && std::abs(closing.z) < std::abs(closing.x)), "the band's ends meet at the wearer's right side (the body faces +z)");
    // The hem at the wearer's right side, where the front's hem cut starts, and at the left, its red piece's
    // bottom right corner: 5 cm lower, as the skirt is 37.5 cm long at the one and 42.5 cm at the other.
    const OpRef<Rect> rect(doc.operations(front)[0]);
    const OpRef<Cut> hemCut(doc.operations(front)[3]);
    const Vec3 right = nearest(1, shapes[front].position(hemCut.start())), left = nearest(3, shapes[doc.panels()[3]].position(rect.bottomRight()));
    std::printf("      the hem at the wearer's right side at y %.1f, at the left at y %.1f\n", right.y, left.y);
    EXPECT((right.x < -10.0 && left.x > 10.0 && right.y - left.y > 3.0), "the skirt is longest at the wearer's left side");
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widestStitch() < 1.0, "every stitch closes, the band's to both folded tops too");
    EXPECT(deepest() > 0.0, "nothing is inside the body: the pressed layers lie within the cloth's thickness");
    EXPECT(hem > 45.0, "it hangs from the waist");
    EXPECT(shut[0] == pleats, "the pleats are shut at the waist");
    EXPECT(shut[1] * 10 >= pleats * 9, "and at the hip line");
    EXPECT(shut[2] * 10 >= pleats * 9, "and at the hem");
    EXPECT(girth < 120.0, "so the hem hangs round the hips, 110 cm, not flared out to its 216 cm of cloth");
    EXPECT(cloth.fastest() < 5.0, "the pressed pleats come to rest: they give the cloth no motion of their own");
}

// #310
TEST_CASE("the pleated skirt sample's side seams stay shut on the avatar: no cloth of the front crosses the back's beside them")
{
    const Document doc = session::samples()[10].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);  // at the particle distance the window has
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, project::avatar(), 6.0);
    const Placement& at = cloth.positions();  // as it is shown, the pressed pleats' layers and the cloth they hide too
    // The front at the wearer's right side, its red piece at the left.
    for (const auto& [front, back] : {std::pair<uint32_t, uint32_t>{1, 2}, std::pair<uint32_t, uint32_t>{3, 2}}) {
    // The side seams' stitches, and how far apart their two sides are.
    std::vector<Vec3> stitches;
    double widest = 0.0;
    for (const Stitch& stitch : mesh.stitches) {
        if (std::minmax(stitch.panelA, stitch.panelB) != std::minmax(front, back)) continue;
        const Vec3 a = at[stitch.panelA][stitch.pointA], b = at[stitch.panelB][stitch.pointB];
        widest = std::max(widest, length(a - b));
        stitches.push_back((a + b) * 0.5);
    }
    REQUIRE(!stitches.empty());
    const auto fromTheSeam = [&](Vec3 p) {
        double nearest = 1e9;
        for (const Vec3 stitch : stitches) nearest = std::min(nearest, length(p - stitch));
        return nearest;
    };
    // The triangles of a panel within a few centimetres of a side seam, those a pleat hides too.
    const auto besideTheSeam = [&](uint32_t panel) {
        std::vector<std::array<Vec3, 3>> found;
        for (const auto& t : mesh.panels[panel].triangles) {
            const std::array<Vec3, 3> corners{at[panel][t[0]], at[panel][t[1]], at[panel][t[2]]};
            if (fromTheSeam((corners[0] + corners[1] + corners[2]) * (1.0 / 3.0)) < 4.0) found.push_back(corners);
        }
        return found;
    };
    // Whether the way from p to q goes through a triangle more than a millimetre from the seam: within one,
    // the two sides are sewn together.
    const auto through = [&](Vec3 p, Vec3 q, const std::array<Vec3, 3>& t) {
        const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0], way = q - p;
        const Vec3 h = cross(way, e2);
        const double det = dot(e1, h);
        if (std::abs(det) < 1e-12) return false;
        const Vec3 s = p - t[0];
        const Vec3 k = cross(s, e1);
        const double u = dot(s, h) / det, v = dot(way, k) / det, along = dot(e2, k) / det;
        constexpr double inside = 1e-3;
        return u > inside && v > inside && u + v < 1 - inside && along > inside && along < 1 - inside && fromTheSeam(p + way * along) > 0.1;
    };
    std::size_t crossing = 0;
    const std::vector<std::array<Vec3, 3>> fronts = besideTheSeam(front), backs = besideTheSeam(back);
    for (const auto& f : fronts)
        for (const auto& b : backs) {
            bool crosses = false;
            for (std::size_t i = 0; i < 3 && !crosses; ++i) crosses = through(f[i], f[(i + 1) % 3], b) || through(b[i], b[(i + 1) % 3], f);
            crossing += crosses ? 1 : 0;
        }
    std::printf("      side seams: widest stitch %.2f mm; %zu of the front's %zu triangles and the back's %zu beside them cross\n", widest * 10, crossing,
                fronts.size(), backs.size());
    EXPECT(crossing == 0, "no triangle of the front crosses one of the back beside a side seam, those a pleat hides neither");
    EXPECT(widest < 0.1, "the side seams' two edges stay within a millimetre of each other");
    }
}

TEST_CASE("a pleated skirt sewn to a waistband sews shut on the avatar, its pleats folded at the waist")
{
    // The school skirt on the avatar's 72 cm waist: one piece with 24 knife pleats hiding 2 x 3 cm,
    // so 216 cm of cloth, closed at the back and sewn to a waistband closed at the back too.
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 72_cm, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> s = doc.add(skirt, Rect{.width = 72_cm, .height = 45_cm});
    doc.add(skirt, Pleats{.edge = s.top(), .count = Expr(24.0), .depth = 3_cm});
    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam::between({skirt, s.left()}, {skirt, s.right()}));
    doc.add(Seam::between({band, bandRect.bottom()}, {skirt, s.top()}));
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 106, 72.0 / (2 * pi)}, .wrap = 350});
    // Wrapped all the way round, every height of it goes round one axis, put in the middle of the body: the
    // hem, where the pleats lie open, is 216 cm round.
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 80, 216.0 / (2 * pi) + 3}, .wrap = 360});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 1.5_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches)
            widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        return widest;
    };
    const auto deepest = [&] {
        double nearest = 1e9;
        for (const auto& panel : cloth.positions())
            for (const Vec3& p : panel) nearest = std::min(nearest, distanceTo(body, p));
        return nearest;
    };
    std::printf("      placed: widest stitch %.2f cm, nearest to the body %.2f cm\n", widestStitch(), deepest());
    run(cloth, body, 6.0);
    double hem = 1e9;
    for (const Vec3& p : cloth.positions()[1]) hem = std::min(hem, p.y);
    std::printf("      pleated skirt: widest stitch %.2f cm, nearest to the body %.2f cm, hem at y %.1f, stretch %.1f%%\n", widestStitch(), deepest(), hem,
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widestStitch() < 1.0, "every stitch closes, the band's to the folded tops too");
    EXPECT(deepest() > 0.15, "no particle is inside the body");
}

// #304
TEST_CASE("a rectangle with 24 pleats that open towards the hem hangs from a waistband as a pleated skirt")
{
    // The school skirt: a 72 x 45 cm rectangle with 24 knife pleats 3 cm deep on its top, so 216 cm of cloth, each fold
    // 180 degrees at the waist and 100 at the hem, sewn to a 72 cm band and closed at the back.
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 72_cm, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> s = doc.add(skirt, Rect{.width = 72_cm, .height = 45_cm});
    doc.add(skirt, Pleats{.edge = s.top(), .count = 24, .depth = 3_cm, .opens = 80_deg});
    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam::between({skirt, s.left()}, {skirt, s.right()}));
    doc.add(Seam::between({band, bandRect.bottom()}, {skirt, s.top()}));
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 106, 72.0 / (2 * pi)}, .wrap = 350});
    // Wrapped all the way round, every height goes round one axis, put in the middle of the body: the hem is about 150 cm round.
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 81.5, 150.0 / (2 * pi)}, .wrap = 360});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);  // at the particle distance the window has
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches)
            widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        return widest;
    };
    // How far from the body's middle the skirt's cloth at a height of the flat panel is, and how high, on average.
    const auto ring = [&](double y) {
        double radius = 0.0, height = 0.0, count = 0.0;
        for (std::size_t i = 0; i < mesh.panels[1].points.size(); ++i) {
            if (std::abs(mesh.panels[1].points[i].y - y) > 0.8) continue;
            const Vec3 p = cloth.positions()[1][i];
            radius += std::hypot(p.x, p.z), height += p.y, count += 1.0;
        }
        return std::pair{radius / count, height / count};
    };
    EXPECT(widestStitch() < 8.0, "it starts as it will hang, the band next to the skirt's waist");
    run(cloth, body, 8.0);
    // Particles as drawn that are more than 0.5 cm inside the body.
    int deepInside = 0;
    for (const auto& panel : cloth.positions())
        for (const Vec3& p : panel)
            if (distanceTo(body, p) < -0.5) ++deepInside;
    // How far every particle of the skirt's top edge, in the pleats too, is from the band's lower edge.
    double furthest = 0.0;
    for (std::size_t i = 0; i < mesh.panels[1].points.size(); ++i) {
        if (mesh.panels[1].points[i].y < 45.0 - 1e-6) continue;
        double least = 1e9;
        for (std::size_t j = 0; j < mesh.panels[0].points.size(); ++j)
            if (mesh.panels[0].points[j].y < 1e-6) least = std::min(least, length(cloth.positions()[1][i] - cloth.positions()[0][j]));
        furthest = std::max(furthest, least);
    }
    const auto [waist, waistHeight] = ring(45.0);
    const auto [hem, hemHeight] = ring(0.0);
    std::printf("      pleats that open: widest stitch %.2f cm, %d particles deep in the body, waist %.1f cm from the middle at y %.1f, hem %.1f at y %.1f\n", widestStitch(), deepInside, waist, waistHeight,
                hem, hemHeight);
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widestStitch() < 0.5, "every stitch closes, the side seam as drawn too");
    EXPECT(deepInside < 15, "all but a few particles are drawn outside the body or just under its skin, the cloth hidden in the pleats too");
    EXPECT(furthest < 3.5, "every layer of every pleat is at the waistband, none hanging loose");
    EXPECT(waistHeight > 85.0, "it hangs from the waist or the hips, not slid down the legs");
    EXPECT(hem > 1.35 * waist, "the pleats open towards the hem, which stands wider than the waist");
}

// #308
TEST_CASE("the pleated skirt sample with its hem cut on a slant after the pleats hangs as the uncut one: every pleat shut at the hem, nothing stretched, still")
{
    // The owner's skirt: the front's hem cut from 5 cm up on the right to 25 cm under the top on the left,
    // curved 8.3 cm, and the back's the mirror of it, so that the side seams stay as long on both sides. Cut
    // on the open cloth, a pleat's hidden layers ended lower than the face over them and were pulled up to it.
    // The owner's cut is on a skirt 45 cm long with a straight hem.
    Document doc = session::samples()[10].build();
    for (const Param parameter : doc.parameters()) {
        if (doc.get(parameter).name == "skirt_length") doc.set(parameter, 45_cm);
        if (doc.get(parameter).name == "hem_slant") doc.set(parameter, 0_cm);
    }
    const std::vector<PanelId> panels = doc.panels();
    for (const bool front : {true, false}) {
        const PanelId panel = panels[front ? 1 : 2];
        const OpRef<Rect> rect(doc.operations(panel)[0]);
        const OpRef<LineBetween> line =
            doc.add(panel, front ? LineBetween{.from = rect.bottomRight(), .fromOffset = {0_cm, 5_cm}, .to = rect.topLeft(), .toOffset = {0_cm, -25_cm}, .bulge = 8.3_cm}
                                 : LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = rect.topRight(), .toOffset = {0_cm, -25_cm}, .bulge = -8.3_cm});
        const OpRef<Cut> cut = doc.add(panel, Cut{.along = line.line(), .keep = front ? Cut::Side::Right : Cut::Side::Left});
        // On the front before the split that gives its red piece a panel of its own, after the ribbon's lines.
        if (front) {
            doc.move(line.id, 6);
            doc.move(cut.id, 7);
        }
    }
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);  // at the particle distance the window has
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, project::avatar(), 6.0);
    // Each pleat where its fold is, and the line it is laid on in whichever piece has it: the front is split
    // through one.
    const auto nearest = [&](std::size_t panel, Vec2 at) {
        const PanelMesh& flat = mesh.panels[panel];
        std::size_t found = 0;
        for (std::size_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return cloth.positions()[panel][found];
    };
    std::size_t pleats = 0, shut = 0;
    for (std::size_t panel = 1; panel < mesh.panels.size(); ++panel)
        for (const Pleat& pleat : mesh.panels[panel].pleats) {
            if (!linesOf(pleat).inPanel[0]) continue;
            ++pleats;
            for (std::size_t other = 1; other < mesh.panels.size(); ++other)
                if (const auto same = std::ranges::find_if(mesh.panels[other].pleats, [&](const Pleat& p) { return p.layer == pleat.layer && length(p.start - pleat.start) < 1e-6; });
                    same != mesh.panels[other].pleats.end() && linesOf(*same).inPanel[2]) {
                    if (length(nearest(panel, linesOf(pleat).fold[2]) - nearest(other, linesOf(*same).laidOn[2])) < 1.0) ++shut;
                    break;
                }
        }
    const double stretch = worstStretch(mesh, cloth.positions());
    std::printf("      cut pleated skirt: shut at the hem %zu of %zu pleats, stretch %.1f%%, fastest %.2f cm/s\n", shut, pleats, 100 * stretch, cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(shut * 10 >= pleats * 9, "the pleats are shut at the hem: a fold ends with the line it is laid on");
    EXPECT(stretch < 0.3, "nowhere stretched more than the uncut skirt is: the hidden layers end under the face");
    EXPECT(cloth.fastest() < 1.0, "it comes to rest");
}

// #307, #316
TEST_CASE("the pleated skirt sample in a wool 5 mm thick sews shut on the avatar and settles, its pleats pressed shut, not splayed, and nothing in the body; seen from below, its hidden layers lie a thickness apart and parallel to the face")
{
    constexpr double thickness = 0.5;
    Document doc = session::samples()[10].build();
    doc.set(Fabric{.thickness = thickness});
    // A straight hem, so that the hem's particles lie on one line across the flat panel.
    for (const Param parameter : doc.parameters())
        if (doc.get(parameter).name == "hem_slant") doc.set(parameter, 0_cm);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0, deepest = 1e9, hem = 1e9;
    for (const Stitch& stitch : mesh.stitches)
        widest = std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    for (std::size_t panel = 0; panel < cloth.positions().size(); ++panel)
        for (const Vec3& p : cloth.positions()[panel]) {
            deepest = std::min(deepest, distanceTo(body, p));
            if (panel > 0) hem = std::min(hem, p.y);
        }
    // Shut, each visible fold stands two layers of the wool over the line it is laid on.
    std::size_t pleats = 0, shut = 0;
    // Seen from below, at the hem: how far each pleat's hidden cloth is from the face over it, in its first layer
    // (from where its fold's round ends to its inner fold) and in its second (from the inner fold's round on).
    // Each round is half a circle as wide as the wool is thick: 7.85 mm of the cloth.
    constexpr double turn = 0.785;
    const auto fromSegment = [](const Vec3& p, const Vec3& a, const Vec3& b) {
        const Vec3 ab = b - a;
        const double t = std::clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-12), 0.0, 1.0);
        return length(p - (a + ab * t));
    };
    std::array<std::size_t, 2> inLayer{};
    std::array<double, 2> nearestLayer{1e9, 1e9}, furthestLayer{0.0, 0.0};
    // Each pleat where its fold is; its hidden cloth, and the line it is laid on, in whichever piece of the
    // front has them, a pleat that a split goes through being in two.
    const auto nearestIn = [&](std::size_t panel, Vec2 at) {
        const PanelMesh& flat = mesh.panels[panel];
        std::size_t found = 0;
        for (std::size_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return cloth.positions()[panel][found];
    };
    const auto hemOf = [&](std::size_t panel) {
        std::vector<uint32_t> hemPoints;
        for (uint32_t i = 0; i < mesh.panels[panel].points.size(); ++i)
            if (mesh.panels[panel].points[i].y < 1e-9) hemPoints.push_back(i);
        return hemPoints;
    };
    // Each panel's own index of the same pleat, if it has it.
    const auto samePleat = [&](std::size_t panel, const Pleat& pleat) -> std::optional<std::size_t> {
        const std::vector<Pleat>& in = mesh.panels[panel].pleats;
        for (std::size_t k = 0; k < in.size(); ++k)
            if (in[k].layer == pleat.layer && length(in[k].start - pleat.start) < 1e-6) return k;
        return std::nullopt;
    };
    for (std::size_t panel = 1; panel < mesh.panels.size(); ++panel) {
        const PanelMesh& flat = mesh.panels[panel];
        const std::vector<uint32_t> hemPoints = hemOf(panel);
        for (std::size_t k = 0; k < flat.pleats.size(); ++k) {
            const PleatLines lines = linesOf(flat.pleats[k]);
            if (!lines.inPanel[0]) continue;
            ++pleats;
            for (std::size_t other = 1; other < mesh.panels.size(); ++other)
                if (const std::optional<std::size_t> there = samePleat(other, flat.pleats[k]); there && linesOf(mesh.panels[other].pleats[*there]).inPanel[2]) {
                    if (length(nearestIn(panel, lines.fold[2]) - nearestIn(other, lines.laidOn[2])) < 1.0 + 2.0 * thickness) ++shut;
                    break;
                }
            // The face over the pleat: the hem from its fold away from its cloth, as far as the cloth is visible.
            const double depth = std::abs(lines.inner[2].x - lines.fold[2].x), away = lines.fold[2].x < lines.laidOn[2].x ? -1.0 : 1.0;
            std::vector<std::pair<double, uint32_t>> face;
            for (const uint32_t i : hemPoints) {
                const double past = (flat.points[i].x - lines.fold[2].x) * away;
                if (past > -1e-6 && past < depth + 1.0) face.emplace_back(past, i);
            }
            std::ranges::sort(face);
            std::size_t visible = 0;
            while (visible < face.size() && !flat.pressedIn[face[visible].second]) ++visible;
            for (std::size_t other = 1; other < mesh.panels.size(); ++other) {
                const std::optional<std::size_t> there = samePleat(other, flat.pleats[k]);
                if (!there) continue;
                for (const uint32_t i : hemOf(other)) {
                    if (mesh.panels[other].pressedIn[i] != *there) continue;
                    const double fromFold = std::abs(mesh.panels[other].points[i].x - lines.fold[2].x);
                    const int layer = fromFold > turn - 1e-3 && fromFold < depth + 1e-3 ? 0 : fromFold > depth + turn - 1e-3 && fromFold < 2.0 * depth - 1e-3 ? 1 : -1;
                    if (layer < 0) continue;
                    double behind = 1e9;
                    for (std::size_t j = 1; j < visible; ++j)
                        behind = std::min(behind, fromSegment(cloth.positions()[other][i], cloth.positions()[panel][face[j - 1].second], cloth.positions()[panel][face[j].second]));
                    ++inLayer[layer];
                    nearestLayer[layer] = std::min(nearestLayer[layer], behind);
                    furthestLayer[layer] = std::max(furthestLayer[layer], behind);
                }
            }
        }
    }
    std::printf("      pleated skirt sample in 5 mm wool: widest stitch %.2f cm, nearest to the body %.2f cm, hem at y %.1f, %zu of %zu pleats shut at the hem, fastest %.2f cm/s\n",
                widest, deepest, hem, shut, pleats, cloth.fastest());
    std::printf("      seen from below: %zu particles of its first layers %.2f to %.2f cm behind the face, %zu of its second %.2f to %.2f cm\n", inLayer[0], nearestLayer[0],
                furthestLayer[0], inLayer[1], nearestLayer[1], furthestLayer[1]);
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 1.0, "every stitch closes");
    EXPECT(deepest > 0.0, "nothing is inside the body");
    EXPECT(hem > 45.0, "it hangs from the waist");
    EXPECT(shut * 10 >= pleats * 9, "the pleats are shut at the hem");
    EXPECT(cloth.fastest() < 5.0, "and the cloth comes to rest");
    EXPECT((inLayer[0] >= pleats && inLayer[1] >= pleats), "seen from below, each pleat's hidden cloth lies in two layers at the hem");
    EXPECT((nearestLayer[0] > 0.4 && furthestLayer[0] < 0.6), "its first layer a thickness behind the face, 5 mm, all along: parallel to it");
    EXPECT((nearestLayer[1] > 0.85 && furthestLayer[1] < 1.15), "its second two thicknesses, 10 mm");
}

// The cloth is carried over to the pattern with the cut off by matching spots of the flat panels: the front
// keeps its place in space, and the part it gets back takes the cloth of the red piece that hung there. The
// cloth hidden in the pleats is not looked at: it is put under the face it follows, which the cut changes.
TEST_CASE("the pleated skirt sample draped on the avatar keeps its drape when its last cut is switched off and on again: no cloth that shows jumps, and it hangs as before")
{
    const Document doc = session::samples()[10].build();
    const PanelId front = doc.panels()[1];
    const OpId lastCut = doc.operations(front).back();
    REQUIRE(std::holds_alternative<Cut>(doc.get(lastCut)));
    const PanelId red = doc.panels().back();
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    onTheAvatar(session);
    session.simulate(true);
    frames(session, 2);
    for (int frame = 0; frame < 1200 && session.cloth().sewing; ++frame) session.update();
    REQUIRE(!session.cloth().sewing);
    frames(session, 120);
    // Where each spot of a flat panel that no pleat hides is in space.
    const auto shownOf = [&](PanelId panel) {
        const sim::ClothMesh& mesh = *session.cloth().mesh;
        std::vector<std::pair<Vec2, Vec3>> spots;
        const sim::PanelMesh* flat = mesh.find(panel);
        if (!flat) return spots;
        const auto& at = session.cloth().positions[static_cast<std::size_t>(flat - mesh.panels.data())];
        for (std::size_t i = 0; i < flat->points.size(); ++i)
            if (i >= flat->pressedIn.size() || !flat->pressedIn[i]) spots.emplace_back(flat->points[i], at[i]);
        return spots;
    };
    const auto bothPieces = [&] {
        std::vector<std::pair<Vec2, Vec3>> spots = shownOf(front);
        for (const auto& spot : shownOf(red)) spots.push_back(spot);
        return spots;
    };
    // How far the cloth went at the spots it shows before and after.
    const auto furthest = [](const std::vector<std::pair<Vec2, Vec3>>& before, const std::vector<std::pair<Vec2, Vec3>>& now) {
        double most = 0.0;
        for (const auto& [flat, here] : now)
            for (const auto& [flatBefore, there] : before)
                if (length(flat - flatBefore) < 1e-6) most = std::max(most, length(here - there));
        return most;
    };
    std::vector<std::pair<Vec2, Vec3>> before = bothPieces();
    const std::vector<std::pair<Vec2, Vec3>> first = before;
    REQUIRE(tests::change(session, [&](Document& d) { d.setEnabled(lastCut, false); }, {.ifItBreaks = session::IfItBreaks::Allow}));
    frames(session, 1);
    const double off = furthest(before, bothPieces());
    frames(session, 120);
    before = bothPieces();
    REQUIRE(tests::change(session, [&](Document& d) { d.setEnabled(lastCut, true); }, {.ifItBreaks = session::IfItBreaks::Allow}));
    frames(session, 1);
    const double on = furthest(before, bothPieces());
    frames(session, 120);
    const double again = furthest(first, bothPieces());
    std::printf("      in the frame after the switch, the cloth that shows went at most %.2f cm with the cut off, %.2f cm with it on again; hanging, it is %.2f cm from where it hung before\n", off, on, again);
    // In a frame the cloth hanging still moves less than a millimetre; a seam that lets go moves it a little.
    EXPECT(off < 2.0, "with the cut off, the front's cloth, with the part it gets back, stays where the front and the red piece hung");
    EXPECT(on < 2.0, "with it on again, the red piece's cloth is where the front's was");
    EXPECT(again < 3.0, "and the skirt hangs as it did before the cut was switched off: no fold turned over");
}
