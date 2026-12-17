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
    const char* key = nullptr;
};

// NOLINTNEXTLINE(bugprone-throwing-static-initialization): colours and literals only, nothing that can throw
const auto toolInfo = std::to_array<ToolInfo>({
    {Tool::Select, Icon::Select, theme::text, "Q"},
    {Tool::Move, Icon::Move, theme::text, "W"},
    {Tool::Rotate, Icon::Rotate, theme::text, "E"},
    {Tool::Scale, Icon::Scale, theme::text, "R"},
    {Tool::Rectangle, Icon::Rectangle, theme::text, ""},
    {Tool::Circle, Icon::Circle, theme::text, "C"},
    {Tool::Ring, Icon::Ring, theme::text, "G"},
    {Tool::Point, Icon::Point, theme::text, "P"},
    {Tool::Dart, Icon::Dart, theme::text, ""},
    {Tool::Curve, Icon::Curve, theme::text, "V"},
    {Tool::FreeCurve, Icon::FreeCurve, theme::text, "Shift+V"},
    {Tool::Line, Icon::Line, theme::text, "L"},
    {Tool::Length, Icon::Lengths, theme::text, ""},
    {Tool::Mirror, Icon::Mirror, theme::symmetry, "M"},
    {Tool::Pleats, Icon::Pleats, theme::text, ""},
    {Tool::Crease, Icon::Crease, theme::text, ""},
    {Tool::Cut, Icon::Cut, theme::text, "X"},
    {Tool::Split, Icon::Split, theme::text, ""},
    {Tool::Sew, Icon::Sew, theme::seam, "S"},
    {Tool::SewSeveral, Icon::SewSeveral, theme::seam, "Shift+S"},
    {Tool::Measure, Icon::Measure, theme::text, "T"},
    {Tool::MeasureAlong, Icon::MeasureAlong, theme::text, "Shift+T"},
});

const ToolInfo& infoOf(Tool tool) {
    for (const ToolInfo& info : toolInfo)
        if (info.tool == tool) return info;
    return toolInfo[0];
}

} // namespace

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
        auto* action = new QAction(icon(info.icon, info.colour), nameOf(info.tool), this);
        action->setCheckable(true);
        action->setToolTip(QString(nameOf(info.tool)) + (info.key[0] ? QString("  ·  ") + info.key : QString()));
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
    splitAtMirror_ = new QAction(icon(Icon::Mirror, theme::symmetry), "Split at the mirror", this);
    splitAtMirror_->setToolTip("Split at the mirror  ·  the selected mirrored panel becomes its half and a mirrored instance of it,\n"
                               "as two fronts that open at the middle. What was sewn to the mirrored half is sewn to the instance.");
    bake_ = new QAction(icon(Icon::FormulaToNumber, theme::formula), "Formulas to numbers", this);
    bake_->setToolTip("Formulas to numbers  ·  every formula of the selected panel becomes the number it comes to now,\nso that it follows no parameter. Useful on a copy.");
    placeFromTable_ = new QAction(icon(Icon::Reset, theme::quiet), "Place in space from the table", this);
    placeFromTable_->setToolTip("Place in space from the table  ·  put the selected panel in space where the table has it, as when it was new");
    sewAsSource_ = new QAction(icon(Icon::Instance, theme::seam), "Sew as source", this);
    sewAsSource_->setToolTip("Sew as source  ·  sew the selected instances as the panels they follow are sewn,\nfor seams made after the instances were");
    for (QAction* panelAction : {instance_, mirroredInstance_, splitAtMirror_, bake_, placeFromTable_, sewAsSource_}) panelAction->setEnabled(false);
    connect(sewAsSource_, &QAction::triggered, this, &Shelf::sewAsSourceRequested);
    connect(placeFromTable_, &QAction::triggered, this, &Shelf::placeFromTableRequested);
    connect(instance_, &QAction::triggered, this, &Shelf::instanceRequested);
    connect(mirroredInstance_, &QAction::triggered, this, &Shelf::mirroredInstanceRequested);
    connect(splitAtMirror_, &QAction::triggered, this, &Shelf::splitAtMirrorRequested);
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
    draft->addAction(splitAtMirror_);
    draft->addSeparator();
    tools(draft, {Tool::Measure, Tool::MeasureAlong});
    draft->addAction(bake_);
    draft->addAction(placeFromTable_);
    QToolBar* sew = row("Sew");
    sew->addAction(action(Tool::Sew));
    sew->addAction(action(Tool::SewSeveral));
    sew->addAction(sewAsSource_);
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
    actionRow_->addAction(resetSelected_);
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
