// Every operation on the pattern, done to a garment that already hangs: the cloth stays where it hangs, or goes as
// far as the operation asks, and does not go through itself. A garment is made step by step on what is draped
// (#596). The garment is a plain one, made in memory: a front that is mirrored from its half and a back, sewn at
// their sides and gathered to a band, over a cone.
//
// A new operation gets a line in `operations`, with how far it may move the cloth.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Locator.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/Simulation.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

struct Skirt {
    Document doc;
    Param waist = doc.add(Parameter{.name = "waist", .value = 48_cm});
    Param length = doc.add(Parameter{.name = "length", .value = 30_cm});
    PanelId front = doc.add(Panel{.name = "front"}), back = doc.add(Panel{.name = "back"}), band = doc.add(Panel{.name = "band"});
    OpRef<Rect> half = doc.add(front, Rect{.width = waist * 0.3, .height = length});
    OpRef<Mirror> mirror = doc.add(front, Mirror{.across = half.right()});
    OpRef<Rect> whole = doc.add(back, Rect{.width = waist * 0.6, .height = length});
    OpRef<Rect> round = doc.add(band, Rect{.width = waist, .height = 4_cm});
    SeamId side = doc.add(Seam::between({front, half.left()}, {back, whole.right()}));

    Skirt() {
        doc.add(Seam::between({front, mirror.image(half.left())}, {back, whole.left()}));
        doc.add(Seam::between({band, round.left()}, {band, round.right()}));
        doc.add(Seam{.a = {SeamStretch::whole({front, mirror.image(half.top())}), SeamStretch::whole({front, half.top()}), SeamStretch::whole({back, whole.top()})},
                     .b = {SeamStretch::whole({band, round.bottom()}, false)}});
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 52, 11.5}, .wrap = 175});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 52, -11.5}, .turn = 180, .wrap = 175});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 69.5, 8.7}, .wrap = 358});
        doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "cone", .surface = tests::limb({0, 79, 0}, {0, 27, 0}, 6, 14.7, 48)}));
        layOutOnTheTable(doc);
    }
};

struct Shape {
    std::shared_ptr<const sim::ClothMesh> mesh;
    sim::Placement at;
};
Shape shapeOf(const Session& session) { return {session.cloth().mesh, session.cloth().positions}; }

// The garment as it hangs, and a session with it.
struct Hanging {
    Skirt skirt;
    Session session{{}, Threading::OneStepPerAdvance};
    Shape draped;

    void play(double seconds) {
        session.simulate(true);
        for (int i = 0; i < static_cast<int>(seconds * 60.0); ++i) session.update();
        session.simulate(false);
        session.update();
    }

    Hanging() {
        // Draped once for all operations, and opened again as it hung for each.
        static const SceneState hung = [] {
            Hanging first{SceneState{}};
            first.play(10.0);
            return first.session.state();
        }();
        open(hung);
        draped = shapeOf(session);
        REQUIRE(sim::testing::crossings(*draped.mesh, draped.at) == 0);
    }

private:
    explicit Hanging(const SceneState& state) { open(state); }
    void open(const SceneState& state) {
        REQUIRE(session.open(skirt.doc, state));
        for (int i = 0; i < 1000 && !session.bodyReady(); ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(session.bodyReady());
        session.update();
    }
};

// How far any spot of the cloth has gone, in cm: a spot is the same as before when it is as far from the panel's
// anchor, or else at the same place of the pattern.
double furthest(const Shape& was, const Shape& is) {
    const auto by = [&](bool fromAnchor) {
        double most = 0.0;
        for (std::size_t p = 0; p < was.mesh->panels.size(); ++p) {
            const sim::PanelMesh& before = was.mesh->panels[p];
            for (std::size_t q = 0; q < is.mesh->panels.size(); ++q) {
                const sim::PanelMesh& after = is.mesh->panels[q];
                if (after.panel != before.panel || after.triangles.empty()) continue;
                const sim::Locator in(after);
                for (std::size_t i = 0; i < before.points.size(); ++i) {
                    const sim::Locator::Found found = in.find(before.points[i] + (fromAnchor ? after.anchor - before.anchor : Vec2{}));
                    if (found.inside) most = std::max(most, length(found.blend(is.at[q].data()) - was.at[p][i]));
                }
            }
        }
        return most;
    };
    return std::min(by(true), by(false));
}

// Runs a command that must succeed, and gives what it made.
template <class Command> auto done(Session& session, const Command& command) {
    auto made = session.run(command);
    INFO((made ? std::string() : made.error()));
    REQUIRE(made.has_value());
    return *made;
}
void setNumber(Session& session, OpId operation, std::string_view label, double value) {
    for (const Field& field : fields(session.document().get(operation)))
        if (field.label == label) {
            done(session, SetField{.field = OperationField{operation, field.id}, .value = Expr(value)});
            return;
        }
    FAIL("no such field: " << label);
}
LineRef lineLow(Hanging& in) {
    return done(in.session, AddLine{.panel = in.skirt.back, .from = EdgePoint{in.skirt.whole.left(), 0.8}, .to = EdgePoint{in.skirt.whole.right(), 0.2}}).line.line();
}
void creaseLow(Hanging& in, double degrees) { setNumber(in.session, done(in.session, FoldLine{in.skirt.back, lineLow(in)}).crease, "Angle", degrees); }

void splitAndSewn(Hanging& in) {
    const PanelId part = done(in.session, SplitPanel{in.skirt.back, lineLow(in)}).part;
    for (const Edge& edge : in.session.editor().shapes()[in.skirt.back].edges)
        if (in.session.document().contains(edge.name.op) && std::holds_alternative<Cut>(in.session.document().get(edge.name.op))) {
            done(in.session, AddSeam{Seam::between({in.skirt.back, edge.name}, {part, edge.name})});
            return;
        }
    FAIL("the split made no edge");
}

constexpr double anywhere = std::numeric_limits<double>::infinity();
constexpr std::size_t anyNumber = std::numeric_limits<std::size_t>::max();

struct Operation {
    const char* name;
    std::function<void(Hanging&)> on;
    double atOnce = 0.0, later = 0.0;     // cm any spot of the cloth may go, at once and in 2 seconds
    std::size_t crossings = 5;            // places where cloth may go through cloth after those 2 seconds: a few come and go
    std::size_t crossingsAtOnce = 0;
};

// The limits are about twice what the operation does; a garment opened from its file and played moves by 1.3 cm even
// with nothing done to it.
const std::vector<Operation>& operations() {
    static const std::vector<Operation> all{
        {"nothing", [](Hanging&) {}, 0.01, 2},
        {"a number typed again", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.waist, .value = 48_cm}); }, 0.01, 2},
        {"a line inside a panel", [](Hanging& in) { done(in.session, AddLine{.panel = in.skirt.back, .from = Vec2{8, 12}, .to = Vec2{20, 12}}); }, 0.01, 2},
        {"a line from side to side", [](Hanging& in) { lineLow(in); }, 0.5, 2},
        {"a line on a mirrored half", [](Hanging& in) { done(in.session, AddLine{.panel = in.skirt.front, .from = EdgePoint{in.skirt.half.left(), 0.7}, .to = EdgePoint{in.skirt.half.right(), 0.3}}); }, 0.5, 4},
        {"a crease of 0 degrees", [](Hanging& in) { creaseLow(in, 0.0); }, 0.5, 2},
        {"a crease of 10 degrees", [](Hanging& in) { creaseLow(in, 10.0); }, 0.5, 2},
        {"a crease of -90 degrees", [](Hanging& in) { creaseLow(in, -90.0); }, 0.5, 4},
        {"a point on the hem", [](Hanging& in) { done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.bottom(), 0.37}}); }, 0.5, 2},
        {"a point on a sewn side", [](Hanging& in) { done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.left(), 0.37}}); }, 0.5, 3},
        {"a point on a mirrored sewn side", [](Hanging& in) { done(in.session, AddCorner{in.skirt.front, {in.skirt.half.left(), 0.37}}); }, 0.5, 3},
        {"a point of the hem pulled by 1 cm", [](Hanging& in) { const CornerRef corner = done(in.session, AddCorner{in.skirt.back, {in.skirt.whole.bottom(), 0.37}}).corner; done(in.session, MoveCorners{.corners = {{in.skirt.back, corner}}, .by = {0, -1}}); }, 0.5, 2},
        {"a dart at the gathered edge", [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.top(), 0.3}}); }, 1.5, 5},
        {"a dart at the hem", [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.bottom(), 0.3}}); }, 0.5, 3},
        {"a dart inside", [](Hanging& in) { done(in.session, AddDart{.panel = in.skirt.back, .at = {in.skirt.whole.bottom(), 0.3}, .fromEdge = 13}); }, 0.5, 4},
        {"a curved hem", [](Hanging& in) { done(in.session, CurveEdge{in.skirt.back, in.skirt.whole.bottom()}); }, 0.01, 2},
        {"a curved sewn side", [](Hanging& in) { done(in.session, CurveEdge{in.skirt.back, in.skirt.whole.left()}); }, 0.01, 2},
        {"an arc for a hem", [](Hanging& in) { done(in.session, ArcEdge{.panel = in.skirt.back, .edge = in.skirt.whole.bottom(), .through = {}}); }, 0.7, 5},
        {"a hem 5 % longer", [](Hanging& in) { setNumber(in.session, done(in.session, GiveEdgeLength{in.skirt.back, in.skirt.whole.bottom()}).layer, "Length", 28.8 * 1.05); }, 1.5, 3},
        {"a panel 5 % wider", [](Hanging& in) { setNumber(in.session, done(in.session, AddLayer{in.skirt.back, Offer::Scale}).operation, "Scale x", 1.05); }, 1.5, 4},
        {"a garment 5 % wider", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.waist, .value = 50.4_cm}); }, 2, 5},
        {"a garment 5 % longer", [](Hanging& in) { done(in.session, SetField{.field = in.skirt.length, .value = 31.5_cm}); }, 0.7, 4},
        {"a cut", [](Hanging& in) { done(in.session, CutPanel{in.skirt.back, lineLow(in), Cut::Side::Left}); }, 0.7, 8, 5, 10},
        {"a panel split and sewn again", [](Hanging& in) { splitAndSewn(in); }, 0.7, 3},
        {"a mirror that is taken away", [](Hanging& in) { done(in.session, SwitchLayer{in.skirt.mirror, false}); }, 0.7, anywhere, anyNumber},
        {"a mirror off and on", [](Hanging& in) { done(in.session, SwitchLayer{in.skirt.mirror, false}); in.session.update(); done(in.session, SwitchLayer{in.skirt.mirror, true}); }, 30, 6},
        {"finer particles", [](Hanging& in) { done(in.session, SetParticleDistance{{in.skirt.back}, Expr(1.5)}); }, 1, 4},
        {"a seam off and on", [](Hanging& in) { done(in.session, SwitchSeam{in.skirt.side, false}); in.session.update(); done(in.session, SwitchSeam{in.skirt.side, true}); }, 0.01, 2},
        {"a fold at a seam", [](Hanging& in) { done(in.session, FoldSeam{.seam = in.skirt.side, .degrees = 30}); }, 0.01, 4},
        {"the grain turned", [](Hanging& in) { done(in.session, SetGrain{{in.skirt.back}, 45}); }, 0.01, 3},
        {"a panel moved on the table", [](Hanging& in) { done(in.session, MovePanels{.panels = {in.skirt.back}, .by = {30, 0}}); }, 0.01, 2},
        {"a line taken back", [](Hanging& in) { lineLow(in); in.session.update(); in.session.undo(); }, 0.01, 2},
        {"pleats at the gathered edge", [](Hanging& in) { done(in.session, AddPleats{in.skirt.back, in.skirt.whole.top()}); }, 10, 12, 230, 70},
        {"pleats at the hem", [](Hanging& in) { done(in.session, AddPleats{in.skirt.back, in.skirt.whole.bottom()}); }, 10, 13, 250, 100},
    };
    return all;
}

} // namespace

TEST_CASE("an operation on the pattern of a garment that hangs leaves the cloth where it hangs, or takes it as far as it asks")
{
    for (const Operation& operation : operations()) {
        INFO(operation.name);
        Hanging in;
        operation.on(in);
        in.session.update();
        const Shape once = shapeOf(in.session);
        const double moved = furthest(in.draped, once);
        const std::size_t through = sim::testing::crossings(*once.mesh, once.at);
        std::printf("      %-34s moves the cloth %5.2f cm at once, %zu places through cloth\n", operation.name, moved, through);
        CHECK(moved <= operation.atOnce);
        CHECK(through <= operation.crossingsAtOnce);
    }
}

TEST_CASE("cloth goes on hanging after an operation on its pattern, and not through itself", "[slow]")
{
    for (const Operation& operation : operations()) {
        INFO(operation.name);
        Hanging in;
        operation.on(in);
        in.play(2.0);
        const Shape after = shapeOf(in.session);
        const double moved = furthest(in.draped, after);
        const std::size_t through = sim::testing::crossings(*after.mesh, after.at);
        std::printf("      %-34s moves the cloth %5.2f cm in 2 s, %zu places through cloth\n", operation.name, moved, through);
        CHECK(moved <= operation.later);
        CHECK(through <= operation.crossings);
    }
}

TEST_CASE("a sheet that lies over a ball, sewn to nothing, keeps its place when it is cut and when its side is pulled")
{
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
    session.simulate(true);
    for (int i = 0; i < 60; ++i) session.update();
    session.simulate(false);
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
    const LineRef line = done(session, AddLine{.panel = sheet, .from = EdgePoint{rect.bottom(), 0.7}, .to = EdgePoint{rect.top(), 0.3}}).line.line();
    done(session, CutPanel{sheet, line, Cut::Side::Left});
    EXPECT((moves("a cut from top to hem") < 1.0), "what is left of it lies where it lay");
}
