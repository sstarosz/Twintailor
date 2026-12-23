#pragma once
// The scene as a tree, as Maya's Outliner: the simulation, the body, the fabrics,
// the panels, the seams, the measurements. Choosing the simulation's or a fabric's row is
// reported: the Attribute Editor then shows its settings.
// A panel's icon says what it is: mirrored (pink), an instance (violet).
// The body's row has two buttons, also in its menu: an eye, to hide the body
// (it is then also out of the simulation) or show it again, and one to make it
// see-through, so that cloth inside it shows.
// Choosing, renaming (double click or F2), copying, making it base only and
// deleting a panel (its context menu, Delete) are only reported, as is
// deleting a seam (its context menu, Delete). Choosing a seam's row is
// reported too: the views light that seam up. Every selected seam's row is
// marked, and every selected panel's. Ctrl-click on a panel's row adds it to
// the selected panels or takes it out; Shift-click adds every row from the
// current one to it.
// A panel's row has three buttons, also in its menu: an eye, to hide it in 3D,
// one to deactivate it (take it out of the simulation), and one to freeze it. A base only panel
// has none. A seam's row has an eye that hides its lines in 3D, and the eye
// on "Seams" does so for all of them. A measurement's row and "Measurements"
// have the same eyes, for the tapes on the body. A click on a button leaves the selection
// as it was.
// The plus on "Fabrics", also in its menu, offers the ready fabrics. A fabric's
// row says how many panels are cut from it, and is renamed, copied and deleted as a panel's is.
//
//   outliner->show(doc, shapes, selected, others, {.name = "avatarV1.obj"});
//   connect(outliner, &Outliner::panelChosen, ...);

#include <QTreeWidget>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/session/Drafting.h"

namespace twintailor {
class Document;
struct Fabric;
struct Result;
}  // namespace twintailor

namespace twintailor::ui {

class Outliner : public QTreeWidget {
    Q_OBJECT
public:
    explicit Outliner(QWidget* parent = nullptr);
    // The body as the row shows it: its name (empty: none), whether it is
    // drawn and simulated, whether it is ready to collide with, and whether it
    // is drawn see-through.
    struct Body {
        QString name{};
        bool shown = true;
        bool ready = true;
        bool seeThrough = false;
        friend bool operator==(const Body&, const Body&) = default;
    };
    // The rows of settings, which are not a thing in the scene: chosen, the Attribute Editor shows them.
    struct Simulation {
        friend bool operator==(Simulation, Simulation) = default;
    };
    using Setting = std::variant<Simulation, FabricId>;
    // `selected` is the current row and `others` the panels selected with it: all their rows are lit.
    // `setting`: its row is the one chosen, when no panel or seam is.
    void show(const Document& doc, const Result& shapes, std::optional<PanelId> selected, const std::vector<PanelId>& others, const Body& body, const std::vector<SeamId>& chosen = {},
              std::optional<Setting> setting = std::nullopt);
    void showBody(const Body& body);  // the body's row alone
    // Which panels are hidden in 3D, which are deactivated and which are frozen: their rows say so.
    void showPanelStates(const std::vector<PanelId>& hidden, const std::vector<PanelId>& inactive, const std::vector<PanelId>& frozen);
    void showSeamStates(const std::vector<SeamId>& hidden);  // which seams have no lines in 3D
    void showMeasurementStates(const std::vector<MeasurementId>& hidden);  // which measurements have no tape in 3D
    // The columns of the buttons: the eye (the body's and the panels') and activation,
    // which on the body's row is where it is made see-through.
    static constexpr int eyeColumn = 2, activeColumn = 3, seeThroughColumn = activeColumn, freezeColumn = 4;
    QString bodyShown() const;        // the words on its row

    // For tests and the window: the panels in the order shown.
    std::vector<PanelId> panelsShown() const;
    std::vector<FabricId> fabricsShown() const;
    QString rowName(FabricId fabric) const;
    std::vector<PanelId> panelsLit() const;  // those whose rows are lit as selected, in the order shown
    void choose(PanelId panel);                   // as a click on its row
    void choose(Setting setting) { emit settingChosen(setting); }  // as a click on its row
    void rename(PanelId panel, const QString& name);  // as typing a name into its row
    void rename(FabricId fabric, const QString& name);
    void remove(FabricId fabric) { emit fabricDeleteRequested(fabric); }
    void copy(PanelId panel) { emit copyRequested(panel); }      // as "Copy" in its menu
    void remove(PanelId panel) { emit deleteRequested(panel); }  // as "Delete" in its menu
    void setBaseOnly(PanelId panel, bool on);                    // as ticking "Base only" in its menu
    void setBodyShown(bool shown) { emit bodyShownChanged(shown); }  // as a click on the body's eye
    QString bodySeeThroughHint() const;                              // the words on the row's other button
    std::vector<SeamId> seamsShown() const;
    void removeSeam(SeamId seam) { emit seamDeleteRequested(seam); }  // as "Delete" in a seam's menu

signals:
    void settingChosen(twintailor::ui::Outliner::Setting setting);
    void fabricAdded(const twintailor::Fabric& fabric);
    void fabricCopyRequested(twintailor::FabricId fabric);
    void fabricRenamed(twintailor::FabricId fabric, QString name);
    void fabricDeleteRequested(twintailor::FabricId fabric);
    void panelChosen(twintailor::PanelId panel);
    // Ctrl-click (Toggle, one panel) or Shift-click (Add, the rows from the current one to the clicked, which is last).
    void panelsPicked(std::vector<twintailor::PanelId> panels, twintailor::session::Pick how);
    void seamChosen(twintailor::SeamId seam);
    void renamed(twintailor::PanelId panel, QString name);
    void copyRequested(twintailor::PanelId panel);
    void deleteRequested(twintailor::PanelId panel);
    // Base only: a panel kept as a base for instances, not cut from cloth.
    void baseOnlyChanged(twintailor::PanelId panel, bool baseOnly);
    void seamDeleteRequested(twintailor::SeamId seam);
    // The body's eye was clicked: shown or hidden.
    void bodyShownChanged(bool shown);
    void bodySeeThroughChanged(bool seeThrough);
    void panelShownChanged(twintailor::PanelId panel, bool shown);
    void panelActiveChanged(twintailor::PanelId panel, bool active);
    void panelFrozenChanged(twintailor::PanelId panel, bool frozen);
    void seamShownChanged(twintailor::SeamId seam, bool shown);
    void measurementShownChanged(twintailor::MeasurementId measurement, bool shown);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    bool viewportEvent(QEvent* event) override;  // follows the pointer, to light the button under it
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    QModelIndex buttonAt(QPoint at) const;  // the cell of the row's button there; not valid where there is none
    static std::optional<PanelId> panelOf(const QTreeWidgetItem* item);
    static std::optional<FabricId> fabricOf(const QTreeWidgetItem* item);
    static std::optional<SeamId> seamOf(const QTreeWidgetItem* item);
    static std::optional<MeasurementId> measurementOf(const QTreeWidgetItem* item);
    // A press on one of a row's buttons: does what it says. False: not on one.
    bool pressButton(const QMouseEvent* event);
    // A press with Ctrl or Shift on a panel's row: reports the panels picked. False: not one.
    bool pressToPick(const QMouseEvent* event);
    void showState(QTreeWidgetItem* item);  // a panel row's buttons and colour
    QTreeWidgetItem* rowOf(Setting setting) const;
    void offerFabrics(QPoint where);  // the menu of the ready ones, at a place on the screen
    void showSeamRows();                    // the seams' eyes, and the one on "Seams"
    // The eye on "Seams": hides every seam, or shows them all when all are hidden.
    void toggleAllSeams();
    void showMeasurementRows();    // the measurements' eyes, and the one on "Measurements"
    void toggleAllMeasurements();  // the eye on "Measurements", as the one on "Seams"

    std::vector<PanelId> hidden_, inactive_, frozen_;
    std::vector<SeamId> hiddenSeams_;
    std::vector<MeasurementId> hiddenMeasurements_;
    std::optional<QPoint> pointer_;  // in the viewport; none: it is elsewhere
    bool onButton_ = false;  // the button held went down on a row's button, or picked panels: the tree hears nothing of it

    Body bodyNow_{.shown = false, .ready = false};  // unlike any body, so that the first one is shown
    QTreeWidgetItem* simulation_;
    QTreeWidgetItem* fabrics_;
    QTreeWidgetItem* body_;
    QTreeWidgetItem* panels_;
    QTreeWidgetItem* seams_;
    QTreeWidgetItem* measurements_;
    bool showing_ = false;  // set while the tree is filled, so that it reports nothing
    std::string shown_;     // what the rows were made from: they are made again only when it changes
};

} // namespace twintailor::ui
