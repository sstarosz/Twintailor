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

}  // namespace

Shelf::Shelf(QWidget* parent) : QWidget(parent) {
    m_tabs = new QTabBar(this);
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_rows = new QStackedWidget(this);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_tabs);
    column->addWidget(m_rows);

    m_toolGroup = new QActionGroup(this);
    m_toolGroup->setExclusive(true);
    for (const ToolInfo& info : toolInfo) {
        auto* action = new QAction(icon(info.icon, info.colour), nameOf(info.tool), this);
        action->setCheckable(true);
        action->setToolTip(QString(nameOf(info.tool)) + (info.key[0] ? QString("  ·  ") + info.key : QString()));
        if (info.key[0]) {
            action->setShortcut(QKeySequence(info.key));
        }
        action->setActionGroup(m_toolGroup);
        const Tool tool = info.tool;
        connect(action, &QAction::triggered, this, [this, tool] { emit toolChosen(tool); });
        m_tools.emplace_back(tool, action);
    }
    action(Tool::Select)->setChecked(true);

    m_modeGroup = new QActionGroup(this);
    for (const auto& [mode, picture, colour, name, key, tip] :
         {std::tuple{SelectionMode::Panel, Icon::PanelMode, theme::text, "Select panels", "1", "Select panels  ·  1"},
          std::tuple{SelectionMode::Corner, Icon::CornerMode, theme::selected, "Select corners", "2", "Select corners  ·  2"},
          std::tuple{SelectionMode::Edge, Icon::EdgeMode, theme::selected, "Select edges", "3", "Select edges  ·  3"},
          std::tuple{SelectionMode::Seam, Icon::SeamMode, theme::seam, "Select seams", "4", "Select seams  ·  4"}}) {
        auto* made = new QAction(icon(picture, colour), name, this);
        made->setCheckable(true);
        made->setActionGroup(m_modeGroup);
        made->setShortcut(QKeySequence(key));
        made->setToolTip(tip);
        const SelectionMode chosen = mode;
        connect(made, &QAction::triggered, this, [this, chosen] { emit modeChosen(chosen); });
        m_modes.emplace_back(mode, made);
    }
    action(SelectionMode::Panel)->setChecked(true);

    const auto fileAction = [&](Icon picture, const char* objectName, const QString& text, QKeySequence::StandardKey key,
                                const QString& tip) {
        auto* made = new QAction(icon(picture), text, this);
        made->setObjectName(objectName);
        made->setShortcut(key);
        made->setToolTip(tip);
        return made;
    };
    m_fileNew = fileAction(Icon::NewFile, "fileNew", "New", QKeySequence::New, "New  ·  Ctrl+N");
    m_fileOpen = fileAction(Icon::OpenFile, "fileOpen", "Open…", QKeySequence::Open, "Open  ·  Ctrl+O");
    m_fileSave = fileAction(Icon::SaveFile, "fileSave", "Save", QKeySequence::Save, "Save  ·  Ctrl+S");
    m_undo = new QAction(icon(Icon::Undo), "Undo", this);
    m_undo->setShortcut(QKeySequence::Undo);
    m_undo->setToolTip("Undo  ·  Ctrl+Z");
    m_redo = new QAction(icon(Icon::Redo), "Redo", this);
    m_redo->setShortcuts({QKeySequence::Redo, QKeySequence("Ctrl+Y")});
    m_redo->setToolTip("Redo  ·  Ctrl+Y");
    m_simulate = new QAction(icon(Icon::Play, theme::formula), "Simulate", this);
    m_simulate->setCheckable(true);
    m_simulate->setShortcut(QKeySequence("Space"));
    m_simulate->setToolTip("Simulate  ·  Space");
    connect(m_simulate, &QAction::toggled, this, [this](bool on) {
        m_simulate->setIcon(on ? icon(Icon::Pause) : icon(Icon::Play, theme::formula));
        m_simulate->setText(on ? "Pause" : "Simulate");
        m_simulate->setToolTip(on ? "Pause  ·  Space" : "Simulate  ·  Space");
    });
    m_reset = new QAction(icon(Icon::Reset), "Reset the cloth", this);
    m_reset->setToolTip("Reset the cloth  ·  drop it again from where the panels are placed");
    m_resetSelected = new QAction(icon(Icon::ResetSelected), "Reset the selected panels", this);
    m_resetSelected->setToolTip(
        "Reset the selected panels  ·  drop only their cloth again from where they are placed;\nthe other panels keep their drape");
    m_resetSelected->setEnabled(false);

    m_instance = new QAction(icon(Icon::Instance, theme::instance), "Instance", this);
    m_instance->setToolTip(
        "Instance  ·  a panel that follows the selected one entirely, sewn as it is.\nSeveral selected panels get one each.");
    m_mirroredInstance = new QAction(icon(Icon::Mirror, theme::instance), "Mirrored instance", this);
    m_mirroredInstance->setToolTip(
        "Mirrored instance  ·  follows the selected panel, flipped left to right, sewn as it is.\nSeveral selected panels get one each.");
    m_splitAtMirror = new QAction(icon(Icon::Mirror, theme::symmetry), "Split at the mirror", this);
    m_splitAtMirror->setToolTip("Split at the mirror  ·  the selected mirrored panel becomes its half and a mirrored instance of it,\n"
                                "as two fronts that open at the middle. What was sewn to the mirrored half is sewn to the instance.");
    m_bake = new QAction(icon(Icon::FormulaToNumber, theme::formula), "Formulas to numbers", this);
    m_bake->setToolTip(
        "Formulas to numbers  ·  every formula of the selected panel becomes the number it comes to now,\nso that it follows no parameter. Useful on a copy.");
    m_placeFromTable = new QAction(icon(Icon::Reset, theme::quiet), "Place in space from the table", this);
    m_placeFromTable->setToolTip(
        "Place in space from the table  ·  put the selected panel in space where the table has it, as when it was new");
    m_sewAsSource = new QAction(icon(Icon::Instance, theme::seam), "Sew as source", this);
    m_sewAsSource->setToolTip(
        "Sew as source  ·  sew the selected instances as the panels they follow are sewn,\nfor seams made after the instances were");
    for (QAction* panelAction : {m_instance, m_mirroredInstance, m_splitAtMirror, m_bake, m_placeFromTable, m_sewAsSource}) {
        panelAction->setEnabled(false);
    }
    connect(m_sewAsSource, &QAction::triggered, this, &Shelf::sewAsSourceRequested);
    connect(m_placeFromTable, &QAction::triggered, this, &Shelf::placeFromTableRequested);
    connect(m_instance, &QAction::triggered, this, &Shelf::instanceRequested);
    connect(m_mirroredInstance, &QAction::triggered, this, &Shelf::mirroredInstanceRequested);
    connect(m_splitAtMirror, &QAction::triggered, this, &Shelf::splitAtMirrorRequested);
    connect(m_bake, &QAction::triggered, this, &Shelf::bakeRequested);

    m_layoutGroup = new QActionGroup(this);
    for (const auto& [which, picture, name] : {std::tuple{ViewLayout::SpaceOnly, Icon::SpaceOnly, "3D view only"},
                                               std::tuple{ViewLayout::TableOnly, Icon::TableOnly, "Table only"},
                                               std::tuple{ViewLayout::SideBySide, Icon::SideBySide, "Side by side"},
                                               std::tuple{ViewLayout::Stacked, Icon::Stacked, "Stacked"}}) {
        auto* action = new QAction(icon(picture, theme::quiet), name, this);
        action->setCheckable(true);
        action->setActionGroup(m_layoutGroup);
        const ViewLayout chosen = which;
        connect(action, &QAction::triggered, this, [this, chosen] { emit layoutChosen(chosen); });
        m_layouts.emplace_back(which, action);
    }
    layout(ViewLayout::SideBySide)->setChecked(true);

    m_mesh = new QAction(icon(Icon::Mesh), "Cloth mesh", this);
    m_mesh->setCheckable(true);
    m_mesh->setToolTip("Cloth mesh  ·  the triangles the cloth is made of");

    const auto tools = [&](QToolBar* to, std::initializer_list<Tool> group) {
        for (Tool tool : group) {
            to->addAction(action(tool));
        }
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
    draft->addAction(m_instance);
    draft->addAction(m_mirroredInstance);
    draft->addAction(m_splitAtMirror);
    draft->addSeparator();
    tools(draft, {Tool::Measure, Tool::MeasureAlong});
    draft->addAction(m_bake);
    draft->addAction(m_placeFromTable);
    QToolBar* sew = row("Sew");
    sew->addAction(action(Tool::Sew));
    sew->addAction(action(Tool::SewSeveral));
    sew->addAction(m_sewAsSource);
    connect(m_tabs, &QTabBar::currentChanged, m_rows, &QStackedWidget::setCurrentIndex);

    // Under the menu, whichever tab is shown. More can be added at the end:
    // the room that is left is the bar's own.
    m_actionRow = bar(22);
    m_actionRow->addAction(m_fileNew);
    m_actionRow->addAction(m_fileOpen);
    m_actionRow->addAction(m_fileSave);
    m_actionRow->addSeparator();
    m_actionRow->addAction(m_undo);
    m_actionRow->addAction(m_redo);
    m_actionRow->addSeparator();
    m_actionRow->addAction(m_simulate);
    m_actionRow->addAction(m_reset);
    m_actionRow->addAction(m_resetSelected);
    m_actionRow->addSeparator();
    m_actionRow->addAction(m_mesh);

    // At the window's left edge: the tools that work on what is there.
    m_toolbox = bar(28);
    m_toolbox->setOrientation(Qt::Vertical);
    for (Tool tool : {Tool::Select, Tool::Move, Tool::Rotate, Tool::Scale}) {
        m_toolbox->addAction(action(tool));
    }
    m_toolbox->addSeparator();
    for (const auto& [mode, modeAction] : m_modes) {
        m_toolbox->addAction(modeAction);
    }
    // The views' layouts sit at the bottom of the bar, as in Maya.
    auto* room = new QWidget(m_toolbox);
    room->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_toolbox->addWidget(room);
    for (const auto& [which, layoutAction] : m_layouts) {
        m_toolbox->addAction(layoutAction);
    }

    // Keys work from every tab, as the actions are on the shelf, which is always shown.
    for (const auto& [which, toolAction] : m_tools) {
        addAction(toolAction);
    }
    for (const auto& [mode, modeAction] : m_modes) {
        addAction(modeAction);
    }
    for (QAction* keyed : {m_fileNew, m_fileOpen, m_fileSave, m_undo, m_redo, m_simulate, m_reset, m_mesh}) {
        addAction(keyed);
    }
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
    m_tabs->addTab(tab);
    m_rows->addWidget(made);
    return made;
}

QAction* Shelf::action(Tool tool) const {
    for (const auto& [which, action] : m_tools) {
        if (which == tool) {
            return action;
        }
    }
    return nullptr;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it changes the buttons shown
void Shelf::setTool(Tool tool) { action(tool)->setChecked(true); }

Tool Shelf::tool() const {
    for (const auto& [which, action] : m_tools) {
        if (action->isChecked()) {
            return which;
        }
    }
    return Tool::Select;
}

QAction* Shelf::action(SelectionMode mode) const {
    for (const auto& [which, action] : m_modes) {
        if (which == mode) {
            return action;
        }
    }
    return nullptr;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it changes the buttons shown
void Shelf::setMode(SelectionMode mode) { action(mode)->setChecked(true); }

QAction* Shelf::layout(ViewLayout which) const {
    for (const auto& [kind, action] : m_layouts) {
        if (kind == which) {
            return action;
        }
    }
    return nullptr;
}

}  // namespace twintailor::ui
