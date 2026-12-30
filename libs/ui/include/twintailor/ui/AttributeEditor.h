#pragma once

#include <cstdint>
#include <QPointer>
#include <QScrollArea>
#include <array>
#include <optional>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Offers.h"
#include "twintailor/session/SeamCommands.h"
#include "twintailor/session/SettingCommands.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Simulator.h"

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QPropertyAnimation;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::sim {
struct OpenSeam;
}  // namespace twintailor::sim

namespace twintailor::session {
enum class DragPhase : uint8_t;
}  // namespace twintailor::session

namespace twintailor::ui {

class Section;
class ValueField;
class ValueLine;

class AttributeEditor : public QScrollArea {
    Q_OBJECT
public:
    explicit AttributeEditor(QWidget* parent = nullptr);
    ~AttributeEditor() override;
    // The simulation's settings as they stand: what its section shows.
    struct SimulationNow {
        Ground ground;
        session::SimulationSettings settings;
        friend bool operator==(const SimulationNow&,
                               const SimulationNow&) = default;
    };
    // The settings shown when no panel or seam is: the simulation's, or a fabric's.
    using Settings = std::variant<SimulationNow, Fabric>;
    // `viewed`: the step the panel is shown as of, if not the last. `seams`: the
    // selected ones, shown when there is no panel. `settings`: shown when there is neither. `others`: the panels
    // selected with this one, which take its grain, wear order and particle distance with it.
    void show(const Document& doc,
              const Result& shapes,
              std::optional<PanelId> panel,
              std::optional<OpId> viewed = std::nullopt,
              const std::vector<SeamId>& seams = {},
              const std::optional<Settings>& settings = std::nullopt,
              const std::vector<PanelId>& others = {});
    // A number of session::SimulationSettings as "Advanced" shows it.
    struct SimulationNumber {
        const char* name;
        const char* tip;
        Unit unit;
        Limits limits;
        double (*of)(const session::SimulationSettings&);
        void (*set)(session::SimulationSettings&,
                    double);
    };
    static const std::array<SimulationNumber, 11>& simulationNumbers();
    ValueField* simulationField(std::size_t number) const { return m_simulationFields[number]; }  // in simulationNumbers' order
    QCheckBox* groundBox() const { return m_groundOn; }  // for tests; hidden unless the simulation's settings are shown
    ValueField* groundHeight() const { return m_groundHeight; }
    ValueField* fabricField(FabricNumber::Of number) const;  // hidden unless a fabric's settings are shown
    QPushButton* frontColour() const { return m_front; }     // hidden as a fabric's numbers are
    QPushButton* backColour() const { return m_back; }
    QComboBox* panelFabric() const { return m_panelFabric; }  // first "none chosen", then the document's fabrics
    // How many particles, triangles and stitches the cloth of the selected panels
    // has now; none while they have no mesh. The mesh follows the shape a few
    // frames late, so this is shown on its own.
    struct MeshCounts {
        std::size_t particles = 0, triangles = 0, stitches = 0, panels = 0;
        friend bool operator==(const MeshCounts&,
                               const MeshCounts&) = default;
    };
    void showMesh(std::optional<MeshCounts> counts);
    // The seams the cloth could not close, as it hangs now: each one's card
    // says how far apart it is and what to do. Cheap to call every frame.
    void showOpenSeams(const std::vector<sim::OpenSeam>& open);
    QString openShown(SeamId seam) const;  // why its card says it is left open; empty if it does not

    // The layers as shown, top first; and whether one shows its fields.
    std::vector<OpId> layersShown() const;
    bool isOpen(OpId layer) const;
    void openLayer(OpId layer);              // shows its fields, and scrolls to it
    void toggleLayer(OpId layer);            // as a click on its name
    void viewStep(OpId layer);               // as Alt+click on its name
    QString problemShown(OpId layer) const;  // what a layer's tooltip says is wrong; empty if nothing
    // What "+ Add operation" offers now, and choosing one as from its menu.
    std::vector<session::Offer> offered() const;
    void addOperation(session::Offer offer);
    std::vector<SeamId> seamsShown() const { return m_seams; }
    ValueField* field(OpId layer,
                      FieldId id) const;  // of an open layer
    ValueField* spaceField(session::SpaceField field) const;
    ValueField* tableField(session::TableField field) const;
    ValueField* particleDistance() const { return m_distance; }
    ValueField* wearOrder() const { return m_wearOrder; }
    ValueField* grain() const { return m_grain; }
    QString meshShown() const;  // the words under the distance, empty if none

signals:
    // The ground switched on or off, and its height pulled or typed.
    void groundChosen(twintailor::Ground ground);
    void groundDragged(twintailor::Ground ground,
                       twintailor::session::DragPhase phase);
    void groundHeightTyped(const QString& text);
    // A number of simulationNumbers typed (Advanced), and the way the lengths are solved chosen.
    void simulationNumberTyped(std::size_t number,
                               const QString& text);
    void simulationSettingsChosen(twintailor::session::SimulationSettings settings);
    // The selected panel's fabric was picked; none: that of the panel it follows, or the first.
    void panelFabricChosen(twintailor::PanelId panel,
                           std::optional<twintailor::FabricId> fabric);
    // The shown fabric's colours, while the dialog is open, and then whether they are kept (OK) or not (Cancel).
    void coloursMoved(twintailor::FabricColour front,
                      std::optional<twintailor::FabricColour> back);
    void colourPicked(bool kept);
    // Its colours, set at once; `back` none: a darker shade of the front.
    void coloursChosen(twintailor::FabricColour front,
                       std::optional<twintailor::FabricColour> back);
    // One of the shown fabric's numbers, typed or dragged.
    void fabricTyped(twintailor::FabricNumber::Of number,
                     QString text);
    void fabricDragged(twintailor::FabricNumber::Of number,
                       double value,
                       twintailor::session::DragPhase phase);
    void layerSwitched(twintailor::OpId layer,
                       bool on);
    // A name typed for a layer on its bar; empty: called by its kind again.
    void layerRenamed(twintailor::OpId layer,
                      QString name);
    // A layer dragged to a place among the panel's operations (oldest first).
    void layerMoved(twintailor::OpId layer,
                    std::size_t to);
    void layerRemoved(twintailor::OpId layer);
    // Show the panel as of a step; empty: as it is now, with every step.
    void stepViewed(std::optional<twintailor::OpId> layer);
    void fieldTyped(twintailor::OpId layer,
                    twintailor::FieldId field,
                    QString text);
    // A number of a panel's place, in space or on the table.
    void placeTyped(twintailor::session::PanelField place,
                    QString text);
    // The same fields dragged: the number, in the field's unit, and where in one drag it is.
    void fieldDragged(twintailor::OpId layer,
                      twintailor::FieldId field,
                      double value,
                      twintailor::session::DragPhase phase);
    void placeDragged(twintailor::session::PanelField place,
                      double value,
                      twintailor::session::DragPhase phase);
    // A panel's number, typed or dragged: the window gives it to every selected panel.
    void particleDistanceTyped(twintailor::PanelId panel,
                               QString text);
    void particleDistanceDragged(twintailor::PanelId panel,
                                 double value,
                                 twintailor::session::DragPhase phase);
    void grainTyped(twintailor::PanelId panel,
                    QString text);
    void grainDragged(twintailor::PanelId panel,
                      double value,
                      twintailor::session::DragPhase phase);
    void wearOrderTyped(twintailor::PanelId panel,
                        QString text);
    void wearOrderDragged(twintailor::PanelId panel,
                          double value,
                          twintailor::session::DragPhase phase);
    // A layer was opened or closed: show again.
    void layerOpened();
    // The name of an edge, corner or line a layer uses was clicked: choose another on the table.
    void referenceClicked(twintailor::OpId layer,
                          twintailor::ReferenceId reference);
    // A panel a layer uses (an instance's source) was chosen from the list.
    void panelReferenceChosen(twintailor::OpId layer,
                              twintailor::ReferenceId reference,
                              twintailor::PanelId panel);
    // The open layer's choices: which side a cut keeps, how a point's place is measured, which end a length
    // keeps, which way pleats turn, a mirror applied last, an instance mirrored.
    void cutSideChosen(twintailor::OpId layer,
                       twintailor::Cut::Side side);
    void pointMeasureChosen(twintailor::OpId layer,
                            twintailor::AddPoint::Measured measured);
    void pleatKindChosen(twintailor::OpId layer,
                         twintailor::Pleats::Kind kind);
    void dartLegsChosen(twintailor::OpId layer,
                        twintailor::Dart::Legs legs);
    void lengthKeepingChosen(twintailor::OpId layer,
                             twintailor::SetLength::Keeping keeping);
    void mirrorLastChanged(twintailor::OpId layer,
                           bool last);
    void instanceChanged(twintailor::OpId layer,
                         bool mirrored,
                         bool exact);
    void seamTurned(twintailor::SeamId seam);
    void seamRemoved(twintailor::SeamId seam);
    void seamSwitched(twintailor::SeamId seam,
                      bool on);
    void seamFoldTyped(twintailor::SeamId seam,
                       const QString& text);  // how far a seam folds the cloth, as typed on its card
    void seamOpensTyped(twintailor::SeamId seam,
                        const QString& text);  // how much less at its lower end
    void seamHoldTyped(twintailor::SeamId seam,
                       const QString& text);  // how firmly it keeps its fold
    void seamDragged(const twintailor::session::FoldSeam& fold,
                     twintailor::session::DragPhase phase);  // one of the three pulled
    // The pointer is on a seam's card, or (empty) has left it.
    void seamHovered(std::optional<twintailor::SeamId> seam);
    // The pointer is on a layer's card, or (empty) has left it: the table lights what the layer does.
    void layerHovered(std::optional<twintailor::OpId> layer);
    // An operation chosen from the "+ Add operation" list.
    void operationOffered(twintailor::PanelId panel,
                          twintailor::session::Offer offer);

protected:
    bool eventFilter(QObject* watched,
                     QEvent* event) override;  // dragging a layer by its name, pointing at a seam's or a layer's card

private:
    void rebuildLayers(const Document& doc,
                       const Result& shapes);
    void pickColour(bool ofBack);
    void showLook(const Fabric& fabric);
    void showPanelFabric(const Document& doc,
                         PanelId panel);
    // The cards of the seams that touch `own`; with none, of the selected ones.
    void rebuildSeams(const Document& doc,
                      const Result& shapes,
                      std::optional<PanelId> own,
                      const std::vector<SeamId>& selected = {});
    void hover(std::optional<SeamId> seam);  // reported when it changes
    std::optional<SeamId> m_hovered;
    void hoverLayer(std::optional<OpId> layer);  // reported when it changes
    std::optional<OpId> m_hoveredLayer;
    // Where a layer dragged with its middle at height `y` (in the layers' coordinates) would go:
    // its place among the operations, and the layer it would sit just above.
    struct Drop {
        std::size_t to;
        OpId above;
    };
    std::optional<Drop> dropAt(OpId layer,
                               int y) const;
    // A layer's row as shown: its card, its name, its summary, and the bar they are on, which is clicked and
    // dragged as the name is.
    struct LayerRow {
        OpId layer;
        QFrame* card = nullptr;
        QPushButton* name = nullptr;
        QLabel* summary = nullptr;
        QFrame* bar = nullptr;
    };
    QRect placeOf(OpId layer) const;  // where the layout puts a layer's row
    void makeRoom(QWidget* row,
                  OpId above);  // the other rows slide to make a gap for it
    void endDrag(bool drop);
    void chooseFromDocument();  // the next refresh makes the rows again, its lists and ticks as the document has them

    QWidget* m_page;
    Section* m_layersSection;
    QScrollArea* m_layerScroll;  // the layers scroll on their own
    QWidget* m_layerPage;        // what scrolls: the rows are its children
    QVBoxLayout* m_layerRows;
    Section* m_spaceSection;
    Section* m_tableSection;
    Section* m_wornSection;
    Section* m_particlesSection;
    Section* m_simulationSection;
    Section* m_panelFabricSection;
    QComboBox* m_panelFabric;
    ValueField* m_grain;
    ValueLine* m_grainLine = nullptr;
    std::vector<FabricId> m_fabrics;                                // the list's entries after the first
    std::vector<std::pair<QString, FabricColour>> m_fabricEntries;  // what the list was made from
    Section* m_lookSection;
    Section* m_physicsSection;
    QPushButton* m_front;
    QPushButton* m_back;
    QToolButton* m_backAsFront;
    Fabric m_look;    // the one whose colours are shown
    Ground m_ground;  // as shown
    QCheckBox* m_groundOn;
    ValueField* m_groundHeight;
    Section* m_advancedSection;                        // the simulation's settings that are not the garment's, closed until it is opened
    session::SimulationSettings m_simulationSettings;  // as shown
    std::array<ValueField*, 11> m_simulationFields{};
    QComboBox* m_lengthPreconditioner;
    std::array<ValueField*, fabricNumbers.size()> m_fabricFields{};  // in the order of fabricNumbers
    ValueField* m_wearOrder;
    ValueLine* m_wearOrderLine = nullptr;
    ValueField* m_distance;
    ValueLine* m_distanceLine = nullptr;
    QLabel* m_meshCounts;
    Section* m_seamsSection;
    QVBoxLayout* m_seamRows;
    std::vector<SeamId> m_seams;
    std::string m_shownSeams;  // what the seam rows were made from
    // What a seam's card says that changes without it being made again: a
    // number during a drag, and what the cloth leaves open.
    struct SeamCard {
        QFrame* card = nullptr;
        QFrame* head = nullptr;      // the card's one line when closed: a click opens or closes it
        QWidget* folding = nullptr;  // the three numbers' fields, hidden while the card is closed
        QLabel* lengths = nullptr;
        QLabel* state = nullptr;  // what is gathered, or how far apart the cloth left the seam
        // How it folds the cloth: how far, how much less at its lower end, how firmly.
        ValueField* fold = nullptr;
        ValueField* opens = nullptr;
        ValueField* hold = nullptr;
        QString gathered;  // the state's words while the seam is not left open
        QString about;     // the tooltip then: why it is broken, and which edges it sews
        QString open;      // why it is left open and what to do; empty while it is not
        bool broken = false, uneven = false, off = false;
    };
    std::vector<SeamCard> m_seamCards;  // in the order of m_seams
    std::vector<sim::OpenSeam> m_openSeams;
    void sayOpenSeams();
    void toggleSeam(SeamId seam);      // as a click on its card's top
    std::vector<SeamId> m_unfolded;    // seam cards the user opened; every other one is closed
    std::vector<ValueField*> m_space;  // in the order of session::SpaceField
    std::vector<ValueField*> m_table;  // in the order of session::TableField
    struct OpenField {
        OpId layer;
        FieldId id;
        ValueField* value = nullptr;
    };
    std::vector<OpenField> m_openFields;

    std::optional<PanelId> m_panel;
    std::vector<LayerRow> m_rows;  // newest on top, as shown
    std::vector<OpId> m_made;      // the same, oldest first: the order they are applied in
    std::vector<OpId> m_onTop;     // the mirrors applied last: they stay on top
    std::vector<OpId> m_closed;    // layers the user closed; every other one shows its fields
    // A layer being dragged by its name: its row stays as a dim gap while a picture of it follows the mouse.
    struct Dragging {
        OpId layer;
        QPoint from;
        bool started = false;
        QPointer<QWidget> row{};
        QPointer<QLabel> picture{};
        int grabbed = 0;  // how far below the top of the row the mouse took hold
        std::optional<Drop> drop{};
    };
    std::optional<Dragging> m_dragging;
    std::vector<QPointer<QPropertyAnimation>> m_slides;
    std::optional<OpId> m_viewed;
    std::vector<std::pair<OpId, QString>> m_problems;  // as the layers' tooltips say them
    std::vector<session::Offered> m_offers;            // what "+ Add operation" offers
    std::string m_shownLayers;                         // what the layer rows were made from, to make them again only when it changes
};

}  // namespace twintailor::ui
