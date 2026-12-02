// Unit tests of Symmetry.cpp: what stands in a mirror's image, on a panel with
// one mirror applied last or with two, and how a drag there comes to the drawn
// side.

#include <algorithm>
#include <cmath>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Session.h"
#include "Symmetry.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// A quarter of a pattern: a square of 10 cm, mirrored across its left edge and then across its bottom edge.
struct Quarter {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    OpRef<Mirror> left, bottom;
    Quarter() {
        panel = doc.add(Panel{.name = "quarter"});
        rect = doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
        left = doc.add(panel, Mirror{.across = rect.left()});
        bottom = doc.add(panel, Mirror{.across = rect.bottom()});
    }
};

bool near(Vec2 a, Vec2 b) { return length(a - b) < 1e-9; }

} // namespace

TEST_CASE("a name in the image of two mirrors comes to the drawn side through both")
{
    const Quarter q;
    EXPECT((mirrorsOf(q.doc, q.panel) == std::vector<OpId>{q.left, q.bottom}), "both, in the order they are applied");
    const CornerRef twice = q.bottom.image(q.left.image(q.rect.topRight()));
    const DrawnCorner corner = drawnSide(q.doc, q.panel, twice);
    EXPECT((corner.corner == q.rect.topRight() && corner.through == std::vector<OpId>{q.bottom, q.left}), "the last applied first");
    const DrawnEdge once = drawnSide(q.doc, q.panel, q.bottom.image(q.rect.top()));
    const DrawnEdge both = drawnSide(q.doc, q.panel, q.bottom.image(q.left.image(q.rect.top())));
    EXPECT((once.edge == q.rect.top() && once.reversed() && both.edge == q.rect.top() && !both.reversed()), "mirrored twice, an edge runs the way it was drawn");
}

TEST_CASE("on a panel with two mirrors, a corner dragged in any quarter follows the mouse and the panel stays symmetric")
{
    const Quarter q;
    for (const CornerRef& corner : {q.rect.topRight(), q.left.image(q.rect.topRight()), q.bottom.image(q.rect.topRight()),
                                    q.bottom.image(q.left.image(q.rect.topRight()))}) {
        Session session(q.doc, Threading::OneStepPerAdvance);
        const Vec2 was = session.editor().shapes()[q.panel].position(corner);
        REQUIRE(session.run(MoveCorners{.corners = {{q.panel, corner}}, .by = {1, 2}}));
        const Pattern& shape = session.editor().shapes()[q.panel];
        EXPECT(near(shape.position(corner), was + Vec2{1, 2}), "the corner dragged is where the mouse took it");
        const Vec2 drawn = shape.position(q.rect.topRight());
        EXPECT((near(shape.position(q.left.image(q.rect.topRight())), {-drawn.x, drawn.y}) &&
                near(shape.position(q.bottom.image(q.rect.topRight())), {drawn.x, -drawn.y}) &&
                near(shape.position(q.bottom.image(q.left.image(q.rect.topRight()))), {-drawn.x, -drawn.y})),
               "and the other quarters are its mirror images");
    }
}

TEST_CASE("a corner on one of two axes slides along it")
{
    const Quarter q;
    Session session(q.doc, Threading::OneStepPerAdvance);
    const CornerRef image = q.left.image(q.rect.bottomRight());  // on the bottom axis, left of the middle
    REQUIRE(session.run(MoveCorners{.corners = {{q.panel, image}}, .by = {-2, 3}}));
    const Pattern& shape = session.editor().shapes()[q.panel];
    EXPECT((near(shape.position(image), {-12, 0}) && near(shape.position(q.rect.bottomRight()), {12, 0})), "it slides out along the axis, and not off it");

    REQUIRE(session.run(MoveCorners{.corners = {{q.panel, q.rect.topLeft()}}, .by = {5, 1}}));
    EXPECT((near(session.editor().shapes()[q.panel].position(q.rect.topLeft()), {0, 11})), "and so does one on the other axis");
}

TEST_CASE("a quarter has cloth, and a length given to an edge that ends on a fold keeps that end")
{
    const Quarter q;
    Session session(q.doc, Threading::OneStepPerAdvance);
    session.update();
    const sim::PanelMesh& cloth = session.mesh()->panels.front();
    EXPECT((cloth.problem.empty() && !cloth.triangles.empty()), "it is meshed whole");

    for (const auto& [edge, keeping] : {std::pair{q.rect.top(), SetLength::Keeping::End}, std::pair{q.rect.right(), SetLength::Keeping::Start}}) {
        const auto given = session.run(GiveEdgeLength{q.panel, edge});
        REQUIRE(given);
        EXPECT((session.document().get(given->layer).keeping == keeping), "the end on the fold stays");
    }
}

TEST_CASE("on a panel with two mirrors, a curve's handle follows the mouse in a mirrored quarter, and a line may not join two quarters")
{
    const Quarter q;
    Session session(q.doc, Threading::OneStepPerAdvance);
    const EdgeRef image = q.bottom.image(q.rect.top());
    const auto made = session.run(CurveEdge{q.panel, image});
    REQUIRE(made);
    const auto handle = [&] { return session.editor().shapes()[q.panel].edge(image).cubic->control1; };
    const Vec2 was = handle();
    REQUIRE(session.run(MoveCurveHandle{q.panel, image, false, {1, -2}}));
    EXPECT(near(handle(), was + Vec2{1, -2}), "the handle at its start moves as dragged");

    const auto across = session.run(AddLine{q.panel, EdgePoint{q.left.image(q.rect.top()), 0.5}, EdgePoint{image, 0.5}});
    EXPECT((!across && across.error().find("mirror") != std::string::npos), "a line from one quarter to another is refused, with why");
    EXPECT(session.run(AddLine{q.panel, EdgePoint{q.left.image(q.rect.top()), 0.5}, EdgePoint{q.left.image(q.rect.right()), 0.5}}), "within one quarter it is drawn");
}
