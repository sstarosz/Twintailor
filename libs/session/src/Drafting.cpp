#include "twintailor/session/Drafting.h"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Pattern.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/DrawingCommands.h"
#include "twintailor/session/Locks.h"
#include "twintailor/session/SeamCommands.h"
#include "twintailor/session/Session.h"
#include "Drags.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// The outcome of something that cannot be done: why, in words.
void refuse(Outcome& outcome,
            std::string why) {
    outcome.notice = std::move(why);
    outcome.refused = true;
}

// Whether a change was taken; on refusal the outcome says why.
template <class Done>
bool taken(const std::expected<Done, std::string>& done,
           Outcome& outcome) {
    if (done) {
        return true;
    }
    refuse(outcome, "Not changed: " + done.error());
    return false;
}

// A place on the table as the panel's own coordinates have it.
Vec2 inOwn(const Document& doc,
           PanelId panel,
           Vec2 onTable) {
    const Panel& shown = doc.get(panel);
    return turned(onTable - shown.at, -shown.angle);
}

// The selected panels in the document's order; only those that are still there.
std::vector<PanelId> selectedInOrder(const Document& doc,
                                     const Drafting::Selection& selection) {
    std::vector<PanelId> panels;
    for (const PanelId panel : doc.panels()) {
        if (selection.has(panel)) {
            panels.push_back(panel);
        }
    }
    return panels;
}

}  // namespace

namespace {

// The edge, corner or line a gesture names, if it names one: what a refusal of it is about.
std::optional<std::variant<PanelEdge, PanelCorner, PanelLine>> placeNamed(const Gesture& gesture) {
    return std::visit(
        [](const auto& g) -> std::optional<std::variant<PanelEdge, PanelCorner, PanelLine>> {
            if constexpr (requires { requires std::same_as<std::remove_cvref_t<decltype(g.panel)>, PanelId>; }) {
                if constexpr (requires { requires std::same_as<std::remove_cvref_t<decltype(g.edge)>, EdgeRef>; }) {
                    return PanelEdge{g.panel, g.edge};
                } else if constexpr (requires { requires std::same_as<std::remove_cvref_t<decltype(g.corner)>, CornerRef>; }) {
                    return PanelCorner{g.panel, g.corner};
                } else if constexpr (requires { requires std::same_as<std::remove_cvref_t<decltype(g.line)>, LineRef>; }) {
                    return PanelLine{g.panel, g.line};
                } else if constexpr (requires { requires std::same_as<std::remove_cvref_t<decltype(g.at)>, OutlinePoint>; }) {
                    return PanelEdge{g.panel, g.at.edge};
                } else {
                    return std::nullopt;
                }
            } else {
                return std::nullopt;
            }
        },
        gesture);
}

}  // namespace

Outcome Drafting::handle(Session& session,
                         const Gesture& gesture) {
    Outcome outcome = std::visit(
        [&](const auto& g) {
            if constexpr (requires { g.phase; }) {
                // Each drag is an edit of its own, from its beginning to its end.
                if (g.phase == DragPhase::Begin) {
                    m_dragged.reset();
                }
                // One whose edit something else ended is over until the mouse is pressed again: the rest of
                // it, said from where it began, would be done on top of what it has done already.
                Outcome done;
                if (!m_dragged || session.editing(*m_dragged)) {
                    done = on(session, g);
                }
                if (g.phase == DragPhase::End) {
                    endDrag(session);
                }
                return done;
            } else {
                return on(session, g);
            }
        },
        gesture);
    if (m_selection.panel) {
        m_selection.seams.clear(), m_selection.edges.clear(), m_selection.lines.clear();  // whatever selected a panel lets go of them
    }
    if (outcome.refused && !outcome.refusedAt) {
        outcome.refusedAt = placeNamed(gesture);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const CancelDrag&) {
    // The edit stays in hand though it is over: the rest of the drag finds it ended (handle).
    if (m_dragged) {
        session.cancel(*m_dragged);
    }
    m_carried.reset();
    m_draggingCorners = false;
    m_draggingHandle = false;
    m_along.clear();
    return {};
}

Edit Drafting::dragIn(Session& session) {
    if (!m_dragged) {
        m_dragged = session.begin();
    }
    return *m_dragged;
}

void Drafting::endDrag(Session& session) {
    if (m_dragged) {
        session.commit(*m_dragged);
    }
    m_dragged.reset();
    m_carried.reset();
    m_draggingCorners = false;
    m_draggingHandle = false;
}

Edit Drafting::typingIn(Session& session) {
    if (!m_typed || !session.editing(*m_typed)) {
        m_typed = session.begin();
    }
    return *m_typed;
}

bool Drafting::typingEnded(const Session& session) const { return m_typed && !session.editing(*m_typed); }

void Drafting::commitTyping(Session& session) {
    if (m_typed) {
        session.commit(*m_typed);
    }
    m_typed.reset();
}

void Drafting::cancelTyping(Session& session) {
    if (m_typed) {
        session.cancel(*m_typed);
    }
    m_typed.reset();
}

const Drafting::Carried* Drafting::carries(const Document& doc,
                                           PanelId panel,
                                           DragPhase phase) {
    if (!doc.contains(panel)) {
        return nullptr;
    }
    if (phase == DragPhase::Begin) {
        const Panel& placed = doc.get(panel);
        std::vector<PanelId> panels = m_selection.has(panel) ? selectedInOrder(doc, m_selection) : std::vector<PanelId>{panel};
        m_carried = Carried{panel, std::move(panels), placed.at, placed.angle};
    }
    if (!m_carried || m_carried->grabbed != panel) {
        return nullptr;
    }
    std::erase_if(m_carried->panels, [&](PanelId one) { return !doc.contains(one); });
    return &*m_carried;
}

void Drafting::forget(const Document& doc) {
    m_draggingCorners = false;
    m_draggingHandle = false;
    m_carried.reset();
    m_selection.corners.clear();
    letGoOfABarePanel();
    for (const PanelId gone : m_selection.panels()) {
        if (!doc.contains(gone)) {
            drop(gone);
        }
    }
    std::erase_if(m_selection.seams, [&](SeamId seam) { return !doc.contains(seam); });
    std::erase_if(m_selection.edges, [&](const PanelEdge& edge) { return !doc.contains(edge.panel); });
    std::erase_if(m_selection.lines, [&](const PanelLine& line) { return !doc.contains(line.panel); });
    if (m_clothSpot && !doc.contains(m_clothSpot->panel)) {
        m_clothSpot.reset();
    }
}

//----------------------------------------------------------------------------
// What is selected.

namespace {

// One corner, edge or seam picked joins those chosen, or with Toggle leaves them if it was one.
template <class Thing>
void take(std::vector<Thing>& chosen,
          const Thing& one,
          Pick how) {
    if (!std::ranges::contains(chosen, one)) {
        chosen.push_back(one);
    } else if (how == Pick::Toggle) {
        std::erase(chosen, one);
    }
}

// Whether the panel is there and has that edge.
bool there(const Result& shapes,
           const PanelEdge& side) {
    const PanelResult* panel = findBy(shapes.panels, side.panel, &PanelResult::panel);
    return panel != nullptr && panel->pattern.contains(side.edge);
}

// Whether the panel is there and has that line, or a pleat with that fold, and which of the two.
struct LineFound {
    bool there = false;
    bool ofPleat = false;
};
LineFound lineIn(const Result& shapes,
                 const PanelLine& line) {
    const PanelResult* shape = findBy(shapes.panels, line.panel, &PanelResult::panel);
    if (!shape) {
        return {};
    }
    for (const Pleat& pleat : shape->pattern.pleats) {
        if (std::ranges::contains(pleat.folds, line.line)) {
            return {true, true};
        }
    }
    return {shape->pattern.contains(line.line), false};
}

}  // namespace

std::vector<PanelId> Drafting::Selection::panels() const {
    std::vector<PanelId> all;
    if (panel) {
        all.push_back(*panel);
    }
    for (const PanelId other : others) {
        if (!std::ranges::contains(all, other)) {
            all.push_back(other);
        }
    }
    return all;
}

bool Drafting::Selection::has(PanelId candidate) const { return panel == candidate || std::ranges::contains(others, candidate); }

void Drafting::join(PanelId panel) {
    if (m_selection.panel == panel) {
        return;
    }
    std::erase(m_selection.others, panel);
    if (m_selection.panel) {
        m_selection.others.push_back(*m_selection.panel);
    }
    m_selection.corners.clear();
    m_selection.panel = panel;
}

void Drafting::drop(PanelId panel) {
    std::erase(m_selection.others, panel);
    if (m_selection.panel != panel) {
        return;
    }
    m_selection.corners.clear();
    m_selection.panel.reset();
    if (!m_selection.others.empty()) {
        m_selection.panel = m_selection.others.back();
        m_selection.others.pop_back();
    }
}

void Drafting::show(const Document& doc,
                    PanelId panel) {
    if (m_selection.panel == panel || !doc.contains(panel)) {
        return;
    }
    if (m_selection.has(panel)) {
        join(panel);
    } else {
        m_selection = {.panel = panel, .corners = {}, .others = {}};
    }
}

Outcome Drafting::on(Session& session,
                     const SelectPanel& g) {
    if (g.how == Pick::Replace) {
        if (g.panel != m_selection.panel) {
            m_selection.corners.clear();
        }
        m_selection.panel = g.panel;
        m_selection.others.clear();
        m_selection.seams.clear();
        m_selection.edges.clear();
        m_selection.lines.clear();
    } else if (g.panel && session.document().contains(*g.panel)) {
        if (g.how == Pick::Toggle && m_selection.has(*g.panel)) {
            drop(*g.panel);
        } else {
            join(*g.panel);
        }
    }
    return {};
}

Outcome Drafting::on(Session& session,
                     const SelectPanels& g) {
    const Document& doc = session.document();
    if (g.how == Pick::Replace) {
        m_selection.panel.reset();
        m_selection.others.clear();
        m_selection.corners.clear();
        m_selection.seams.clear();
        m_selection.edges.clear();
        m_selection.lines.clear();
    }
    for (const PanelId panel : g.panels) {
        if (!doc.contains(panel)) {
            continue;
        }
        if (g.how == Pick::Toggle && m_selection.has(panel)) {
            drop(panel);
        } else {
            join(panel);
        }
    }
    return {};
}

Outcome Drafting::on(Session& session,
                     const SelectEdges& g) {
    if (g.how == Pick::Replace) {
        m_selection = {};
    }
    const Result& shapes = session.editor().shapes();
    const auto onlyEdgesAndLines = [&] {
        m_selection = {
            .panel = {}, .corners = {}, .others = {}, .edges = std::move(m_selection.edges), .lines = std::move(m_selection.lines)};
    };
    for (const PanelEdge& edge : g.edges) {
        if (!there(shapes, edge)) {
            continue;
        }
        onlyEdgesAndLines();
        take(m_selection.edges, edge, g.how);
    }
    for (const PanelLine& line : g.lines) {
        if (!lineIn(shapes, line).there) {
            continue;
        }
        onlyEdgesAndLines();
        take(m_selection.lines, line, g.how);
    }
    return {};
}

bool Drafting::picked(PanelId panel,
                      const EdgeRef& edge) const {
    return std::ranges::contains(m_selection.edges, PanelEdge{panel, edge});
}

std::optional<Gesture> Drafting::onSelectedEdges(const Result& shapes) const {
    std::vector<PanelEdge> edges;
    for (const PanelEdge& edge : m_selection.edges) {
        if (there(shapes, edge)) {
            edges.push_back(edge);
        }
    }
    if (m_tool == Tool::Sew && edges.size() == 2) {
        return SewEdges{edges[0], edges[1]};
    }
    std::vector<PanelLine> lines;
    for (const PanelLine& line : m_selection.lines) {
        if (lineIn(shapes, line).there) {
            lines.push_back(line);
        }
    }
    if (edges.empty() && lines.size() == 1) {
        const auto [panel, line] = lines.front();
        if (m_tool == Tool::Crease) {
            return FoldAt{panel, line};
        }
        if (m_tool == Tool::Curve) {
            return BendLineAt{panel, line};
        }
        if (m_tool == Tool::Length) {
            return EditLineLength{panel, line};
        }
        if (m_tool == Tool::Split) {
            return SplitAt{panel, line};
        }
    }
    if (edges.size() != 1) {
        return std::nullopt;
    }
    const auto [panel, edge] = edges.front();
    if (m_tool == Tool::Curve || m_tool == Tool::FreeCurve) {
        return BendEdge{panel, edge, m_tool == Tool::FreeCurve};
    }
    if (m_tool == Tool::Length) {
        return EditLength{panel, edge, true};
    }
    if (m_tool == Tool::Mirror) {
        return MirrorAcross{panel, edge};
    }
    if (m_tool == Tool::Pleats) {
        return PleatEdge{panel, edge};
    }
    if (m_tool == Tool::Measure) {
        return NameLength{panel, edge};
    }
    return std::nullopt;
}

Outcome Drafting::on(Session& session,
                     const SelectSeams& g) {
    if (g.how == Pick::Replace) {
        m_selection = {};
    }
    for (const SeamId seam : g.seams) {
        if (!session.document().contains(seam)) {
            continue;
        }
        m_selection = {.panel = {}, .corners = {}, .others = {}, .seams = std::move(m_selection.seams)};
        take(m_selection.seams, seam, g.how);
    }
    return {};
}

void Drafting::enter(SelectionMode chosen) {
    m_mode = chosen;
    if (chosen != SelectionMode::Edge) {
        m_selection.edges.clear(), m_selection.lines.clear();
    }
    if (chosen != SelectionMode::Seam) {
        m_selection.seams.clear();
    }
    if (chosen == SelectionMode::Panel) {
        // It shows the corners of one panel only.
        std::erase_if(m_selection.corners, [&](const PanelCorner& corner) { return m_selection.panel != corner.panel; });
        return;
    }
    if (chosen == SelectionMode::Corner) {
        m_selection.others.clear();
        letGoOfABarePanel();
    } else {
        m_selection = {.panel = {},
                       .corners = {},
                       .others = {},
                       .seams = std::move(m_selection.seams),
                       .edges = std::move(m_selection.edges),
                       .lines = std::move(m_selection.lines)};
    }
}

// Left selected, such a panel would be removed by the next Delete, which is meant for corners.
void Drafting::letGoOfABarePanel() {
    if (m_mode == SelectionMode::Corner && m_selection.corners.empty()) {
        m_selection = {};
    }
}

void Drafting::use(Tool chosen) {
    m_tool = chosen;
    m_placing.reset();  // another tool, or the tool chosen anew, drops what was to be placed
    m_along.clear();    // and the spots clicked for a tape
    if (gizmoOf(chosen) && m_mode != SelectionMode::Panel) {
        enter(SelectionMode::Panel);
    }
}

Outcome Drafting::on(Session&,
                     const ChooseMode& g) {
    enter(g.mode);
    if (g.mode != SelectionMode::Panel) {
        m_tool = Tool::Select;
    }
    return {};
}

Outcome Drafting::on(Session& session,
                     const SelectCorners& g) {
    const Document& doc = session.document();
    std::vector<PanelCorner> chosen;
    if (g.how != Pick::Replace) {
        chosen = m_selection.corners;
    }
    std::optional<PanelId> picked;  // of the last corner picked
    for (const PanelCorner& corner : g.corners) {
        if (!doc.contains(corner.panel)) {
            continue;
        }
        take(chosen, corner, g.how);
        picked = corner.panel;
    }
    if (picked) {
        // The panel mode shows the corners of one panel only.
        if (m_mode != SelectionMode::Corner) {
            std::erase_if(chosen, [&](const PanelCorner& one) { return !(one.panel == *picked); });
        }
        // Shown: the panel of the corner picked last, or if that was taken out, of one still selected.
        if (!chosen.empty() && !std::ranges::contains(chosen, *picked, &PanelCorner::panel)) {
            picked = chosen.back().panel;
        }
        show(doc, *picked);
    }
    m_selection.corners = std::move(chosen);
    letGoOfABarePanel();
    return {};
}

//----------------------------------------------------------------------------
// What the tools of the table draw, cut and sew.

Outcome Drafting::on(Session& session,
                     const SewEdges& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.a.panel) || !doc.contains(g.b.panel)) {
        return outcome;
    }
    const bool wereSelected = picked(g.a.panel, g.a.edge) && picked(g.b.panel, g.b.edge);
    if (const auto sewn = session.run(AddSeam{Seam::between(g.a, g.b)}); !sewn) {
        refuse(outcome, sewn.error());
    } else if (wereSelected) {
        m_selection.edges.clear();  // the seam is what is there now
        outcome.notice =
            "Sewn: the start of one edge to the end of the other. If the wrong ends meet, press 4, click the seam and press the twist button on its card.";
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const Sew& g) {
    Outcome outcome;
    const Document& doc = session.document();
    const auto there = [&](const SeamStretch& stretch) { return doc.contains(stretch.panel); };
    if (g.a.empty() || g.b.empty() || !std::ranges::all_of(g.a, there) || !std::ranges::all_of(g.b, there)) {
        return outcome;
    }
    const Seam seam{.a = g.a, .b = g.b};
    if (g.replacing && doc.contains(*g.replacing)) {
        if (taken(session.run(SetSeam{*g.replacing, seam}), outcome)) {
            m_selection = {std::nullopt, {}, {}, {*g.replacing}};  // still being looked at
        }
    } else {
        taken(session.run(AddSeam{seam}), outcome);
    }
    return outcome;
}

void Drafting::draw(Session& session,
                    const AddPanel& command,
                    Outcome& outcome) {
    // In the typing edit: what is set on the shape's card is one undo step with the panel.
    const auto made = session.run(typingIn(session), command);
    if (!taken(made, outcome)) {
        return;
    }
    m_selection = {made->panel, {}, {}};
    outcome.setShape = Outcome::ShapeField{made->shape, made->panel};
}

Expr radiusFrom(const Expr& size,
                RoundSize typed) {
    const std::optional<double> number = asNumber(size);
    switch (typed) {
    case RoundSize::Radius: return size;
    case RoundSize::Diameter: return number ? Expr(*number / 2.0) : size / 2;
    case RoundSize::Circumference: return number ? Expr(*number / (2.0 * pi)) : size / (Expr(pi) * 2);
    }
    return size;
}

Expr sizeOf(const Expr& radius,
            RoundSize shown) {
    const std::optional<double> number = asNumber(radius);
    switch (shown) {
    case RoundSize::Radius: return radius;
    case RoundSize::Diameter: return number ? Expr(*number * 2.0) : radius * 2;
    case RoundSize::Circumference: return number ? Expr(*number * 2.0 * pi) : radius * 2 * Expr(pi);
    }
    return radius;
}

Outcome Drafting::on(Session& session,
                     const DrawRect& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    draw(session, AddPanel{.shape = Rect{.width = Expr(g.width), .height = Expr(g.height)}, .at = g.at}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DrawCircle& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    draw(session, AddPanel{.shape = Circle{.radius = Expr(g.radius)}, .at = g.centre}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DrawRing& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    // Half centimetres, as the drag gives them.
    const double depth = std::max(0.5, std::round(g.radius * 0.75 * 2.0) / 2.0);
    const double inner = std::max(0.5, g.radius - depth);
    const double innerLength = std::max(0.5, std::round(inner * pi * 2.0) / 2.0);
    draw(session, AddPanel{.shape = RingSector{.innerLength = Expr(innerLength), .sweep = 180_deg, .depth = Expr(depth)}, .at = g.centre},
         outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const EditShape& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    const std::vector<OpId> layers = doc.operations(g.panel);
    if (layers.empty()) {
        return outcome;
    }
    const OpData& first = doc.get(layers.front());
    if (!std::holds_alternative<Rect>(first) && !std::holds_alternative<Circle>(first) && !std::holds_alternative<RingSector>(first)) {
        return outcome;
    }
    m_selection = {g.panel, {}, {}};
    outcome.setShape = Outcome::ShapeField{layers.front(), g.panel};
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const BendEdge& g) {
    Outcome outcome;
    m_tool = Tool::Select;  // so the handles can be dragged straight away
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    const bool wasSelected = picked(g.panel, g.edge);
    const EdgeRef drawn = drawnSide(doc, g.panel, g.edge).edge;
    if (g.free) {
        // A free curve already shows its handles.
        const bool bends = !curveOf(doc, g.panel, drawn) && session.editor().shapes()[g.panel].contains(drawn);
        if (bends && !taken(session.run(CurveEdge{g.panel, g.edge}), outcome)) {
            return outcome;
        }
    } else if (!arcOf(doc, g.panel, drawn)) {
        // The usual gentle bend, or less where that would break the panel. An arc already shows its circle.
        std::expected<Nothing, std::string> bent = std::unexpected("");
        for (const double gently : {1.0, 0.5, 0.25}) {
            bent = session.run(ArcEdge{g.panel, g.edge, std::nullopt, gently});
            if (bent) {
                break;
            }
        }
        if (!taken(bent, outcome)) {
            return outcome;
        }
    }
    enter(SelectionMode::Panel);  // the mode that has the handles
    show(session.document(), g.panel);
    if (wasSelected || !g.free) {
        outcome.notice = g.free ? "Drag the curve's handles to shape it." : "Drag the circle in the middle of the edge to shape the arc.";
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const BendLineAt& g) {
    Outcome outcome;
    m_tool = Tool::Select;  // so the handle can be dragged straight away
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    // A curved line shows its handle already.
    const Pattern& shape = session.editor().shapes()[g.panel];
    const bool straight = shape.contains(g.line) && std::abs(shape.line(g.line).bulge) < 1e-9;
    if (straight) {
        // The usual gentle bend, or less where that would take the line out of the panel.
        std::expected<Nothing, std::string> bent = std::unexpected("");
        for (const double gently : {1.0, 0.5, 0.25}) {
            bent = session.run(BendLine{g.panel, g.line, std::nullopt, gently});
            if (bent) {
                break;
            }
        }
        if (!taken(bent, outcome)) {
            return outcome;
        }
    }
    enter(SelectionMode::Panel);  // the mode that has the handles
    show(session.document(), g.panel);
    if (!straight) {
        outcome.notice = "Drag the handle in the middle of the line to shape it.";
    }
    return outcome;
}

namespace {

// The place a click meant, for the commands.
LineEnd lineEnd(const Document& doc,
                PanelId panel,
                const ClickedPlace& place) {
    if (const CornerRef* corner = std::get_if<CornerRef>(&place)) {
        return *corner;
    }
    if (const OutlinePoint* point = std::get_if<OutlinePoint>(&place)) {
        return EdgePoint{point->edge, Expr(point->along)};
    }
    return inOwn(doc, panel, std::get<Vec2>(place));
}

}  // namespace

Outcome Drafting::on(Session& session,
                     const AddPointOn& g) {
    Outcome outcome;
    m_tool = Tool::Select;  // to drag the new corner straight away,
    if (m_mode != SelectionMode::Corner) {
        enter(SelectionMode::Panel);  // in a mode that has corners
    }
    const auto added = session.run(AddCorner{g.panel, {g.at.edge, Expr(g.at.along)}});
    if (!taken(added, outcome)) {
        return outcome;
    }
    show(session.document(), g.panel);
    if (m_mode == SelectionMode::Corner) {
        m_selection.corners = {{g.panel, added->corner}};
    }
    outcome.notice = "Drag the point to move it. Double-click it to type how far it is from the corner.";
    return outcome;
}

namespace {

constexpr const char* dartNumbers =
    "Type how wide and how high the dart is, and choose straight, concave or convex legs. Drag its tip to move it. Enter keeps it, Esc takes the changes back.";

Outcome::DartField dartField(OpRef<Dart> dart,
                             PanelId panel) {
    return {dart, panel, FieldId{1}, FieldId{2}, FieldId{3}, FieldId{4}, FieldId{5}, FieldId{6}, FieldId{7}};
}

}  // namespace

Outcome Drafting::on(Session& session,
                     const AddDartOn& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    AddDart add{.panel = g.panel, .at = {g.at.edge, Expr(g.at.along)}};
    if (g.inside) {
        const Document& doc = session.document();
        const std::optional<DartFoot> foot =
            doc.contains(g.panel) ? dartFootFor(session.editor().shapes()[g.panel], inOwn(doc, g.panel, *g.inside),
                                                g.toward.transform([&](Vec2 to) { return inOwn(doc, g.panel, to); }), g.snapping)
                                  : std::nullopt;
        if (!foot) {
            outcome.notice = "A dart inside the panel is measured from the edge under it, and there is none here. Draw it over an edge.";
            outcome.refused = true;
            return outcome;
        }
        add.at = {foot->foot.edge, Expr(foot->foot.along)};
        add.fromEdge = foot->fromEdge;
        add.depth = foot->depth;
        add.tail = foot->tail;
        add.lean = foot->lean;
    }
    const auto added = session.run(typingIn(session), add);
    if (!taken(added, outcome)) {
        return outcome;
    }
    show(session.document(), g.panel);
    outcome.notice = dartNumbers;
    outcome.setDart = dartField(added->dart, g.panel);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const EditPoint& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    // On a symmetric panel the point is the drawn one, whichever of the two was clicked.
    const OpId made = drawnSide(doc, g.panel, g.corner).corner.op;
    if (doc.contains(made) && std::holds_alternative<Dart>(doc.get(made)) && doc.panelOf(made) == g.panel) {
        show(doc, g.panel);
        outcome.notice = dartNumbers;
        outcome.setDart = dartField(OpRef<Dart>(made), g.panel);
        return outcome;
    }
    if (!doc.contains(made) || !std::holds_alternative<AddPoint>(doc.get(made)) || !(doc.panelOf(made) == g.panel)) {
        // Any other corner is placed where it is typed to be on the table, unless a formula places it.
        const Pattern& shape = session.editor().shapes()[g.panel];
        if (!shape.contains(g.corner)) {
            return outcome;
        }
        if (const auto movable = movableCorners(doc, session.editor().shapes(), {PanelCorner{g.panel, g.corner}}, Vec2{}); !movable) {
            refuse(outcome, movable.error().empty() ? "This corner cannot be moved." : movable.error());
            return outcome;
        }
        show(doc, g.panel);
        const Panel& placed = doc.get(g.panel);
        outcome.notice = "Type where the corner is to be on the table, x and y. Enter keeps it, Esc takes the changes back.";
        outcome.setCorner = Outcome::CornerField{g.panel, g.corner, turned(shape.position(g.corner), placed.angle) + placed.at};
        return outcome;
    }
    show(doc, g.panel);
    outcome.notice =
        "Type how far the point is from the corner, or choose the other corner or a share of the edge. Enter keeps it, Esc takes the changes back.";
    outcome.setPoint = Outcome::PointField{OpRef<AddPoint>(made), g.panel, FieldId{0}, FieldId{1}, FieldId{2}};
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DrawLine& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    show(doc, g.panel);
    taken(session.run(AddLine{g.panel, lineEnd(doc, g.panel, g.from), lineEnd(doc, g.panel, g.to)}), outcome);
    return outcome;
}

namespace {

// The line's own crease: the latest Crease layer on it that is on.
std::optional<OpRef<Crease>> creaseOn(const Document& doc,
                                      PanelId panel,
                                      LineRef line) {
    std::optional<OpRef<Crease>> own;
    for (const OpId op : doc.operations(panel)) {
        if (const Crease* crease = std::get_if<Crease>(&doc.get(op)); crease && crease->line == line && doc.enabled(op)) {
            own = OpRef<Crease>(op);
        }
    }
    return own;
}

constexpr const char* creaseNumbers =
    "Type how far the cloth is turned at the line, how firmly it is held, and how much less it is turned at its lower end. Enter keeps it, Esc takes the changes back.";

Outcome::CreaseField creaseField(OpRef<Crease> crease,
                                 PanelLine line,
                                 bool ofPleat) {
    return {crease, line, FieldId{0}, FieldId{1}, FieldId{2}, ofPleat};
}

}  // namespace

Outcome Drafting::on(Session& session,
                     const FoldAt& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    show(doc, g.panel);
    const LineFound found = lineIn(session.editor().shapes(), {g.panel, g.line});
    if (found.ofPleat && creaseOn(doc, g.panel, g.line)) {
        return on(session, EditCrease{g.panel, g.line});  // the pleat sets which way it turns
    }
    const auto folded = session.run(typingIn(session), FoldLine{g.panel, g.line});
    if (!taken(folded, outcome)) {
        return outcome;
    }
    outcome.notice =
        found.ofPleat
            ? "This fold has a crease of its own now, with the numbers it had: change them on its card. The other folds keep the Pleats layer's."
            : "Folded along the line. Click it again to fold the other way; change its angle, hold and opening on its card.";
    outcome.setCrease = creaseField(folded->crease, {g.panel, g.line}, found.ofPleat);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const EditCrease& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    const LineFound found = lineIn(session.editor().shapes(), {g.panel, g.line});
    if (!found.there) {
        return outcome;
    }
    std::optional<OpRef<Crease>> crease = creaseOn(doc, g.panel, g.line);
    if (!crease && !found.ofPleat) {
        refuse(outcome, "This line has no crease. Click it with the Crease tool to fold the cloth along it.");
        return outcome;
    }
    if (!crease) {
        const auto made = session.run(typingIn(session), FoldLine{g.panel, g.line});
        if (!taken(made, outcome)) {
            return outcome;
        }
        crease = made->crease;
    }
    if (m_mode == SelectionMode::Panel) {
        show(session.document(), g.panel);
    }
    outcome.notice = creaseNumbers;
    outcome.setCrease = creaseField(*crease, {g.panel, g.line}, found.ofPleat);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const CutAway& g) {
    Outcome outcome;
    show(session.document(), g.panel);
    taken(session.run(CutPanel{g.panel, g.line, g.keep}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const SplitAt& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    show(session.document(), g.panel);
    taken(session.run(SplitPanel{g.panel, g.line}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MirrorAcross& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    const Result& shapes = session.editor().shapes();
    if (!session.document().contains(g.panel) || !shapes[g.panel].contains(g.edge)) {
        return outcome;
    }
    if (const Edge& edge = shapes[g.panel].edge(g.edge); edge.arc || edge.cubic) {
        refuse(outcome, "A mirror needs a straight edge. Choose a straight one.");
        return outcome;
    }
    const bool wasSelected = picked(g.panel, g.edge);
    if (!taken(session.run(AddMirror{g.panel, g.edge}), outcome)) {
        return outcome;
    }
    show(session.document(), g.panel);
    if (wasSelected) {
        outcome.notice = "Mirrored across the edge.";
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const PleatEdge& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    const auto added = session.run(typingIn(session), AddPleats{g.panel, g.edge});
    if (!taken(added, outcome)) {
        return outcome;
    }
    show(session.document(), g.panel);
    outcome.notice =
        "Type how many pleats and how deep, and choose which way they turn; for a skirt, how far down the hips are and how wide it is there. "
        "Enter keeps them, Esc takes them back.";
    outcome.setPleats = Outcome::PleatsField{
        added->pleats, PanelEdge{g.panel, g.edge}, FieldId{0}, FieldId{1}, FieldId{2}, FieldId{3}, FieldId{4}, FieldId{5}, FieldId{6},
        FieldId{7}};
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const NameLength& g) {
    Outcome outcome;
    m_tool = Tool::Select;
    const std::expected<NameEdgeLength::Done, std::string> named = session.run(typingIn(session), NameEdgeLength{g.panel, g.edge});
    if (!taken(named, outcome)) {
        return outcome;
    }
    const std::string& name = session.document().get(named->parameter).name;
    outcome.notice =
        std::format("This length is {} now. Double-click it on the table, or change {} in Parameters: both change the edge.", name, name);
    outcome.nameLength = Outcome::NameField{named->parameter, PanelEdge{g.panel, g.edge}, name};
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MeasureAt& g) {
    Outcome outcome;
    const bool along = g.lie == TapeLie::Along;
    if (!g.spot) {
        outcome.notice = along ? "Click the body where the tape begins, then where it ends. Ctrl-click adds a spot on the way."
                               : "Click the body to measure round it. Shift-click measures straight across an arm or a leg.";
        return outcome;
    }
    const Document& doc = session.document();
    if (m_placing && !doc.contains(*m_placing)) {
        m_placing.reset();
    }
    std::vector<SurfaceSpot> spots{*g.spot};
    if (along) {
        m_along.push_back(*g.spot);
        if (m_along.size() < 2 || (g.more && m_along.size() < mostSpotsOfAMeasurement)) {
            outcome.notice = std::format(
                "{} spot{} so far. Click where the tape ends; Ctrl-click to go through another spot first. Escape starts again.",
                m_along.size(), m_along.size() == 1 ? "" : "s");
            return outcome;
        }
        spots = std::move(m_along);
        m_along.clear();
    }
    std::optional<MeasurementId> done = m_placing;
    if (m_placing) {
        if (!taken(session.run(PlaceMeasurement{*m_placing, spots, g.lie}), outcome)) {
            return outcome;
        }
        m_placing.reset();
    } else {
        const auto added = session.run(AddMeasurement{spots, g.lie});
        if (!taken(added, outcome)) {
            return outcome;
        }
        done = added->measurement;
    }
    const Measurement& measured = session.document().get(*done);
    outcome.notice = along ? std::format("{}: {} along the skin through {} spots.", measured.name,
                                         formatValue(measured.length, Unit::Length), measured.spots.size())
                           : std::format("{}: {} round, {}.", measured.name, formatValue(measured.length, Unit::Length),
                                         measured.lie == TapeLie::Level ? "level" : "across");
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const PlaceAgain& g) {
    Outcome outcome;
    if (!session.document().contains(g.measurement)) {
        return outcome;
    }
    const Measurement& measured = session.document().get(g.measurement);
    use(measured.lie == TapeLie::Along ? Tool::MeasureAlong : Tool::Measure);
    m_placing = g.measurement;
    outcome.notice =
        measured.lie == TapeLie::Along
            ? std::format("Click the body where {} begins, then where it ends. Ctrl-click adds a spot on the way.", measured.name)
            : std::format("Click the body where {} is measured. Shift-click measures straight across a limb.", measured.name);
    return outcome;
}

//----------------------------------------------------------------------------
// What is dragged on the table and in space.

Along axisOf(Vec2 by) { return std::abs(by.x) >= std::abs(by.y) ? Along::X : Along::Y; }

Outcome Drafting::on(Session& session,
                     const RotatePanel& g) {
    Outcome outcome;
    if (const Carried* carried = carries(session.document(), g.panel, g.phase)) {
        taken(session.preview(dragIn(session), TurnPanels{carried->panels, g.angle - carried->angle}), outcome);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const ScalePanel& g) {
    Outcome outcome;
    const Carried* const carried = carries(session.document(), g.panel, g.phase);
    if (!carried) {
        return outcome;
    }
    if (g.x == 1.0 && g.y == 1.0) {
        // A drag that is where it began has changed nothing: no layer and no undo step.
        if (m_dragged) {
            session.cancel(*m_dragged);
        }
        m_dragged.reset();
    } else {
        taken(session.preview(dragIn(session), ScalePanels{carried->panels, g.x, g.y}), outcome);
    }
    return outcome;
}

// Carrying or turning a panel in space only places it: its shape stays, and a draped panel takes its drape along.
Outcome Drafting::on(Session& session,
                     const MoveInSpace& g) {
    Outcome outcome;
    if (carries(session.document(), g.panel, g.phase)) {
        taken(session.preview(dragIn(session), MovePanelInSpace{g.panel, g.by}), outcome);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const TurnInSpace& g) {
    Outcome outcome;
    if (carries(session.document(), g.panel, g.phase)) {
        taken(session.preview(dragIn(session), TurnPanelInSpace{g.panel, g.axis, g.degrees, g.about}), outcome);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MovePanel& g) {
    Outcome outcome;
    // A move says where the panel is to be, so one that was not seen to begin can start here.
    if (const Carried* carried = carries(session.document(), g.panel, carrying(g.panel) ? g.phase : DragPhase::Begin)) {
        taken(session.preview(dragIn(session), MovePanels{carried->panels, g.at - carried->at}), outcome);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MoveCorner& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    // Dragging a selected corner moves the whole selection; dragging any
    // other corner selects just that one.
    const PanelCorner held{g.panel, g.corner};
    if (g.phase == DragPhase::Begin) {
        std::vector<PanelCorner> chosen = m_selection.corners;
        show(doc, g.panel);  // may let the corners go
        if (!std::ranges::contains(chosen, held)) {
            chosen = {held};
        }
        m_selection.corners = std::move(chosen);
    }
    const std::vector<PanelCorner> grabbed =
        std::ranges::contains(m_selection.corners, held) ? m_selection.corners : std::vector<PanelCorner>{held};

    if (g.phase == DragPhase::Begin) {
        const auto movable = movableCorners(session.document(), session.editor().shapes(), grabbed, Vec2{});
        m_draggingCorners = movable.has_value();
        if (!movable) {
            refuse(outcome, movable.error());  // a formula places them
        }
    }
    if (!m_draggingCorners) {
        return outcome;
    }
    // Held to one axis, the other coordinate is not moved at all, whatever the pointer does.
    const Vec2 by{g.along == Along::Y ? 0.0 : g.by.x, g.along == Along::X ? 0.0 : g.by.y};
    // Refused, for instance, for the only point of a whole circle.
    taken(session.preview(dragIn(session), MoveCorners{.corners = grabbed, .by = by}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MoveHandle& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    if (g.phase == DragPhase::Begin) {
        const std::string why = handleLock(doc, g.panel, g.edge, g.endHandle);
        m_draggingHandle = why.empty();
        outcome.notice = why;
    }
    if (!m_draggingHandle) {
        return outcome;
    }
    taken(session.preview(dragIn(session), MoveCurveHandle{g.panel, g.edge, g.endHandle, g.by}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MoveLineBend& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    if (g.phase == DragPhase::Begin) {
        // Whether it can be bent at all: drawn by the Line tool, and not by a formula.
        const LineBetween* between = doc.contains(g.line.op) ? std::get_if<LineBetween>(&doc.get(g.line.op)) : nullptr;
        const bool formula = between != nullptr && !asNumber(between->bulge);
        m_draggingHandle = between != nullptr && !formula;
        if (!between) {
            outcome.notice = "This line was drawn by another layer, so it stays straight.";
        }
        if (formula) {
            outcome.notice = "Locked: this line's bulge comes from a formula. Change the formula in its layer.";
        }
    }
    if (!m_draggingHandle) {
        return outcome;
    }
    taken(session.preview(dragIn(session), BendLine{g.panel, g.line, inOwn(doc, g.panel, g.to)}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MoveLineEndTo& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    if (g.phase == DragPhase::Begin) {
        // Locked where it ends by a formula, or drawn by another layer or panel: the first step says why, and the rest do nothing.
        const LineBetween* between =
            doc.contains(g.line.op) && doc.panelOf(g.line.op) == g.panel ? std::get_if<LineBetween>(&doc.get(g.line.op)) : nullptr;
        const Offset* const offset = !between ? nullptr : g.end == LineBetween::Corner::Start ? &between->fromOffset : &between->toOffset;
        m_draggingHandle = offset != nullptr && asNumber(offset->x) && asNumber(offset->y);
        if (m_mode != SelectionMode::Edge) {
            show(doc, g.panel);
            m_selection.corners = {{g.panel, cornerOf(g.line.op, g.end)}};
        }
    } else if (!m_draggingHandle) {
        return outcome;
    }
    taken(session.preview(dragIn(session), MoveLineEnd{g.panel, g.line, g.end, lineEnd(doc, g.panel, g.to)}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const MoveEdgeBend& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    if (g.phase == DragPhase::Begin) {
        const std::optional<std::string> why = bulgeLock(doc, g.panel, g.edge);
        m_draggingHandle = why && why->empty();
        if (why && !why->empty()) {
            outcome.notice = *why;
        }
    }
    if (!m_draggingHandle) {
        return outcome;
    }
    taken(session.preview(dragIn(session), ArcEdge{g.panel, g.edge, inOwn(doc, g.panel, g.to)}), outcome);
    return outcome;
}

//----------------------------------------------------------------------------
// An edge's length typed on the table.

namespace {

// A field that is nothing but a parameter's name: what is typed for it is the parameter's value.
void nameIn(Outcome::LengthField& field,
            const Document& doc,
            const Field& setting) {
    const std::optional<Param> named = asParameter(setting.value);
    if (!named || !doc.contains(*named)) {
        return;
    }
    field.parameter = named;
    field.parameterName = doc.get(*named).name;
}

// What a window needs to let a length be typed: the field, and whether it is the
// edge's own or its shape's, which end an own one keeps, and whether the other is on offer.
Outcome::LengthField lengthFieldFor(const Document& doc,
                                    const EdgeRef& shown,
                                    const LengthSetting& setting) {
    const OpData& data = doc.get(setting.operation);
    Outcome::LengthField field{.operation = setting.operation, .field = setting.field, .edge = shown};
    if (const SetLength* set = std::get_if<SetLength>(&data)) {
        field.edge = set->edge;  // the drawn side, where the length was given
        field.ownLength = true;
        field.keeping = set->keeping;
    }
    if (doc.contains(shown.op)) {
        for (const Dimension& dimension : dimensions(doc.get(shown.op), shown.op)) {
            if (dimension.edge.role == shown.role) {
                field.canSwitch = true;
                field.shapeSetting = std::string(fields(doc.get(shown.op))[dimension.field.index].label);
            }
        }
    }
    nameIn(field, doc, fields(data)[setting.field.index]);
    field.label = std::string(fields(data)[setting.field.index].label) + " of " + nameOf(Reference(shown), doc);
    field.caption = std::string(fields(data)[setting.field.index].label) + " of " + edgeName(shown, doc);
    return field;
}

// The field of a SetLineLength, as a window types it.
Outcome::LengthField lengthFieldForLine(const Document& doc,
                                        const LineRef& line,
                                        const LengthSetting& setting) {
    const auto& set = std::get<SetLineLength>(doc.get(setting.operation));
    Outcome::LengthField field{.operation = setting.operation, .field = setting.field, .edge = {}, .line = line};
    field.ownLength = true;
    field.keeping = set.keeping;
    nameIn(field, doc, fields(doc.get(setting.operation))[setting.field.index]);
    field.label = "distance between the ends of the line";
    field.caption = "Length of line";
    return field;
}

}  // namespace

Outcome Drafting::on(Session& session,
                     const EditLineLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    show(doc, g.panel);
    if (!session.editor().shapes()[g.panel].contains(g.line)) {
        return outcome;
    }
    // The Length tool has done its work once there is a length to type.
    const auto done = [&] {
        if (m_tool == Tool::Length) {
            m_tool = Tool::Select;
        }
    };
    if (const std::optional<LengthSetting> setting = lineLengthSetBy(doc, session.editor().shapes(), g.panel, g.line)) {
        outcome.typeLength = lengthFieldForLine(doc, g.line, *setting);
        done();
        return outcome;
    }
    const auto given = session.run(typingIn(session), GiveLineLength{g.panel, g.line});
    if (!taken(given, outcome)) {
        return outcome;  // the tool stays, to try another line
    }
    done();
    outcome.typeLength = lengthFieldForLine(session.document(), g.line, LengthSetting{given->layer, FieldId{0}});
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const EditLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    show(doc, g.panel);
    const Pattern& shape = session.editor().shapes()[g.panel];
    if (!shape.contains(g.edge)) {
        return outcome;
    }
    // The Length tool (`ownLength`) has done its work once there is a length to type.
    const auto done = [&] {
        if (g.ownLength) {
            m_tool = Tool::Select;
        }
    };
    const std::optional<LengthSetting> setting = lengthSetBy(doc, session.editor().shapes(), g.panel, g.edge);
    const bool ownAlready = setting && std::holds_alternative<SetLength>(doc.get(setting->operation));
    if (setting && (ownAlready || !g.ownLength)) {
        outcome.typeLength = lengthFieldFor(doc, g.edge, *setting);
        done();
        return outcome;
    }
    // Nothing sets this edge's length yet (a T-shirt's shoulder, or an edge whose
    // corners were dragged), or the tool wants one of its own: give it one, as
    // long as it is now, and type that. On a symmetric panel it is made for the drawn side.
    const auto given = session.run(typingIn(session), GiveEdgeLength{g.panel, g.edge});
    if (!taken(given, outcome)) {
        return outcome;  // the tool stays, to try another edge
    }
    done();
    outcome.typeLength = lengthFieldFor(session.document(), g.edge, LengthSetting{given->layer, FieldId{0}});
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const UseShapeLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) {
        return outcome;
    }
    show(doc, g.panel);
    if (!ownLengthsOf(doc, g.panel, drawnSide(doc, g.panel, g.edge).edge).empty()) {
        if (!taken(session.run(typingIn(session), RemoveEdgeLength{g.panel, g.edge}), outcome)) {
            // The edge's own length stays what is typed.
            if (const std::optional<LengthSetting> now = lengthSetBy(doc, session.editor().shapes(), g.panel, g.edge)) {
                outcome.typeLength = lengthFieldFor(doc, g.edge, *now);
            }
            return outcome;
        }
    }
    // The shape's setting gives the edge its length again, as long as it was when it was given up.
    if (const std::optional<LengthSetting> setting = lengthSetBy(session.document(), session.editor().shapes(), g.panel, g.edge)) {
        outcome.typeLength = lengthFieldFor(session.document(), g.edge, *setting);
    } else {
        outcome.notice =
            "Its corners were moved, so this edge's length is not the shape's setting now. Give it a length of its own, or change the shape's.";
    }
    return outcome;
}

//----------------------------------------------------------------------------
// Panels deleted, copied, pasted, added beside and sewn as others.

namespace {

// "2 seams sewn as on front.": what was sewn for as many `panels` as follow or copy (`how`) others, `source`
// being the first one's.
std::string sewnAsOn(std::size_t seams,
                     std::size_t panels,
                     const std::string& source,
                     Follow how = Follow::Instance) {
    return std::format("{} {} sewn as on {}.", seams, seams == 1 ? "seam" : "seams",
                       panels == 1           ? source
                       : how == Follow::Copy ? "the panels they copy"
                                             : "the panels they follow");
}

}  // namespace

std::vector<PanelId> Drafting::add(Session& session,
                                   const DuplicatePanels& command,
                                   Outcome& outcome,
                                   std::optional<Edit> edit) {
    const Answer<DuplicatePanels> made = edit ? session.run(*edit, command) : session.run(command);
    if (!taken(made, outcome)) {
        return {};
    }
    m_selection = {made->panels.front(), {}, {made->panels.begin() + 1, made->panels.end()}};
    if (made->seams > 0) {
        outcome.notice = sewnAsOn(made->seams, command.panels.size(), session.document().get(command.panels.front()).name, command.how);
    }
    return made->panels;
}

Outcome Drafting::on(Session& session,
                     const AddBeside& g) {
    Outcome outcome;
    if (!session.document().contains(g.source)) {
        return outcome;
    }
    add(session, DuplicatePanels{.panels = {g.source}, .how = g.how}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DeletePanel& g) {
    Outcome outcome;
    if (!session.document().contains(g.panel)) {
        return outcome;
    }
    if (taken(session.run(DeletePanels{{g.panel}}), outcome)) {
        drop(g.panel);
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DeleteSelection& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!m_selection.seams.empty()) {
        const Edit all = session.begin();  // however many, one undo step
        for (const SeamId seam : m_selection.seams) {
            if (doc.contains(seam)) {
                taken(session.run(all, RemoveSeam{seam}), outcome);
            }
        }
        session.commit(all);
        m_selection.seams.clear();
        return outcome;
    }
    if (!m_selection.edges.empty()) {
        refuse(outcome, "Delete does not remove an edge. To take out a point you added, press 1, click its corner and press Delete.");
        return outcome;
    }
    if (!m_selection.lines.empty()) {
        refuse(
            outcome,
            "Delete does not remove a line. To take a crease away, double-click it and press Delete on its card; to take a line out, remove its layer under Layers in the Attribute Editor.");
        return outcome;
    }
    const std::vector<PanelId> panels = selectedInOrder(doc, m_selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing is selected. Click a panel, some of its corners or a seam, and press Delete again.");
        return outcome;
    }
    if (g.wholePanels || m_selection.corners.empty()) {
        if (taken(session.run(DeletePanels{panels}), outcome)) {
            for (const PanelId panel : panels) {
                drop(panel);
            }
        }
        return outcome;
    }
    const DeleteCorners remove{m_selection.corners};
    if (const auto done = session.run(remove); !done) {
        refuse(outcome, done.error());  // a sentence that says what to do instead
        if (const auto no = remove.refusal(doc)) {
            outcome.openLayer = no->layer;
        }
    } else {
        m_selection.corners.clear();
        letGoOfABarePanel();
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const CopySelection&) {
    Outcome outcome;
    const Document& doc = session.document();
    const std::vector<PanelId> panels = selectedInOrder(doc, m_selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing to copy. Click a panel first, then press Ctrl+C.");
        return outcome;
    }
    m_copied = panels;
    outcome.notice = panels.size() == 1
                         ? std::format("Copied {}. Press Ctrl+V to paste it where the pointer is.", doc.get(panels.front()).name)
                         : std::format("Copied {} panels. Press Ctrl+V to paste them where the pointer is.", panels.size());
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const DuplicateSelection& g) {
    Outcome outcome;
    const std::vector<PanelId> panels = selectedInOrder(session.document(), m_selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing to duplicate. Click a panel first, then press Ctrl+D.");
        return outcome;
    }
    add(session, DuplicatePanels{.panels = panels, .how = g.how}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const PastePanel& g) {
    Outcome outcome;
    if (g.phase != DragPhase::Begin) {
        // The copies follow the pointer from where they were pasted.
        if (!m_carried || !g.at) {
            return outcome;
        }
        const MovePanels follow{m_carried->panels, *g.at - m_carried->at};
        taken(session.preview(dragIn(session), follow), outcome);
        return outcome;
    }
    if (m_copied.empty()) {
        refuse(outcome, "Nothing has been copied. Select a panel and press Ctrl+C first.");
        return outcome;
    }
    // Panels deleted since they were copied are left out.
    const std::size_t copiedBefore = m_copied.size();
    std::erase_if(m_copied, [&](PanelId panel) { return !session.document().contains(panel); });
    if (m_copied.empty()) {
        refuse(outcome, copiedBefore == 1 ? "The panel that was copied is gone. Select a panel and press Ctrl+C again."
                                          : "The panels that were copied are gone. Select a panel and press Ctrl+C again.");
        return outcome;
    }
    const std::vector<PanelId> made =
        add(session, {.panels = m_copied, .how = Follow::Copy, .at = g.at}, outcome, g.at ? std::optional(dragIn(session)) : std::nullopt);
    if (g.at && !made.empty()) {
        m_carried = Carried{made.front(), made, *g.at, 0.0};
    }
    return outcome;
}

Outcome Drafting::on(Session& session,
                     const SewAsSource&) const {
    Outcome outcome;
    const Document& doc = session.document();
    std::vector<PanelId> instances;
    PanelId followed{};  // by the first of them
    for (const PanelId panel : selectedInOrder(doc, m_selection)) {
        if (const auto instance = doc.instanceOf(panel)) {
            if (instances.empty()) {
                followed = instance->source;
            }
            instances.push_back(panel);
        }
    }
    if (instances.empty()) {
        refuse(outcome, "Select an instance first: only a panel that follows another can be sewn as that one is.");
        return outcome;
    }

    const auto sewn = session.run(SewInstances{instances});
    if (!sewn) {
        refuse(outcome, sewn.error());
        return outcome;
    }
    outcome.notice = sewnAsOn(sewn->seams, instances.size(), session.document().get(followed).name);
    if (sewn->left > 0) {
        outcome.notice += std::format(
            " {} left out: the instance's edge is sewn to something else already. Remove that seam first to sew it as the source is.",
            sewn->left == 1 ? "One seam is" : std::format("{} seams are", sewn->left));
    }
    return outcome;
}

}  // namespace twintailor::session
