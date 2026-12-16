#include "twintailor/ui/Shelf.h"

#include <QAction>
#include <QActionGroup>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <array>

#include "Icons.h"

namespace twintailor::ui {

namespace {

struct ToolInfo {
    Tool tool{};
    Icon icon{};
    QColor colour;
    const char* name = nullptr;
    const char* key = nullptr;
    const char* hint = nullptr;
};

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): colours and literals only, nothing that can throw
const auto toolInfo = std::to_array<ToolInfo>({
    {Tool::Select, Icon::Select, theme::text, "Select", "Q", "Shift holds a drag to one axis, Ctrl snaps to the grid. Shift-click or a box selects several panels; a box on one panel selects its corners. Delete removes; Ctrl+C, V and D copy."},
    {Tool::Move, Icon::Move, theme::text, "Move", "W", "Drag an arrow to move along it, a square to move in its plane. Ctrl: whole centimetres."},
    {Tool::Rotate, Icon::Rotate, theme::text, "Rotate", "E", "Drag a ring to turn about its axis. Ctrl: steps of 15°."},
    {Tool::Scale, Icon::Scale, theme::text, "Scale", "R", "Drag a handle to stretch along it, the middle to scale evenly. Ctrl: steps of 10 %."},
    {Tool::Rectangle, Icon::Rectangle, theme::text, "Rectangle", "", "Drag on the table."},
    {Tool::Circle, Icon::Circle, theme::text, "Circle", "C", "Drag from the centre out."},
    {Tool::Ring, Icon::Ring, theme::text, "Ring", "G", "Click on the table."},
    {Tool::Point, Icon::Point, theme::text, "Point", "P", "Click an edge: a point goes there. Drag it to move it; double-click it to type how far it is from the corner."},
    {Tool::Dart, Icon::Dart, theme::text, "Dart", "", "Click an edge: a dart goes into it, sewn shut. Press inside a panel and drag: a dart with two tips is drawn from one tip to the other, leaning as you draw it; Ctrl: square to its edge, or 45°. A click inside puts one of the usual size. Then drag its points to correct it, or type its numbers in its card."},
    {Tool::Curve, Icon::Curve, theme::text, "Curve", "V", "Click an edge or a line: it bends into an arc. Drag the circle in its middle to shape it."},
    {Tool::FreeCurve, Icon::FreeCurve, theme::text, "Free curve", "Shift+V", "Click an edge: it becomes a free curve. Drag its two handles to shape it."},
    {Tool::Line, Icon::Line, theme::text, "Line", "L", "Click where it starts, then where it ends."},
    {Tool::Length, Icon::Lengths, theme::text, "Length", "", "Click an edge or a line, then type its length: a waist and an ankle can differ, and so can a knee."},
    {Tool::Mirror, Icon::Mirror, theme::symmetry, "Mirror", "M", "Click a straight edge."},
    {Tool::Pleats, Icon::Pleats, theme::text, "Pleats", "", "Click a straight edge, or the inner edge of a ring: pleats are spread evenly along it, to the side across; on a ring they fan out. Then type how many and how deep, and choose which way they turn."},
    {Tool::Crease, Icon::Crease, theme::text, "Crease", "", "Click an internal line: the cloth folds along it, flat towards the front, and a card opens with its angle, hold and opening. Click it again to fold the other way. Click a fold of a pleat to give that one fold numbers of its own."},
    {Tool::Cut, Icon::Cut, theme::text, "Cut", "X", "Click a line across a panel, then the piece that stays."},
    {Tool::Split, Icon::Split, theme::text, "Split", "", "Click an internal line."},
    {Tool::Sew, Icon::Sew, theme::seam, "Sew", "S", "Click an edge near the end where it starts, then the edge to sew it to: it runs the way that sews the two straight, and start meets start."},
    {Tool::SewSeveral, Icon::SewSeveral, theme::seam, "Sew several", "Shift+S",
     "Click the edges of one side, the first near the end where it starts; the others run the way that sews it straight, and edges that meet are sewn in the order round the outline. A chosen one clicked again turns round, Backspace or Ctrl+Z takes the last back. Enter, then the other side, and Enter sews. Esc drops it. With a seam selected, it opens that seam to change it."},
    {Tool::Measure, Icon::Measure, theme::text, "Measure", "T", "Click the body in 3D to measure round it, level. Shift-click: straight across an arm or a leg. With one edge selected on the table: names its length, to use in formulas."},
    {Tool::MeasureAlong, Icon::MeasureAlong, theme::text, "Measure along", "Shift+T", "Click two spots on the body in 3D to measure the way along the skin between them. Ctrl-click adds a spot on the way."},
});

const ToolInfo& infoOf(Tool tool) {
    for (const ToolInfo& info : toolInfo)
        if (info.tool == tool) return info;
    return toolInfo[0];
}

} // namespace

const char* nameOf(Tool tool) { return infoOf(tool).name; }

const char* hintFor(Tool tool) { return infoOf(tool).hint; }

const char* hintFor(SelectionMode mode, bool oneSeam) {
    if (mode == SelectionMode::Panel) return "Panel mode: a click or a box takes panels; the chosen panel's corners and handles drag. 2 chooses corners, 3 edges, 4 seams.";
    if (mode == SelectionMode::Corner)
        return "Corner mode: click or drag any corner, or box several; Shift or Ctrl adds. Delete removes added points. Esc: panels.";
    if (mode == SelectionMode::Edge)
        return "Edge mode: click an edge or a line, or drag a box across several; Shift or Ctrl adds. S sews two; V curves one, M mirrors, T names its length. Double-click a crease or a pleat's fold to set it. Esc: panels.";
    if (oneSeam)
        return "Drag a bar at an end of the seam along the outline to shorten or extend it. Click a notch (the short mark across an edge) to turn its stretch round; Shift+S opens the seam to change more; Delete removes it. Esc goes back to panels.";
    return "Seam mode: click a seam to choose it, then drag its ends to shorten or extend it. Click a sewn edge or its dotted link, or drag a box across edges; Shift or Ctrl adds. Esc goes back to panels.";
}

Shelf::Shelf(QWidget* parent) : QWidget(parent) {
    tabs_ = new QTabBar(this);
    tabs_->setDrawBase(false);
    tabs_->setExpanding(false);
    rows_ = new QStackedWidget(this);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(tabs_);
    column->addWidget(rows_);

    toolGroup_ = new QActionGroup(this);
    toolGroup_->setExclusive(true);
    for (const ToolInfo& info : toolInfo) {
        auto* action = new QAction(icon(info.icon, info.colour), info.name, this);
        action->setCheckable(true);
        action->setToolTip(QString(info.name) + (info.key[0] ? QString("  ·  ") + info.key : QString()));
        if (info.key[0]) action->setShortcut(QKeySequence(info.key));
        action->setActionGroup(toolGroup_);
        const Tool tool = info.tool;
        connect(action, &QAction::triggered, this, [this, tool] { emit toolChosen(tool); });
        tools_.emplace_back(tool, action);
    }
    action(Tool::Select)->setChecked(true);

    modeGroup_ = new QActionGroup(this);
    for (const auto& [mode, picture, colour, name, key, tip] :
         {std::tuple{SelectionMode::Panel, Icon::PanelMode, theme::text, "Select panels", "1", "Select panels  ·  1"},
          std::tuple{SelectionMode::Corner, Icon::CornerMode, theme::selected, "Select corners", "2", "Select corners  ·  2"},
          std::tuple{SelectionMode::Edge, Icon::EdgeMode, theme::selected, "Select edges", "3", "Select edges  ·  3"},
          std::tuple{SelectionMode::Seam, Icon::SeamMode, theme::seam, "Select seams", "4", "Select seams  ·  4"}}) {
        auto* made = new QAction(icon(picture, colour), name, this);
        made->setCheckable(true);
        made->setActionGroup(modeGroup_);
        made->setShortcut(QKeySequence(key));
        made->setToolTip(tip);
        const SelectionMode chosen = mode;
        connect(made, &QAction::triggered, this, [this, chosen] { emit modeChosen(chosen); });
        modes_.emplace_back(mode, made);
    }
    action(SelectionMode::Panel)->setChecked(true);

    const auto fileAction = [&](Icon picture, const char* objectName, const QString& text, QKeySequence::StandardKey key, const QString& tip) {
        auto* made = new QAction(icon(picture), text, this);
        made->setObjectName(objectName);
        made->setShortcut(key);
        made->setToolTip(tip);
        return made;
    };
    fileNew_ = fileAction(Icon::NewFile, "fileNew", "New", QKeySequence::New, "New  ·  Ctrl+N");
    fileOpen_ = fileAction(Icon::OpenFile, "fileOpen", "Open…", QKeySequence::Open, "Open  ·  Ctrl+O");
    fileSave_ = fileAction(Icon::SaveFile, "fileSave", "Save", QKeySequence::Save, "Save  ·  Ctrl+S");
    undo_ = new QAction(icon(Icon::Undo), "Undo", this);
    undo_->setShortcut(QKeySequence::Undo);
    undo_->setToolTip("Undo  ·  Ctrl+Z");
    redo_ = new QAction(icon(Icon::Redo), "Redo", this);
    redo_->setShortcuts({QKeySequence::Redo, QKeySequence("Ctrl+Y")});
    redo_->setToolTip("Redo  ·  Ctrl+Y");
    simulate_ = new QAction(icon(Icon::Play, theme::formula), "Simulate", this);
    simulate_->setCheckable(true);
    simulate_->setShortcut(QKeySequence("Space"));
    simulate_->setToolTip("Simulate  ·  Space");
    connect(simulate_, &QAction::toggled, this, [this](bool on) {
        simulate_->setIcon(on ? icon(Icon::Pause) : icon(Icon::Play, theme::formula));
        simulate_->setText(on ? "Pause" : "Simulate");
        simulate_->setToolTip(on ? "Pause  ·  Space" : "Simulate  ·  Space");
    });
    reset_ = new QAction(icon(Icon::Reset), "Reset the cloth", this);
    reset_->setToolTip("Reset the cloth  ·  drop it again from where the panels are placed");
    resetSelected_ = new QAction(icon(Icon::ResetSelected), "Reset the selected panels", this);
    resetSelected_->setToolTip("Reset the selected panels  ·  drop only their cloth again from where they are placed;\nthe other panels keep their drape");
    resetSelected_->setEnabled(false);

    instance_ = new QAction(icon(Icon::Instance, theme::instance), "Instance", this);
    instance_->setToolTip("Instance  ·  a panel that follows the selected one entirely, sewn as it is.\nSeveral selected panels get one each.");
    mirroredInstance_ = new QAction(icon(Icon::Mirror, theme::instance), "Mirrored instance", this);
    mirroredInstance_->setToolTip("Mirrored instance  ·  follows the selected panel, flipped left to right, sewn as it is.\nSeveral selected panels get one each.");
    bake_ = new QAction(icon(Icon::FormulaToNumber, theme::formula), "Formulas to numbers", this);
    bake_->setToolTip("Formulas to numbers  ·  every formula of the selected panel becomes the number it comes to now,\nso that it follows no parameter. Useful on a copy.");
    placeFromTable_ = new QAction(icon(Icon::Reset, theme::quiet), "Place in space from the table", this);
    placeFromTable_->setToolTip("Place in space from the table  ·  put the selected panel in space where the table has it, as when it was new");
    sewAsSource_ = new QAction(icon(Icon::Instance, theme::seam), "Sew as source", this);
    sewAsSource_->setToolTip("Sew as source  ·  sew the selected instances as the panels they follow are sewn,\nfor seams made after the instances were");
    for (QAction* panelAction : {instance_, mirroredInstance_, bake_, placeFromTable_, sewAsSource_}) panelAction->setEnabled(false);
    connect(sewAsSource_, &QAction::triggered, this, &Shelf::sewAsSourceRequested);
    connect(placeFromTable_, &QAction::triggered, this, &Shelf::placeFromTableRequested);
    connect(instance_, &QAction::triggered, this, &Shelf::instanceRequested);
    connect(mirroredInstance_, &QAction::triggered, this, &Shelf::mirroredInstanceRequested);
    connect(bake_, &QAction::triggered, this, &Shelf::bakeRequested);

    layoutGroup_ = new QActionGroup(this);
    for (const auto& [which, picture, name] : {std::tuple{ViewLayout::SpaceOnly, Icon::SpaceOnly, "3D view only"},
                                                std::tuple{ViewLayout::TableOnly, Icon::TableOnly, "Table only"},
                                                std::tuple{ViewLayout::SideBySide, Icon::SideBySide, "Side by side"},
                                                std::tuple{ViewLayout::Stacked, Icon::Stacked, "Stacked"}}) {
        auto* action = new QAction(icon(picture, theme::quiet), name, this);
        action->setCheckable(true);
        action->setActionGroup(layoutGroup_);
        const ViewLayout chosen = which;
        connect(action, &QAction::triggered, this, [this, chosen] { emit layoutChosen(chosen); });
        layouts_.emplace_back(which, action);
    }
    layout(ViewLayout::SideBySide)->setChecked(true);

    mesh_ = new QAction(icon(Icon::Mesh), "Cloth mesh", this);
    mesh_->setCheckable(true);
    mesh_->setToolTip("Cloth mesh  ·  the triangles the cloth is made of");

    const auto tools = [&](QToolBar* to, std::initializer_list<Tool> group) {
        for (Tool tool : group) to->addAction(action(tool));
        to->addSeparator();
    };
    // Each action is shown once. What every stage needs is in the two bars
    // around the shelf; the tabs hold what is made in that stage. Draft is in
    // groups: shapes; what changes an edge or a line; the folds that stand for
    // several of those at once; what repeats a whole panel; the body; the panel's
    // formulas and place.
    QToolBar* draft = row("Draft");
    tools(draft, {Tool::Rectangle, Tool::Circle, Tool::Ring});
    tools(draft, {Tool::Point, Tool::Curve, Tool::FreeCurve, Tool::Line, Tool::Length, Tool::Cut, Tool::Split});
    tools(draft, {Tool::Dart, Tool::Pleats, Tool::Crease});
    draft->addAction(action(Tool::Mirror));
    draft->addAction(instance_);
    draft->addAction(mirroredInstance_);
    draft->addSeparator();
    tools(draft, {Tool::Measure, Tool::MeasureAlong});
    draft->addAction(bake_);
    draft->addAction(placeFromTable_);
    QToolBar* sew = row("Sew");
    sew->addAction(action(Tool::Sew));
    sew->addAction(action(Tool::SewSeveral));
    sew->addAction(sewAsSource_);
    QToolBar* simulate = row("Simulate");
    simulate->addAction(resetSelected_);
    connect(tabs_, &QTabBar::currentChanged, rows_, &QStackedWidget::setCurrentIndex);

    // Under the menu, whichever tab is shown. More can be added at the end:
    // the room that is left is the bar's own.
    actionRow_ = bar(22);
    actionRow_->addAction(fileNew_);
    actionRow_->addAction(fileOpen_);
    actionRow_->addAction(fileSave_);
    actionRow_->addSeparator();
    actionRow_->addAction(undo_);
    actionRow_->addAction(redo_);
    actionRow_->addSeparator();
    actionRow_->addAction(simulate_);
    actionRow_->addAction(reset_);
    actionRow_->addSeparator();
    actionRow_->addAction(mesh_);

    // At the window's left edge: the tools that work on what is there.
    toolbox_ = bar(28);
    toolbox_->setOrientation(Qt::Vertical);
    for (Tool tool : {Tool::Select, Tool::Move, Tool::Rotate, Tool::Scale}) toolbox_->addAction(action(tool));
    toolbox_->addSeparator();
    for (const auto& [mode, modeAction] : modes_) toolbox_->addAction(modeAction);
    // The views' layouts sit at the bottom of the bar, as in Maya.
    auto* room = new QWidget(toolbox_);
    room->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    toolbox_->addWidget(room);
    for (const auto& [which, layoutAction] : layouts_) toolbox_->addAction(layoutAction);

    // Keys work from every tab, as the actions are on the shelf, which is always shown.
    for (const auto& [which, toolAction] : tools_) addAction(toolAction);
    for (const auto& [mode, modeAction] : modes_) addAction(modeAction);
    for (QAction* keyed : {fileNew_, fileOpen_, fileSave_, undo_, redo_, simulate_, reset_, mesh_}) addAction(keyed);
}

QToolBar* Shelf::bar(int iconSize) {
    auto* made = new QToolBar(this);
    made->setObjectName("shelfRow");
    made->setIconSize(QSize(iconSize, iconSize));
    made->setToolButtonStyle(Qt::ToolButtonIconOnly);
    made->setMovable(false);
    return made;
}

QToolBar* Shelf::row(const QString& tab) {
    QToolBar* made = bar(28);
    tabs_->addTab(tab);
    rows_->addWidget(made);
    return made;
}

QAction* Shelf::action(Tool tool) const {
    for (const auto& [which, action] : tools_)
        if (which == tool) return action;
    return nullptr;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it changes the buttons shown
void Shelf::setTool(Tool tool) { action(tool)->setChecked(true); }

Tool Shelf::tool() const {
    for (const auto& [which, action] : tools_)
        if (action->isChecked()) return which;
    return Tool::Select;
}

QAction* Shelf::action(SelectionMode mode) const {
    for (const auto& [which, action] : modes_)
        if (which == mode) return action;
    return nullptr;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it changes the buttons shown
void Shelf::setMode(SelectionMode mode) { action(mode)->setChecked(true); }

QAction* Shelf::layout(ViewLayout which) const {
    for (const auto& [kind, action] : layouts_)
        if (kind == which) return action;
    return nullptr;
}

int Shelf::tabCount() const { return tabs_->count(); }

} // namespace twintailor::ui
