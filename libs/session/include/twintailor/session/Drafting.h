#pragma once
// On a symmetric panel (mirrors applied last), what is done on a mirrored side
// is done on the drawn side, the mirrored way.

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/CornerCommands.h"
#include "twintailor/session/PanelCommands.h"
#include "twintailor/session/Tools.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::session {

struct AddPanel;
struct DuplicatePanels;
class Session;

// A drag is reported every time it moves: once as Begin, then Continue,
// and End when the button is released. One whose edit something else ended
// (a command, undo) is over: nothing more of it is done until the next Begin.
enum class DragPhase { Begin, Continue, End };

// A spot of a panel's cloth, as the flat panel has it: it is the same spot of the cloth however the cloth
// hangs and when its mesh is made again.
struct ClothSpot {
    PanelId panel;
    Vec2 flat;  // in the panel's own coordinates, in cm
    friend bool operator==(const ClothSpot&,
                           const ClothSpot&) = default;
};

// How what a click or a box picks joins what is selected already.
enum class Pick {
    Replace,  // only these are selected
    Add,      // these join the others; one already selected stays
    Toggle,   // each of these goes in, or out if it was in (Shift-click on a corner, Ctrl-click on a panel)
};
// A click on a panel. With Add or Toggle it joins the panels selected already, and
// becomes the one the docks and the gizmo show.
struct SelectPanel {
    std::optional<PanelId> panel;  // empty: clicked on nothing
    Pick how = Pick::Replace;
};
// Edges chosen by a click or a box on the table, each with its panel, on one
// panel or on several, and with them the lines inside the panels, a pleat's
// folds too, which are chosen as edges are. Panels, edges and seams are not
// selected together: choosing one kind lets go of the others. Replace with none
// chooses nothing.
struct SelectEdges {
    std::vector<PanelEdge> edges{};
    Pick how = Pick::Replace;
    std::vector<PanelLine> lines{};
};
// Seams chosen: a click or a box on the table, or a row in the Outliner.
// Replace with none chooses nothing.
struct SelectSeams {
    std::vector<SeamId> seams;
    Pick how = Pick::Replace;
};
// A selection mode chosen. What the mode does not show is let go: the panel and
// corner modes both show a panel's selected corners, and a panel with none is let
// go on the way into the corner mode. In every mode but the panel one the tool is
// Select, as the gizmo tools work on panels.
struct ChooseMode {
    SelectionMode mode{};
};
// A box dragged over panels. Replace with none inside chooses nothing.
struct SelectPanels {
    std::vector<PanelId> panels;
    Pick how;
};
// The panel dragged moves to (x, y); if it is one of several selected panels, they
// all move by as much, as one undo step (MovePanels).
struct MovePanel {
    PanelId panel;
    Vec2 at;  // where the panel's origin should now be on the table
    DragPhase phase{};
};
// Which way a dragged corner may go on the table: both ways, or only along its x or its y.
enum class Along { Both, X, Y };
// The axis a drag has gone furthest along (X when it went further sideways than up or down;
// a tie is X). It is for a window to decide once, when a drag with Shift has gone far enough.
Along axisOf(Vec2 by);

struct MoveCorner {
    PanelId panel;
    CornerRef corner;
    Vec2 by;  // how far it has been dragged since the drag began, on the table
    DragPhase phase{};
    Along along = Along::Both;  // X or Y: the other coordinate does not change at all
};
struct MoveHandle {
    PanelId panel;
    EdgeRef edge;
    bool endHandle{};  // the handle at the edge's end, not its start
    Vec2 by;           // how far it has been dragged since the drag began, on the table
    DragPhase phase{};
};
// A panel turned by the rotate gizmo: `angle` is where it now points, in degrees.
// If it is one of several selected panels, they all turn by as much (TurnPanels).
struct RotatePanel {
    PanelId panel;
    double angle{};
    DragPhase phase{};
};
// A panel scaled by the scale gizmo, along its own x and y: how many times as
// big as when the drag began (1 is as it was). If it is one of several selected
// panels, they are all scaled. What changes: see ScalePanels.
struct ScalePanel {
    PanelId panel;
    double x{}, y{};
    DragPhase phase{};
};
// A click or a box dragged over corners: in the corner mode of any panels, in
// the panel mode of one. The panel of the last one picked is shown. Replace with
// none chooses no corner. In the corner mode, taking out the last selected corner
// lets the panel go too.
struct SelectCorners {
    std::vector<PanelCorner> corners;
    Pick how;
};
// A shape drawn with the Rectangle, Circle or Ring tool: a new panel, in the typing edit, and its card asks for
// its numbers (Outcome::setShape). Escape on the card takes the panel back.
struct DrawRect {
    Vec2 at;  // the bottom-left corner, on the table
    double width{}, height{};
};
struct DrawCircle {
    Vec2 centre;  // on the table
    double radius{};
};
// A ring is dragged from its centre to its outer edge: half a turn, hanging down, its inner radius a quarter of
// the outer one.
struct DrawRing {
    Vec2 centre;      // on the table
    double radius{};  // of its outer edge
};
// A double-click inside a panel drawn with the Rectangle, Circle or Ring tool opens its card again (setShape).
// What is set there is one undo step; on any other panel it does nothing.
struct EditShape {
    PanelId panel;
};
// A click on an edge with the Curve tool: it bends into an arc, with a circle in its middle to drag.
// With the Free curve tool (`free`) it becomes a free curve, with two handles.
struct BendEdge {
    PanelId panel;
    EdgeRef edge;
    bool free = false;
};
// A click on an internal line with the Curve tool: it bends a little, and its handle is shown.
struct BendLineAt {
    PanelId panel;
    LineRef line;
};
// The handle of an internal line's curve dragged: the line is highest at `to`, on the table.
struct MoveLineBend {
    PanelId panel;
    LineRef line;
    Vec2 to;
    DragPhase phase{};
};
// An end of an internal line dragged to a place: onto a corner, the end of another line or an edge it is
// that one's from then on; inside the panel it goes there.
struct MoveLineEndTo {
    PanelId panel;
    LineRef line;
    LineBetween::Corner end{};
    std::variant<CornerRef, OutlinePoint, Vec2> to;  // a ClickedPlace
    DragPhase phase{};
};
// The circle in the middle of an edge an arc layer bends, dragged: the edge bulges through `to`, on the table.
struct MoveEdgeBend {
    PanelId panel;
    EdgeRef edge;
    Vec2 to;
    DragPhase phase{};
};
// A place a click means on a panel: a corner or the end of a line that is there, a place on an edge, or a
// place inside the panel, in table coordinates.
using ClickedPlace = std::variant<CornerRef, OutlinePoint, Vec2>;
// A click on an edge with the Point tool: a corner goes there.
struct AddPointOn {
    PanelId panel;
    OutlinePoint at;
};
// A click on an edge with the Dart tool: a dart goes there (AddDart), its legs sewn, in the typing
// edit (typingIn), and the outcome asks for its width, its depth and its legs (setDart): changing
// them there, then commitTyping, is one undo step with the dart.
// With `inside`, a click inside the panel (where on the table), the dart is a diamond there,
// measured from the edge under it (dartFootFor), and `at` is not read. With `toward` too it was
// drawn by hand, pressed at `inside` and let go there: its tips are at the two. `snapping`, it is
// square to its edge or leans 45 degrees, whichever is nearer the way it was drawn.
struct AddDartOn {
    PanelId panel;
    OutlinePoint at;
    std::optional<Vec2> inside{};
    std::optional<Vec2> toward{};
    bool snapping = false;
};
// A double-click on a corner that a Point layer made: the outcome asks for the point's place in cm
// or as a share, and how far it is moved from there (setPoint). On a corner of a dart it asks for the
// dart's numbers (setDart). Changing them in the typing edit (typingIn), then commitTyping, is one
// undo step. Any other corner asks where it is to be on the table (setCorner), moved there by
// MoveCorners in the typing edit; one that a formula places is refused, saying why.
struct EditPoint {
    PanelId panel;
    CornerRef corner;
};
// Two clicks with the Line tool. A place on an edge gets a corner; a place inside the panel is an
// offset from the nearest corner.
struct DrawLine {
    PanelId panel;
    ClickedPlace from, to;
};
// A click on an internal line with the Crease tool: the cloth folds along it (FoldLine); clicked again, the
// other way. On a fold of a pleat: the fold gets a crease of its own, with the numbers it had; one that has
// its own already is only opened. Either way the outcome asks for the crease's numbers (setCrease), as
// EditCrease does, in the typing edit (typingIn) with the fold: commitTyping keeps both as one undo step.
struct FoldAt {
    PanelId panel;
    LineRef line;
};
// A double-click on a line that has a crease, or on a fold of a pleat: the outcome asks for the crease's
// angle, hold and opening (setCrease). A fold of a pleat with no crease of its own gets one, with the numbers
// its Pleats layer gives it, in the typing edit (typingIn): changing them there, then commitTyping, is one
// undo step; cancelTyping leaves the fold to its Pleats layer. A line with no crease is refused: the
// Crease tool folds it.
struct EditCrease {
    PanelId panel;
    LineRef line;
};
struct CutAway {
    PanelId panel;
    LineRef line;
    Cut::Side keep{};
};
struct SplitAt {
    PanelId panel;
    LineRef line;
};
struct MirrorAcross {
    PanelId panel;
    EdgeRef edge;
};
// A click on an edge with the Pleats tool: pleats are spread evenly along it
// (AddPleats), in the typing edit (typingIn), and the outcome asks for their count,
// depth and kind (setPleats): changing them there, then commitTyping, is one undo
// step with the pleats.
struct PleatEdge {
    PanelId panel;
    EdgeRef edge;
};
// The Measure tool chosen while one edge is selected: the edge's length gets a name
// (NameEdgeLength), which any formula can use, and a length typed on the table or a
// number in Parameters changes it. An edge named already keeps its name. The name is
// made in the typing edit (typingIn) and the outcome asks for a better one: renaming
// the parameter in that edit, then commitTyping, is one undo step with the naming.
struct NameLength {
    PanelId panel;
    EdgeRef edge;
};
// Two selected edges sewn by the Sew key, as two panels laid side by side meet:
// the start of one to the end of the other (Seam::between).
struct SewEdges {
    PanelEdge a, b;
};
// Stretches sewn to stretches, as a Sew tool chose them: each side in the order
// they were taken, each running the way it was given. With `replacing`, that
// seam takes them instead, in one undo step: a seam opened again and changed.
struct Sew {
    std::vector<SeamStretch> a, b;
    std::optional<SeamId> replacing{};
};
// The selected panel carried through space by the move gizmo in 3D, or by
// itself: how far, in cm, since the drag began. It only places the panel.
struct MoveInSpace {
    PanelId panel;
    Vec3 by;
    DragPhase phase{};
};
// The selected panel turned in space by the rotate gizmo: about which axis,
// how many degrees since the drag began (counter-clockwise looking down the
// axis), about an axis through `about` (where the gizmo stands, which on
// draped cloth may be away from the anchor), else through its anchor. It only
// places the panel.
struct TurnInSpace {
    PanelId panel;
    Vec3 axis;
    double degrees{};
    DragPhase phase{};
    std::optional<Vec3> about{};
};
// A double-click on an edge's length: the user wants to type it. With
// `ownLength` (the Length tool's click) the edge gets a length of its own even
// where its shape has a setting for it, as a rectangle's top shares its width
// with the bottom; that is how a trousers' waist and ankle come to differ.
struct EditLength {
    PanelId panel;
    EdgeRef edge;
    bool ownLength = false;
};
// A click with the Length tool on an internal line, or a double-click on its label: the distance
// between its ends is typed, as an edge's length is. It is a layer of its own (SetLineLength),
// made as long as the line is now.
struct EditLineLength {
    PanelId panel;
    LineRef line;
};
// The edge's own length is given up: it is the shape's setting again (a rectangle's
// width or height), and the length that was given to the edge alone is removed.
struct UseShapeLength {
    PanelId panel;
    EdgeRef edge;
};

// A new panel just right of `source`, selected (see DuplicatePanels).
struct AddBeside {
    PanelId source;
    Follow how{};
};
// A panel removed with what it holds. Whatever used it (an instance, a seam)
// stays and shows a problem; undo brings everything back.
struct DeletePanel {
    PanelId panel;
};
// What Delete does: the selected seams go; else the selected corners that were
// added with the Point tool go (their layer is dropped), and the darts whose corners
// are selected; with no corner
// selected, the selected panels go. Each is one undo step. With edges or lines
// selected nothing goes, and the outcome says what to do.
struct DeleteSelection {
    bool wholePanels = false;  // ignore selected corners: the 3D view shows none
};
// The selected panels are what Paste will copy: only remembered, nothing in the document changes.
struct CopySelection {};
// What Ctrl+D and the shelf's instance buttons do: the selected panels each get
// a copy (or an instance, or a mirrored instance) just right of the group,
// keeping their layout; for mirrored instances the layout is mirrored too. The
// new panels become the selection. Instances are sewn as their sources are, so
// a front and a back sewn together give two instances sewn together. One undo step.
struct DuplicateSelection {
    Follow how = Follow::Copy;
};
// The selected instances sewn as the panels they follow are sewn, for seams made
// on a source after its instance (Document::sewAsSource). One undo step.
struct SewAsSource {};
// The copied panels, copied again as a group with its middle at `at` on the
// table, each keeping its place in the group; with no place (the 3D view has
// none), just right of the originals, and done. The copies are selected. Pasted
// at a place they follow it, as a drag does: Begin makes them, Continue moves
// their middle to `at`, End puts them down, and a CancelDrag takes them back
// unmade. One undo step.
struct PastePanel {
    std::optional<Vec2> at;
    DragPhase phase{};
};

// A click on the body in 3D with a Measure tool. With Measure the spot is
// measured, level or across a limb (Shift). With Measure along, the first click
// is where the tape begins and the next is where it ends, unless `more` (Ctrl)
// says that it goes on through another. While a measurement is being placed
// again (PlaceAgain) it is that one. No spot: the click was beside the body.
struct MeasureAt {
    std::optional<SurfaceSpot> spot;
    TapeLie lie = TapeLie::Level;
    bool more = false;
};
// A measurement to be placed on the body again: the next click with the Measure
// tool that suits it, which is chosen, is where.
struct PlaceAgain {
    MeasurementId measurement;
};

// Escape, or a tool chosen, while something is held: all the drag has made is
// taken back, and what is left of it, until the next Begin, does nothing.
struct CancelDrag {};

using Gesture = std::variant<SelectPanel,
                             MovePanel,
                             MoveCorner,
                             MoveHandle,
                             DrawRect,
                             DrawCircle,
                             DrawRing,
                             BendEdge,
                             BendLineAt,
                             MoveLineBend,
                             MoveLineEndTo,
                             MoveEdgeBend,
                             DrawLine,
                             EditLineLength,
                             FoldAt,
                             EditCrease,
                             CutAway,
                             SplitAt,
                             MirrorAcross,
                             PleatEdge,
                             NameLength,
                             EditLength,
                             UseShapeLength,
                             RotatePanel,
                             SelectCorners,
                             SewEdges,
                             Sew,
                             AddPointOn,
                             AddDartOn,
                             EditPoint,
                             EditShape,
                             ScalePanel,
                             MoveInSpace,
                             TurnInSpace,
                             AddBeside,
                             DeletePanel,
                             DeleteSelection,
                             CopySelection,
                             DuplicateSelection,
                             PastePanel,
                             SelectPanels,
                             SewAsSource,
                             SelectEdges,
                             SelectSeams,
                             ChooseMode,
                             MeasureAt,
                             PlaceAgain,
                             CancelDrag>;

// What a gesture came to, beyond the document: words for the help line, and
// what the window should do next.
struct Outcome {
    std::string notice{};  // empty: nothing to say
    bool refused = false;  // the notice says why nothing changed
    // What a refusal is about, when the gesture named it: the edge, corner or line, for the window to say
    // why there.
    std::optional<std::variant<PanelEdge, PanelCorner, PanelLine>> refusedAt{};
    std::optional<OpId> openLayer{};  // DeleteSelection refused: the layer to change instead, for the window to open
    struct LengthField {              // EditLength: the field that is this edge's length
        OpId operation;
        FieldId field;
        EdgeRef edge;                                 // the edge, so that a window can type on its label
        std::optional<LineRef> line{};                // or the line, whose distance between its ends it is (then `edge` is not used)
        std::string label{};                          // "Width of 1. Rectangle"
        std::string caption{};                        // "Width of top edge": what a window names the field by
        bool ownLength = false;                       // the field is a length given to this edge alone (SetLength)
        bool canSwitch = false;                       // the edge also has a setting of its shape: the window offers the other one
        std::string shapeSetting{};                   // what the shape calls that setting ("Width"), when canSwitch
        std::optional<SetLength::Keeping> keeping{};  // of an own length: which end stays; the window shows it
        // The field is nothing but this parameter's name (NameLength): what is typed is the parameter's
        // value, so the edge keeps its name. Its name, for the window to say what is changed.
        std::optional<Param> parameter{};
        std::string parameterName{};
    };
    std::optional<LengthField> typeLength{};
    struct NameField {  // NameLength: the length that was named, for the window to ask for a name
        Param parameter;
        PanelEdge edge;      // where its label is
        std::string name{};  // the name it has now
    };
    std::optional<NameField> nameLength{};
    struct PleatsField {  // PleatEdge: the pleats that were added, for the window to ask for their numbers
        OpRef<Pleats> layer;
        PanelEdge edge;  // the edge they are on, where the window shows them
        FieldId count;   // the layer's fields for how many there are and how deep they are,
        FieldId depth;
        FieldId hipDown;  // how far down the hip line is, and how wide the panel is there
        FieldId hipWidth;
        FieldId stitchedDown;  // how far down from the edge they are stitched shut
        FieldId angle;         // how every fold is pressed: how far turned at the edge, how firmly held,
        FieldId hold;
        FieldId opens;  // and how much less it is turned at the side across
    };
    std::optional<PleatsField> setPleats{};
    struct PointField {  // EditPoint: the point that was chosen, for the window to ask for its place
        OpRef<AddPoint> layer;
        PanelId panel;  // the panel whose corner it is, where the window shows it
        FieldId place;  // the layer's fields for where it is on its edge,
        FieldId moveX;  // and how far it is moved from there
        FieldId moveY;
    };
    std::optional<PointField> setPoint{};
    struct CornerField {  // EditPoint on any other corner: for the window to ask where it is to be
        PanelId panel;
        CornerRef corner;  // the one double-clicked
        Vec2 at;           // where it is on the table as it is asked
    };
    std::optional<CornerField> setCorner{};
    struct DartField {  // AddDartOn, EditPoint: the dart that was added or chosen, for the window to ask for its numbers
        OpRef<Dart> layer;
        PanelId panel;  // the panel it is in, where the window shows it
        FieldId width;  // the layer's fields for how wide it is at the edge, how high,
        FieldId height;
        FieldId depth;     // how much further its tip goes than the height puts it
        FieldId bow;       // and how far concave or convex legs bow
        FieldId fromEdge;  // a dart inside the panel: how far in from its edge, and how long its tail
        FieldId tail;      // (how much further than the height puts it)
        FieldId lean;      // and how many degrees it leans
    };
    std::optional<DartField> setDart{};
    struct CreaseField {  // FoldAt, EditCrease: the crease to set, for the window to ask for its numbers
        OpRef<Crease> layer;
        PanelLine line;  // the line or fold it presses, where the window shows it
        FieldId angle;   // the layer's fields for how far the cloth is turned, how firmly it is held,
        FieldId hold;
        FieldId opens;         // and how much less it is turned at the line's lower end
        bool ofPleat = false;  // a fold of a pleat: the pleat sets which way it turns, only the angle's size counts
    };
    std::optional<CreaseField> setCrease{};
    struct ShapeField {  // DrawRect, DrawCircle, DrawRing, EditShape: the panel drawn, for the window to ask for its numbers
        OpId layer;      // its starting layer (a Rect, Circle or RingSector), every field of which the card shows
        PanelId panel;
    };
    std::optional<ShapeField> setShape{};
};

// What a circle's size is typed as: the radius it keeps, the diameter, twice it, or the circumference, the
// length once round it.
enum class RoundSize : uint8_t { Radius, Diameter, Circumference };
// The radius a circle keeps for a size typed as `typed`. A number stays a number, a formula is divided.
Expr radiusFrom(const Expr& size,
                RoundSize typed);
// The size shown for a radius, as `shown`: a number as a number.
Expr sizeOf(const Expr& radius,
            RoundSize shown);

class Drafting {
public:
    Outcome handle(Session& session,
                   const Gesture& gesture);
    // A new document, or undo and redo: drags in progress are over, and a
    // selection that no longer exists goes.
    void forget(const Document& doc);

    // A length is typed in one edit, so that whoever shows the field can keep
    // all of it or take all of it back. EditLength and UseShapeLength change the
    // pattern in it, and so does what is typed: typingIn is that edit, a new one
    // if none is open. Something else done meanwhile ends it: typingEnded says
    // so, and a field shown for it should close.
    Edit typingIn(Session& session);
    bool typingEnded(const Session& session) const;
    void commitTyping(Session& session);
    void cancelTyping(Session& session);

    // What is selected. Windows read and set it as they please. `panel` is the
    // one the docks show and the gizmo stands at; `others` are the panels selected
    // with it (Ctrl-click, a box with Ctrl). The corners are `panel`'s, or in the
    // corner mode may be of several panels, `panel` one of them.
    struct Selection {
        std::optional<PanelId> panel;
        std::vector<PanelCorner> corners;
        std::vector<PanelId> others;
        std::vector<SeamId> seams{};     // the selected seams; there are none while a panel is selected
        std::vector<PanelEdge> edges{};  // the selected edges, as a seam names a panel's edge; none while a panel is
        std::vector<PanelLine> lines{};  // the selected lines inside panels, a pleat's folds too; selected with edges
        // Every selected panel, `panel` first.
        std::vector<PanelId> panels() const;
        bool has(PanelId candidate) const;
    };
    Selection selection;
    // The spot of the cloth pressed last in 3D, with any tool, playing or paused: a blue dot on the cloth
    // there and on the same spot of the flat panel on the table, so that it says which side of the panel
    // faces the eye. It stays until the cloth is pressed somewhere else, and goes with its panel.
    std::optional<ClothSpot> clothSpot;
    // The tool in use. Windows set it with `use`; a drawing tool that has done its
    // work goes back to Select by itself.
    Tool tool = Tool::Select;
    // A tool chosen. One with a gizmo works on panels, so it chooses that mode.
    void use(Tool chosen);
    // The spots clicked so far for a tape along the skin, drawn while it waits for the last.
    const std::vector<SurfaceSpot>& spotsSoFar() const { return m_along; }
    SelectionMode mode() const { return m_mode; }
    // What the tool in use does to the selected edges as soon as it is chosen, for a window to
    // hand back to handle(): Sew sews two; Curve, Length, Mirror, Pleats and Measure act on one. With one
    // line selected and no edge, Crease, Curve, Length and Split act on the line. Empty: nothing,
    // and the tool waits for its clicks. `shapes` are the panels as they are now.
    std::optional<Gesture> onSelectedEdges(const Result& shapes) const;
    // The panels Paste would copy, if any were copied. A new Drafting (a new
    // document) has none.
    const std::vector<PanelId>& copied() const { return m_copied; }

private:
    Outcome on(Session&,
               const SelectPanel&);
    Outcome on(Session&,
               const SelectPanels&);
    Outcome on(Session&,
               const MovePanel&);
    Outcome on(Session&,
               const MoveCorner&);
    Outcome on(Session&,
               const MoveHandle&);
    Outcome on(Session&,
               const RotatePanel&);
    Outcome on(Session&,
               const ScalePanel&);
    Outcome on(Session&,
               const SelectCorners&);
    Outcome on(Session&,
               const DrawRect&);
    Outcome on(Session&,
               const DrawCircle&);
    Outcome on(Session&,
               const DrawRing&);
    Outcome on(Session&,
               const BendEdge&);
    Outcome on(Session&,
               const BendLineAt&);
    Outcome on(Session&,
               const MoveLineBend&);
    Outcome on(Session&,
               const MoveLineEndTo&);
    Outcome on(Session&,
               const MoveEdgeBend&);
    Outcome on(Session&,
               const AddPointOn&);
    Outcome on(Session&,
               const AddDartOn&);
    Outcome on(Session&,
               const DrawLine&);
    Outcome on(Session&,
               const FoldAt&);
    Outcome on(Session&,
               const EditCrease&);
    Outcome on(Session&,
               const CutAway&);
    Outcome on(Session&,
               const SplitAt&);
    Outcome on(Session&,
               const MirrorAcross&);
    Outcome on(Session&,
               const PleatEdge&);
    Outcome on(Session&,
               const NameLength&);
    Outcome on(Session&,
               const SewEdges&);
    Outcome on(Session&,
               const Sew&);
    Outcome on(Session&,
               const EditLength&);
    Outcome on(Session&,
               const EditLineLength&);
    Outcome on(Session&,
               const EditPoint&);
    Outcome on(Session&,
               const EditShape&);
    Outcome on(Session&,
               const UseShapeLength&);
    Outcome on(Session&,
               const MoveInSpace&);
    Outcome on(Session&,
               const TurnInSpace&);
    Outcome on(Session&,
               const AddBeside&);
    Outcome on(Session&,
               const DeletePanel&);
    Outcome on(Session&,
               const DeleteSelection&);
    Outcome on(Session&,
               const CopySelection&);
    Outcome on(Session&,
               const DuplicateSelection&);
    Outcome on(Session&,
               const PastePanel&);
    Outcome on(Session&,
               const SewAsSource&) const;
    Outcome on(Session&,
               const SelectEdges&);
    Outcome on(Session&,
               const SelectSeams&);
    Outcome on(Session&,
               const ChooseMode&);
    Outcome on(Session&,
               const MeasureAt&);
    Outcome on(Session&,
               const PlaceAgain&);
    // The mode is `chosen`, and what the others had selected is let go.
    void enter(SelectionMode chosen);
    Outcome on(Session&,
               const CancelDrag&);
    // In the corner mode a panel is selected for its corners: one with none selected is let go.
    void letGoOfABarePanel();
    // Whether this edge is one of the selected ones.
    bool picked(PanelId panel,
                const EdgeRef& edge) const;
    // `panel` joins the selection as the one shown, or goes out of it; the others stay.
    void join(PanelId panel);
    void drop(PanelId panel);
    // `panel` is worked on: it is shown, with no corners of another. One that was not selected becomes the only one.
    void show(const Document& doc,
              PanelId panel);
    // The edit the drag in progress is made in; and its end, which keeps what it made.
    Edit dragIn(Session& session);
    void endDrag(Session& session);
    std::optional<Edit> m_dragged, m_typed;

    // The new panels become the selection; the help line says how they were sewn.
    std::vector<PanelId> add(Session&,
                             const DuplicatePanels&,
                             Outcome&,
                             std::optional<Edit> edit = {});
    // The new panel becomes the selection.
    void draw(Session&,
              const AddPanel&,
              Outcome&);
    bool m_draggingCorners = false;  // a drag of corners that began with one that can move
    bool m_draggingHandle = false;   // the same for a curve's handle, or the bend of a line
    // A drag of panels, on the table or in space: those it takes along, and where
    // the one taken hold of was on the table as it began.
    struct Carried {
        PanelId grabbed;
        std::vector<PanelId> panels;
        Vec2 at;
        double angle;
    };
    std::optional<Carried> m_carried;
    // What a drag of `panel` carries, if it carries panels; else none. One that begins takes hold of the
    // selected panels if `panel` is one of them, else of it alone; those that are gone are let go.
    const Carried* carries(const Document& doc,
                           PanelId panel,
                           DragPhase phase);
    // Whether a drag of `panel` is in progress.
    bool carrying(PanelId panel) const { return m_carried && m_carried->grabbed == panel; }
    std::optional<MeasurementId> m_placing;  // the measurement the next click places again
    std::vector<SurfaceSpot> m_along;        // the spots of a tape along the skin clicked so far
    std::vector<PanelId> m_copied;           // what CopySelection remembered
    SelectionMode m_mode = SelectionMode::Panel;
};

}  // namespace twintailor::session
