#include "twintailor/ui/Outliner.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionViewItem>

#include <algorithm>

#include "Icons.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/ReadyFabrics.h"

namespace twintailor::ui {

namespace {

// A switch that is on is drawn bright, one that is off dim, so that the two are told apart at a glance.
QIcon switchIcon(bool on, Icon whenOn, Icon whenOff) { return on ? icon(whenOn, theme::text) : icon(whenOff, theme::switchedOff); }

constexpr int panelRole = Qt::UserRole + 1;
constexpr int baseOnlyRole = Qt::UserRole + 2;  // a panel kept as a base for instances, not cut from cloth
constexpr int seamRole = Qt::UserRole + 3;
constexpr int offRole = Qt::UserRole + 4;  // a seam that is switched off
constexpr int measurementRole = Qt::UserRole + 6;
constexpr int fabricRole = Qt::UserRole + 7;
constexpr int failedRole = Qt::UserRole + 5;  // a panel with a problem in one of its steps

// What a panel is, for its icon: an instance follows another; a mirror makes two halves.
Icon iconOf(const Document& doc, PanelId panel, QColor& colour) {
    if (doc.instanceOf(panel)) {
        colour = theme::instance;
        return Icon::Instance;
    }
    const bool mirrored = std::ranges::any_of(doc.operations(panel), [&](OpId op) { return std::holds_alternative<Mirror>(doc.get(op)); });
    colour = mirrored ? theme::symmetry : theme::text;
    return mirrored ? Icon::Mirror : Icon::Rectangle;
}

// The panel, seam, fabric or measurement a row is of, kept under `role`; none: the row is of something else.
template <class Id>
std::optional<Id> idOf(const QTreeWidgetItem* item, int role) {
    if (!item || !item->data(0, role).isValid()) return std::nullopt;
    return Id{item->data(0, role).toUInt()};
}

template <class Id>
std::vector<Id> idsUnder(const QTreeWidgetItem* group, int role) {
    std::vector<Id> ids;
    ids.reserve(static_cast<std::size_t>(group->childCount()));
    for (int i = 0; i < group->childCount(); ++i)
        if (const std::optional<Id> id = idOf<Id>(group->child(i), role)) ids.push_back(*id);
    return ids;
}

template <class Id>
QTreeWidgetItem* rowUnder(const QTreeWidgetItem* group, int role, Id id) {
    for (int i = 0; i < group->childCount(); ++i)
        if (idOf<Id>(group->child(i), role) == id) return group->child(i);
    return nullptr;
}

template <class Report>
QAction* addSwitch(QMenu& menu, const QString& text, bool on, Report report) {
    QAction* action = menu.addAction(text, report);
    action->setCheckable(true);
    action->setChecked(on);
    return action;
}

// The eye on a group: hides every row's, or shows them all when all are hidden. Which
// ones is settled first, because each report changes what is hidden.
template <class Id, class Report>
void switchAll(std::vector<Id> ids, const std::vector<Id>& hidden, Report report) {
    const bool show = std::ranges::all_of(ids, [&](Id id) { return std::ranges::contains(hidden, id); });
    std::erase_if(ids, [&](Id id) { return std::ranges::contains(hidden, id) != show; });
    for (const Id id : ids) report(id, show);
}

// The eye of each row in a group, and the group's own.
template <class Id, class Colour>
void showEyes(QTreeWidgetItem* group, int role, const std::vector<Id>& hidden, const QString& shownTip, const QString& hideAll, const QString& showAll, Colour colour) {
    bool any = false;
    for (int i = 0; i < group->childCount(); ++i) {
        QTreeWidgetItem* item = group->child(i);
        const std::optional<Id> id = idOf<Id>(item, role);
        const bool shown = id && !std::ranges::contains(hidden, *id);
        any = any || shown;
        item->setIcon(Outliner::eyeColumn, switchIcon(shown, Icon::Eye, Icon::EyeShut));
        item->setToolTip(Outliner::eyeColumn, shown ? shownTip : "Hidden in 3D. Click to show it.");
        item->setForeground(0, shown ? colour(item) : theme::switchedOff);
    }
    const bool none = group->childCount() == 0;
    group->setIcon(Outliner::eyeColumn, none ? QIcon() : switchIcon(any, Icon::Eye, Icon::EyeShut));
    group->setToolTip(Outliner::eyeColumn, none ? QString() : any ? hideAll : showAll);
}

} // namespace

Outliner::Outliner(QWidget* parent) : QTreeWidget(parent) {
    setObjectName("outliner");
    setColumnCount(5);  // the name, how many steps, and the three buttons
    header()->hide();
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < columnCount(); ++column) header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    setRootIsDecorated(true);
    viewport()->setMouseTracking(true);
    setIndentation(14);
    setFrameShape(QFrame::NoFrame);
    simulation_ = new QTreeWidgetItem(this, {"Simulation"});
    simulation_->setIcon(0, icon(Icon::Play, theme::quiet));
    simulation_->setToolTip(0, "The cloth's settings, shown in the Attribute Editor: the ground.");
    body_ = new QTreeWidgetItem(this, {"No body"});
    showBody({});
    fabrics_ = new QTreeWidgetItem(this, {"Fabrics"});
    fabrics_->setIcon(0, icon(Icon::Fabric, theme::quiet));
    fabrics_->setToolTip(0, "The cloths the panels are cut from. Choose one to change how it looks and falls.");
    fabrics_->setIcon(eyeColumn, icon(Icon::Plus, theme::text));
    fabrics_->setToolTip(eyeColumn, "Add a fabric");
    fabrics_->setExpanded(true);
    panels_ = new QTreeWidgetItem(this, {"Panels"});
    panels_->setIcon(0, icon(Icon::Folder, theme::quiet));
    seams_ = new QTreeWidgetItem(this, {"Seams"});
    seams_->setIcon(0, icon(Icon::Sew, theme::seam));
    seams_->setForeground(0, theme::seam);
    measurements_ = new QTreeWidgetItem(this, {"Measurements"});
    measurements_->setIcon(0, icon(Icon::Measure, theme::quiet));
    measurements_->setToolTip(0, "The lengths measured on the body. Their names and numbers are under Parameters.");
    panels_->setExpanded(true);
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (showing_) return;
        // The row may be made again while it is reported: nothing of it is used afterwards.
        if (const std::optional<PanelId> panel = panelOf(item)) emit panelChosen(*panel);
        else if (const std::optional<SeamId> seam = seamOf(item)) emit seamChosen(*seam);
        else if (const std::optional<FabricId> fabric = fabricOf(item)) emit settingChosen(*fabric);
        else if (item == simulation_) emit settingChosen(Simulation{});
    });
    // A click on the current row, as when several seams are selected and it is to be the only one.
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        if (const std::optional<SeamId> seam = seamOf(item)) emit seamChosen(*seam);
        else if (const std::optional<PanelId> panel = panelOf(item)) emit panelChosen(*panel);
    });
    // Only the name column of a panel is edited, and only by double click or F2.
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int column) {
        if (column == 0 && (panelOf(item) || fabricOf(item))) editItem(item, 0);
    });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (showing_ || column != 0) return;
        if (const std::optional<PanelId> panel = panelOf(item)) emit renamed(*panel, item->text(0));
        else if (const std::optional<FabricId> fabric = fabricOf(item)) emit fabricRenamed(*fabric, item->text(0));
    });
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& where) {
        QTreeWidgetItem* item = itemAt(where);
        if (item == body_ && !bodyNow_.name.isEmpty()) {
            QMenu menu(this);
            addSwitch(menu, "Shown", bodyNow_.shown, [this](bool on) { emit bodyShownChanged(on); })->setToolTip("Hidden, the body is also taken out of the simulation.");
            addSwitch(menu, "See-through", bodyNow_.seeThrough, [this](bool on) { emit bodySeeThroughChanged(on); });
            menu.exec(viewport()->mapToGlobal(where));
            return;
        }
        if (item == fabrics_) {
            offerFabrics(viewport()->mapToGlobal(where));
            return;
        }
        if (const std::optional<FabricId> fabric = fabricOf(item)) {
            QMenu menu(this);
            menu.addAction(icon(Icon::Copy, theme::text), "Copy", [this, fabric] { emit fabricCopyRequested(*fabric); });
            menu.addAction("Rename", [this, item] { editItem(item, 0); });
            menu.addAction(icon(Icon::Delete, theme::error), "Delete", [this, fabric] { emit fabricDeleteRequested(*fabric); });
            menu.exec(viewport()->mapToGlobal(where));
            return;
        }
        if (const std::optional<SeamId> seam = seamOf(item)) {
            QMenu menu(this);
            addSwitch(menu, "Shown in 3D", !std::ranges::contains(hiddenSeams_, *seam), [this, seam](bool on) { emit seamShownChanged(*seam, on); });
            menu.addSeparator();
            menu.addAction(icon(Icon::Delete, theme::error), "Delete", [this, seam] { emit seamDeleteRequested(*seam); });
            menu.exec(viewport()->mapToGlobal(where));
            return;
        }
        if (const std::optional<MeasurementId> measurement = measurementOf(item)) {
            QMenu menu(this);
            addSwitch(menu, "Shown in 3D", !std::ranges::contains(hiddenMeasurements_, *measurement), [this, measurement](bool on) { emit measurementShownChanged(*measurement, on); });
            menu.exec(viewport()->mapToGlobal(where));
            return;
        }
        const std::optional<PanelId> panel = panelOf(item);
        if (!panel) return;
        QMenu menu(this);
        if (!item->data(0, baseOnlyRole).toBool()) {
            addSwitch(menu, "Shown in 3D", !std::ranges::contains(hidden_, *panel), [this, panel](bool on) { emit panelShownChanged(*panel, on); });
            addSwitch(menu, "Active in the simulation", !std::ranges::contains(inactive_, *panel), [this, panel](bool on) { emit panelActiveChanged(*panel, on); });
            addSwitch(menu, "Frozen", std::ranges::contains(frozen_, *panel), [this, panel](bool on) { emit panelFrozenChanged(*panel, on); });
            menu.addSeparator();
        }
        menu.addAction(icon(Icon::Copy, theme::text), "Copy", [this, panel] { emit copyRequested(*panel); });
        menu.addAction("Rename", [this, item] { editItem(item, 0); });
        addSwitch(menu, "Base only: not cut from cloth", item->data(0, baseOnlyRole).toBool(), [this, panel](bool on) { emit baseOnlyChanged(*panel, on); })
            ->setToolTip("A base for instances to follow. It is not meshed or simulated.");
        menu.addAction(icon(Icon::Delete, theme::error), "Delete", [this, panel] { emit deleteRequested(*panel); });
        menu.exec(viewport()->mapToGlobal(where));
    });
}

std::optional<PanelId> Outliner::panelOf(const QTreeWidgetItem* item) { return idOf<PanelId>(item, panelRole); }
std::optional<FabricId> Outliner::fabricOf(const QTreeWidgetItem* item) { return idOf<FabricId>(item, fabricRole); }
std::optional<SeamId> Outliner::seamOf(const QTreeWidgetItem* item) { return idOf<SeamId>(item, seamRole); }
std::optional<MeasurementId> Outliner::measurementOf(const QTreeWidgetItem* item) { return idOf<MeasurementId>(item, measurementRole); }

QTreeWidgetItem* Outliner::rowOf(Setting setting) const {
    const FabricId* fabric = std::get_if<FabricId>(&setting);
    return fabric ? rowUnder(fabrics_, fabricRole, *fabric) : simulation_;
}

void Outliner::offerFabrics(QPoint where) {
    auto* menu = new QMenu(this);
    menu->setObjectName("readyFabrics");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    for (const Fabric& ready : session::readyFabrics())
        menu->addAction(swatch({ready.front.red, ready.front.green, ready.front.blue}), QString::fromStdString(ready.name), [this, fabric = &ready] { emit fabricAdded(*fabric); });
    menu->popup(where);
}

void Outliner::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Delete && state() != EditingState) {
        if (const std::optional<PanelId> panel = panelOf(currentItem())) {
            emit deleteRequested(*panel);
            return;
        }
        if (const std::optional<FabricId> fabric = fabricOf(currentItem())) {
            emit fabricDeleteRequested(*fabric);
            return;
        }
        if (const std::optional<SeamId> seam = seamOf(currentItem())) {
            emit seamDeleteRequested(*seam);
            return;
        }
    }
    QTreeWidget::keyPressEvent(event);
}

bool Outliner::pressButton(const QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return false;
    const QPoint at = event->position().toPoint();
    const QTreeWidgetItem* item = itemAt(at);
    const int column = columnAt(at.x());
    if (item == body_ && !bodyNow_.name.isEmpty() && (column == eyeColumn || column == seeThroughColumn)) {
        if (column == eyeColumn) emit bodyShownChanged(!bodyNow_.shown);
        else emit bodySeeThroughChanged(!bodyNow_.seeThrough);
        return true;
    }
    if (column == eyeColumn) {
        if (item == fabrics_) {
            offerFabrics(event->globalPosition().toPoint());
            return true;
        }
        if (item == seams_ && seams_->childCount() > 0) {
            switchAll(seamsShown(), hiddenSeams_, [this](SeamId seam, bool shown) { emit seamShownChanged(seam, shown); });
            return true;
        }
        if (const std::optional<SeamId> seam = seamOf(item)) {
            emit seamShownChanged(*seam, std::ranges::contains(hiddenSeams_, *seam));
            return true;
        }
        if (item == measurements_ && measurements_->childCount() > 0) {
            switchAll(idsUnder<MeasurementId>(measurements_, measurementRole), hiddenMeasurements_, [this](MeasurementId measurement, bool shown) { emit measurementShownChanged(measurement, shown); });
            return true;
        }
        if (const std::optional<MeasurementId> measurement = measurementOf(item)) {
            emit measurementShownChanged(*measurement, std::ranges::contains(hiddenMeasurements_, *measurement));
            return true;
        }
    }
    const std::optional<PanelId> panel = panelOf(item);
    if (!panel || item->data(0, baseOnlyRole).toBool()) return false;
    // What is reported may make the rows again: nothing of this one is used afterwards.
    if (column == eyeColumn) emit panelShownChanged(*panel, std::ranges::contains(hidden_, *panel));
    else if (column == activeColumn) emit panelActiveChanged(*panel, std::ranges::contains(inactive_, *panel));
    else if (column == freezeColumn) emit panelFrozenChanged(*panel, !std::ranges::contains(frozen_, *panel));
    else return false;
    return true;
}

bool Outliner::pressToPick(const QMouseEvent* event) {
    const bool toggles = event->modifiers() & Qt::ControlModifier, extends = event->modifiers() & Qt::ShiftModifier;
    if (event->button() != Qt::LeftButton || (!toggles && !extends)) return false;
    const QTreeWidgetItem* item = itemAt(event->position().toPoint());
    const std::optional<PanelId> panel = panelOf(item);
    if (!panel) return false;
    // What is reported may make the rows again: nothing of them is used afterwards.
    std::vector<PanelId> picked;
    if (const int from = panels_->indexOfChild(currentItem()), to = panels_->indexOfChild(const_cast<QTreeWidgetItem*>(item)); extends && !toggles && from >= 0)
        for (int row = from; row != to; row += to > from ? 1 : -1) picked.push_back(*panelOf(panels_->child(row)));
    picked.push_back(*panel);
    emit panelsPicked(std::move(picked), toggles ? session::Pick::Toggle : session::Pick::Add);
    return true;
}

void Outliner::mousePressEvent(QMouseEvent* event) {
    onButton_ = pressButton(event) || pressToPick(event);
    if (!onButton_) QTreeWidget::mousePressEvent(event);
}

// The second of two quick clicks on a button is a click like the first.
void Outliner::mouseDoubleClickEvent(QMouseEvent* event) {
    onButton_ = pressButton(event);
    if (!onButton_) QTreeWidget::mouseDoubleClickEvent(event);
}

void Outliner::mouseMoveEvent(QMouseEvent* event) {
    if (!onButton_ || !(event->buttons() & Qt::LeftButton)) QTreeWidget::mouseMoveEvent(event);
}

void Outliner::mouseReleaseEvent(QMouseEvent* event) {
    if (!std::exchange(onButton_, false)) QTreeWidget::mouseReleaseEvent(event);
}

QModelIndex Outliner::buttonAt(QPoint at) const {
    const QModelIndex cell = indexAt(at);
    return cell.column() >= eyeColumn && !itemFromIndex(cell)->icon(cell.column()).isNull() ? cell : QModelIndex();
}

bool Outliner::viewportEvent(QEvent* event) {
    if (event->type() == QEvent::MouseMove || event->type() == QEvent::Leave) {
        const QModelIndex before = pointer_ ? buttonAt(*pointer_) : QModelIndex();
        if (event->type() == QEvent::Leave) pointer_.reset();
        else pointer_ = static_cast<const QMouseEvent*>(event)->position().toPoint();
        if (before != (pointer_ ? buttonAt(*pointer_) : QModelIndex())) viewport()->update();
    }
    return QTreeWidget::viewportEvent(event);
}

void Outliner::drawRow(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QTreeWidget::drawRow(painter, option, index);
    const QModelIndex button = pointer_ ? buttonAt(*pointer_) : QModelIndex();
    if (!button.isValid() || button.siblingAtColumn(0) != index.siblingAtColumn(0)) return;
    QStyleOptionViewItem cell;
    initViewItemOption(&cell);
    cell.rect = visualRect(button);
    cell.features |= QStyleOptionViewItem::HasDecoration;
    const QRect picture = style()->subElementRect(QStyle::SE_ItemViewItemDecoration, &cell, this);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(theme::hoveredButtonEdge);
    painter->setBrush(theme::hoveredButton);
    painter->drawRoundedRect(picture.toRectF().adjusted(-2.5, -0.5, 2.5, 0.5), 4.0, 4.0);
    itemFromIndex(button)->icon(button.column()).paint(painter, picture);
    painter->restore();
}

void Outliner::showState(QTreeWidgetItem* item) {
    const std::optional<PanelId> panel = panelOf(item);
    if (!panel) return;
    const bool cut = !item->data(0, baseOnlyRole).toBool();  // a base only panel is not in 3D or in the cloth
    const bool shown = !std::ranges::contains(hidden_, *panel), active = !std::ranges::contains(inactive_, *panel), frozen = std::ranges::contains(frozen_, *panel);
    item->setIcon(eyeColumn, cut ? switchIcon(shown, Icon::Eye, Icon::EyeShut) : QIcon());
    item->setToolTip(eyeColumn, !cut ? QString() : shown ? "Shown in 3D. Click to hide it; it stays in the simulation." : "Hidden in 3D. Click to show it.");
    item->setIcon(activeColumn, cut ? switchIcon(active, Icon::Active, Icon::Inactive) : QIcon());
    item->setToolTip(activeColumn, !cut     ? QString()
                                   : active ? "Simulated. Click to deactivate it: it stays where it is and nothing touches it."
                                            : "Deactivated. Click to simulate it again.");
    item->setIcon(freezeColumn, cut ? icon(Icon::Freeze, frozen ? theme::frozen : theme::switchedOff) : QIcon());
    item->setToolTip(freezeColumn, !cut     ? QString()
                                   : frozen ? "Frozen. Click to unfreeze it: it moves again from where it is."
                                            : "Click to freeze it: it keeps still, and other cloth rests on it.");
    if (item->data(0, failedRole).toBool()) item->setForeground(0, theme::error);
    else if (cut && (!active || !shown)) item->setForeground(0, theme::switchedOff);
    else item->setData(0, Qt::ForegroundRole, QVariant());
}

void Outliner::showPanelStates(const std::vector<PanelId>& hidden, const std::vector<PanelId>& inactive, const std::vector<PanelId>& frozen) {
    if (hidden == hidden_ && inactive == inactive_ && frozen == frozen_) return;
    hidden_ = hidden;
    inactive_ = inactive;
    frozen_ = frozen;
    const QSignalBlocker quiet(this);
    for (int i = 0; i < panels_->childCount(); ++i) showState(panels_->child(i));
}

void Outliner::showSeamRows() {
    showEyes(seams_, seamRole, hiddenSeams_, "Its lines are shown in 3D while it is open or selected. Click to hide them.", "Click to hide the lines of every seam in 3D.",
             "Every seam is hidden in 3D. Click to show them.", [](const QTreeWidgetItem* item) { return item->data(0, offRole).toBool() ? theme::switchedOff : theme::seam; });
}

void Outliner::showSeamStates(const std::vector<SeamId>& hidden) {
    if (hidden == hiddenSeams_) return;
    hiddenSeams_ = hidden;
    const QSignalBlocker quiet(this);
    showSeamRows();
}

void Outliner::showMeasurementRows() {
    showEyes(measurements_, measurementRole, hiddenMeasurements_, "Its tape is shown on the body in 3D. Click to hide it; formulas use it as before.",
             "Click to hide the tape of every measurement in 3D.", "Every measurement is hidden in 3D. Click to show them.", [](const QTreeWidgetItem*) { return theme::text; });
}

void Outliner::showMeasurementStates(const std::vector<MeasurementId>& hidden) {
    if (hidden == hiddenMeasurements_) return;
    hiddenMeasurements_ = hidden;
    const QSignalBlocker quiet(this);
    showMeasurementRows();
}

void Outliner::rename(PanelId panel, const QString& name) {
    if (QTreeWidgetItem* row = rowUnder(panels_, panelRole, panel)) row->setText(0, name);
}

QString Outliner::rowName(FabricId fabric) const {
    const QTreeWidgetItem* row = rowOf(fabric);
    return row ? row->text(0) : QString();
}

void Outliner::rename(FabricId fabric, const QString& name) {
    if (QTreeWidgetItem* row = rowOf(fabric)) row->setText(0, name);
}

void Outliner::showBody(const Body& body) {
    if (body == bodyNow_) return;
    bodyNow_ = body;
    const bool none = body.name.isEmpty();
    const QSignalBlocker quiet(this);
    // Working out how to collide with a new avatar takes a moment; the cloth waits for it.
    body_->setText(0, none ? QString("No body") : body.ready ? body.name : body.name + "  ·  preparing…");
    body_->setIcon(0, icon(Icon::Body, theme::quiet));
    body_->setForeground(0, none || !body.shown ? theme::switchedOff : theme::text);
    body_->setIcon(eyeColumn, none ? QIcon() : switchIcon(body.shown, Icon::Eye, Icon::EyeShut));
    body_->setToolTip(eyeColumn, none ? QString() : body.shown ? "Shown. Click to hide it; hidden, it is also out of the simulation." : "Hidden. Click to show it.");
    body_->setIcon(seeThroughColumn, none ? QIcon() : icon(body.seeThrough ? Icon::SeeThrough : Icon::Solid, theme::quiet));
    body_->setToolTip(seeThroughColumn, none ? QString() : body.seeThrough ? "See-through. Click to make it solid." : "Solid. Click to see through it to the cloth inside.");
}

QString Outliner::bodySeeThroughHint() const { return body_->toolTip(seeThroughColumn); }

QString Outliner::bodyShown() const { return body_->text(0); }

void Outliner::show(const Document& doc, const Result& shapes, std::optional<PanelId> selected, const std::vector<PanelId>& others, const Body& body, const std::vector<SeamId>& chosen,
                    std::optional<Setting> setting) {
    showBody(body);
    // Everything the rows say. The window shows the document again after every
    // change, each step of a drag included; rows that would come out the same
    // are left alone, so that nothing is made or painted again.
    const std::vector<PanelId> panels = doc.panels();
    std::string signature = selected                                ? std::to_string(selected->value)
                            : !setting                                     ? "-"
                            : std::holds_alternative<Simulation>(*setting) ? "S"
                                                                           : "F" + std::to_string(std::get<FabricId>(*setting).value);
    for (const PanelId other : others) signature += "+" + std::to_string(other.value);
    for (const SeamId seam : chosen) signature += "," + std::to_string(seam.value);
    const std::vector<FabricId> fabrics = doc.fabrics();
    const auto cutFrom = [&](FabricId fabric) { return std::ranges::count_if(panels, [&](PanelId panel) { return doc.fabricOf(panel) == fabric; }); };
    const auto colourOf = [&](FabricId fabric) {
        const FabricColour& front = doc.get(fabric).front;
        return QColor(front.red, front.green, front.blue);
    };
    for (const FabricId fabric : fabrics)
        signature += "|f" + std::to_string(fabric.value) + doc.get(fabric).name + "," + std::to_string(cutFrom(fabric)) + colourOf(fabric).name().toStdString();
    for (const PanelId panel : panels) {
        QColor colour;
        const Icon picture = iconOf(doc, panel, colour);
        bool failed = false;
        for (const OpId op : doc.operations(panel)) failed = failed || shapes.failed(op);
        signature += "|p" + std::to_string(panel.value) + doc.get(panel).name + "," + std::to_string(doc.operations(panel).size()) + "," + std::to_string(static_cast<int>(picture)) +
                     colour.name().toStdString() + (doc.get(panel).construction ? "c" : "") + (failed ? "f" : "");
    }
    // A side of a seam in words: its panels, each once, and the edges its stretches start on.
    const auto panelsOf = [&](const std::vector<SeamStretch>& side) {
        std::vector<std::string> names;
        for (const SeamStretch& stretch : side)
            if (const std::string name = doc.contains(stretch.panel) ? doc.get(stretch.panel).name : std::string("?"); !std::ranges::contains(names, name)) names.push_back(name);
        std::string joined;
        for (const std::string& name : names) joined += (joined.empty() ? "" : ", ") + name;
        return joined;
    };
    const auto edgesOf = [&](const std::vector<SeamStretch>& side) {
        std::string names;
        for (const SeamStretch& stretch : side) names += (names.empty() ? "" : ", ") + nameOf(Reference(stretch.from.edge), doc);
        return names;
    };
    for (const SeamId id : doc.seams()) {
        const Seam& sewn = doc.get(id);
        signature += "|s" + std::to_string(id.value) + edgesOf(sewn.a) + edgesOf(sewn.b) + panelsOf(sewn.a) + panelsOf(sewn.b);
        if (!sewn.on) signature += "o";
    }
    for (const MeasurementId id : doc.measurements()) signature += "|m" + std::to_string(id.value) + doc.get(id).name;
    // Rows the user has been typing in, or has selected, are not as the document has them.
    // Of several seams, the one chosen last is the current row.
    const std::optional<SeamId> current = chosen.empty() ? std::nullopt : std::optional(chosen.back());
    const bool rowChosen = selected     ? panelOf(currentItem()) == selected
                           : current    ? seamOf(currentItem()) == current
                           : setting    ? currentItem() == rowOf(*setting)
                                        : currentItem() == nullptr;
    bool asShown = signature == shown_ && panels_->childCount() == static_cast<int>(panels.size()) && rowChosen;
    for (int i = 0; asShown && i < panels_->childCount(); ++i) asShown = panels_->child(i)->text(0) == QString::fromStdString(doc.get(panels[static_cast<std::size_t>(i)]).name);
    for (int i = 0; asShown && i < fabrics_->childCount(); ++i) asShown = fabrics_->child(i)->text(0) == QString::fromStdString(doc.get(fabrics[static_cast<std::size_t>(i)]).name);
    if (asShown) return;
    shown_ = signature;
    showing_ = true;
    qDeleteAll(panels_->takeChildren());
    qDeleteAll(seams_->takeChildren());
    qDeleteAll(measurements_->takeChildren());
    qDeleteAll(fabrics_->takeChildren());
    for (const FabricId fabric : fabrics) {
        auto* item = new QTreeWidgetItem(fabrics_, {QString::fromStdString(doc.get(fabric).name), QString::number(cutFrom(fabric))});
        item->setIcon(0, swatch(colourOf(fabric)));
        item->setData(0, fabricRole, fabric.value);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setForeground(1, theme::quiet);
        item->setToolTip(1, "How many panels are cut from it");
    }
    for (const PanelId panel : doc.panels()) {
        QColor colour;
        const Icon picture = iconOf(doc, panel, colour);
        auto* item = new QTreeWidgetItem(panels_, {QString::fromStdString(doc.get(panel).name), QString::number(doc.operations(panel).size())});
        item->setIcon(0, icon(picture, colour));
        item->setData(0, panelRole, panel.value);
        item->setData(0, baseOnlyRole, doc.get(panel).construction);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setForeground(1, theme::quiet);
        // A panel with a problem in one of its steps says so in its colour.
        for (const OpId op : doc.operations(panel))
            if (shapes.failed(op)) item->setData(0, failedRole, true);
        showState(item);
        if (selected && *selected == panel) setCurrentItem(item);
    }
    for (const SeamId id : doc.seams()) {
        const Seam& sewn = doc.get(id);
        auto* item = new QTreeWidgetItem(seams_, {QString::fromStdString(panelsOf(sewn.a) + "  ↔  " + panelsOf(sewn.b))});
        item->setData(0, seamRole, id.value);
        item->setData(0, offRole, !sewn.on);
        item->setToolTip(0, QString::fromStdString((sewn.on ? "" : "Switched off\n") + edgesOf(sewn.a) + "\n" + edgesOf(sewn.b)));
        if (!sewn.on) item->setIcon(0, icon(Icon::Inactive, theme::quiet));  // the sign its switch shows on the card
        if (current == id) setCurrentItem(item);
    }
    for (int i = 0; i < seams_->childCount(); ++i)
        if (const std::optional<SeamId> seam = seamOf(seams_->child(i)); seam && std::ranges::contains(chosen, *seam)) seams_->child(i)->setSelected(true);
    for (int i = 0; i < panels_->childCount(); ++i)
        if (const std::optional<PanelId> panel = panelOf(panels_->child(i)); panel && std::ranges::contains(others, *panel)) panels_->child(i)->setSelected(true);
    seams_->setText(1, QString::number(doc.seams().size()));
    seams_->setForeground(1, theme::quiet);
    showSeamRows();
    for (const MeasurementId id : doc.measurements()) {
        auto* item = new QTreeWidgetItem(measurements_, {QString::fromStdString(doc.get(id).name)});
        item->setData(0, measurementRole, id.value);
    }
    measurements_->setText(1, QString::number(doc.measurements().size()));
    measurements_->setForeground(1, theme::quiet);
    showMeasurementRows();
    if (!selected && !current) setCurrentItem(setting ? rowOf(*setting) : nullptr);
    showing_ = false;
}

std::vector<PanelId> Outliner::panelsShown() const { return idsUnder<PanelId>(panels_, panelRole); }
std::vector<FabricId> Outliner::fabricsShown() const { return idsUnder<FabricId>(fabrics_, fabricRole); }
std::vector<SeamId> Outliner::seamsShown() const { return idsUnder<SeamId>(seams_, seamRole); }

std::vector<PanelId> Outliner::panelsLit() const {
    std::vector<PanelId> lit;
    for (int i = 0; i < panels_->childCount(); ++i)
        if (panels_->child(i)->isSelected()) lit.push_back(*panelOf(panels_->child(i)));
    return lit;
}

void Outliner::choose(PanelId panel) {
    if (QTreeWidgetItem* row = rowUnder(panels_, panelRole, panel)) setCurrentItem(row);
}

} // namespace twintailor::ui
