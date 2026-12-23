#pragma once
// The 2D table: every panel's outline where the table has it, seams in
// blue with a notch across each part a fifth of the way from where it starts,
// dashed lines from the start and the end of each sewn edge to where they meet
// the other side, the selected panel in amber, mirror axes in pink, and the
// spot of the cloth pressed last in 3D as a blue dot. The seam
// under the pointer, the selected seams (wider, with amber dashed lines) and
// the one being sewn show their second side in green, and, where they have
// several pieces sewn to each other, every other piece darker and each piece's
// number on both sides; View > All stitch
// lines shows a stitch line every 2 cm of every seam. With the Select
// tool (Q) a panel is chosen and dragged, its corners and curve handles are
// dragged (a drag from empty table draws a box that selects the corners in
// it, Shift adds them to the ones selected, and a click on empty table
// chooses nothing; Shift held while a corner is dragged keeps it on the x
// or y it first moved along, Ctrl snaps the other to the grid; so do a
// panel, a curve handle and the move gizmo's middle). Shift- or Ctrl-click adds a panel to the selection or takes it out. A box dragged on
// empty table selects the panels it touches (Shift or Ctrl adds them), or, if
// one panel is selected and the box touches only that one, its corners. Drag
// one of several selected panels, or their gizmo, and they all move or turn. A
// double-click on an edge, or a click with the Length tool, opens a box on
// its length label to type it (Enter keeps it, Esc leaves it). Move (W), Rotate (E) and Scale
// (R) do the same and show their gizmo on the selected panel
// (session/TableGizmo): its arrows move it, its ring turns it about its
// middle, its handles scale it.
// The drawing tools work here too: Rectangle and Circle are dragged out,
// Ring is a click, Point, Curve, Mirror and Sew click edges (Sew walks the
// first edge from the end nearer its click and the second the way that sews
// the two straight, and the start of one meets the start of the other, shown
// before the second click), Sew several clicks the edges of one side in order,
// Enter, then those of the other, and Enter sews; every edge after the first
// runs the way that sews the seam straight, and edges of one panel that meet
// are sewn in the order the seam walks them, whatever order they were clicked in (a click on
// an edge a chosen stretch passes turns that stretch round, Backspace or Ctrl+Z
// takes the last back); chosen with one seam selected, it opens that seam, and Enter puts
// the changed seam in its place. In both Sew
// tools a press on an edge dragged along the outline takes only the part
// dragged over, past corners too, the way it was dragged; its ends snap to
// corners and the middles of edges. Line clicks two points on one outline, Cut
// and Split click an internal line, and Crease an internal line or a pleat's
// fold, which is lit under the pointer, and opens its crease's card.
// In the other modes (session::SelectionMode) a click or a box takes corners of
// any panels, which drag at once, or edges and the lines inside the panels, a
// pleat's folds too, or seams, and the one under the pointer is ringed or lit.
// In the edge mode a double-click on a line with a crease, or on a pleat's
// fold, opens the crease's card; on any other line it types its length. A box takes what it touches, and what it would take
// shows while it is held (boxTakes). With one seam selected in the seam mode, a
// click on one of its notches turns that stretch round, and the grip at a
// stretch's start or end dragged along the outline moves that end (seamHandles).
// Holding Ctrl snaps to the grid; F frames what is selected (corners, else
// edges and lines, else seams, else panels), or every panel where nothing is;
// Esc drops what is half done, and then goes back to the panel mode. Delete removes the selected corners that were added with the
// Point tool, or, with no corner selected, the selected panel; Ctrl+C
// remembers the selected panel, Ctrl+V pastes a copy with its middle under
// the pointer, and Ctrl+D duplicates it beside the original. The keys work
// while the table has the focus (a click on it gives it). It only reports
// what the user did: the window hands each gesture to session::Drafting.
//
//   table->show(doc, shapes, selected, corners, drafting.tool, others, drafting.selection.seams, drafting.mode(), drafting.selection.edges,
//               drafting.selection.lines);
//   connect(table, &TableView::gestured, [&](const session::Gesture& g) { ... });

#include <QImage>
#include <QWidget>
class QLineEdit;
class QPainter;
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Pattern.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/Lengths.h"
#include "twintailor/session/TableCorners.h"
#include "twintailor/session/TableEdges.h"
#include "twintailor/session/TableGizmo.h"
#include "twintailor/session/TableSeams.h"
#include "twintailor/session/Tools.h"
#include "twintailor/ui/PleatsCard.h"
#include "twintailor/ui/CreaseCard.h"
#include "twintailor/ui/ShapeCard.h"
#include "twintailor/ui/DartCard.h"
#include "twintailor/ui/CornerCard.h"
#include "twintailor/ui/PointCard.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::sim {
struct ClothMesh;
}  // namespace twintailor::sim

namespace twintailor::ui {

class LengthCard;
class NameCard;

class TableView : public QWidget {
    Q_OBJECT
public:
    explicit TableView(QWidget* parent = nullptr);
    // What to show, and with which tool: another tool than before drops what was half done.
    // `selected` is the panel with handles and gizmo; `others` are panels selected with it. `inactive` are the
    // deactivated panels (Session::inactivePanels), drawn faded; `frozen` the frozen ones, drawn frosted.
    void show(const Document& doc, const Result& shapes, std::optional<PanelId> selected, const std::vector<session::PanelCorner>& corners, session::Tool tool,
              const std::vector<PanelId>& others = {}, const std::vector<SeamId>& seams = {},
              session::SelectionMode mode = session::SelectionMode::Panel, const std::vector<PanelEdge>& edges = {}, const std::vector<PanelLine>& lines = {},
              const std::vector<PanelId>& inactive = {}, const std::vector<PanelId>& frozen = {});
    // The cloth mesh to draw over the panels, or none. The table keeps a share of it.
    void setMesh(std::shared_ptr<const sim::ClothMesh> mesh);
    bool meshShown() const { return mesh_ != nullptr; }
    // The spot of the cloth pressed last in 3D (Drafting::clothSpot): a blue dot on the same spot of the flat
    // panel, as the 3D view has one on the cloth, so that it says which side of the panel faces the eye
    // there. None: no dot.
    void showClothSpot(std::optional<session::ClothSpot> spot);
    // Asks the user to click an edge, corner or line of one panel, for a
    // layer's reference: the candidates are what that layer could use, in
    // the panel's own coordinates. Empty: nothing is being chosen.
    struct Choice {
        enum class Kind { Edge, Corner, Line };
        PanelId panel;
        Kind kind{};
        Pattern candidates;
    };
    void choose(std::optional<Choice> choice);
    bool choosing() const { return choosing_.has_value(); }
    void fit();     // every panel in view
    // Whether the grid is drawn; snapping to it with Ctrl works either way.
    void setGridShown(bool shown);
    // Whether every edge of every panel shows its length, or only those of the chosen panel and the selected edges.
    void setLengthsShown(bool shown);
    bool lengthsShown() const { return lengthsShown_; }
    bool gridShown() const { return gridShown_; }
    // An arrow on every panel along its fabric's warp (View > Grain on the table).
    bool grainShown() const { return grainShown_; }
    void setGrainShown(bool shown);
    // The arrow's two ends on the screen, the one the warp points at first; none while it is not shown.
    std::optional<std::array<QPointF, 2>> grainArrow(PanelId panel) const;
    // Whether every seam is drawn in full, with which way it runs, what meets, a stitch line every 2 cm and the
    // numbers of its stretches (View > Every seam in full). Otherwise a seam is drawn in its colour, with which
    // way it runs, only while it touches a selected panel, is selected or under the pointer, or seams are picked
    // or sewn; the others are plain edges, and only the seams in colour say how much longer one side is. What
    // meets, the dashed lines between the two sides, only the selected seams and the one under the pointer show.
    void setAllSeamsShown(bool shown);
    bool allSeamsShown() const { return allSeamsShown_; }
    bool drawnInFull(SeamId seam) const;
    bool drawsLinksOf(SeamId seam) const;
    // For tests: what the uneven seams drawn in full say, beside their longer side, as "+2 cm".
    const std::vector<std::pair<SeamId, QString>>& longerSides() const { return longerSides_; }
    // For tests: the stitch lines drawn now.
    std::vector<std::pair<Vec2, Vec2>> stitchLines() const;
    // For tests: the grid's step as written in the corner, where the length
    // labels were last painted, and the links between the ends of each seam.
    QString gridKey() const;
    const std::vector<std::pair<QRectF, EdgeRef>>& lengthLabels() const { return lengthLabels_; }
    // For tests: where each panel's name was painted. A length label keeps clear of them.
    const std::vector<std::pair<QRectF, PanelId>>& nameBoxes() const { return nameBoxes_; }
    // The lengths painted beside the edges of the other panels, and in the edge mode of all of them; and the
    // total of the selected edges, when there are several.
    const std::vector<std::pair<QRectF, PanelEdge>>& edgeLabels() const { return edgeLabels_; }
    const std::optional<QRectF>& edgeTotal() const { return edgeTotal_; }
    const std::vector<std::pair<QRectF, LineRef>>& lineLabels() const { return lineLabels_; }
    std::vector<std::pair<Vec2, Vec2>> seamLinks() const;
    // With a Sew tool, the links of the seam a click would make, or that a drag
    // of a seam's end makes. Else empty.
    std::vector<std::pair<Vec2, Vec2>> previewLinks() const;
    // A whole edge as the Sew tool takes it: from the end nearer where it was clicked (`along`: 0 at its start, 1 at its end).
    static SeamStretch sewnFrom(const PanelEdge& edge, double along);
    // Stretches being sewn, as the table would have their seam.
    session::TableSeam placedSeam(const std::vector<SeamStretch>& a, const std::vector<SeamStretch>& b) const;
    // In the seam mode, with one seam selected, its handles on the screen: the notch of each part (a click turns its
    // stretch round) and the grips at each stretch's start and end, bars across the edge (dragged along the outline,
    // they move that end). The grips first.
    struct SeamHandle {
        enum class Kind { Notch, Start, End } kind;
        bool sideB = false;
        std::size_t stretch = 0;  // of its side, counted from 0
        QPointF at;               // where it is on the screen
        QPointF along{1, 0};      // the way the edge runs there, one pixel long
    };
    std::vector<SeamHandle> seamHandles() const;
    // The edges lit as the selected seams', as points on the table.
    std::vector<std::vector<Vec2>> litSeamEdges() const;
    // The seam whose card the pointer is on in a dock: its edges and links are
    // drawn brighter. Empty: none.
    void lightSeam(std::optional<SeamId> seam);
    // What a layer pointed at in a dock does: drawn lit over the panels until it is lit again with nothing.
    void lightLayer(session::LitByLayer lit);
    const session::LitByLayer& litLayer() const { return litLayer_; }
    // The edges drawn so, and those of the seam a click on the table would take.
    std::vector<std::vector<Vec2>> pointedSeamEdges() const;
    // Where the pointer was last on the table, in the table's pixels.
    QPointF pointer() const { return pointer_; }
    // Where an edge's middle, a corner or a line's middle is on the table, in the table's pixels: where a
    // refusal about it is said. None when it is not drawn.
    std::optional<QPointF> placeOf(const std::variant<PanelEdge, session::PanelCorner, PanelLine>& about) const;
    // What is written in red under a panel: the problems of its layers.
    std::vector<QString> problemsUnder(PanelId panel) const;
    // Where the ring is that shows which corner or handle a press would take hold of.
    std::optional<QPointF> ringed() const { return offered_; }
    // The edge a click would take in the edge mode; or the line inside a panel, a pleat's fold too, where no edge is near.
    std::optional<PanelEdge> pointedEdge() const { return pointedEdge_; }
    std::optional<PanelLine> pointedLine() const { return pointedLine_; }
    // What letting go of the box held on the table would select, which is lit while it is held.
    // Empty with no box, and for one that would change nothing.
    std::optional<session::Gesture> boxTakes() const;
    void cancel();  // forgets a drag in progress
    // Undo while a Sew tool has edges chosen takes back the last one chosen, as Backspace does, and not a change
    // of the pattern. False: no edge is chosen, and undo is the document's.
    bool takeBack();
    bool sewing() const { return (tool_ == session::Tool::Sew && sewFrom_) || (tool_ == session::Tool::SewSeveral && sewing_); }
    // With a Sew tool, the seam a click would make, with the edge under the pointer (the first edge walked from the
    // end nearer the pointer, every other the way that sews the seam straight); or the selected seam as a
    // drag of one of its ends makes it. The 3D view shows it (render::SceneOptions::sewing); sewingChanged says
    // when it is another.
    std::optional<Seam> sewingNow() const;
    // Opens a bar by an edge's length label with `text` in it, to type the length (see LengthCard).
    // Every edit is reported (lengthEdited), so that the window can show the result as it is typed; the
    // table shows the outline as it was beside it, dashed, and how far the ends moved. Enter or apply
    // reports lengthCommitted; Escape or a click elsewhere, lengthCancelled. For an edge's own length
    // the table also draws three anchors on the edge: a click on one says which stays put.
    void typeLength(const session::Outcome::LengthField& what, const QString& text);
    QLineEdit* lengthEditor() const;
    // What is written beside the pointer while something is dragged, "+3.0, +0.0 cm  x only"; empty with no drag.
    [[nodiscard]] QString readout() const { return readout_; }
    LengthCard* lengthCard() const { return card_; }
    QString anchorWord(SetLength::Keeping keeping) const;
    // Where that anchor is on the screen, and so where it is clicked; the origin when none is shown.
    QPointF anchorPosition(SetLength::Keeping keeping) const;
    // The length being typed, while the bar is open; the window closes the bar when what it is for is gone.
    const std::optional<session::Outcome::LengthField>& lengthBeingTyped() const { return typing_; }
    void closeLength();
    // A length just named is asked for a better name, in a bar by its label. The window renames it (nameChosen),
    // or says why it cannot (showNameProblem) and the bar stays; keeping the name (Escape, a click elsewhere)
    // is nameKept. closeName closes the bar when the window took the name.
    void nameLength(const session::Outcome::NameField& what);
    void closeName();
    void showNameProblem(const QString& problem);
    QLineEdit* nameEditor() const;
    NameCard* nameCard() const { return nameCard_; }
    // Pleats just added are asked for their numbers and kind, in a card by their edge (see PleatsCard), whose
    // arrows point the ways the edge runs on the screen. The window answers the card's signals; a click
    // elsewhere on the table keeps the pleats.
    void openPleats(const session::Outcome::PleatsField& what, PleatsCard::Shown shown);
    PleatsCard* pleatsCard() const { return pleatsCard_; }
    // A point that is double-clicked is asked for its place on its edge, in a card (see PointCard) whose
    // arrows point to the edge's two corners on the screen. The card stays beside where the point was when
    // it opened, so that it does not move under the pointer as the point does. The window answers the
    // card's signals; a click elsewhere on the table keeps what was set.
    void openPoint(const session::Outcome::PointField& what, PointCard::Shown shown);
    PointCard* pointCard() const { return pointCard_; }
    // Any other corner that is double-clicked is asked where it is to be on the table, x and y, in a card
    // (see CornerCard) beside where it was when the card opened. The window answers the card's signals; a
    // click elsewhere on the table keeps what was typed.
    void openCorner(const session::Outcome::CornerField& what);
    CornerCard* cornerCard() const { return cornerCard_; }
    // A dart just added, or one whose corner is double-clicked, is asked for its numbers and its kind of
    // legs, in a card (see DartCard) beside its opening, which stays where it opened. The window answers
    // the card's signals; a click elsewhere on the table keeps the dart.
    void openDart(const session::Outcome::DartField& what, const DartCard::Shown& shown);
    DartCard* dartCard() const { return dartCard_; }
    // A crease the Crease tool has just made or clicked, or one whose line or pleat's fold is double-clicked in
    // the edge mode, is asked for its numbers in a card (see CreaseCard) beside the middle of its line, which
    // stays where it opened. The window answers the card's signals; a click elsewhere on the table keeps it.
    void openCrease(const session::Outcome::CreaseField& what, const CreaseCard::Shown& shown);
    CreaseCard* creaseCard() const { return creaseCard_; }
    // A shape just drawn with the Rectangle, Circle or Ring tool is asked for its numbers in a card (see
    // ShapeCard) under it, or over it where it `hangsDown` from where it was placed (a ring), so that it grows
    // away from the card. The card stays where it opened while the shape changes. The window answers its edits.
    void openShape(const session::Outcome::ShapeField& what, const ShapeCard::Shown& shown, bool hangsDown);
    ShapeCard* shapeCard() const { return shapeCard_; }
    // The point whose card is open, for the table to mark: its corner ringed, and how its place is
    // measured drawn inside the panel, an arrow from the corner it is measured from to its place on
    // the edge with the number beside it, and a dashed line from there to the point where it is moved.
    // In the panel's own coordinates. A press on that point drags it and leaves the card open.
    struct PointMeasure {
        PanelId panel;
        CornerRef corner;
        Vec2 from;      // the corner of the edge it is measured from
        Vec2 place;     // its place on the edge, before it is moved
        QString label;  // "8.3 cm"
        friend bool operator==(const PointMeasure&, const PointMeasure&) = default;
    };
    void showPointMeasure(std::optional<PointMeasure> measure);
    // Shows which end is kept as the document has it: the click on an anchor does not change what is
    // shown by itself, since the change may be refused.
    void showKeeping(SetLength::Keeping keeping);
    // What is wrong with what is typed, under the field; empty clears it.
    void showLengthProblem(const QString& problem);

    // Table point <-> widget pixel, for tests and gestures.
    QPointF toScreen(Vec2 tablePoint) const;
    Vec2 toTable(QPointF screen) const;
    double scale() const { return scale_; }
    // The selected panel's gizmo as it stands now, in table cm; empty with
    // Select, a drawing tool, or nothing selected. For tests.
    std::optional<session::TableGizmo> gizmo() const;
    // The gizmo as it is painted now: while its handle is dragged, one that moves goes with the panel
    // and one that turns or scales stays where it was taken hold of. For tests.
    std::optional<session::TableGizmo> gizmoDrawn() const;

signals:
    void gestured(const twintailor::session::Gesture& gesture);
    // An end of a panel's grain arrow dragged: Panel::grain as it is now.
    void grainDragged(twintailor::PanelId panel, double degrees, twintailor::session::DragPhase phase);
    void pointerAt(twintailor::Vec2 tablePoint);
    void told(const QString& why);     // why what was pressed cannot be dragged
    void hinted(const QString& next);  // what to do next, in a tool of two clicks
    void referencePicked(const twintailor::Reference& reference);
    void choosingDropped();  // Esc while choosing
    void lengthEdited(twintailor::OpId operation, twintailor::FieldId field, const QString& text);
    void lengthCommitted(twintailor::OpId operation, twintailor::FieldId field, const QString& text);
    void lengthCancelled();
    void nameChosen(twintailor::Param parameter, const QString& name);
    void nameKept();
    void keepingChosen(twintailor::OpId operation, twintailor::SetLength::Keeping keeping);
    // The table painted itself, which took that long (View > Developer).
    void painted(double milliseconds);
    // sewingNow is another than it was.
    void sewingChanged();

protected:
    // Every event, and then whether the seam being sewn changed with it.
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    // Shift or Ctrl pressed or let go while a box is held changes whether it adds.
    void keyOverBox(const QKeyEvent& event, bool down);
    // The box around what is selected: the corners, else the edges and lines, else the seams, else the panels.
    // None: nothing is.
    std::optional<Bounds> chosenBounds() const;
    void frameOn(const Bounds& box);  // this much of the table in view
    // Delete, copy, paste and duplicate; false for any other key.
    bool edit(const QKeyEvent& event);

    // A panel as drawn: its outline turned and moved to its place on the table.
    struct Drawn {
        PanelId panel;
        std::string name;
        Pattern pattern;  // in table coordinates
        std::vector<std::pair<Vec2, Vec2>> axes;
        bool instance = false;
        FabricColour cloth{};  // its fabric's front
        Vec2 place;       // the panel's place on the table
        double angle = 0; // its angle on the table, degrees
        double grain = 0; // Document::grainOf
        Vec2 pivot;       // where it turns about: the centre of its own box, on the table
        // Selected panel only: why a corner (by vertex) or a handle (by edge,
        // start then end) cannot be dragged; empty when it can.
        std::vector<std::string> cornerLocks;
        std::vector<std::pair<std::string, std::string>> handleLocks;
        // By edge: why the circle in the middle of an edge an arc layer bends cannot be dragged (empty when
        // it can); none for an edge with no such circle.
        std::vector<std::optional<std::string>> bulgeLocks;
        // Its edges' lengths, each with the formula that sets it, if one does, and the parameters that read it.
        std::vector<session::EdgeLength> lengths{};
        std::vector<session::LineLength> lineLengths{};  // and those of its lines
        // Its darts and their images, in table coordinates: the two ends of the opening and the tip; of a dart
        // inside the panel the ends of its widest place, its tail and its foot on the edge too.
        struct DrawnDart {
            Vec2 start, tip, end;
            std::optional<Vec2> tail{}, foot{};
            friend bool operator==(const DrawnDart&, const DrawnDart&) = default;
        };
        std::vector<DrawnDart> darts{};
        bool active = true;  // deactivated: it takes no part in the cloth, and is drawn faded
        bool frozen = false;
        std::vector<QString> problems{};  // what is wrong with its layers, each with its layer's name, written under it
        friend bool operator==(const Drawn&, const Drawn&) = default;
    };

    // What the pointer would take hold of on the selected panel.
    struct Grab {
        enum class Kind { Panel, Corner, Handle, Gizmo, Box, Bend, LineEnd } kind;
        PanelId panel;
        CornerRef corner{};
        EdgeRef edge{};
        bool endHandle = false;  // Handle, LineEnd: the one at the end, not the start
        Vec2 thingWasAt{};  // where the panel's place, the corner or the handle was
        session::TableHandle handle = session::TableHandle::Middle;  // the gizmo's handle taken hold of
        LineRef line{};  // LineEnd: the line it is an end of. Bend: the internal line whose middle was taken hold of; with none, `edge`'s
    };
    struct Drag {
        Grab grab;
        Vec2 pressedAt;
        QPointF pressedOnScreen;
        double angleWas = 0;
        bool moved = false;
        std::optional<session::TableGizmo> gizmo;  // the gizmo as it stood when it was taken hold of
        session::Along along = session::Along::Both;  // what is dragged held to one axis (Shift), once the pointer has chosen it
        // A press on a panel that is selected leaves the selection alone, so that a drag moves them all; what
        // a click (no drag) then does is told on release: Toggle takes the panel out (Shift or Ctrl), Replace
        // selects it alone.
        std::optional<session::Pick> onClick{};
        Pattern patternWas{};  // LineEnd: the panel as it was, whose corners and edges the end can be put on
        std::optional<Vec2> onto{};  // LineEnd: the corner or place on an edge it would be put on now
        bool adds = false;  // a box: Shift or Ctrl is down, so what it takes joins what is selected
    };

    // What a drawing tool would act on, under the pointer.
    struct Offer {
        PanelId panel;
        std::optional<EdgeRef> edge{};        // Curve, Mirror, Sew
        std::optional<session::ClickedPlace> place{};  // Point, Line: what a click would be about
        Vec2 placeAt{};                                // and where it is on the table
        std::optional<LineRef> line{};        // Cut, Split
        QString note{};                       // shown by the pointer: "26.0 cm", "40 % along"
        double along = 0.0;                   // Sew: how far along the edge the pointer is
    };

    const Drawn* chosen() const;
    const Drawn* drawnOf(PanelId panel) const;
    // The panel a place on the table is in; the selected one where they overlap.
    const Drawn* under(Vec2 at) const;
    // Places on the table, where they are on the screen.
    QPolygonF onScreen(std::span<const Vec2> points) const;
    // How far, in pixels, a place on the screen is from a point of the table, or from a line through several.
    double pixelsFrom(QPointF screen, std::span<const Vec2> shape) const;
    std::optional<Offer> offerAt(QPointF screen) const;
    void pressWithTool(QPointF screen, bool snapping);
    std::optional<Reference> choiceAt(QPointF screen) const;
    void paintChoice(QPainter& painter) const;
    void paintTool(QPainter& painter) const;
    // Select, Move, Rotate or Scale: the tools that select and drag on the table.
    bool selecting() const;
    // A click or a box takes corners, edges or seams; picking() is any of these, instead of panels.
    bool pickingCorners() const;
    bool pickingEdges() const;
    bool pickingSeams() const;
    bool picking() const { return pickingCorners() || pickingEdges() || pickingSeams(); }
    // What a click at a place on the table does, where there was no panel or corner to take hold of.
    void clickOn(Vec2 at, bool adding);
    // A box held, as it is drawn: what it takes is lit, and unless it adds to the selection,
    // what is selected is drawn as it will be without it.
    struct Held {
        session::Gesture takes;
        bool adds = false;
    };
    std::optional<Held> held() const;
    // Whether the corner is drawn filled: it is selected.
    bool isFilled(PanelId panel, const CornerRef& corner) const;
    // Every panel's corners, in the corner mode; the selected ones filled if they stay selected.
    void paintCorners(QPainter& painter, bool selectedStay) const;
    // The selected edges, and over them the one a click would take, or those a box would.
    void paintEdges(QPainter& painter, const std::optional<Held>& box) const;
    // In the edge mode: the length of each selected edge beside it, and beside the last the total of them all.
    // The lengths of the edges of every panel, but where `chosenIsLabelled` the chosen panel's, which are drawn already.
    QRectF clearOfNames(QRectF box, QPointF away) const;
    void paintEdgeLengths(QPainter& painter, std::vector<QRectF>& taken, bool chosenIsLabelled);
    void paintPointedSeams(QPainter& painter) const;
    void paintLitLayer(QPainter& painter) const;
    // A seam that folds the cloth, as a crease is marked, over each of its parts in the crease's colour: dashes for
    // a fold towards the front, dashes and dots for one towards the back, its angle by each part long enough on the
    // screen for it to be read.
    void paintSeamFolds(QPainter& painter) const;
    // Which way seams' parts run: a notch across each part a fifth of the way from where it starts. `twoSides`: the
    // second side's in green; `on`: else faded.
    void paintSeamWays(QPainter& painter, std::span<const session::TableSeam* const> seams, bool twoSides, bool on) const;
    // Which pieces of a seam's sides are sewn to each other, where there are several: every other piece darker, as
    // wide as `width`, and each piece's number on both sides. With View > Every seam in full, its stitch lines too.
    void paintMatching(QPainter& painter, const session::TableSeam& seam, bool twoSides, bool on, double width) const;
    // The seams that show their stitch lines: every one, or those pointed at and the selected ones.
    std::vector<const session::TableSeam*> stitchedSeams() const;
    // sewingNow as the table has it. Empty with nothing to show.
    std::optional<session::TableSeam> sewPreview() const;
    // Says sewingChanged when sewingNow is another than it last said.
    void tellSewing();
    std::optional<Seam> sewingTold_;
    // The stretch a click or a drag would take now: the part of the outline dragged over, or the edge under the pointer.
    std::optional<SeamStretch> candidate() const;
    // Sew several's sides with a stretch taken: added to the side being chosen, walked the way that sews the seam
    // straight unless it is the very first; or, clicked on an edge that a chosen stretch of either side passes, that
    // stretch turned round.
    std::array<std::vector<SeamStretch>, 2> sidesWith(const SeamStretch& stretch) const;
    // A side's stretches in the order the seam walks them: those of one panel that meet, one where the other ends,
    // run on into each other, wherever in the side they were clicked; the others stay in the order clicked.
    std::vector<SeamStretch> walkOrdered(const std::vector<SeamStretch>& side) const;
    // Whether a stretch chosen in Sew several, of either side, passes an edge: a click on that edge turns it round.
    bool chosenToSew(const PanelEdge& edge) const;
    // A stretch taken by a Sew tool: Sew's first or second, or one of Sew several's side.
    void take(const SeamStretch& stretch);
    // A press on an edge with a Sew tool, followed along the outline to the pointer.
    void dragAlongOutline(QPointF screen);
    // Sew several's Enter and Backspace; false for any other key, or with nothing chosen.
    bool sewingKey(const QKeyEvent& event);
    // What Sew several says to do next, with the lengths of both sides.
    QString sewingHint() const;
    // The seams drawn brighter: the one a click would take, one pointed at in a dock, and those a box would take.
    std::vector<const session::TableSeam*> pointedSeams() const;
    // Rings round the corners that a box would take; the panels it would take are filled as they are drawn.
    void paintTaken(QPainter& painter, const session::SelectCorners& takes) const;
    bool isLit(SeamId seam) const;
    void paintGizmo(QPainter& painter) const;
    void paintPointMeasure(QPainter& painter) const;
    void paintShapeMeasure(QPainter& painter) const;
    bool onThePointBeingSet(QPointF screen) const;
    // The gizmo's handle, a curve handle or a corner of the selected panel under a screen point;
    // `locked` says why when it is one that cannot be dragged.
    std::optional<Grab> grabAt(QPointF screen, std::string& locked) const;
    // The two ends of the line selected in the edge mode, when it is the only thing selected there: to be dragged.
    std::vector<Grab> lineEnds() const;
    std::optional<Grab> lineEndAt(QPointF screen) const;
    // Where an end of a line dragged to a screen point goes: a corner, the end of another line or a place on an
    // edge that is near, else `free`.
    session::ClickedPlace lineEndGoes(Drag& drag, QPointF screen, Vec2 free) const;
    std::optional<EdgeRef> edgeAt(QPointF screen) const;
    // The edge whose length is painted where the point is, when it is not the chosen panel's own label.
    std::optional<PanelEdge> edgeLabelAt(QPointF screen) const;
    Vec2 snapped(Vec2 point, bool snapping) const;
    double gridStep() const;
    bool gridShown_ = true;
    bool lengthsShown_ = true;
    bool grainShown_ = false;
    // An end of the arrow held, and the grain it has been turned to.
    struct GrainHeld {
        PanelId panel;
        bool tail = false;
        std::optional<double> to{};
    };
    std::optional<GrainHeld> grainHeld_;
    std::optional<GrainHeld> grainEndAt(QPointF screen) const;
    void turnGrain(GrainHeld& held, QPointF to, bool snapping);
    void paintGrain(QPainter& p) const;
    bool allSeamsShown_ = false;
    mutable std::vector<std::pair<SeamId, QString>> longerSides_;
    void paintLongerSides(QPainter& p, const std::vector<bool>& full) const;
    session::Links linksDrawn() const { return allSeamsShown_ ? session::Links::Drawn : session::Links::NotDrawn; }  // `full`: whether each seam is drawn in full
    bool drawnInFull(const session::TableSeam& seam, std::span<const session::TableSeam* const> pointed) const;
    // The table's floor: the background and the grid. Drawn once and painted
    // again as long as the view does not move. Its hundreds of lines cost more
    // than everything else on the table together (16 ms on a 4K table), and
    // every mouse move paints the table again.
    struct Floor {
        QImage image;
        QSize size;
        qreal ratio = 0.0;
        Vec2 centre{0, 0};
        double scale = 0.0;
        bool grid = false;
    };
    void paintFloor(QPainter& painter);
    Floor floor_;
    // `oneAxis`: Shift is down, so a corner goes along x or y only.
    void dragTo(QPointF screen, bool snapping, bool oneAxis, bool released);

    std::vector<Drawn> drawn_;
    std::vector<session::TableSeam> seams_;  // every seam, where the table has it
    std::vector<SeamId> chosenSeams_;
    session::SelectionMode mode_ = session::SelectionMode::Panel;
    std::optional<SeamId> hovered_;  // the seam a click would take
    std::optional<SeamId> lit_;      // the seam pointed at in a dock (lightSeam)
    std::optional<SeamId> seamNear_;  // in the panel mode, the seam under the pointer: drawn in full
    session::LitByLayer litLayer_;   // what the layer pointed at in a dock does (lightLayer)
    std::vector<session::TableCorner> allCorners_;  // every corner, in the corner mode only
    std::vector<session::TableEdge> edges_;         // every edge, in the edge mode only
    std::vector<PanelEdge> chosenEdges_;
    std::optional<PanelEdge> pointedEdge_;
    std::vector<session::TableLine> lines_;         // every line inside a panel, a pleat's folds too, in the edge mode only
    std::vector<PanelLine> chosenLines_;
    std::optional<PanelLine> pointedLine_;
    // Where the length labels were painted, for a double-click on one.
    std::vector<std::pair<QRectF, EdgeRef>> lengthLabels_;
    std::vector<std::pair<QRectF, LineRef>> lineLabels_;  // and of the distance between the ends of a line
    std::vector<std::pair<QRectF, PanelId>> nameBoxes_;  // where the panels' names were painted
    std::optional<QRectF> edgeTotal_;  // where the total of the selected edges was painted: a click on it takes nothing
    std::vector<std::pair<QRectF, PanelEdge>> edgeLabels_;  // where the other lengths were painted: a click on one keeps the selection
    LengthCard* card_ = nullptr;
    NameCard* nameCard_ = nullptr;
    PleatsCard* pleatsCard_ = nullptr;
    PointCard* pointCard_ = nullptr;
    struct CardPlace {
        Vec2 by;           // on the table
        QPointF outward;   // on the screen
        // What the card sets, the thing itself first (a dart's box, then those of the panel's other darts and
        // of their images; a point), on the table as it was when the card opened. The card covers none of it.
        std::vector<Bounds> clearOf{};
    };
    std::optional<CardPlace> pointCardPlace_;  // where the point was when its card opened
    CornerCard* cornerCard_ = nullptr;
    std::optional<CardPlace> cornerCardPlace_;  // where the corner was when its card opened
    DartCard* dartCard_ = nullptr;
    std::optional<CardPlace> dartCardPlace_;   // where the middle of the dart's opening was when its card opened
    CreaseCard* creaseCard_ = nullptr;
    ShapeCard* shapeCard_ = nullptr;
    // The Cut tool's line, clicked, while the piece that stays is chosen with the next click; and the side the
    // pointer is on, which would stay.
    struct Cutting {
        PanelId panel;
        LineRef line;
        std::optional<Cut::Side> keep{};
    };
    std::optional<Cutting> cutting_;
    std::optional<CardPlace> shapeCardPlace_;  // by the shape as it was drawn
    std::optional<CardPlace> creaseCardPlace_;  // where the middle of the crease's line was when its card opened
    std::optional<PointMeasure> pointMeasure_;
    std::optional<session::Outcome::NameField> naming_;  // the length being asked a name for, while its bar is open
    std::optional<session::Outcome::LengthField> typing_;  // the length being typed, while the bar is open
    Pattern ghost_;                                        // the panel as it was when the bar opened
    // The three places on the edge being typed where an end can be kept, and where to click on them
    // (on the edge, or in a row beside it when the edge is short on the screen).
    struct Anchors {
        std::array<QPointF, 3> at;      // on the edge: the end that comes first on the screen, the middle, the other
        std::array<QPointF, 3> target;  // where each is drawn and clicked
        std::array<SetLength::Keeping, 3> keeps{};
        std::array<QString, 3> word;    // "Left", "Midpoint", "Right" (or Top, Bottom for an edge that runs up)
        bool beside = false;
        QPointF outward;    // away from the panel, as a unit step on the screen
    };
    std::optional<Anchors> anchors() const;
    std::optional<SetLength::Keeping> anchorAt(QPointF screen) const;
    void paintLengthEdit(QPainter& p);
    // Each pleat of a panel: the cloth it hides darker, its visible fold dashed, the line it is laid on
    // dotted, and an arrow from the one to the other a little in from the pleated edge; the hip line, if
    // the pleats have one, in teal, with how wide the panel is there folded.
    void paintPleats(QPainter& p, const Pattern& pattern, const QPolygonF& outline, const QColor& cloth) const;
    static QColor clothOf(const Drawn& d);  // its fabric's front, faded when the panel is off
    void placeEditor();  // by the label of the edge being typed, once the labels have places
    void placeNameCard();  // under the label of the edge being named
    void placePleatsCard();  // beside the edge being pleated, away from its panel
    void placePointCard();   // beside where the point was when its card opened, away from its panel
    void placeCornerCard();  // beside where the corner was when its card opened, away from its panel
    void placeDartCard();    // beside where the dart's opening was when its card opened, away from its panel
    void placeShapeCard();   // where the shape's card opened
    void placeCreaseCard();  // beside where the middle of the crease's line was when its card opened
    // The side of the line being cut that the pointer is on, inside the panel; none off it.
    std::optional<Cut::Side> sideOfCut(QPointF screen) const;
    void paintCutAway(QPainter& painter) const;  // the line being cut, and the cloth that would go shaded
    // Each dart's middle line, dashed from its opening to its tip; on the selected panel also how wide
    // and how deep it is.
    void paintDarts(QPainter& painter) const;
    // A card put by `anchor` on the screen, a step `outward` from it, inside the table.
    // Puts a card beside `anchor` on the screen, on the `outward` side, inside the view. Every card on the table
    // is placed by this. `clearOf` is what the card sets, on the table, the thing itself first: where the view's
    // border would push the card back over any of it, the card goes on the first other side of the first
    // (right, left, below, above) where it covers none.
    void placeBeside(QWidget& card, QPointF anchor, QPointF outward, std::span<const Bounds> clearOf = {});
    std::optional<PanelId> selected_;
    std::vector<session::PanelCorner> corners_;
    std::vector<PanelId> others_;  // selected with `selected_`: drawn as selected
    Vec2 groupPivot_{};            // the middle of all the selected panels, where their gizmo stands
    bool isSelected(PanelId panel) const;
    // Several panels are selected: they are moved and turned together, and have no corners or lengths of their own to work on.
    bool grouped() const { return !others_.empty(); }
    std::shared_ptr<const sim::ClothMesh> mesh_;
    std::optional<session::ClothSpot> clothSpot_;
    session::Tool tool_ = session::Tool::Select;
    Vec2 centre_{0, 0};   // the table point in the middle of the widget
    double scale_ = 4.0;  // pixels per cm
    bool fitted_ = false;
    QPointF panFrom_;

    std::optional<Drag> drag_;
    std::optional<QPointF> offered_;  // the grab the pointer is over, to ring it
    std::optional<session::TableHandle> gizmoOffered_;  // the gizmo's handle the pointer is over, to light it
    QString readout_;                 // what a drag is doing: "+1.5, -2.0 cm", "30.0°"
    QPointF pointer_;
    bool pasting_ = false;  // pasted panels follow the pointer until a click puts them down
    bool pointerInside_ = false;  // the pointer has moved over the table and not left it since

    // A layer's reference being chosen: what can be clicked, where it is on the table (a corner is one
    // point, an edge or a line is the points it goes through).
    struct Candidate {
        Reference reference;
        std::vector<Vec2> shape;
        friend bool operator==(const Candidate&, const Candidate&) = default;
    };
    std::optional<std::vector<Candidate>> choosing_;
    std::optional<Reference> choiceOffered_;

    // A drawing tool's work in progress.
    std::optional<Offer> offer_;          // what the pointer is over
    std::optional<Vec2> drawFrom_;        // Rectangle, Circle: where the drag began, on the table
    std::optional<SeamStretch> sewFrom_;  // Sew: the first stretch
    // A Sew tool's press on an edge: a click takes the whole edge, from the end nearer it; a drag along the outline
    // takes the part dragged over, the way it went round once the pointer had moved.
    struct AlongOutline {
        PanelId panel;
        OnEdge from, to;
        double along = 0.0;  // where on the edge it was pressed, 0 at its start
        QPointF pressedOnScreen;
        std::optional<bool> forwards;
    };
    std::optional<AlongOutline> alongOutline_;
    // Sew several: the stretches chosen, each side in the order clicked; the second side once Enter finished the
    // first; and the seam they change, when a selected seam was opened.
    struct Sewing {
        std::array<std::vector<SeamStretch>, 2> sides;
        bool second = false;
        std::optional<SeamId> replacing{};
    };
    // Whether a seam is drawn as the document has it: not while it is open in Sew several, nor while an end of it is dragged.
    bool drawnAsSewn(SeamId seam) const;
    std::optional<Sewing> sewing_;
    // In the seam mode, with one seam selected: that seam as the document has it. Its notches and the grips at its
    // stretches' ends are handles: a click on a notch turns that stretch round, a grip is dragged along the outline.
    struct SelectedSeam {
        SeamId id;
        Seam seam;
    };
    std::optional<SelectedSeam> selectedSeam_;
    std::optional<SeamHandle> seamHandleAt(QPointF screen) const;
    // The grips at the ends of a seam's stretches.
    std::vector<SeamHandle> endsOf(const session::TableSeam& seam) const;
    // A grip held, and where on the outline it has been dragged to.
    struct EndHeld {
        SeamHandle handle;
        QPointF pressedOnScreen;
        std::optional<OnEdge> to{};
    };
    std::optional<EndHeld> endHeld_;
    // The selected seam with the held end where it has been dragged to, or with a stretch turned round.
    std::optional<Seam> seamAsHeld() const;
    std::optional<Seam> seamTurnedAt(const SeamHandle& notch) const;
    // The place on a panel's outline nearest a place on the screen; the ends and middles of edges snap within a few pixels.
    std::optional<OnEdge> outlinePlaceAt(const Drawn& d, QPointF screen) const;
    struct LineStart {
        PanelId panel;
        session::ClickedPlace place;
        Vec2 at;  // where it is on the table
    };
    std::optional<LineStart> lineFrom_;  // Line: the first end
    // The Dart tool's press inside a panel, told on release: let go where it was pressed it is a click, and the
    // dart has its usual size there; dragged, the dart is drawn from where it was pressed to the pointer.
    struct DartDrawn {
        PanelId panel;
        Vec2 from;                // on the table
        std::optional<Vec2> to;   // once the pointer has moved
        bool snapping = false;    // Ctrl is down: square to its edge, or leaning 45 degrees
        QPointF pressedOnScreen;
    };
    std::optional<DartDrawn> dartDrawn_;
};

} // namespace twintailor::ui
