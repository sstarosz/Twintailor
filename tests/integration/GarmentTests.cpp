// The samples, the scenes and a plain garment, draped as a session drapes them. The samples hang on the project's avatar.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Avatar.h"
#include "Change.h"
#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Locator.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Measure.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

using namespace twintailor::session;
using namespace twintailor::sim::testing;
using namespace twintailor::sim;
using namespace twintailor;

// ---- On the avatar ----

namespace {

void frames(session::Session& session,
            int count) {
    for (int i = 0; i < count; ++i) {
        session.update();
    }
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

}  // namespace

TEST_CASE("the project's avatar is a body") {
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

TEST_CASE("a sewn tube stays on the hips") {
    // A band: one rectangle wrapped all the way round at the waist and sewn into a tube.
    // 80 cm around: loose at the avatar's waist (about 65) and too narrow to pass its hips (about 98).
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> rect = doc.add(band, Rect{.width = 80_cm, .height = 6_cm});
    doc.add(Seam::between({band, rect.left()}, {band, rect.right()}));
    const Body& body = project::avatar();
    const double waistLine = project::avatarWaist;
    const double hipLine = project::avatarHips;
    doc.arrange(band, Arrangement{.placed = true, .at = {0, waistLine + 2, 80.0 / (2 * pi)}, .wrap = 358});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Simulator cloth(mesh, arranged(doc, mesh));
    run(cloth, body, 5.0);
    double lowest = 1e9;
    double highest = -1e9;
    double deepest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
        deepest = std::min(deepest, distanceTo(body, p));
    }
    std::printf("      band: y %.1f..%.1f (waist %.1f, hips %.1f), nearest to the body %.2f cm, fastest %.2f cm/s, stretch %.1f%%\n",
                lowest, highest, waistLine, hipLine, deepest, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((deepest > 0.15), "no particle is inside the body");
    EXPECT((highest < waistLine + 5 - 1.0), "it has slipped down from where it was put");
    EXPECT((lowest > hipLine - 4.0), "and is caught by the hips");
    // Where it is wedged on the hips single triangle sides give a little; around, it keeps its length.
    double around = 0.0;
    const EdgeParticles* hem = mesh.panels[0].along(rect.bottom());
    for (std::size_t i = 1; i < hem->points.size(); ++i) {
        around += length(cloth.positions()[0][hem->points[i]] - cloth.positions()[0][hem->points[i - 1]]);
    }
    std::printf("      its lower edge is now %.1f cm around (cut 80)\n", around);
    EXPECT((around < 80.0 * 1.04 && around > 80.0 * 0.97), "its lower edge is still 80 cm around, within 4%");
    EXPECT((cloth.fastest() < 10.0), "and it has settled");

    // The same every time.
    Simulator again(mesh, arranged(doc, mesh));
    run(again, body, 5.0);
    EXPECT((length(again.positions()[0][7] - cloth.positions()[0][7]) == 0.0), "the same input gives exactly the same motion");
}

namespace {

// Four panels of trousers, a front and a back for each leg, draped: they sew
// shut and hang from the waist.
void expectTrousersToHang(const Document& doc) {
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 6);
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0;
    double deepest = 1e9;
    double lowest = 1e9;
    double waist = 0.0;
    std::size_t waistPoints = 0;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const Vec3& at : cloth.positions()[p]) {
            deepest = std::min(deepest, distanceTo(body, at)), lowest = std::min(lowest, at.y);
        }
        // A leg's waist is the top of the rectangle it starts with: its source's, for an instance. The
        // waistbands, pieces of a ring, are left out.
        const PanelId panel = mesh.panels[p].panel;
        const PanelId drawn = doc.instanceOf(panel) ? doc.instanceOf(panel)->source : panel;
        if (!std::holds_alternative<Rect>(doc.get(doc.operations(drawn).front()))) {
            continue;
        }
        const EdgeRef top = OpRef<Rect>(doc.operations(drawn).front()).top();
        for (const uint32_t i : mesh.panels[p].along(top)->points) {
            waist += cloth.positions()[p][i].y, ++waistPoints;
        }
    }
    waist /= static_cast<double>(waistPoints);
    // How far the cloth stands off the body at its sides, from the hips up to the waist: at
    // each height, the particles furthest to the left and to the right within a centimetre of it.
    double offTheSides = 0.0;
    for (double height = project::avatarHips; height <= project::avatarWaist - 6.0; height += 2.0) {
        Vec3 left{1e9, 0, 0};
        Vec3 right{-1e9, 0, 0};
        for (const std::vector<Vec3>& panel : cloth.positions()) {
            for (const Vec3& at : panel) {
                if (std::abs(at.y - height) >= 1.0) {
                    continue;
                }
                if (at.x < left.x) {
                    left = at;
                }
                if (at.x > right.x) {
                    right = at;
                }
            }
        }
        if (left.x > right.x) {
            continue;  // no cloth at this height
        }
        offTheSides = std::max({offTheSides, distanceTo(body, left), distanceTo(body, right)});
    }
    std::printf(
        "      trousers: widest stitch %.2f cm, nearest to the body %.2f cm, waist at %.1f cm, hem down to %.1f cm, stretch %.1f%%, fastest %.1f cm/s, "
        "%.1f cm off the sides of the hips\n",
        widest, deepest, waist, lowest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest(), offTheSides);
    EXPECT((offTheSides < 2.0), "from the hips to the waist the sides lie within 2 cm of the body: no bags over the hips");
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed, also at the crotch, where four corners are sewn into one point");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((waist > project::avatarHips + 10.0), "it hangs from the waist, well above the hips");
    EXPECT((lowest > 0.0), "and the hem is above the floor");
    // Where the corners of the panels meet at the waist one side of a triangle can stretch more, as far as
    // the triangles there happen to lie: how many sides are stretched says how the trousers fit.
    std::size_t stretched = 0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const auto& t : mesh.panels[p].triangles) {
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]];
                const Vec2 b = mesh.panels[p].points[t[(i + 1) % 3]];
                if (length(cloth.positions()[p][t[(i + 1) % 3]] - cloth.positions()[p][t[i]]) > 1.15 * length(b - a)) {
                    ++stretched;
                }
            }
        }
    }
    std::printf("      %zu sides stretched more than 15%%\n", stretched);
    EXPECT((stretched < 10 && worstStretch(mesh, cloth.positions()) < 0.35),
           "nowhere stretched much, but for a side or two where the corners meet: the waist and the crotch are loose enough");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
}

}  // namespace

TEST_CASE("the trousers sample sews shut on the avatar and hangs from the waist",
          "[slow]") {
    // The sample as the window opens it: a front and
    // a back for each leg, the left leg a mirrored instance of the right one.
    expectTrousersToHang(session::samples()[6].build());
}

namespace {

// A shirt worn over the sample's trousers, sewn on the avatar. The shirt's front and back are the first two
// panels; `trousers` is the index of the trousers' first: their four panels, then their two waistbands.
void expectTheShirtOverTheTrousers(const Document& doc,
                                   std::size_t trousers) {
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == trousers + 6);
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0;
    double hem = 1e9;
    double waistband = 0.0;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (std::size_t p = 0; p < 2; ++p) {
        for (const Vec3& at : cloth.positions()[p]) {
            hem = std::min(hem, at.y);
        }
    }
    for (std::size_t p = trousers; p < trousers + 4; ++p) {
        for (const Vec3& at : cloth.positions()[p]) {
            waistband = std::max(waistband, at.y);
        }
    }
    // Where the two lie on each other: is the shirt's particle further from the body than the trousers' nearest one?
    std::size_t over = 0;
    std::size_t under = 0;
    for (std::size_t p = 0; p < 2; ++p) {
        for (const Vec3& at : cloth.positions()[p]) {
            const Vec3* nearest = nullptr;
            for (std::size_t q = trousers; q < trousers + 4; ++q) {
                for (const Vec3& other : cloth.positions()[q]) {
                    if (!nearest || length(other - at) < length(*nearest - at)) {
                        nearest = &other;
                    }
                }
            }
            if (length(*nearest - at) < 3.0) {
                ++(distanceTo(body, at) > distanceTo(body, *nearest) ? over : under);
            }
        }
    }
    std::printf(
        "      outfit: widest stitch %.2f cm, shirt hem at %.1f cm, trousers' top at %.1f cm, over %zu, under %zu, stretch %.1f%%, fastest %.1f cm/s\n",
        widest, hem, waistband, over, under, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed");
    EXPECT((hem < waistband), "the shirt reaches down over the trousers: no skin shows between them");
    EXPECT((over > 9 * under && over > 50), "the shirt lies over the trousers");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
    EXPECT((waistband > project::avatarHips + 10.0), "the trousers hang from the waist");
}

}  // namespace

TEST_CASE("the T-shirt and trousers sample sews shut on the avatar, the shirt over the trousers",
          "[slow]") {
    expectTheShirtOverTheTrousers(session::samples()[7].build(), 2);
}

TEST_CASE("the fitted shirt and trousers sample sews shut on the avatar, the shirt over the trousers",
          "[slow]") {
    expectTheShirtOverTheTrousers(session::samples()[13].build(), 8);  // after the shirt's sleeves, cuffs and collar
}

TEST_CASE(
    "the school uniform sample starts with no cloth through cloth and is worn in its order: the shirt's hem inside the skirt, the jacket over both",
    "[slow]") {
    const Document doc = session::samples()[14].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {});
    Simulator cloth(mesh, arranged(doc, mesh));
    EXPECT((crossings(mesh, cloth.positions()) == 0), "its pieces start clear of each other");
    const Body& body = project::avatar();
    run(cloth, body, 4.0);
    double widest = 0.0;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    const auto placesOf = [&](std::initializer_list<const char*> names) {
        std::vector<Vec3> places;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            if (std::ranges::contains(names, doc.get(mesh.panels[p].panel).name)) {
                places.insert(places.end(), cloth.positions()[p].begin(), cloth.positions()[p].end());
            }
        }
        return places;
    };
    const std::vector<Vec3> shirt = placesOf({"front", "back"});
    const std::vector<Vec3> skirt = placesOf({"skirt front", "skirt back"});
    const std::vector<Vec3> bands = placesOf({"front waistband", "back waistband"});
    const std::vector<Vec3> jacket = placesOf({"jacket left front", "jacket right front", "jacket back"});
    REQUIRE((!shirt.empty() && !skirt.empty() && !bands.empty() && !jacket.empty()));
    // Of the outer cloth near the inner one, the share that is further from the body than it.
    const auto over = [&](const std::vector<Vec3>& outer, const std::vector<Vec3>& inner) {
        std::size_t near = 0;
        std::size_t further = 0;
        for (const Vec3& at : outer) {
            const Vec3 other = *std::ranges::min_element(inner, {}, [&](const Vec3& place) { return length(place - at); });
            if (length(other - at) > 2.0) {
                continue;
            }
            ++near, further += distanceTo(body, at) > distanceTo(body, other) ? 1 : 0;
        }
        return near < 50 ? 0.0 : static_cast<double>(further) / static_cast<double>(near);
    };
    const double skirtOver = over(skirt, shirt);
    const double jacketOver = over(jacket, shirt);
    const double waist = std::ranges::min(bands, {}, &Vec3::y).y;
    std::printf(
        "      uniform: widest stitch %.2f cm, the skirt is over the shirt at %.0f%% of it, the jacket at %.0f%%, the waistband's lowest %.1f cm\n",
        widest, 100.0 * skirtOver, 100.0 * jacketOver, waist);
    EXPECT((cloth.sound() && !cloth.sewing() && widest < 0.6), "it is sewn");
    EXPECT((skirtOver > 0.9 && jacketOver > 0.9), "each garment is outside the one it is worn over");
    EXPECT((waist > project::avatarWaist - 10.0), "the skirt hangs from the waist");
}

TEST_CASE("the thigh-high stockings sample sews shut round the legs and stays up",
          "[slow]") {
    const Document doc = session::samples()[9].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 2);  // a stocking for each leg
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto heights = [&] {
        double low = 1e9;
        double high = -1e9;
        for (const auto& panel : cloth.positions()) {
            for (const Vec3& at : panel) {
                low = std::min(low, at.y), high = std::max(high, at.y);
            }
        }
        return std::pair{low, high};
    };
    const double topAtFirst = heights().second;
    run(cloth, body, 8.0);
    double widest = 0.0;
    double deepest = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& at : panel) {
            deepest = std::min(deepest, distanceTo(body, at));
        }
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        double low = 1e9;
        double high = -1e9;
        double sx = 0;
        double sz = 0;
        double worst = 0;
        for (const Vec3& at : cloth.positions()[p]) {
            low = std::min(low, at.y), high = std::max(high, at.y), sx += at.x, sz += at.z;
        }
        const auto n = static_cast<double>(cloth.positions()[p].size());
        for (const auto& t : mesh.panels[p].triangles) {
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]];
                const Vec2 b = mesh.panels[p].points[t[(i + 1) % 3]];
                worst = std::max(
                    worst,
                    length(cloth.positions()[p][t[(i + 1) % 3]] - cloth.positions()[p][t[i]]) / std::hypot(b.x - a.x, b.y - a.y) - 1.0);
            }
        }
        std::printf("        panel %zu: y %.1f..%.1f, centre x %.1f z %.1f, worst stretch %.0f%%\n", p, low, high, sx / n, sz / n,
                    100 * worst);
    }
    std::printf(
        "      stockings: widest stitch %.2f cm, nearest to the body %.2f cm, hem at %.1f cm, top %.1f cm (from %.1f), stretch %.0f%%, fastest %.1f cm/s\n",
        widest, deepest, heights().first, heights().second, topAtFirst, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed");
    EXPECT((deepest > 0.1), "no particle is inside the body");
    EXPECT((heights().first > 0.0), "the hem is above the floor");
    EXPECT((heights().second > topAtFirst - 6.0),
           "the top has not slid down more than a hand's width: the stocking stays up on a 3 % negative ease");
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
    const auto girth = [&](const char* name, double cm) {
        return doc.add(Measurement{.name = name, .length = cm, .ease = -3.0, .easeInPercent = true});
    };
    const auto distance = [&](const char* name, double cm) {
        return doc.add(Measurement{.name = name, .lie = TapeLie::Along, .length = cm});
    };
    const Expr ankle = girth("ankle", 21.0);
    const Expr calf = girth("calf", 36.2);
    const Expr knee = girth("knee", 35.8);
    const Expr thigh = girth("thigh", 47.5);
    const Expr foot = girth("foot", 20.7);
    const Expr toCalf = distance("ankle_to_calf", 25.6);
    const Expr toKnee = distance("ankle_to_knee", 34.3);
    const Expr toThigh = distance("ankle_to_thigh", 52.0);
    const Expr footLength = distance("foot_length", 19.7);

    const Expr footHeight = foot / 2;          // half a girth is how wide the flat stocking is there
    const Expr toeHeight = footHeight * 0.85;  // the toe is a little lower than the foot at the ankle
    const Expr height = footHeight + toThigh;
    const Expr calfAt = footHeight + toCalf;
    const Expr kneeAt = footHeight + toKnee;
    const Expr toeRound = 3_cm;
    const Expr heelRound = 4_cm;  // how much of the corner is cut off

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
        for (std::size_t i = distances.size(); i-- > 0;) {
            done.points[i] =
                doc.add(piece, AddPoint{.at = {edge, i + 1 == distances.size() ? distances[i] : distances[i] / distances[i + 1]}});
        }
        done.pieces.push_back(edge);
        for (const OpRef<AddPoint>& point : done.points) {
            done.pieces.push_back(point.after(edge));
        }
        return done;
    };
    const Split right = split(body.right(), {toeRound / height, (toeHeight - toeRound) / height, toeHeight / height, footHeight / height,
                                             calfAt / height, kneeAt / height});
    const Split left = split(body.left(), {(height - kneeAt) / height, (height - calfAt) / height, (height - footHeight) / height,
                                           (height - heelRound) / height});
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
    made.pieces = {instance("right stocking, outer", true), instance("right stocking, inner", false),
                   instance("left stocking, outer", false), instance("left stocking, inner", true)};
    const Result shapes = evaluate(doc);
    for (std::size_t pair = 0; pair < 4; pair += 2) {
        for (const Edge& edge : shapes[piece].edges) {
            if (!(edge.name == body.top())) {
                doc.add(Seam::between({made.pieces[pair], edge.name}, {made.pieces[pair + 1], edge.name}));
            }
        }
    }
    // Flat at the sides of each leg with the foot toward +z; a mirrored piece is turned the other way.
    const double sole = 0.4;
    doc.arrange(made.pieces[0], Arrangement{.placed = true, .at = {-19.0, sole + 31.2, 1.0}, .turn = -90});
    doc.arrange(made.pieces[1], Arrangement{.placed = true, .at = {-1.3, sole + 31.2, 1.0}, .turn = 90});
    doc.arrange(made.pieces[2], Arrangement{.placed = true, .at = {19.0, sole + 31.2, 1.0}, .turn = 90});
    doc.arrange(made.pieces[3], Arrangement{.placed = true, .at = {1.3, sole + 31.2, 1.0}, .turn = -90});
    return made;
}

}  // namespace

TEST_CASE(
    "a stocking with a foot is drafted with curves: a heel, a toe and an instep; its pieces face out, with the foot forward, at the start") {
    const Footed made = footedStocking();
    const Result shapes = evaluate(made.doc);
    REQUIRE(shapes.ok());
    const Pattern& shape = shapes[made.pattern];
    std::size_t arcs = 0;
    for (const Edge& edge : shape.edges) {
        arcs += static_cast<std::size_t>(edge.arc.has_value());
    }
    EXPECT((arcs >= 8), "the heel, the toe and the instep are arcs, and so are the sides of the leg");
    double toe = -1e9;
    double heel = 1e9;
    for (const Vertex& vertex : shape.vertices) {
        if (vertex.position.y < 10.0) {
            toe = std::max(toe, vertex.position.x), heel = std::min(heel, vertex.position.x);
        }
    }
    EXPECT((toe - heel > 19.0 && toe - heel < 20.5), "the foot is as long as the foot measured along the sole");
    EXPECT((made.doc.seams().size() == 2 * (shape.edges.size() - 1)), "every edge but the top is sewn to the other piece's, for each leg");

    const ClothMesh mesh = meshOf(made.doc, shapes, {.particleDistance = 2_cm});
    REQUIRE((mesh.panels.size() == 4 && !mesh.stitches.empty()));
    const Simulator cloth(mesh, arranged(made.doc, mesh));
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto& at = cloth.positions()[p];
        Vec3 normal{};
        Vec3 centre{};
        for (const auto& t : mesh.panels[p].triangles) {
            normal = normal + cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
        }
        for (const Vec3& v : at) {
            centre = centre + v;
        }
        centre = centre * (1.0 / static_cast<double>(at.size()));
        double front = -1e9;
        double back = 1e9;
        for (const Vec3& v : at) {
            if (v.y < 10.0) {
                front = std::max(front, v.z), back = std::min(back, v.z);
            }
        }
        const double legX = centre.x < 0 ? -10.4 : 10.4;
        INFO("piece " << p);
        EXPECT((dot(normal, Vec3{centre.x - legX, 0.0, 0.0}) > 0.0),
               "it faces away from the leg, so that its outside is the stocking's outside");
        EXPECT((front - back > 15.0), "the foot is laid out along the leg's forward direction");
    }
}

TEST_CASE("the T-shirt sample sews shut on the avatar, a sleeve round each arm",
          "[slow]") {
    const Document doc = session::samples()[8].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    REQUIRE(mesh.panels.size() == 4);  // front, back, left sleeve, right sleeve
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0;
    double deepest = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& p : panel) {
            deepest = std::min(deepest, distanceTo(body, p));
        }
    }
    std::printf("      sleeved T-shirt: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%, fastest %.1f cm/s\n", widest,
                deepest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    // An arm goes through a sleeve if the middle of the sleeve's particles is
    // inside the body.
    for (std::size_t p = 2; p < 4; ++p) {
        const double side = p == 2 ? 1.0 : -1.0;  // the left arm is at +x
        Vec3 sum{};
        Vec3 low{1e9, 1e9, 1e9};
        Vec3 high{-1e9, -1e9, -1e9};
        for (const Vec3& at : cloth.positions()[p]) {
            sum = sum + at;
            low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
            high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
        }
        const Vec3 middle = sum * (1.0 / static_cast<double>(cloth.positions()[p].size()));
        std::printf("      sleeve: x %.1f..%.1f, y %.1f..%.1f, z %.1f..%.1f, its middle %.2f cm from the skin\n", low.x, high.x, low.y,
                    high.y, low.z, high.z, distanceTo(body, middle));
        INFO((side > 0 ? "left" : "right") << " sleeve");
        EXPECT((side * middle.x > 15.0), "it is on its own side");
        EXPECT((distanceTo(body, middle) < 0.0), "the arm goes through it");
    }
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.6), "every stitch is closed");
    EXPECT((deepest > 0.05), "no particle is inside the body");  // under the arms, at the seams, the nearest are 1 mm off it
    EXPECT((cloth.fastest() < 5.0), "it has settled");
}

TEST_CASE(
    "the fitted shirt sample sews shut on the avatar, its darts closed, its arms in the sleeves and its collar turned down round the neck, and comes to rest",
    "[slow]") {
    const Document doc = session::samples()[11].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0;
    double deepest = 1e9;
    double lowest = 1e9;
    double highest = -1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& p : panel) {
            deepest = std::min(deepest, distanceTo(body, p)), lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
        }
    }
    // The sides of triangles stretched more than 15 %, and the longest of them as it is flat.
    std::size_t stretched = 0;
    double longestStretched = 0.0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const auto& t : mesh.panels[p].triangles) {
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]];
                const Vec2 b = mesh.panels[p].points[t[(i + 1) % 3]];
                const double flat = std::hypot(b.x - a.x, b.y - a.y);
                if (length(cloth.positions()[p][t[(i + 1) % 3]] - cloth.positions()[p][t[i]]) > 1.15 * flat) {
                    ++stretched, longestStretched = std::max(longestStretched, flat);
                }
            }
        }
    }
    std::printf(
        "      fitted shirt: widest stitch %.2f cm, nearest to the body %.2f cm, from %.1f to %.1f cm, %zu sides stretched over 15 %% (the longest %.2f cm flat), worst %.0f%%, fastest %.1f cm/s\n",
        widest, deepest, lowest, highest, stretched, longestStretched, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "it is sewn, and every position is a number");
    EXPECT((widest < 0.5), "every stitch is closed: the sides, the shoulders, the legs of the six darts, the sleeves and the cuffs");
    EXPECT((deepest > -0.5), "no particle is deep inside the body");
    EXPECT((lowest > 65.0 && highest > 130.0), "it hangs from the shoulders, its cuffs at the wrists");
    // Each arm is in its sleeve: all the way down, the sleeve's cloth is round the arm's own line, never beside it.
    for (const std::size_t sleeve : {std::size_t{2}, std::size_t{4}}) {
        double farthest = 0.0;
        for (const Vec3& p : cloth.positions()[sleeve]) {
            farthest = std::max(farthest, distanceTo(body, p));
        }
        EXPECT((farthest < 4.0), "no part of a sleeve is more than 4 cm from the arm");
    }
    // The collar's leaf hangs from the stand's top, outside it: its free edge is below the edge sewn to the stand
    // on both sides of the neck, and it lies on the shirt.
    const std::size_t stand = 6;
    const std::size_t leaf = 7;
    // How far each particle of the leaf is, on the table, from the edge sewn to the stand, and each of the stand from
    // the edge sewn to the leaf: both edges are curved.
    std::vector<uint32_t> sewnToStand;
    std::vector<uint32_t> sewnToLeaf;
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA == stand && stitch.panelB == leaf) {
            sewnToStand.push_back(stitch.pointB), sewnToLeaf.push_back(stitch.pointA);
        }
        if (stitch.panelA == leaf && stitch.panelB == stand) {
            sewnToStand.push_back(stitch.pointA), sewnToLeaf.push_back(stitch.pointB);
        }
    }
    REQUIRE(!sewnToStand.empty());
    const auto apartFrom = [&](std::size_t panel, const std::vector<uint32_t>& edge) {
        const std::vector<Vec2>& points = mesh.panels[panel].points;
        std::vector<double> apart(points.size(), 1e9);
        for (std::size_t k = 0; k < points.size(); ++k) {
            for (const uint32_t sewn : edge) {
                apart[k] = std::min(apart[k], length(points[k] - points[sewn]));
            }
        }
        return apart;
    };
    const std::vector<double> fromSeam = apartFrom(leaf, sewnToStand);
    const std::vector<double> standFromSeam = apartFrom(stand, sewnToLeaf);
    double farthest = 0.0;
    std::array<double, 2> sewnEdge{};
    std::array<double, 2> freeEdge{};
    std::array<int, 2> sewnCount{};
    std::array<int, 2> freeCount{};
    for (std::size_t k = 0; k < mesh.panels[leaf].points.size(); ++k) {
        const Vec3 p = cloth.positions()[leaf][k];
        farthest = std::max(farthest, distanceTo(body, p));
        const std::size_t side = p.x < 0.0 ? 0 : 1;
        if (fromSeam[k] < 0.1) {
            sewnEdge[side] += p.y, ++sewnCount[side];
        } else if (fromSeam[k] > 4.0) {
            freeEdge[side] += p.y, ++freeCount[side];
        }
    }
    std::printf(
        "      its collar: the leaf's sewn edge at %.1f and %.1f cm, its free edge at %.1f and %.1f cm, farthest from the body %.2f cm\n",
        sewnEdge[0] / sewnCount[0], sewnEdge[1] / sewnCount[1], freeEdge[0] / freeCount[0], freeEdge[1] / freeCount[1], farthest);
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        EXPECT((freeEdge[side] / freeCount[side] < sewnEdge[side] / sewnCount[side] - 1.5),
               "the leaf's free edge is at least 1.5 cm below the edge sewn to the stand, on each side of the neck");
    }
    EXPECT((farthest < 4.0), "no part of the leaf is more than 4 cm from the body");
    // The seam's fold turns the leaf down over the stand: the angle between the two at the seam, from each particle
    // of the leaf's first row beside the seam to the seam and on to the stand's first row. With no fold it is
    // over 110 degrees: the leaf leans away from the stand and the stand's top shows.
    double between = 0.0;
    int beside = 0;
    for (std::size_t k = 0; k < mesh.panels[leaf].points.size(); ++k) {
        if (fromSeam[k] < 0.5 || fromSeam[k] > 1.5) {
            continue;
        }
        const Vec3 onLeaf = cloth.positions()[leaf][k];
        Vec3 seam = cloth.positions()[leaf][sewnToStand.front()];
        for (const uint32_t sewn : sewnToStand) {
            if (length(cloth.positions()[leaf][sewn] - onLeaf) < length(seam - onLeaf)) {
                seam = cloth.positions()[leaf][sewn];
            }
        }
        std::optional<Vec3> onStand;
        for (std::size_t s = 0; s < mesh.panels[stand].points.size(); ++s) {
            if (standFromSeam[s] >= 0.5 && standFromSeam[s] <= 1.5 &&
                (!onStand || length(cloth.positions()[stand][s] - seam) < length(*onStand - seam))) {
                onStand = cloth.positions()[stand][s];
            }
        }
        if (!onStand || length(onLeaf - seam) < 1e-6 || length(*onStand - seam) < 1e-6) {
            continue;
        }
        between += degrees(std::acos(std::clamp(dot(normalized(onLeaf - seam), normalized(*onStand - seam)), -1.0, 1.0)));
        ++beside;
    }
    REQUIRE(beside > 0);
    std::printf("      at the seam the leaf and the stand are %.0f degrees apart\n", between / beside);
    EXPECT((between / beside < 95.0),
           "the seam's fold turns the leaf down over the stand: at the seam the two are less than 95 degrees apart");
    EXPECT((cloth.fastest() < 5.0), "it has settled");
    // A cuff caught on a thumb went to and fro within each step, and the step took three times as long.
    int searched = 0;
    for (int step = 0; step < 30; ++step) {
        cloth.step(body);
        if (cloth.lastStep().of(StepPart::Search) > 0.0) {
            ++searched;
        }
    }
    std::printf("      cloth near cloth is looked for in %d of 30 steps at rest\n", searched);
    EXPECT((searched < 10), "nothing moves within the steps either: what is near what is not looked for anew in each");
}

TEST_CASE("trousers with only the right leg arranged, the left made as mirrored instances, hang as well",
          "[slow]") {
    // The sample without its left leg and its left waistband, which are then
    // made as in the window: nothing of them is placed or sewn by hand but the
    // centre seams, in front and behind each the crotch curve and the straight
    // centre above it, and the two ends of the waistband.
    Document right = session::samples()[6].build();
    std::vector<PanelId> pieces = right.panels();
    REQUIRE(pieces.size() == 6);
    const PanelId front = pieces[0];
    const PanelId back = pieces[1];
    const PanelId band = pieces[4];
    // The last seams of the sample: the centre seams, the bands sewn to the legs, right then left, and the bands' ends.
    const std::vector<SeamId> seams = right.seams();
    const auto edgeOfSeam = [&](std::size_t fromLast) { return right.get(seams[seams.size() - fromLast]).a.front().from.edge; };
    const EdgeRef frontRise = edgeOfSeam(10);
    const EdgeRef frontCentre = edgeOfSeam(9);
    const EdgeRef backRise = edgeOfSeam(8);
    const EdgeRef backCentre = edgeOfSeam(7);
    const EdgeRef bandFront = edgeOfSeam(2);
    const EdgeRef bandBack = edgeOfSeam(1);
    right.remove(pieces[2]);
    right.remove(pieces[3]);
    right.remove(pieces[5]);
    REQUIRE((right.panels().size() == 3 && right.seams().size() == 7));

    session::Session table(right, session::Threading::OneStepPerAdvance);
    session::Drafting drafting;
    drafting.handle(table, session::SelectPanels{{front, back, band}, session::Pick::Replace});
    drafting.handle(table, session::DuplicateSelection{session::Follow::MirroredInstance});
    const std::vector<PanelId> made = drafting.selection().panels();
    REQUIRE(made.size() == 3);
    drafting.handle(table, session::SewEdges{{front, frontRise}, {made[0], frontRise}});
    drafting.handle(table, session::SewEdges{{front, frontCentre}, {made[0], frontCentre}});
    drafting.handle(table, session::SewEdges{{back, backRise}, {made[1], backRise}});
    drafting.handle(table, session::SewEdges{{back, backCentre}, {made[1], backCentre}});
    drafting.handle(table, session::SewEdges{{band, bandFront}, {made[2], bandFront}});
    drafting.handle(table, session::SewEdges{{band, bandBack}, {made[2], bandBack}});
    REQUIRE(table.document().seams().size() == 20);
    expectTrousersToHang(table.document());
}

TEST_CASE("a draped skirt made longer keeps its waist and grows at the hem",
          "[slow]") {
    // A band closed round the waist, and a skirt hanging from it.
    Document doc;
    const Param length = doc.add(Parameter{.name = "length", .value = 50});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 72_cm, .height = 6_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 105_cm, .height = length});
    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam::between({band, bandRect.bottom()}, {skirt, rect.top()}));
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 108, 72.0 / (2 * pi)}, .wrap = 350});
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 80, 105.0 / (2 * pi) + 3}, .wrap = 340});
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    onTheAvatar(session);
    session.play();
    // Until it is sewn and has hung under its own weight for a while: a skirt
    // still falling into place would move its waist by itself, whatever the change.
    frames(session, 2);
    for (int frame = 0; frame < 900 && session.cloth().state->sewing; ++frame) {
        session.update();
    }
    REQUIRE(!session.cloth().state->sewing);
    frames(session, 180);
    const auto waistAndHem = [&] {
        const sim::PanelMesh& panel = *session.cloth().state->mesh->find(skirt);
        const auto& at = session.cloth().state->positions[static_cast<std::size_t>(&panel - session.cloth().state->mesh->panels.data())];
        double waist = 0.0;
        double hem = 0.0;
        for (const uint32_t i : panel.along(rect.top())->points) {
            waist += at[i].y / static_cast<double>(panel.along(rect.top())->points.size());
        }
        for (const uint32_t i : panel.along(rect.bottom())->points) {
            hem += at[i].y / static_cast<double>(panel.along(rect.bottom())->points.size());
        }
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
TEST_CASE("a tapered stocking sews shut round a leg with no particle left through it") {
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
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches) {
            widest =
                std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        }
        return widest;
    };
    // How many eighths of a turn, seen from the middle of the leg at three heights, have no cloth.
    const auto open = [&] {
        int eighths = 0;
        for (const Vec3 leg : {Vec3{10.7, 20, -5.1}, Vec3{10.6, 33, -4.9}, Vec3{9.3, 45, -2.0}}) {
            std::array<bool, 8> there{};
            for (const Vec3& p : cloth.positions()[0]) {
                if (std::abs(p.y - leg.y) < 4.0) {
                    there[static_cast<std::size_t>((std::atan2(p.z - leg.z, p.x - leg.x) + pi) / (2 * pi) * 7.999)] = true;
                }
            }
            eighths += static_cast<int>(std::ranges::count(there, false));
        }
        return eighths;
    };
    const double apart = widestStitch();
    const int openAsPlaced = open();
    EXPECT((apart < 3.0 && openAsPlaced == 0), "placed, it goes round the leg all the way down, its sides all but meeting");
    run(cloth, body, 5.0);
    const double widest = widestStitch();
    double deepest = 1e9;
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        deepest = std::min(deepest, distanceTo(body, p)), lowest = std::min(lowest, p.y);
    }
    std::printf("      placed: widest stitch %.2f cm, open %d; draped down to y %.1f\n", apart, openAsPlaced, lowest);
    std::printf("      stocking: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%\n", widest, deepest,
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 0.5, "every stitch closes");
    EXPECT(deepest > 0.15, "no particle is inside the body");
    EXPECT(open() == 0, "and the leg is inside the stocking all the way down");  // it slides down some way: nothing holds it
}

// #250
TEST_CASE(
    "on the project's avatar the way along the front of the thigh from the hip to the knee is a little longer than the straight line") {
    const auto loaded = loadObj(project::avatarPath());
    REQUIRE(loaded.has_value());
    const BodySurface body = avatarOf(*loaded, "avatarV1.obj").surface;
    const auto nearTo = [&](Vec3 place) {
        SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
        double least = 1e30;
        for (std::uint32_t t = 0; t < body.triangles.size(); ++t) {
            const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
            const double off = length(*placeOf(body, here) - place);
            if (off < least) {
                least = off, best = here;
            }
        }
        return best;
    };
    const SurfaceSpot hip = nearTo({10, 85, 8});
    const SurfaceSpot knee = nearTo({9.5, 48, 6});
    const SurfaceSpot ankle = nearTo({9.0, 8, 0});
    const double straight = length(*placeOf(body, hip) - *placeOf(body, knee));
    const std::optional<Tape> along = tapeAlong(body, {hip, knee});
    REQUIRE(along);
    EXPECT((along->length > straight && along->length < straight * 1.1), "a little longer than the straight line, as the thigh is round");
    EXPECT((along->length > 36.0 && along->length < 42.0), "about 38 cm, as a thigh is long between the hip and the knee");
    bool front = true;
    for (const Vec3& p : along->round) {
        front = front && p.z > 2.0;
    }
    EXPECT(front, "along the front of the leg");
    const std::optional<Tape> down = tapeAlong(body, {hip, knee, ankle});
    REQUIRE(down);
    EXPECT(down->length > along->length + 30.0, "on through the knee to the ankle it is longer by the shin");
}

// #232, #304
TEST_CASE(
    "the pleated skirt sample with its pleats not stitched sews shut on the avatar: the hip line gives the cloth for the hips and nothing holds the pleats but the band and their folds",
    "[slow]") {
    Document doc = session::samples()[10].build();
    std::size_t freed = 0;
    for (const PanelId panel : doc.panels()) {
        for (const OpId op : doc.operations(panel)) {
            if (std::holds_alternative<Pleats>(doc.get(op))) {
                doc.set(OpRef<Pleats>(op), &Pleats::stitchedDown, Expr(0.0)), ++freed;
            }
        }
    }
    REQUIRE(freed > 0);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);
    EXPECT((std::ranges::none_of(mesh.stitches, [](const Stitch& stitch) { return stitch.seam == SeamId{}; })),
           "every stitch is a seam's: none holds a pleat");
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 12.0);
    double widest = 0.0;
    double nearest = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& p : panel) {
            nearest = std::min(nearest, distanceTo(body, p));
        }
    }
    std::printf(
        "      pleated skirt sample, not stitched: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%, fastest %.2f cm/s\n",
        widest, nearest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 1.0, "every seam closes");
    EXPECT(nearest > 0.0, "no cloth is in the body");
    EXPECT(worstStretch(mesh, cloth.positions()) < 0.4, "and nothing is stretched as cloth pushed out of the body is");
}

// #322
TEST_CASE(
    "the waistband and skirt sample and the circle skirt sample sew shut on the avatar and hang from the waist, the circle skirt at a quarter to two thirds of a circle",
    "[slow]") {
    struct Case {
        std::size_t sample;
        double fullness;  // of the circle skirt; 0 for the other
    };
    for (const Case each : {Case{0, 0.0}, Case{1, 0.25}, Case{1, 0.5}, Case{1, 0.65}}) {
        Document doc = session::samples()[each.sample].build();
        for (const Param parameter : doc.parameters()) {
            if (doc.get(parameter).name == "fullness") {
                doc.set(parameter, Expr(each.fullness));
            }
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Simulator cloth(mesh, arranged(doc, mesh));
        const Body& body = project::avatar();
        const auto nearestToBody = [&] {
            double nearest = 1e9;
            for (const std::vector<Vec3>& panel : cloth.positions()) {
                for (const Vec3& at : panel) {
                    nearest = std::min(nearest, distanceTo(body, at));
                }
            }
            return nearest;
        };
        run(cloth, body, 1.0);
        CHECK(nearestToBody() > -0.5);  // no cloth is drawn into the body while its seams close
        run(cloth, body, 7.0);
        const double nearest = nearestToBody();
        double widest = 0.0;
        double bandLow = 1e9;
        double bandHigh = -1e9;
        double hem = 1e9;
        for (const Stitch& stitch : mesh.stitches) {
            widest =
                std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        }
        for (std::size_t panel = 0; panel < cloth.positions().size(); ++panel) {
            for (const Vec3& p : cloth.positions()[panel]) {
                if (panel == 0) {
                    bandLow = std::min(bandLow, p.y), bandHigh = std::max(bandHigh, p.y);
                } else {
                    hem = std::min(hem, p.y);
                }
            }
        }
        std::printf(
            "      %s, fullness %.2f: widest stitch %.2f cm, nearest to the body %.2f cm, the band at y %.1f to %.1f, the hem at y %.1f, fastest %.2f cm/s\n",
            session::samples()[each.sample].name, each.fullness, widest, nearest, bandLow, bandHigh, hem, cloth.fastest());
        INFO(session::samples()[each.sample].name << ", fullness " << each.fullness);
        EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
        EXPECT(widest < 1.0, "every seam closes");
        EXPECT(nearest > 0.0, "no cloth is in the body");
        EXPECT((bandLow > project::avatarHips + 10.0 && bandHigh < project::avatarWaist + 4.0),
               "the waistband stays up, a little under the waist, which is narrower than it");
        EXPECT(hem > 30.0, "and the skirt hangs from it, not on the floor");
    }
}

TEST_CASE(
    "the flared pleated skirt sample sews shut on the avatar and flares: its pleats fan out, the hem is wider round than the hips, and it comes to rest",
    "[slow]") {
    const Document doc = session::samples()[12].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);
    const Placement start = arranged(doc, mesh);
    Simulator cloth(mesh, start);
    const Body& body = project::avatar();
    run(cloth, body, 10.0);
    double widest = 0.0;
    double nearest = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& p : panel) {
            nearest = std::min(nearest, distanceTo(body, p));
        }
    }
    // How far out the hem is, side to side and front to back: the outer edge of each half's ring.
    double left = 1e9;
    double right = -1e9;
    double back = 1e9;
    double front = -1e9;
    for (std::size_t i = 0; i < mesh.panels.size(); ++i) {
        for (const EdgeParticles& edge : mesh.panels[i].edges) {
            if (!(edge.edge == OpRef<RingSector>(doc.operations(mesh.panels[i].panel).front()).outer())) {
                continue;
            }
            for (const uint32_t point : edge.points) {
                const Vec3 p = cloth.positions()[i][point];
                left = std::min(left, p.x), right = std::max(right, p.x), back = std::min(back, p.z), front = std::max(front, p.z);
            }
        }
    }
    std::printf(
        "      flared pleated skirt sample: widest stitch %.2f cm, nearest to the body %.2f cm, stretch %.1f%%, fastest %.2f cm/s, the hem %.1f cm across and %.1f cm deep\n",
        widest, nearest, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest(), right - left, front - back);
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 1.0, "every seam closes");
    EXPECT(nearest > 0.0, "no cloth is in the body");
    EXPECT((right - left > 50.0 && front - back > 40.0), "the hem stands out round the body: wider than the hips, which are 35 cm across");
    EXPECT(worstStretch(mesh, cloth.positions()) < 0.5, "nothing is stretched as cloth pushed out of the body is");
    EXPECT(cloth.fastest() < 3.0, "and it has come to rest");
}

TEST_CASE("the flared pleated skirt sample with its pleats stitched down comes to rest on the avatar and does not turn round the waist",
          "[slow]") {
    // Stitched down 10 cm the skirt went round the waist for good, some 50 degrees a second; stitched down as far
    // as the pleats go, too. Its knife pleats all lie one way, and the body's friction, held back between the
    // corrections of the stitches, pushed the skirt round a little in every step.
    for (const double down : {10.0, 40.0}) {
        Document doc = session::samples()[12].build();
        for (const Param parameter : doc.parameters()) {
            if (doc.get(parameter).name == "stitched_down") {
                doc.set(parameter, Expr(down));
            }
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Simulator cloth(mesh, arranged(doc, mesh));
        // Where a particle of the front's waist is round the body, in degrees.
        const auto round = [&] {
            const Vec3 p = cloth.positions()[1][0];
            return std::atan2(p.z, p.x) * 180.0 / pi;
        };
        run(cloth, project::avatar(), 6.0);
        const double sewn = round();
        run(cloth, project::avatar(), 6.0);
        const double turned = std::abs(std::remainder(round() - sewn, 360.0));
        std::printf("      stitched down %.0f cm: turned %.1f degrees in 6 s after sewing, fastest %.2f cm/s\n", down, turned,
                    cloth.fastest());
        INFO("stitched down " << down << " cm");
        EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
        EXPECT(turned < 2.0, "the skirt does not turn round the waist");
        EXPECT(cloth.fastest() < 1.0, "and it has come to rest");
    }
}

namespace {

// #310: next to no cloth of the front crosses the back's beside a side seam.
void expectSideSeamsShut(const ClothMesh& mesh,
                         const Placement& at) {
    // The front at the wearer's right side, its red piece at the left.
    for (const auto& [front, back] : {std::pair<uint32_t, uint32_t>{1, 2}, std::pair<uint32_t, uint32_t>{3, 2}}) {
        // The side seams' stitches, and how far apart their two sides are.
        std::vector<Vec3> stitches;
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches) {
            if (std::minmax(stitch.panelA, stitch.panelB) != std::minmax(front, back)) {
                continue;
            }
            const Vec3 a = at[stitch.panelA][stitch.pointA];
            const Vec3 b = at[stitch.panelB][stitch.pointB];
            widest = std::max(widest, length(a - b));
            stitches.push_back((a + b) * 0.5);
        }
        REQUIRE(!stitches.empty());
        const auto fromTheSeam = [&](Vec3 p) {
            double nearest = 1e9;
            for (const Vec3 stitch : stitches) {
                nearest = std::min(nearest, length(p - stitch));
            }
            return nearest;
        };
        // The triangles of a panel within a few centimetres of a side seam, those a pleat hides too.
        const auto besideTheSeam = [&](uint32_t panel) {
            std::vector<std::array<Vec3, 3>> found;
            for (const auto& t : mesh.panels[panel].triangles) {
                const std::array<Vec3, 3> corners{at[panel][t[0]], at[panel][t[1]], at[panel][t[2]]};
                if (fromTheSeam((corners[0] + corners[1] + corners[2]) * (1.0 / 3.0)) < 4.0) {
                    found.push_back(corners);
                }
            }
            return found;
        };
        // Whether the way from p to q goes through a triangle more than a millimetre from the seam: within one,
        // the two sides are sewn together.
        const auto through = [&](Vec3 p, Vec3 q, const std::array<Vec3, 3>& t) {
            const Vec3 e1 = t[1] - t[0];
            const Vec3 e2 = t[2] - t[0];
            const Vec3 way = q - p;
            const Vec3 h = cross(way, e2);
            const double det = dot(e1, h);
            if (std::abs(det) < 1e-12) {
                return false;
            }
            const Vec3 s = p - t[0];
            const Vec3 k = cross(s, e1);
            const double u = dot(s, h) / det;
            const double v = dot(way, k) / det;
            const double along = dot(e2, k) / det;
            constexpr double inside = 1e-3;
            return u > inside && v > inside && u + v < 1 - inside && along > inside && along < 1 - inside &&
                   fromTheSeam(p + way * along) > 0.1;
        };
        std::size_t crossing = 0;
        const std::vector<std::array<Vec3, 3>> fronts = besideTheSeam(front);
        const std::vector<std::array<Vec3, 3>> backs = besideTheSeam(back);
        for (const auto& f : fronts) {
            for (const auto& b : backs) {
                bool crosses = false;
                for (std::size_t i = 0; i < 3 && !crosses; ++i) {
                    crosses = through(f[i], f[(i + 1) % 3], b) || through(b[i], b[(i + 1) % 3], f);
                }
                crossing += crosses ? 1 : 0;
            }
        }
        std::printf("      side seams: widest stitch %.2f mm; %zu of the front's %zu triangles and the back's %zu beside them cross\n",
                    widest * 10, crossing, fronts.size(), backs.size());
        EXPECT(crossing <= 3,
               "next to no triangle of the front crosses one of the back beside a side seam: three of some hundred and fifty at most");
        // At the band a side seam's corner lies inside a pleat the band's seam is sewn through: two layers of cloth 1 mm thick under what
        // shows, each as far from the next as cloth keeps from cloth, 2 mm.
        EXPECT(widest < 0.45,
               "the side seams' two edges stay within a millimetre of each other, and within the layers of a pleat at the band");
    }
}

}  // namespace

TEST_CASE(
    "the pleated skirt sample sews shut on the avatar and hangs with its pleats stitched down: shut from the waist to the hip line, folded under it, and still",
    "[slow]") {
    const Document doc = session::samples()[10].build();
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);  // at the particle distance the window has
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    const auto widestStitch = [&] {
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches) {
            widest =
                std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
        }
        return widest;
    };
    const auto deepest = [&] {
        double nearest = 1e9;
        for (const auto& panel : cloth.positions()) {
            for (const Vec3& p : panel) {
                nearest = std::min(nearest, distanceTo(body, p));
            }
        }
        return nearest;
    };
    run(cloth, body, 6.0);
    expectSideSeamsShut(mesh, cloth.positions());
    run(cloth, body, 6.0);
    double hem = 1e9;
    for (std::size_t panel = 1; panel < cloth.positions().size(); ++panel) {
        for (const Vec3& p : cloth.positions()[panel]) {
            hem = std::min(hem, p.y);
        }
    }
    std::printf(
        "      pleated skirt sample: widest stitch %.2f cm, nearest to the body %.2f cm, hem at y %.1f, stretch %.1f%%, fastest %.2f cm/s\n",
        widestStitch(), deepest(), hem, 100 * worstStretch(mesh, cloth.positions()), cloth.fastest());
    // The skirt's top lies inside the band: each particle of it above the particle of the band's lower edge
    // it is sewn to. Edge to edge, the layers of a pleat pushed each other off the seam and left holes in it.
    std::size_t lapped = 0;
    std::size_t inside = 0;
    double least = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.lap == 0.0) {
            continue;
        }
        const double up = cloth.positions()[stitch.panelB][stitch.pointB].y - cloth.positions()[stitch.panelA][stitch.pointA].y;
        ++lapped, least = std::min(least, up);
        inside += up > 0.03 ? 1 : 0;
    }
    std::printf("      %zu of %zu particles of the skirt's top lie inside the band, the least %.2f cm above its edge\n", inside, lapped,
                least);
    EXPECT((lapped >= 60 && inside == lapped), "the skirt's top lies inside the band: no hole shows in the seam");
    // How many pleats are shut at the waist, at the hip line and at the hem: each visible fold lies on the
    // line it is laid on, the two layers under it between them. Open, the two are a pleat's cloth apart.
    // Under the hip line nothing holds a pleat shut.
    // A pleat a split goes through has its fold in one piece and the line it is laid on in another: each is
    // counted where its fold is.
    std::size_t pleats = 0;
    std::array<std::size_t, 3> shut{};
    std::vector<Vec2>
        round;  // the hem seen from above: the lowest 8 cm, as the hem is 5 cm higher at the wearer's right side than at the left
    const auto nearest = [&](std::size_t panel, Vec2 at) {
        const PanelMesh& flat = mesh.panels[panel];
        std::size_t found = 0;
        for (std::size_t i = 0; i < flat.points.size(); ++i) {
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) {
                found = i;
            }
        }
        return cloth.positions()[panel][found];
    };
    const auto laidOnIn = [&](std::size_t panel, const Pleat& pleat) -> std::optional<std::size_t> {
        if (linesOf(pleat).inPanel[2]) {
            return panel;
        }
        for (std::size_t other = 1; other < mesh.panels.size(); ++other) {
            for (const Pleat& same : shapes[mesh.panels[other].panel].pleats) {
                if (other != panel && same.layer == pleat.layer && length(same.start - pleat.start) < 1e-6 && linesOf(same).inPanel[2]) {
                    return other;
                }
            }
        }
        return std::nullopt;
    };
    for (std::size_t panel = 1; panel < mesh.panels.size(); ++panel) {
        for (const Pleat& pleat : shapes[mesh.panels[panel].panel].pleats) {
            const PleatLines lines = linesOf(pleat);
            if (!lines.inPanel[0]) {
                continue;
            }
            const std::optional<std::size_t> laidIn = laidOnIn(panel, pleat);
            REQUIRE(laidIn.has_value());
            ++pleats;
            for (std::size_t k = 0; k < 3; ++k) {
                if (length(nearest(panel, lines.fold[k]) - nearest(*laidIn, lines.laidOn[k])) < 1.0) {
                    ++shut[k];
                }
            }
        }
        for (const Vec3& p : cloth.positions()[panel]) {
            if (p.y < hem + 8.0) {
                round.push_back({p.x, p.z});
            }
        }
    }
    // How far round the hem is: the outline of what it covers seen from above.
    std::ranges::sort(round, [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    std::vector<Vec2> hull;
    for (int pass = 0; pass < 2; ++pass) {
        const std::size_t start = hull.size();
        for (const Vec2 p : round) {
            while (hull.size() >= start + 2 && cross(hull.back() - hull[hull.size() - 2], p - hull.back()) <= 0.0) {
                hull.pop_back();
            }
            hull.push_back(p);
        }
        hull.pop_back();
        std::ranges::reverse(round);
    }
    double girth = 0.0;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        girth += length(hull[(i + 1) % hull.size()] - hull[i]);
    }
    std::printf("      shut at the waist %zu, at the hip line %zu, at the hem %zu of %zu pleats; the hem goes %.0f cm round\n", shut[0],
                shut[1], shut[2], pleats, girth);
    // The front's top left corner, where the band's ends meet.
    const PanelId front = doc.panels()[1];
    const Vec2 bandEnds = shapes[front].position(OpRef<Rect>(doc.operations(front)[0]).topLeft());
    std::size_t corner = 0;
    for (std::size_t i = 0; i < mesh.panels[1].points.size(); ++i) {
        if (length(mesh.panels[1].points[i] - bandEnds) < length(mesh.panels[1].points[corner] - bandEnds)) {
            corner = i;
        }
    }
    const Vec3 closing = cloth.positions()[1][corner];
    // That corner is where the first pleat's fold is laid, two layers under the cloth that shows.
    std::printf("      the band's ends meet at x %.1f, z %.1f\n", closing.x, closing.z);
    EXPECT((closing.x < -8.0 && std::abs(closing.z) < 0.25 * std::abs(closing.x)),
           "the band's ends meet at the wearer's right side (the body faces +z): the skirt has not turned round the waist");
    // The hem at the wearer's right side, where the front's hem cut starts, and at the left, its red piece's
    // bottom right corner: 5 cm lower, as the skirt is 37.5 cm long at the one and 42.5 cm at the other.
    const OpRef<Rect> rect(doc.operations(front)[0]);
    const OpRef<Cut> hemCut(doc.operations(front)[3]);
    const Vec3 right = nearest(1, shapes[front].position(hemCut.start()));
    const Vec3 left = nearest(3, shapes[doc.panels()[3]].position(rect.bottomRight()));
    std::printf("      the hem at the wearer's right side at y %.1f, at the left at y %.1f\n", right.y, left.y);
    EXPECT((right.x < -10.0 && left.x > 10.0 && right.y - left.y > 3.0), "the skirt is longest at the wearer's left side");
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widestStitch() < 1.0, "every stitch closes, the band's to both folded tops too");
    EXPECT(deepest() > 0.0, "nothing is inside the body");
    EXPECT(hem > 45.0, "it hangs from the waist");
    EXPECT(shut[0] == pleats, "the pleats are shut at the waist");
    EXPECT(shut[1] * 10 >= pleats * 9, "and at the hip line");
    EXPECT(girth < 150.0, "under the hip line the pleats hang free and folded: the hem goes far less round than its 216 cm of cloth");
    EXPECT(cloth.fastest() < 5.0, "and after twelve seconds it hangs still");
}

// #308
TEST_CASE("the pleated skirt sample with its hem cut on a slant after the pleats hangs as the uncut one: nothing stretched, and still",
          "[slow]") {
    // The owner's skirt: the front's hem cut from 5 cm up on the right to 25 cm under the top on the left,
    // curved 8.3 cm, and the back's the mirror of it, so that the side seams stay as long on both sides. Cut
    // on the open cloth, a pleat's hidden layers ended lower than the face over them and were pulled up to it.
    // The owner's cut is on a skirt 45 cm long with a straight hem.
    Document doc = session::samples()[10].build();
    for (const Param parameter : doc.parameters()) {
        if (doc.get(parameter).name == "skirt_length") {
            doc.set(parameter, 45_cm);
        }
        if (doc.get(parameter).name == "hem_slant") {
            doc.set(parameter, 0_cm);
        }
    }
    const std::vector<PanelId> panels = doc.panels();
    for (const bool front : {true, false}) {
        const PanelId panel = panels[front ? 1 : 2];
        const OpRef<Rect> rect(doc.operations(panel)[0]);
        const OpRef<LineBetween> line = doc.add(panel, front ? LineBetween{.from = rect.bottomRight(),
                                                                           .fromOffset = {0_cm, 5_cm},
                                                                           .to = rect.topLeft(),
                                                                           .toOffset = {0_cm, -25_cm},
                                                                           .bulge = 8.3_cm}
                                                             : LineBetween{.from = rect.bottomLeft(),
                                                                           .fromOffset = {0_cm, 5_cm},
                                                                           .to = rect.topRight(),
                                                                           .toOffset = {0_cm, -25_cm},
                                                                           .bulge = -8.3_cm});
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
    Simulator cloth(mesh, arranged(doc, mesh));
    run(cloth, project::avatar(), 11.0);
    // Its pleats twitch now and then: the fastest it moves is looked for through a whole second, not at one moment.
    double fastest = 0.0;
    for (int step = 0; step < 60; ++step) {
        cloth.step(project::avatar());
        fastest = std::max(fastest, cloth.fastest());
    }
    const double stretch = worstStretch(mesh, cloth.positions());
    std::printf("      cut pleated skirt: stretch %.1f%%, fastest in its twelfth second %.2f cm/s\n", 100 * stretch, fastest);
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(stretch < 0.3, "nowhere stretched more than the uncut skirt is");
    EXPECT(fastest < 8.0, "in its twelfth second it moves no faster than a twitch of its pleats");
}

// #307
TEST_CASE("the pleated skirt sample in a wool 5 mm thick sews shut on the avatar and settles, with nothing in the body",
          "[slow]") {
    Document doc = session::samples()[10].build();
    doc.set(FabricId{}, Fabric{.thickness = 0.5, .stiffnessWarp = 125.0, .stiffnessWeft = 125.0});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh mesh = meshOf(doc, shapes);
    Simulator cloth(mesh, arranged(doc, mesh));
    const Body& body = project::avatar();
    run(cloth, body, 6.0);
    double widest = 0.0;
    double deepest = 1e9;
    double hem = 1e9;
    for (const Stitch& stitch : mesh.stitches) {
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]) -
                                 std::abs(stitch.under));
    }
    for (std::size_t panel = 0; panel < cloth.positions().size(); ++panel) {
        for (const Vec3& p : cloth.positions()[panel]) {
            deepest = std::min(deepest, distanceTo(body, p));
            if (panel > 0) {
                hem = std::min(hem, p.y);
            }
        }
    }
    std::printf(
        "      pleated skirt sample in 5 mm wool: widest stitch %.2f cm, nearest to the body %.2f cm, hem at y %.1f, fastest %.2f cm/s\n",
        widest, deepest, hem, cloth.fastest());
    EXPECT((cloth.sound() && !cloth.sewing()), "the sewing is over");
    EXPECT(widest < 1.0, "every stitch closes");
    EXPECT(deepest > 0.0, "nothing is inside the body");
    EXPECT(hem > 45.0, "it hangs from the waist");
    EXPECT(cloth.fastest() < 5.0, "and the cloth comes to rest");
}

// The cloth is carried over to the pattern with the cut off by matching spots of the flat panels: the front
// keeps its place in space, and the part it gets back takes the cloth of the red piece that hung there.
TEST_CASE(
    "the pleated skirt sample draped on the avatar keeps its drape when its last cut is switched off and on again: no cloth that shows jumps, and it hangs as before",
    "[slow]") {
    const Document doc = session::samples()[10].build();
    const PanelId front = doc.panels()[1];
    const OpId lastCut = doc.operations(front).back();
    REQUIRE(std::holds_alternative<Cut>(doc.get(lastCut)));
    const PanelId red = doc.panels().back();
    session::Session session(doc, session::Threading::OneStepPerAdvance);
    onTheAvatar(session);
    session.play();
    frames(session, 2);
    for (int frame = 0; frame < 1200 && session.cloth().state->sewing; ++frame) {
        session.update();
    }
    REQUIRE(!session.cloth().state->sewing);
    frames(session, 120);
    // Where each spot of a flat panel is in space.
    const auto shownOf = [&](PanelId panel) {
        const sim::ClothMesh& mesh = *session.cloth().state->mesh;
        std::vector<std::pair<Vec2, Vec3>> spots;
        const sim::PanelMesh* flat = mesh.find(panel);
        if (!flat) {
            return spots;
        }
        const auto& at = session.cloth().state->positions[static_cast<std::size_t>(flat - mesh.panels.data())];
        for (std::size_t i = 0; i < flat->points.size(); ++i) {
            spots.emplace_back(flat->points[i], at[i]);
        }
        return spots;
    };
    const auto bothPieces = [&] {
        std::vector<std::pair<Vec2, Vec3>> spots = shownOf(front);
        for (const auto& spot : shownOf(red)) {
            spots.push_back(spot);
        }
        return spots;
    };
    // How far the cloth went at the spots it shows before and after.
    const auto furthest = [](const std::vector<std::pair<Vec2, Vec3>>& before, const std::vector<std::pair<Vec2, Vec3>>& now) {
        double most = 0.0;
        for (const auto& [flat, here] : now) {
            for (const auto& [flatBefore, there] : before) {
                if (length(flat - flatBefore) < 1e-6) {
                    most = std::max(most, length(here - there));
                }
            }
        }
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
    std::printf(
        "      in the frame after the switch, the cloth that shows went at most %.2f cm with the cut off, %.2f cm with it on again; hanging, it is %.2f cm from where it hung before\n",
        off, on, again);
    // In a frame the cloth moves a few millimetres while its pleats still swing; a seam that lets go moves it a little, and
    // so does the band's seam, sewn through the pleat that is whole again.
    EXPECT(off < 4.5, "with the cut off, the front's cloth, with the part it gets back, stays where the front and the red piece hung");
    EXPECT(on < 3.0, "with it on again, the red piece's cloth is where the front's was");
    EXPECT(again < 5.0, "and the skirt hangs as it did before the cut was switched off: no fold turned over");
}

// ---- Every operation on a garment that hangs ----
// The cloth stays where it hangs, or goes as far as the operation asks, and does not go through itself (#596).
// The garment is a front mirrored from its half and a back, sewn at their sides and gathered to a band, over a cone.
//
// A new operation gets a line in `operations`, with how far it may move the cloth.

namespace {

// What a skirt is cut to.
struct Shaping {
    double length = 30.0;              // cm
    double fullness = 1.2;             // the skirt's width at its top, of the band's length
    double above = 6.0, below = 14.7;  // the cone's radius at its top and at its foot, in cm
};

struct Skirt {
    Shaping shaping;
    Document doc;
    Param waist = doc.add(Parameter{.name = "waist", .value = 48_cm});
    Param length = doc.add(Parameter{.name = "length", .value = Expr(shaping.length)});
    PanelId front = doc.add(Panel{.name = "front"}), back = doc.add(Panel{.name = "back"}), band = doc.add(Panel{.name = "band"});
    OpRef<Rect> half = doc.add(front, Rect{.width = waist * (0.25 * shaping.fullness), .height = length});
    OpRef<Mirror> mirror = doc.add(front, Mirror{.across = half.right()});
    OpRef<Rect> whole = doc.add(back, Rect{.width = waist * (0.5 * shaping.fullness), .height = length});
    OpRef<Rect> round = doc.add(band, Rect{.width = waist, .height = 4_cm});
    SeamId side = doc.add(Seam::between({front, half.left()}, {back, whole.right()}));

    explicit Skirt(Shaping to = {}) : shaping(to) {
        doc.add(Seam::between({front, mirror.image(half.left())}, {back, whole.left()}));
        doc.add(Seam::between({band, round.left()}, {band, round.right()}));
        doc.add(Seam{.a = {SeamStretch::whole({front, mirror.image(half.top())}), SeamStretch::whole({front, half.top()}),
                           SeamStretch::whole({back, whole.top()})},
                     .b = {SeamStretch::whole({band, round.bottom()}, false)}});
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 52, 11.5}, .wrap = 175});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 52, -11.5}, .turn = 180, .wrap = 175});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 69.5, 8.7}, .wrap = 358});
        doc.setAvatar(std::make_shared<const Avatar>(
            Avatar{.name = "cone", .surface = tests::limb({0, 79, 0}, {0, 27, 0}, shaping.above, shaping.below, 48)}));
        layOutOnTheTable(doc);
    }
};

struct Shape {
    std::shared_ptr<const sim::ClothMesh> mesh;
    sim::Placement at;
};
Shape shapeOf(const Session& session) { return {session.cloth().state->mesh, session.cloth().state->positions}; }

// The garment as it hangs, and a session with it.
struct Hanging {
    Skirt skirt;
    Session session{{}, Threading::OneStepPerAdvance};
    Shape draped;

    void play(double seconds) {
        session.play();
        for (int i = 0; i < static_cast<int>(seconds * 60.0); ++i) {
            session.update();
        }
        session.pause();
        session.update();
    }

    Hanging() {
        // Draped once for all operations, and opened again as it hung for each.
        static const SceneState hung = Hanging(Shaping{}).session.state();
        open(hung);
    }
    Hanging(Shaping shaping,
            double seconds)
        : skirt(shaping) {
        open({});
        play(seconds);
        draped = shapeOf(session);
    }
    explicit Hanging(const SavedScene& saved) {
        skirt.doc = saved.document;
        open(saved.state);
    }
    explicit Hanging(Shaping shaping) : Hanging(shaping, 6.0) { REQUIRE(sim::testing::crossings(*draped.mesh, draped.at) == 0); }

private:
    void open(const SceneState& state) {
        REQUIRE(session.open(skirt.doc, state));
        for (int i = 0; i < 1000 && !session.bodyReady(); ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(session.bodyReady());
        session.update();
        draped = shapeOf(session);
    }
};

// How far any spot of the cloth has gone, in cm: a spot is the same as before when it is as far from the panel's
// anchor, or else at the same place of the pattern.
double furthest(const Shape& was,
                const Shape& is) {
    const auto by = [&](bool fromAnchor) {
        double most = 0.0;
        for (std::size_t p = 0; p < was.mesh->panels.size(); ++p) {
            const sim::PanelMesh& before = was.mesh->panels[p];
            for (std::size_t q = 0; q < is.mesh->panels.size(); ++q) {
                const sim::PanelMesh& after = is.mesh->panels[q];
                if (after.panel != before.panel || after.triangles.empty()) {
                    continue;
                }
                const sim::Locator in(after);
                for (std::size_t i = 0; i < before.points.size(); ++i) {
                    const sim::Locator::Found found = in.find(before.points[i] + (fromAnchor ? after.anchor - before.anchor : Vec2{}));
                    if (found.inside) {
                        most = std::max(most, length(found.blend(is.at[q].data()) - was.at[p][i]));
                    }
                }
            }
        }
        return most;
    };
    return std::min(by(true), by(false));
}

// Runs a command that must succeed, and gives what it made.
template <class Command>
auto done(Session& session,
          const Command& command) {
    auto made = session.run(command);
    INFO((made ? std::string() : made.error()));
    REQUIRE(made.has_value());
    return *made;
}
void setNumber(Session& session,
               OpId operation,
               std::string_view label,
               double value) {
    for (const Field& field : fields(session.document().get(operation))) {
        if (field.label == label) {
            done(session, SetField{.field = OperationField{operation, field.id}, .value = Expr(value)});
            return;
        }
    }
    FAIL("no such field: " << label);
}
LineRef lineLow(Hanging& in) {
    return done(
               in.session,
               AddLine{.panel = in.skirt.back, .from = EdgePoint{in.skirt.whole.left(), 0.8}, .to = EdgePoint{in.skirt.whole.right(), 0.2}})
        .line.line();
}
void creaseLow(Hanging& in,
               double degrees) {
    setNumber(in.session, done(in.session, FoldLine{in.skirt.back, lineLow(in)}).crease, "Angle", degrees);
}

void splitAndSewn(Hanging& in) {
    const PanelId part = done(in.session, SplitPanel{in.skirt.back, lineLow(in)}).part;
    for (const Edge& edge : in.session.editor().shapes()[in.skirt.back].edges) {
        if (in.session.document().contains(edge.name.op) && std::holds_alternative<Cut>(in.session.document().get(edge.name.op))) {
            done(in.session, AddSeam{Seam::between({in.skirt.back, edge.name}, {part, edge.name})});
            return;
        }
    }
    FAIL("the split made no edge");
}

constexpr double anywhere = std::numeric_limits<double>::infinity();
constexpr std::size_t anyNumber = std::numeric_limits<std::size_t>::max();

struct Operation {
    const char* name;
    std::function<void(Hanging&)> on;
    double atOnce = 0.0, later = 0.0;  // cm any spot of the cloth may go, at once and in 2 seconds
    std::size_t crossings = 5;         // places where cloth may go through cloth after those 2 seconds: a few come and go
    std::size_t crossingsAtOnce = 5;
};

// The limits are about twice the most the operation does to skirts of eight lengths from 28 to 31.5 cm; a garment opened from its file and played moves by up to 2.4 cm even
// with nothing done to it. How many places go through cloth after pleats is asked below, of many skirts.
const std::vector<Operation>& operations() {
    static const std::vector<Operation> all{
        {"nothing", [](Hanging&) {}, 0.01, 5},
        {"a number typed again", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.waist, .value = 48_cm}); }, 0.01, 5},
        {"a line inside a panel",
         [](Hanging& in) { done(in.session, AddLine{.panel = in.skirt.back, .from = Vec2{8, 12}, .to = Vec2{20, 12}}); }, 0.01, 5},
        {"a line from side to side", [](Hanging& in) { lineLow(in); }, 0.8, 5},
        {"a line on a mirrored half",
         [](Hanging& in) {
             done(in.session, AddLine{.panel = in.skirt.front,
                                      .from = EdgePoint{in.skirt.half.left(), 0.7},
                                      .to = EdgePoint{in.skirt.half.right(), 0.3}});
         },
         0.8, 9},
        {"a crease of 0 degrees", [](Hanging& in) { creaseLow(in, 0.0); }, 0.8, 5},
        {"a crease of 10 degrees", [](Hanging& in) { creaseLow(in, 10.0); }, 0.8, 5},
        {"a crease of -90 degrees", [](Hanging& in) { creaseLow(in, -90.0); }, 0.8, 6},
        {"a point on the hem", [](Hanging& in) { done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.bottom(), 0.37}}); }, 0.8, 5},
        {"a point on a sewn side", [](Hanging& in) { done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.left(), 0.37}}); }, 0.8, 5},
        {"a point on a mirrored sewn side", [](Hanging& in) { done(in.session, AddCorner{in.skirt.front, {in.skirt.half.left(), 0.37}}); },
         0.8, 5},
        {"a point of the hem pulled by 1 cm",
         [](Hanging& in) {
             const CornerRef corner = done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.bottom(), 0.37}}).corner;
             done(in.session, MoveCorners{.corners = {{in.skirt.back, corner}}, .by = {0, -1}});
         },
         0.8, 5},
        {"a dart at the gathered edge",
         [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.top(), 0.3}}); }, 1.5, 8},
        {"a dart at the hem", [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.bottom(), 0.3}}); },
         0.8, 5},
        {"a dart inside",
         [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.bottom(), 0.3}, .fromEdge = 13}); }, 0.8,
         8},
        {"a curved hem", [](Hanging& in) { done(in.session, CurveEdge{in.skirt.back, in.skirt.whole.bottom()}); }, 0.01, 5},
        {"a curved sewn side", [](Hanging& in) { done(in.session, CurveEdge{in.skirt.back, in.skirt.whole.left()}); }, 0.01, 7},
        {"an arc for a hem",
         [](Hanging& in) { done(in.session, ArcEdge{.panel = in.skirt.back, .edge = in.skirt.whole.bottom(), .through = {}}); }, 0.8, 7},
        {"a hem 5 % longer",
         [](Hanging& in) {
             setNumber(in.session, done(in.session, GiveEdgeLength{in.skirt.back, in.skirt.whole.bottom()}).layer, "Length", 28.8 * 1.05);
         },
         2.5, 5},
        {"a panel 5 % wider",
         [](Hanging& in) { setNumber(in.session, done(in.session, AddLayer{in.skirt.back, Offer::Scale}).operation, "Scale x", 1.05); },
         2.5, 7},
        {"a garment 5 % wider", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.waist, .value = 50.4_cm}); }, 3, 7},
        {"a garment 5 % longer", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.length, .value = 31.5_cm}); }, 1, 10},
        {"a cut", [](Hanging& in) { done(in.session, CutPanel{in.skirt.back, lineLow(in), Cut::Side::Left}); }, 1.2, 11, 5, 30},
        {"a panel split and sewn again", [](Hanging& in) { splitAndSewn(in); }, 0.8, 6},
        {"a mirror that is taken away", [](Hanging& in) { done(in.session, SwitchLayer{in.skirt.mirror, false}); }, 1.2, anywhere,
         anyNumber},
        {"a mirror off and on",
         [](Hanging& in) {
             done(in.session, SwitchLayer{in.skirt.mirror, false});
             in.session.update();
             done(in.session, SwitchLayer{in.skirt.mirror, true});
         },
         50, 9, 5, 15},
        {"finer particles", [](Hanging& in) { done(in.session, SetParticleDistance{{in.skirt.back}, Expr(1.5)}); }, 1.3, 6},
        {"a seam off and on",
         [](Hanging& in) {
             done(in.session, SwitchSeam{in.skirt.side, false});
             in.session.update();
             done(in.session, SwitchSeam{in.skirt.side, true});
         },
         0.01, 5},
        {"a fold at a seam", [](Hanging& in) { done(in.session, FoldSeam{.seam = in.skirt.side, .degrees = 30}); }, 0.01, 7},
        {"the grain turned", [](Hanging& in) { done(in.session, SetGrain{{in.skirt.back}, 45}); }, 0.01, 7},
        {"a panel moved on the table", [](Hanging& in) { done(in.session, MovePanels{.panels = {in.skirt.back}, .by = {30, 0}}); }, 0.01,
         5},
        {"a line taken back",
         [](Hanging& in) {
             lineLow(in);
             in.session.update();
             in.session.undo();
         },
         0.01, 5},
        {"pleats at the gathered edge", [](Hanging& in) { done(in.session, AddPleats{in.skirt.back, in.skirt.whole.top()}); }, 17, 17,
         anyNumber, 80},
        {"pleats at the hem", [](Hanging& in) { done(in.session, AddPleats{in.skirt.back, in.skirt.whole.bottom()}); }, 17, 19, anyNumber,
         130},
    };
    return all;
}

}  // namespace

TEST_CASE(
    "an operation on the pattern of a garment that hangs leaves the cloth where it hangs, or takes it as far as it asks, and it goes on hanging",
    "[slow]") {
    for (const Operation& operation : operations()) {
        INFO(operation.name);
        Hanging in;
        operation.on(in);
        in.session.update();
        const auto look = [&](const char* when, double furthestAllowed, std::size_t crossingsAllowed) {
            const Shape now = shapeOf(in.session);
            const double moved = furthest(in.draped, now);
            const std::size_t through = sim::testing::crossings(*now.mesh, now.at);
            std::printf("      %-34s moves the cloth %5.2f cm %s, %zu places through cloth\n", operation.name, moved, when, through);
            CHECK(moved <= furthestAllowed);
            CHECK(through <= crossingsAllowed);
        };
        look("at once", operation.atOnce, operation.crossingsAtOnce);
        in.play(2.0);
        look("in 2 s", operation.later, operation.crossings);
    }
}

// The cloth that is not closed, opened or undone is what it is compared with. The mean of those that hang still, tight
// ones (they slip without their speed, and when near cloth is searched for anew) and loose ones that go through themselves (they jump when that is pushed out at
// full strength again).
TEST_CASE("a garment that hangs still does so when its project is opened again, and when it comes back by redo",
          "[slow]") {
    double opened = 0.0;
    double redone = 0.0;
    int still = 0;
    for (const double fullness : {1.0, 1.2, 2.2}) {
        for (const double length : {24.0, 30.0, 36.0}) {
            Hanging in(Shaping{.length = length, .fullness = fullness}, 6.0);
            const std::variant<SavedScene, FileError> file = fromText(toText(in.skirt.doc, in.session.state()));
            REQUIRE(std::holds_alternative<SavedScene>(file));
            Hanging again(std::get<SavedScene>(file));
            Hanging back(Shaping{.length = length, .fullness = fullness}, 6.0);
            REQUIRE((back.session.undo() && back.session.redo()));
            back.session.update();
            for (Hanging* each : {&in, &again, &back}) {
                each->play(2.0);
            }
            const double itself = furthest(in.draped, shapeOf(in.session));
            const double whenOpened = furthest(in.draped, shapeOf(again.session));
            const double whenRedone = furthest(in.draped, shapeOf(back.session));
            std::printf("      %.0f cm long, fullness %.1f: %.3f cm by itself, %.3f cm opened, %.3f cm after undo and redo\n", length,
                        fullness, itself, whenOpened, whenRedone);
            if (itself > 0.05) {
                continue;
            }
            ++still;
            opened += whenOpened, redone += whenRedone;
        }
    }
    REQUIRE(still >= 4);
    std::printf("      %d skirts that hang still move by %.3f cm when opened, %.3f cm after undo and redo, by the mean\n", still,
                opened / still, redone / still);
    CHECK(opened / still < 0.1);
    CHECK(redone / still < 0.1);
}

// The layers of new pleats go through each other here and there as they come to rest, at none to 84 places in one skirt
// and another that differ by half a centimetre: one skirt says nothing, so it is the mean of twelve that is asked.
// They are not gathered: a gathered skirt that is pleated too crumples, also when it is draped anew.
// They hang on a slim cone: as tight as they are, they slid up the wide one and off its top, and the waistband fell in.
TEST_CASE("pleats folded into skirts that hang go through themselves at far fewer places than when their layers start in one",
          "[slow]") {
    std::size_t through = 0;
    std::size_t skirts = 0;
    for (const double length : {27.0, 28.5, 29.5, 30.5, 31.5, 33.0}) {
        for (const bool atTheHem : {false, true}) {
            Hanging in(Shaping{.length = length, .fullness = 1.0, .above = 7.0, .below = 8.5});
            done(in.session, AddPleats{in.skirt.back, atTheHem ? in.skirt.whole.bottom() : in.skirt.whole.top()});
            in.play(2.0);
            const Shape after = shapeOf(in.session);
            through += sim::testing::crossings(*after.mesh, after.at);
            ++skirts;
        }
    }
    const double mean = static_cast<double>(through) / static_cast<double>(skirts);
    std::printf("      pleats folded into %zu skirts: %.0f places through cloth in each, by the mean\n", skirts, mean);
    CHECK(mean < 80.0);
}

TEST_CASE("a sheet that lies over a ball, sewn to nothing, keeps its place when it is cut and when its side is pulled") {
    Document doc;
    const PanelId sheet = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(sheet, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 62, 0}, .tilt = 90});
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "ball", .surface = tests::limb({0, 50, 0}, {0, 50, 0}, 10, 10, 32)}));
    layOutOnTheTable(doc);
    Session session({}, Threading::OneStepPerAdvance);
    REQUIRE(session.open(doc));
    for (int i = 0; i < 1000 && !session.bodyReady(); ++i) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    session.play();
    for (int i = 0; i < 60; ++i) {
        session.update();
    }
    session.pause();
    session.update();
    const Shape hung = shapeOf(session);
    const auto moves = [&](const char* what) {
        session.update();
        const double moved = furthest(hung, shapeOf(session));
        std::printf("      %-34s moves the cloth %5.2f cm at once\n", what, moved);
        session.undo();
        session.update();
        return moved;
    };
    done(session, ArcEdge{.panel = sheet, .edge = rect.right(), .through = {}});
    EXPECT((moves("an arc for a free side") < 1.0), "an arc takes only the cloth beside the side");
    done(session, MoveCorners{.corners = {{sheet, rect.topRight()}}, .by = {4, 0}});
    EXPECT((moves("a corner pulled by 4 cm") < 4.5), "a corner takes only the cloth beside it");
    const LineRef line =
        done(session, AddLine{.panel = sheet, .from = EdgePoint{rect.bottom(), 0.7}, .to = EdgePoint{rect.top(), 0.3}}).line.line();
    done(session, CutPanel{sheet, line, Cut::Side::Left});
    EXPECT((moves("a cut from top to hem") < 1.0), "what is left of it lies where it lay");
}

// ---- The scenes ----
// That they open and run, not that the cloth is right.

namespace {

std::vector<std::filesystem::path> scenes() {
    std::vector<std::filesystem::path> found;
    for (const auto& entry : std::filesystem::directory_iterator(filePath(TWINTAILOR_SCENES_DIR))) {
        if (entry.path().extension() == ".twintail") {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
}

// The furthest any of the cloth is from where it was, in cm; infinite once a place is no number.
double furthestMoved(const sim::Placement& from,
                     const sim::Placement& to) {
    double furthest = 0.0;
    for (std::size_t panel = 0; panel < from.size(); ++panel) {
        for (std::size_t point = 0; point < from[panel].size(); ++point) {
            const double moved = length(to[panel][point] - from[panel][point]);
            if (!std::isfinite(moved)) {
                return std::numeric_limits<double>::infinity();
            }
            furthest = std::max(furthest, moved);
        }
    }
    return furthest;
}

}  // namespace

TEST_CASE("every scene kept beside this test opens and plays") {
    const std::vector<std::filesystem::path> files = scenes();
    REQUIRE(!files.empty());
    for (const std::filesystem::path& file : files) {
        const std::u8string name = file.filename().u8string();
        DYNAMIC_SECTION(std::string(name.begin(), name.end())) {
            const std::u8string path = file.generic_u8string();
            std::variant<SavedScene, FileError> read = open({path.begin(), path.end()});
            if (const FileError* error = std::get_if<FileError>(&read)) {
                FAIL("line " << error->line << ": " << error->message);
            }
            auto& scene = std::get<SavedScene>(read);
            EXPECT(!scene.document.avatar(), "a scene is cloth alone: the avatar is the user's, and makes the file large");
            EXPECT(evaluate(scene.document).ok(), "its pattern has no errors");
            const bool draped = scene.state.drape.has_value();

            session::Session session({}, session::Threading::OneStepPerAdvance);
            REQUIRE(session.open(std::move(scene.document), std::move(scene.state)));
            session.update();
            EXPECT(session.clothShown() == draped, "cloth that was saved hangs again");
            REQUIRE(session.mesh());
            REQUIRE(!session.mesh()->panels.empty());
            for (const sim::PanelMesh& panel : session.mesh()->panels) {
                EXPECT(panel.problem.empty(), panel.problem);
            }

            const sim::Placement start = session.shownPositions();
            const double before = session.cloth().state->time;
            session.play();
            for (int step = 0; step < 60; ++step) {
                const auto problem = session.update();
                EXPECT(!problem, problem.value_or(""));
            }
            REQUIRE(session.clothShown());  // cloth that breaks down is dropped
            EXPECT(session.cloth().state->time > before, "it was simulated");
            const sim::Placement& end = session.shownPositions();
            REQUIRE(end.size() == start.size());
            // Cloth that only falls for a second falls 490 cm.
            EXPECT(furthestMoved(start, end) < 500.0, "no cloth is thrown away");
        }
    }
}
