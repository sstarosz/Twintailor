#pragma once

#include <cstdint>
#include <QImage>
#include <QWidget>
class QLineEdit;
class QPainter;
#include <array>
#include <map>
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

namespace twintailor::cloth {
struct ClothRestShape;
}  // namespace twintailor::cloth

namespace twintailor::ui {

class LengthCard;
class NameCard;

class TableView : public QWidget {
    Q_OBJECT
public:
    explicit TableView(QWidget* parent = nullptr);
    // What to show, and with which tool: another tool than before drops what was half done.
    // `selected` is the panel with handles and gizmo; `others` are panels selected with it. `inactive` are the
    // deactivated panels (SimulationMode::Deactivated), drawn faded; `frozen` the frozen ones, drawn frosted.
    void show(const Document& doc,
              const Result& shapes,
              std::optional<PanelId> selected,
              const std::vector<session::PanelCorner>& corners,
              session::Tool tool,
              const std::vector<PanelId>& others = {},
              const std::vector<SeamId>& seams = {},
              session::SelectionMode mode = session::SelectionMode::Panel,
              const std::vector<PanelEdge>& edges = {},
              const std::vector<PanelLine>& lines = {},
              const std::vector<PanelId>& inactive = {},
              const std::vector<PanelId>& frozen = {});
    // The cloth mesh to draw over the panels, or none. The table keeps a share of it.
    void setMesh(std::shared_ptr<const cloth::ClothRestShape> mesh);
    bool meshShown() const { return m_mesh != nullptr; }
    // The spot of the cloth pressed last in 3D (Drafting::clothSpot): a blue dot on the same spot of the flat
    // panel, as the 3D view has one on the cloth, so that it says which side of the panel faces the eye
    // there. None: no dot.
    void showClothSpot(std::optional<session::ClothSpot> spot);
    // Asks the user to click an edge, corner or line of one panel, for a
    // layer's reference: the candidates are what that layer could use, in
    // the panel's own coordinates. Empty: nothing is being chosen.
    struct Choice {
        enum class Kind : uint8_t { Edge, Corner, Line };
        PanelId panel;
        Kind kind{};
        Pattern candidates;
    };
    void choose(std::optional<Choice> choice);
    bool choosing() const { return m_choosing.has_value(); }
    void fit();  // every panel in view
    // Whether the grid is drawn; snapping to it with Ctrl works either way.
    void setGridShown(bool shown);
    // Whether every edge of every panel shows its length, or only those of the chosen panel and the selected edges.
    void setLengthsShown(bool shown);
    bool lengthsShown() const { return m_lengthsShown; }
    bool gridShown() const { return m_gridShown; }
    // An arrow on every panel along its fabric's warp (View > Grain on the table).
    bool grainShown() const { return m_grainShown; }
    void setGrainShown(bool shown);
    // The arrow's two ends on the screen, the one the warp points at first; none while it is not shown.
    std::optional<std::array<QPointF, 2>> grainArrow(PanelId panel) const;
    // Whether every seam is drawn in full, with which way it runs, what meets, a stitch line every 2 cm and the
    // numbers of its stretches (View > Every seam in full). Otherwise a seam is drawn in its colour, with which
    // way it runs, only while it touches a selected panel, is selected or under the pointer, or seams are picked
    // or sewn; the others are plain edges, and only the seams in colour say how much longer one side is. What
    // meets, the dashed lines between the two sides, only the selected seams and the one under the pointer show.
    void setAllSeamsShown(bool shown);
    bool allSeamsShown() const { return m_allSeamsShown; }
    bool drawnInFull(SeamId seam) const;
    bool drawsLinksOf(SeamId seam) const;
    // For tests: what the uneven seams drawn in full say, beside their longer side, as "+2 cm".
    const std::vector<std::pair<SeamId, QString>>& longerSides() const { return m_longerSides; }
    // For tests: the stitch lines drawn now.
    std::vector<std::pair<Vec2, Vec2>> stitchLines() const;
    // For tests: the grid's step as written in the corner, where the length
    // labels were last painted, and the links between the ends of each seam.
    QString gridKey() const;
    const std::vector<std::pair<QRectF, EdgeRef>>& lengthLabels() const { return m_lengthLabels; }
    // For tests: where each panel's name was painted. A length label keeps clear of them.
    const std::vector<std::pair<QRectF, PanelId>>& nameBoxes() const { return m_nameBoxes; }
    // The lengths painted beside the edges of the other panels, and in the edge mode of all of them; and the
    // total of the selected edges, when there are several.
    const std::vector<std::pair<QRectF, PanelEdge>>& edgeLabels() const { return m_edgeLabels; }
    const std::optional<QRectF>& edgeTotal() const { return m_edgeTotal; }
    const std::vector<std::pair<QRectF, LineRef>>& lineLabels() const { return m_lineLabels; }
    std::vector<std::pair<Vec2, Vec2>> seamLinks() const;
    // With a Sew tool, the links of the seam a click would make, or that a drag
    // of a seam's end makes. Else empty.
    std::vector<std::pair<Vec2, Vec2>> previewLinks() const;
    // A whole edge as the Sew tool takes it: from the end nearer where it was clicked (`along`: 0 at its start, 1 at its end).
    static SeamStretch sewnFrom(const PanelEdge& edge,
                                double along);
    // Stretches being sewn, as the table would have their seam.
    session::TableSeam placedSeam(const std::vector<SeamStretch>& a,
                                  const std::vector<SeamStretch>& b) const;
    // In the seam mode, with one seam selected, its handles on the screen: the notch of each part (a click turns its
    // stretch round) and the grips at each stretch's start and end, bars across the edge (dragged along the outline,
    // they move that end). The grips first.
    struct SeamHandle {
        enum class Kind : uint8_t { Notch, Start, End } kind;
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
    const session::LitByLayer& litLayer() const { return m_litLayer; }
    // The edges drawn so, and those of the seam a click on the table would take.
    std::vector<std::vector<Vec2>> pointedSeamEdges() const;
    // Where the pointer was last on the table, in the table's pixels.
    QPointF pointer() const { return m_pointer; }
    // Where an edge's middle, a corner or a line's middle is on the table, in the table's pixels: where a
    // refusal about it is said. None when it is not drawn.
    std::optional<QPointF> placeOf(const std::variant<PanelEdge, session::PanelCorner, PanelLine>& about) const;
    // What is written in red under a panel: the problems of its layers.
    std::vector<QString> problemsUnder(PanelId panel) const;
    // Where the ring is that shows which corner or handle a press would take hold of.
    std::optional<QPointF> ringed() const { return m_offered; }
    // The edge a click would take in the edge mode; or the line inside a panel, a pleat's fold too, where no edge is near.
    std::optional<PanelEdge> pointedEdge() const { return m_pointedEdge; }
    std::optional<PanelLine> pointedLine() const { return m_pointedLine; }
    // What letting go of the box held on the table would select, which is lit while it is held.
    // Empty with no box, and for one that would change nothing.
    std::optional<session::Gesture> boxTakes() const;
    void cancel();  // forgets a drag in progress
    // Undo while a Sew tool has edges chosen takes back the last one chosen, as Backspace does, and not a change
    // of the pattern. False: no edge is chosen, and undo is the document's.
    bool takeBack();
    bool sewing() const { return (m_tool == session::Tool::Sew && m_sewFrom) || (m_tool == session::Tool::SewSeveral && m_sewing); }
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
    void typeLength(const session::Outcome::LengthField& what,
                    const QString& text);
    QLineEdit* lengthEditor() const;
    // What is written beside the pointer while something is dragged, "+3.0, +0.0 cm  x only"; empty with no drag.
    [[nodiscard]] QString readout() const { return m_readout; }
    LengthCard* lengthCard() const { return m_card; }
    QString anchorWord(SetLength::Keeping keeping) const;
    // Where that anchor is on the screen, and so where it is clicked; the origin when none is shown.
    QPointF anchorPosition(SetLength::Keeping keeping) const;
    // The length being typed, while the bar is open; the window closes the bar when what it is for is gone.
    const std::optional<session::Outcome::LengthField>& lengthBeingTyped() const { return m_typing; }
    void closeLength();
    // A length just named is asked for a better name, in a bar by its label. The window renames it (nameChosen),
    // or says why it cannot (showNameProblem) and the bar stays; keeping the name (Escape, a click elsewhere)
    // is nameKept. closeName closes the bar when the window took the name.
    void nameLength(const session::Outcome::NameField& what);
    void closeName();
    void showNameProblem(const QString& problem);
    QLineEdit* nameEditor() const;
    NameCard* nameCard() const { return m_nameCard; }
    // The cards that set something drawn on the table. Each opens beside it and stays there while it changes; the
    // window answers their signals, and a click elsewhere on the table keeps what was set.
    std::array<Card*, 6> cards() const { return {m_pleatsCard, m_dartCard, m_creaseCard, m_shapeCard, m_pointCard, m_cornerCard}; }
    void openPleats(const session::Outcome::PleatsField& what,
                    PleatsCard::Shown shown);
    PleatsCard* pleatsCard() const { return m_pleatsCard; }
    void openDart(const session::Outcome::DartField& what,
                  const DartCard::Shown& shown);
    DartCard* dartCard() const { return m_dartCard; }
    void openCrease(const session::Outcome::CreaseField& what,
                    const CreaseCard::Shown& shown);
    CreaseCard* creaseCard() const { return m_creaseCard; }
    // Under the shape, or over it where it `hangsDown` from where it was placed (a ring), so that it grows away from it.
    void openShape(const session::Outcome::ShapeField& what,
                   const ShapeCard::Shown& shown,
                   bool hangsDown);
    ShapeCard* shapeCard() const { return m_shapeCard; }
    void openPoint(const session::Outcome::PointField& what,
                   PointCard::Shown shown);
    PointCard* pointCard() const { return m_pointCard; }
    void openCorner(const session::Outcome::CornerField& what);
    CornerCard* cornerCard() const { return m_cornerCard; }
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
        friend bool operator==(const PointMeasure&,
                               const PointMeasure&) = default;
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
    double scale() const { return m_scale; }
    // The selected panel's gizmo as it stands now, in table cm; empty with
    // Select, a drawing tool, or nothing selected. For tests.
    std::optional<session::TableGizmo> gizmo() const;
    // The gizmo as it is painted now: while its handle is dragged, one that moves goes with the panel
    // and one that turns or scales stays where it was taken hold of. For tests.
    std::optional<session::TableGizmo> gizmoDrawn() const;

signals:
    void gestured(const twintailor::session::Gesture& gesture);
    // An end of a panel's grain arrow dragged: Panel::grain as it is now.
    void grainDragged(twintailor::PanelId panel,
                      double degrees,
                      twintailor::session::DragPhase phase);
    void pointerAt(twintailor::Vec2 tablePoint);
    void told(const QString& why);     // why what was pressed cannot be dragged
    void hinted(const QString& next);  // what to do next, in a tool of two clicks
    void referencePicked(const twintailor::Reference& reference);
    void choosingDropped();  // Esc while choosing
    void lengthEdited(twintailor::OpId operation,
                      twintailor::FieldId field,
                      const QString& text);
    void lengthCommitted(twintailor::OpId operation,
                         twintailor::FieldId field,
                         const QString& text);
    void lengthCancelled();
    void nameChosen(twintailor::Param parameter,
                    const QString& name);
    void nameKept();
    void keepingChosen(twintailor::OpId operation,
                       twintailor::SetLength::Keeping keeping);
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
    void keyOverBox(const QKeyEvent& event,
                    bool down);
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
        Vec2 place;            // the panel's place on the table
        double angle = 0;      // its angle on the table, degrees
        double grain = 0;      // Document::grainOf
        Vec2 pivot;            // where it turns about: the centre of its own box, on the table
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
            friend bool operator==(const DrawnDart&,
                                   const DrawnDart&) = default;
        };
        std::vector<DrawnDart> darts{};
        bool active = true;  // deactivated: it takes no part in the cloth, and is drawn faded
        bool frozen = false;
        std::vector<QString> problems{};  // what is wrong with its layers, each with its layer's name, written under it
        friend bool operator==(const Drawn&,
                               const Drawn&) = default;
    };

    // What the pointer would take hold of on the selected panel.
    struct Grab {
        enum class Kind : uint8_t { Panel, Corner, Handle, Gizmo, Box, Bend, LineEnd } kind;
        PanelId panel;
        CornerRef corner{};
        EdgeRef edge{};
        bool endHandle = false;                                      // Handle, LineEnd: the one at the end, not the start
        Vec2 thingWasAt{};                                           // where the panel's place, the corner or the handle was
        session::TableHandle handle = session::TableHandle::Middle;  // the gizmo's handle taken hold of
        LineRef line{};  // LineEnd: the line it is an end of. Bend: the internal line whose middle was taken hold of; with none, `edge`'s
    };
    struct Drag {
        Grab grab;
        Vec2 pressedAt;
        QPointF pressedOnScreen;
        double angleWas = 0;
        bool moved = false;
        std::optional<session::TableGizmo> gizmo;     // the gizmo as it stood when it was taken hold of
        session::Along along = session::Along::Both;  // what is dragged held to one axis (Shift), once the pointer has chosen it
        // A press on a panel that is selected leaves the selection alone, so that a drag moves them all; what
        // a click (no drag) then does is told on release: Toggle takes the panel out (Shift or Ctrl), Replace
        // selects it alone.
        std::optional<session::Pick> onClick{};
        Pattern patternWas{};        // LineEnd: the panel as it was, whose corners and edges the end can be put on
        std::optional<Vec2> onto{};  // LineEnd: the corner or place on an edge it would be put on now
        bool adds = false;           // a box: Shift or Ctrl is down, so what it takes joins what is selected
    };

    // What a drawing tool would act on, under the pointer.
    struct Offer {
        PanelId panel;
        std::optional<EdgeRef> edge{};                 // Curve, Mirror, Sew
        std::optional<session::ClickedPlace> place{};  // Point, Line: what a click would be about
        Vec2 placeAt{};                                // and where it is on the table
        std::optional<LineRef> line{};                 // Cut, Split
        QString note{};                                // shown by the pointer: "26.0 cm", "40 % along"
        double along = 0.0;                            // Sew: how far along the edge the pointer is
    };

    const Drawn* chosen() const;
    const Drawn* drawnOf(PanelId panel) const;
    // The panel a place on the table is in; the selected one where they overlap.
    const Drawn* under(Vec2 at) const;
    // Places on the table, where they are on the screen.
    QPolygonF onScreen(std::span<const Vec2> points) const;
    // How far, in pixels, a place on the screen is from a point of the table, or from a line through several.
    double pixelsFrom(QPointF screen,
                      std::span<const Vec2> shape) const;
    std::optional<Offer> offerAt(QPointF screen) const;
    void pressWithTool(QPointF screen,
                       bool snapping);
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
    void clickOn(Vec2 at,
                 bool adding);
    // A box held, as it is drawn: what it takes is lit, and unless it adds to the selection,
    // what is selected is drawn as it will be without it.
    struct Held {
        session::Gesture takes;
        bool adds = false;
    };
    std::optional<Held> held() const;
    // Whether the corner is drawn filled: it is selected.
    bool isFilled(PanelId panel,
                  const CornerRef& corner) const;
    // Every panel's corners, in the corner mode; the selected ones filled if they stay selected.
    void paintCorners(QPainter& painter,
                      bool selectedStay) const;
    // The selected edges, and over them the one a click would take, or those a box would.
    void paintEdges(QPainter& painter,
                    const std::optional<Held>& box) const;
    // In the edge mode: the length of each selected edge beside it, and beside the last the total of them all.
    // The lengths of the edges of every panel, but where `chosenIsLabelled` the chosen panel's, which are drawn already.
    QRectF clearOfNames(QRectF box,
                        QPointF away) const;
    void paintEdgeLengths(QPainter& painter,
                          std::vector<QRectF>& taken,
                          bool chosenIsLabelled);
    void paintPointedSeams(QPainter& painter) const;
    void paintLitLayer(QPainter& painter) const;
    // A seam that folds the cloth, as a crease is marked, over each of its parts in the crease's colour: dashes for
    // a fold towards the front, dashes and dots for one towards the back, its angle by each part long enough on the
    // screen for it to be read.
    void paintSeamFolds(QPainter& painter) const;
    // Which way seams' parts run: a notch across each part a fifth of the way from where it starts. `twoSides`: the
    // second side's in green; `on`: else faded.
    void paintSeamWays(QPainter& painter,
                       std::span<const session::TableSeam* const> seams,
                       bool twoSides,
                       bool on) const;
    // Which pieces of a seam's sides are sewn to each other, where there are several: every other piece darker, as
    // wide as `width`, and each piece's number on both sides. With View > Every seam in full, its stitch lines too.
    void paintMatching(QPainter& painter,
                       const session::TableSeam& seam,
                       bool twoSides,
                       bool on,
                       double width) const;
    // The seams that show their stitch lines: every one, or those pointed at and the selected ones.
    std::vector<const session::TableSeam*> stitchedSeams() const;
    // sewingNow as the table has it. Empty with nothing to show.
    std::optional<session::TableSeam> sewPreview() const;
    // Says sewingChanged when sewingNow is another than it last said.
    void tellSewing();
    std::optional<Seam> m_sewingTold;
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
    void paintTaken(QPainter& painter,
                    const session::SelectCorners& takes) const;
    bool isLit(SeamId seam) const;
    void paintGizmo(QPainter& painter) const;
    void paintPointMeasure(QPainter& painter) const;
    void paintShapeMeasure(QPainter& painter) const;
    bool onThePointBeingSet(QPointF screen) const;
    // The gizmo's handle, a curve handle or a corner of the selected panel under a screen point;
    // `locked` says why when it is one that cannot be dragged.
    std::optional<Grab> grabAt(QPointF screen,
                               std::string& locked) const;
    // The two ends of the line selected in the edge mode, when it is the only thing selected there: to be dragged.
    std::vector<Grab> lineEnds() const;
    std::optional<Grab> lineEndAt(QPointF screen) const;
    // Where an end of a line dragged to a screen point goes: a corner, the end of another line or a place on an
    // edge that is near, else `free`.
    session::ClickedPlace lineEndGoes(Drag& drag,
                                      QPointF screen,
                                      Vec2 free) const;
    std::optional<EdgeRef> edgeAt(QPointF screen) const;
    // The edge whose length is painted where the point is, when it is not the chosen panel's own label.
    std::optional<PanelEdge> edgeLabelAt(QPointF screen) const;
    Vec2 snapped(Vec2 point,
                 bool snapping) const;
    double gridStep() const;
    bool m_gridShown = true;
    bool m_lengthsShown = true;
    bool m_grainShown = false;
    // An end of the arrow held, and the grain it has been turned to.
    struct GrainHeld {
        PanelId panel;
        bool tail = false;
        std::optional<double> to{};
    };
    std::optional<GrainHeld> m_grainHeld;
    std::optional<GrainHeld> grainEndAt(QPointF screen) const;
    void turnGrain(GrainHeld& held,
                   QPointF to,
                   bool snapping);
    void paintGrain(QPainter& p) const;
    bool m_allSeamsShown = false;
    std::vector<std::pair<SeamId, QString>> m_longerSides;
    void paintLongerSides(QPainter& p,
                          const std::vector<bool>& full);
    session::Links linksDrawn() const { return m_allSeamsShown ? session::Links::Drawn : session::Links::NotDrawn; }
    bool drawnInFull(const session::TableSeam& seam,
                     std::span<const session::TableSeam* const> pointed) const;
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
    Floor m_floor;
    // `oneAxis`: Shift is down, so a corner goes along x or y only.
    void dragTo(QPointF screen,
                bool snapping,
                bool oneAxis,
                bool released);

    std::vector<Drawn> m_drawn;
    std::vector<session::TableSeam> m_seams;  // every seam, where the table has it
    std::vector<SeamId> m_chosenSeams;
    session::SelectionMode m_mode = session::SelectionMode::Panel;
    std::optional<SeamId> m_hovered;                 // the seam a click would take
    std::optional<SeamId> m_lit;                     // the seam pointed at in a dock (lightSeam)
    std::optional<SeamId> m_seamNear;                // in the panel mode, the seam under the pointer: drawn in full
    session::LitByLayer m_litLayer;                  // what the layer pointed at in a dock does (lightLayer)
    std::vector<session::TableCorner> m_allCorners;  // every corner, in the corner mode only
    std::vector<session::TableEdge> m_edges;         // every edge, in the edge mode only
    std::vector<PanelEdge> m_chosenEdges;
    std::optional<PanelEdge> m_pointedEdge;
    std::vector<session::TableLine> m_lines;  // every line inside a panel, a pleat's folds too, in the edge mode only
    std::vector<PanelLine> m_chosenLines;
    std::optional<PanelLine> m_pointedLine;
    // Where the length labels were painted, for a double-click on one.
    std::vector<std::pair<QRectF, EdgeRef>> m_lengthLabels;
    std::vector<std::pair<QRectF, LineRef>> m_lineLabels;  // and of the distance between the ends of a line
    std::vector<std::pair<QRectF, PanelId>> m_nameBoxes;   // where the panels' names were painted
    std::optional<QRectF> m_edgeTotal;                     // where the total of the selected edges was painted: a click on it takes nothing
    std::vector<std::pair<QRectF, PanelEdge>> m_edgeLabels;  // where the other lengths were painted: a click on one keeps the selection
    LengthCard* m_card = nullptr;
    NameCard* m_nameCard = nullptr;
    PleatsCard* m_pleatsCard = nullptr;
    PointCard* m_pointCard = nullptr;
    struct CardPlace {
        Vec2 by;          // on the table
        QPointF outward;  // on the screen
        // What the card sets, the thing itself first (a dart's box, then those of the panel's other darts and
        // of their images; a point), on the table as it was when the card opened. The card covers none of it.
        std::vector<Bounds> clearOf{};
    };
    std::map<Card*, CardPlace> m_cardPlaces;  // where what a card sets was when it opened; the pleats' card follows their edge
    CornerCard* m_cornerCard = nullptr;
    DartCard* m_dartCard = nullptr;
    CreaseCard* m_creaseCard = nullptr;
    ShapeCard* m_shapeCard = nullptr;
    // The Cut tool's line, clicked, while the piece that stays is chosen with the next click; and the side the
    // pointer is on, which would stay.
    struct Cutting {
        PanelId panel;
        LineRef line;
        std::optional<Cut::Side> keep{};
    };
    std::optional<Cutting> m_cutting;
    std::optional<PointMeasure> m_pointMeasure;
    std::optional<session::Outcome::NameField> m_naming;    // the length being asked a name for, while its bar is open
    std::optional<session::Outcome::LengthField> m_typing;  // the length being typed, while the bar is open
    Pattern m_ghost;                                        // the panel as it was when the bar opened
    // The three places on the edge being typed where an end can be kept, and where to click on them
    // (on the edge, or in a row beside it when the edge is short on the screen).
    struct Anchors {
        std::array<QPointF, 3> at;      // on the edge: the end that comes first on the screen, the middle, the other
        std::array<QPointF, 3> target;  // where each is drawn and clicked
        std::array<SetLength::Keeping, 3> keeps{};
        std::array<QString, 3> word;  // "Left", "Midpoint", "Right" (or Top, Bottom for an edge that runs up)
        bool beside = false;
        QPointF outward;  // away from the panel, as a unit step on the screen
    };
    std::optional<Anchors> anchors() const;
    std::optional<SetLength::Keeping> anchorAt(QPointF screen) const;
    void paintLengthEdit(QPainter& p);
    // Each pleat of a panel: the cloth it hides darker, its visible fold dashed, the line it is laid on
    // dotted, and an arrow from the one to the other a little in from the pleated edge; the hip line, if
    // the pleats have one, in teal, with how wide the panel is there folded.
    void paintPleats(QPainter& p,
                     const Pattern& pattern,
                     const QPolygonF& outline,
                     const QColor& cloth) const;
    static QColor clothOf(const Drawn& d);  // its fabric's front, faded when the panel is off
    void placeEditor();                     // by the label of the edge being typed, once the labels have places
    void placeNameCard();                   // under the label of the edge being named
    void placePleatsCard();                 // beside the edge being pleated, away from its panel
    // The side of the line being cut that the pointer is on, inside the panel; none off it.
    std::optional<Cut::Side> sideOfCut(QPointF screen) const;
    void paintCutAway(QPainter& painter) const;  // the line being cut, and the cloth that would go shaded
    // Each dart's middle line, dashed from its opening to its tip; on the selected panel also how wide
    // and how deep it is.
    void paintDarts(QPainter& painter) const;
    // Puts a card beside `anchor` on the screen, on the `outward` side, inside the view. Every card on the table
    // is placed by this. `clearOf` is what the card sets, on the table, the thing itself first: where the view's
    // border would push the card back over any of it, the card goes on the first other side of the first
    // (right, left, below, above) where it covers none.
    void openBeside(Card& card,
                    CardPlace place);
    void placeCard(Card& card,
                   const CardPlace& place);
    void placeBeside(QWidget& card,
                     QPointF anchor,
                     QPointF outward,
                     std::span<const Bounds> clearOf = {});
    std::optional<PanelId> m_selected;
    std::vector<session::PanelCorner> m_corners;
    std::vector<PanelId> m_others;  // selected with `m_selected`: drawn as selected
    Vec2 m_groupPivot{};            // the middle of all the selected panels, where their gizmo stands
    bool isSelected(PanelId panel) const;
    // Several panels are selected: they are moved and turned together, and have no corners or lengths of their own to work on.
    bool grouped() const { return !m_others.empty(); }
    std::shared_ptr<const cloth::ClothRestShape> m_mesh;
    std::optional<session::ClothSpot> m_clothSpot;
    session::Tool m_tool = session::Tool::Select;
    Vec2 m_centre{0, 0};   // the table point in the middle of the widget
    double m_scale = 4.0;  // pixels per cm
    bool m_fitted = false;
    QPointF m_panFrom;

    std::optional<Drag> m_drag;
    std::optional<QPointF> m_offered;                    // the grab the pointer is over, to ring it
    std::optional<session::TableHandle> m_gizmoOffered;  // the gizmo's handle the pointer is over, to light it
    QString m_readout;                                   // what a drag is doing: "+1.5, -2.0 cm", "30.0°"
    QPointF m_pointer;
    bool m_pasting = false;        // pasted panels follow the pointer until a click puts them down
    bool m_pointerInside = false;  // the pointer has moved over the table and not left it since

    // A layer's reference being chosen: what can be clicked, where it is on the table (a corner is one
    // point, an edge or a line is the points it goes through).
    struct Candidate {
        Reference reference;
        std::vector<Vec2> shape;
        friend bool operator==(const Candidate&,
                               const Candidate&) = default;
    };
    std::optional<std::vector<Candidate>> m_choosing;
    std::optional<Reference> m_choiceOffered;

    // A drawing tool's work in progress.
    std::optional<Offer> m_offer;          // what the pointer is over
    std::optional<Vec2> m_drawFrom;        // Rectangle, Circle: where the drag began, on the table
    std::optional<SeamStretch> m_sewFrom;  // Sew: the first stretch
    // A Sew tool's press on an edge: a click takes the whole edge, from the end nearer it; a drag along the outline
    // takes the part dragged over, the way it went round once the pointer had moved.
    struct AlongOutline {
        PanelId panel;
        OnEdge from, to;
        double along = 0.0;  // where on the edge it was pressed, 0 at its start
        QPointF pressedOnScreen;
        std::optional<bool> forwards;
    };
    std::optional<AlongOutline> m_alongOutline;
    // Sew several: the stretches chosen, each side in the order clicked; the second side once Enter finished the
    // first; and the seam they change, when a selected seam was opened.
    struct Sewing {
        std::array<std::vector<SeamStretch>, 2> sides;
        bool second = false;
        std::optional<SeamId> replacing{};
    };
    // Whether a seam is drawn as the document has it: not while it is open in Sew several, nor while an end of it is dragged.
    bool drawnAsSewn(SeamId seam) const;
    std::optional<Sewing> m_sewing;
    // In the seam mode, with one seam selected: that seam as the document has it. Its notches and the grips at its
    // stretches' ends are handles: a click on a notch turns that stretch round, a grip is dragged along the outline.
    struct SelectedSeam {
        SeamId id;
        Seam seam;
    };
    std::optional<SelectedSeam> m_selectedSeam;
    std::optional<SeamHandle> seamHandleAt(QPointF screen) const;
    // The grips at the ends of a seam's stretches.
    std::vector<SeamHandle> endsOf(const session::TableSeam& seam) const;
    // A grip held, and where on the outline it has been dragged to.
    struct EndHeld {
        SeamHandle handle;
        QPointF pressedOnScreen;
        std::optional<OnEdge> to{};
    };
    std::optional<EndHeld> m_endHeld;
    // The selected seam with the held end where it has been dragged to, or with a stretch turned round.
    std::optional<Seam> seamAsHeld() const;
    std::optional<Seam> seamTurnedAt(const SeamHandle& notch) const;
    // The place on a panel's outline nearest a place on the screen; the ends and middles of edges snap within a few pixels.
    std::optional<OnEdge> outlinePlaceAt(const Drawn& d,
                                         QPointF screen) const;
    struct LineStart {
        PanelId panel;
        session::ClickedPlace place;
        Vec2 at;  // where it is on the table
    };
    std::optional<LineStart> m_lineFrom;  // Line: the first end
    // The Dart tool's press inside a panel, told on release: let go where it was pressed it is a click, and the
    // dart has its usual size there; dragged, the dart is drawn from where it was pressed to the pointer.
    struct DartDrawn {
        PanelId panel;
        Vec2 from;               // on the table
        std::optional<Vec2> to;  // once the pointer has moved
        bool snapping = false;   // Ctrl is down: square to its edge, or leaning 45 degrees
        QPointF pressedOnScreen;
    };
    std::optional<DartDrawn> m_dartDrawn;
};

}  // namespace twintailor::ui
