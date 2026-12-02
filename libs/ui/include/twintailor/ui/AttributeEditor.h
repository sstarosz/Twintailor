#pragma once
// The selected panel, as Maya's Attribute Editor: where it is in space and
// on the table, its seams, and at the bottom its operations as layers (newest
// on top, the base shape last). Every layer is open, showing its fields; a
// click on its name closes it. The eye switches one off, dragging a name moves
// the layer, the bin removes it, Alt+click on a name shows the panel as it was
// at that step (Escape shows all steps again). A seam that is broken or left
// open says so in red in few words, a layer with a problem has a red name and
// a warning sign, and the card's tooltip says why: no card changes its height,
// so the eye of a layer stays where it is on screen. With seams selected and
// no panel, it shows those seams' cards alone; with the simulation chosen and
// neither, the simulation's settings; with a guide chosen on the table and none of
// these, that guide's card: its name, what it hangs from, how far, the panels it is on.
// Everything typed, clicked or pointed at is only reported.
//
//   editor->show(doc, shapes, panel, viewedStep);
//   connect(editor, &AttributeEditor::fieldTyped, ...);

#include <QPointer>
#include <QScrollArea>
#include <optional>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/Offers.h"
#include "twintailor/sim/Cloth.h"

class QCheckBox;
class QComboBox;
class QFrame;
class QLineEdit;
class QLabel;
class QPropertyAnimation;
class QPushButton;
class QVBoxLayout;

namespace twintailor::ui {

class Section;
class ValueField;

class AttributeEditor : public QScrollArea {
    Q_OBJECT
public:
    explicit AttributeEditor(QWidget* parent = nullptr);
    // The simulation's settings as they stand: what its section shows.
    struct SimulationNow {
        bool ground = true;
        friend bool operator==(const SimulationNow&, const SimulationNow&) = default;
    };
    // `viewed`: the step the panel is shown as of, if not the last. `seams`: the
    // selected ones, shown when there is no panel. `simulation`: its settings,
    // shown when there is neither.
    void show(const Document& doc, const Result& shapes, std::optional<PanelId> panel, std::optional<OpId> viewed = std::nullopt,
              const std::vector<SeamId>& seams = {}, const std::optional<SimulationNow>& simulation = std::nullopt,
              const std::optional<GuideId>& guide = std::nullopt);
    // For tests: the guide's card, shown only while a guide is chosen and no panel is.
    QLineEdit* guideName() const { return guideName_; }
    QComboBox* guideFrom() const { return guideFrom_; }
    ValueField* guideDistance() const { return guideDistance_; }
    QPushButton* guideRemove() const { return guideRemove_; }
    QCheckBox* guidePanelBox(PanelId panel) const;
    QString guideProblem() const;  // what its card says is wrong with it; empty if nothing
    QCheckBox* groundBox() const { return ground_; }  // for tests; hidden unless the simulation's settings are shown
    // How many particles, triangles and stitches the selected panel's cloth
    // has now; none while it has no mesh. The mesh follows the shape a few
    // frames late, so this is shown on its own.
    struct MeshCounts {
        std::size_t particles = 0, triangles = 0, stitches = 0;
        friend bool operator==(const MeshCounts&, const MeshCounts&) = default;
    };
    void showMesh(std::optional<MeshCounts> counts);
    // The seams the cloth could not close, as it hangs now: each one's card
    // says how far apart it is and what to do. Cheap to call every frame.
    void showOpenSeams(const std::vector<sim::OpenSeam>& open);
    QString openShown(SeamId seam) const;  // why its card says it is left open; empty if it does not

    // The layers as shown, top first; and whether one shows its fields.
    std::vector<OpId> layersShown() const;
    bool isOpen(OpId layer) const;
    void openLayer(OpId layer);              // shows its fields, if closed
    void toggleLayer(OpId layer);            // as a click on its name
    void switchLayer(OpId layer, bool on);   // as a click on its eye
    // As dragging its name: `to` is its place among the panel's operations, oldest first.
    void moveLayer(OpId layer, std::size_t to);
    void removeLayer(OpId layer);            // as a click on its bin
    void viewStep(OpId layer);               // as Alt+click on its name
    void showAllSteps();                     // as Escape while looking back
    QString problemShown(OpId layer) const;  // what a layer's tooltip says is wrong; empty if nothing
    // What "+ Add operation" offers now, and choosing one as from its menu.
    std::vector<session::Offer> offered() const;
    void addOperation(session::Offer offer);
    std::vector<SeamId> seamsShown() const { return seams_; }
    void reverseSeam(SeamId seam, bool reversed);  // as a click on its twist button
    void removeSeam(SeamId seam);                  // as a click on its bin
    void switchSeam(SeamId seam, bool on);         // as a click on its switch
    ValueField* field(OpId layer, FieldId id) const;  // of an open layer
    ValueField* spaceField(session::SpaceField field) const;
    ValueField* tableField(session::TableField field) const;
    ValueField* particleDistance() const { return distance_; }
    QString meshShown() const;  // the words under the distance, empty if none

signals:
    // The guide's card: renamed; hung from a side of the panel or from another guide; its distance typed;
    // put on a panel or taken off; removed.
    void guideRenamed(twintailor::GuideId guide, QString name);
    void guideHungOnSide(twintailor::GuideId guide, twintailor::PanelSide side);
    void guideHungOnGuide(twintailor::GuideId guide, twintailor::GuideId other);
    void guideDistanceTyped(twintailor::GuideId guide, QString text);
    void guidePanelSwitched(twintailor::GuideId guide, twintailor::PanelId panel, bool on);
    void guideRemoved(twintailor::GuideId guide);
    // The simulation's ground switched on or off.
    void groundChosen(bool on);
    void layerSwitched(twintailor::OpId layer, bool on);
    // A layer dragged to a place among the panel's operations (oldest first).
    void layerMoved(twintailor::OpId layer, std::size_t to);
    void layerRemoved(twintailor::OpId layer);
    // Show the panel as of a step; empty: as it is now, with every step.
    void stepViewed(std::optional<twintailor::OpId> layer);
    void fieldTyped(twintailor::OpId layer, twintailor::FieldId field, QString text);
    // A number of a panel's place, in space or on the table.
    void placeTyped(twintailor::session::PanelField place, QString text);
    // The same fields dragged: the number, in the field's unit, and where in one drag it is.
    void fieldDragged(twintailor::OpId layer, twintailor::FieldId field, double value, twintailor::session::DragPhase phase);
    void placeDragged(twintailor::session::PanelField place, double value, twintailor::session::DragPhase phase);
    // The panel's particle distance, typed or dragged.
    void particleDistanceTyped(twintailor::PanelId panel, QString text);
    void particleDistanceDragged(twintailor::PanelId panel, double value, twintailor::session::DragPhase phase);
    // A layer was opened or closed: show again.
    void layerOpened();
    // The name of an edge, corner or line a layer uses was clicked: choose another on the table.
    void referenceClicked(twintailor::OpId layer, twintailor::ReferenceId reference);
    // A panel a layer uses (an instance's source) was chosen from the list.
    void panelReferenceChosen(twintailor::OpId layer, twintailor::ReferenceId reference, twintailor::PanelId panel);
    // The open layer's choices: which side a cut keeps, which end a length keeps, a mirror applied last, an instance mirrored.
    void cutSideChosen(twintailor::OpId layer, twintailor::Cut::Side side);
    void lengthKeepingChosen(twintailor::OpId layer, twintailor::SetLength::Keeping keeping);
    void mirrorLastChanged(twintailor::OpId layer, bool last);
    void instanceMirroredChanged(twintailor::OpId layer, bool mirrored);
    void seamReversed(twintailor::SeamId seam, bool reversed);
    void seamRemoved(twintailor::SeamId seam);
    void seamSwitched(twintailor::SeamId seam, bool on);
    // The pointer is on a seam's card, or (empty) has left it.
    void seamHovered(std::optional<twintailor::SeamId> seam);
    // An operation chosen from the "+ Add operation" list.
    void operationOffered(twintailor::PanelId panel, twintailor::session::Offer offer);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;  // dragging a layer by its name, pointing at a seam's card

private:
    void rebuildLayers(const Document& doc, const Result& shapes);
    // The cards of the seams that touch `own`; with none, of the selected ones.
    void rebuildSeams(const Document& doc, const Result& shapes, std::optional<PanelId> own, const std::vector<SeamId>& selected = {});
    void hover(std::optional<SeamId> seam);  // reported when it changes
    std::optional<SeamId> hovered_;
    // Where a layer dragged with its middle at height `y` (in the layers' coordinates) would go:
    // its place among the operations, and the layer it would sit just above.
    struct Drop {
        std::size_t to;
        OpId above;
    };
    std::optional<Drop> dropAt(OpId layer, int y) const;
    // A layer's row as shown: its card, the name it is dragged by, and its summary.
    struct LayerRow {
        OpId layer;
        QFrame* card = nullptr;
        QPushButton* name = nullptr;
        QLabel* summary = nullptr;
    };
    QRect placeOf(OpId layer) const;          // where the layout puts a layer's row
    void makeRoom(QWidget* row, OpId above);  // the other rows slide to make a gap for it
    void endDrag(bool drop);

    QWidget* page_;
    Section* layersSection_;
    QScrollArea* layerScroll_;  // the layers scroll on their own
    QWidget* layerPage_;        // what scrolls: the rows are its children
    QVBoxLayout* layerRows_;
    Section* spaceSection_;
    Section* tableSection_;
    Section* particlesSection_;
    Section* simulationSection_;
    QCheckBox* ground_;
    // The chosen guide's card.
    void buildGuideCard();
    void showGuide(const Document& doc, const Result& shapes, GuideId id);
    Section* guideSection_ = nullptr;
    QLineEdit* guideName_ = nullptr;
    QComboBox* guideFrom_ = nullptr;
    ValueField* guideDistance_ = nullptr;
    QLabel* guideWords_ = nullptr;
    QPushButton* guideRemove_ = nullptr;
    QVBoxLayout* guidePanels_ = nullptr;
    std::optional<GuideId> guide_;
    std::vector<std::variant<PanelSide, GuideId>> fromChoices_;  // in the order of the combo's rows
    std::vector<std::pair<PanelId, QCheckBox*>> panelBoxes_;
    std::string shownGuide_;  // what the card's lists were made from
    ValueField* distance_;
    QLabel* meshCounts_;
    Section* seamsSection_;
    QVBoxLayout* seamRows_;
    std::vector<SeamId> seams_;
    std::string shownSeams_;  // what the seam rows were made from
    // What a seam's card says that changes without it being made again: a
    // number during a drag, and what the cloth leaves open.
    struct SeamCard {
        QFrame* card = nullptr;
        QLabel* lengths = nullptr;
        QLabel* state = nullptr;  // what is gathered, or how far apart the cloth left the seam
        QString gathered;         // the state's words while the seam is not left open
        QString about;            // the tooltip then: why it is broken, and which edges it sews
        QString open;             // why it is left open and what to do; empty while it is not
        bool broken = false, uneven = false, off = false;
    };
    std::vector<SeamCard> seamCards_;  // in the order of seams_
    std::vector<sim::OpenSeam> openSeams_;
    void sayOpenSeams();
    std::vector<ValueField*> space_;  // in the order of session::SpaceField
    std::vector<ValueField*> table_;  // in the order of session::TableField
    struct OpenField {
        OpId layer;
        FieldId id;
        ValueField* value = nullptr;
    };
    std::vector<OpenField> openFields_;

    std::optional<PanelId> panel_;
    std::vector<LayerRow> rows_;  // newest on top, as shown
    std::vector<OpId> made_;   // the same, oldest first: the order they are applied in
    std::vector<OpId> onTop_;  // the mirrors applied last: they stay on top
    std::vector<OpId> closed_;  // layers the user closed; every other one shows its fields
    // A layer being dragged by its name: its row stays as a dim gap while a picture of it follows the mouse.
    struct Dragging {
        OpId layer;
        QPoint from;
        bool started = false;
        QPointer<QWidget> row;
        QPointer<QLabel> picture;
        int grabbed = 0;  // how far below the top of the row the mouse took hold
        std::optional<Drop> drop;
    };
    std::optional<Dragging> dragging_;
    std::vector<QPointer<QPropertyAnimation>> slides_;
    std::optional<OpId> viewed_;
    std::vector<std::pair<OpId, QString>> problems_;  // as the layers' tooltips say them
    std::vector<session::Offered> offers_;             // what "+ Add operation" offers
    std::string shownLayers_;  // what the layer rows were made from, to make them again only when it changes
};

} // namespace twintailor::ui
