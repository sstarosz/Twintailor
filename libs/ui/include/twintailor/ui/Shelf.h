#pragma once
// The shelf, as in Maya, and the two bars that go with it. It owns every
// action, and shows each one in one place only:
//   - the shelf: tabs of tools that make something (Draft, Sew, Simulate);
//   - the action row, under the menu: new, open, save, undo, redo, play,
//     pause, reset, and the room for more of what is wanted whichever tab is
//     shown;
//   - the toolbox, at the window's left edge: Select, Move, Rotate, Scale,
//     the selection mode (panels, corners, edges or seams), and how the two views share the
//     middle.
// The shelf only reports: the main window decides what a tool or a button does.
// The window places the two bars with QMainWindow::addToolBar.
//
//   connect(shelf, &Shelf::toolChosen, [&](Tool tool) { ... });
//   shelf->action(Tool::Point)->trigger();
//   window.addToolBar(Qt::LeftToolBarArea, shelf->toolbox());

#include <QWidget>

#include "twintailor/session/Tools.h"

class QAction;
class QActionGroup;
class QStackedWidget;
class QTabBar;
class QToolBar;

namespace twintailor::ui {

// The tools and the selection modes are the session's (session/Tools.h): the
// shelf only shows them.
using session::SelectionMode;
using session::Tool;

// How the two views share the middle of the window: one alone, or both,
// side by side or stacked.
enum class ViewLayout { SpaceOnly, TableOnly, SideBySide, Stacked };

// Its name and a few words on what to do with it, for the tooltip and the help line.
const char* nameOf(Tool tool);
const char* hintFor(Tool tool);
// What a click takes in a selection mode, and the keys that go with it. `oneSeam`: in the seam mode one seam is
// chosen, and what can be done with it is said.
const char* hintFor(SelectionMode mode, bool oneSeam = false);

class Shelf : public QWidget {
    Q_OBJECT
public:
    explicit Shelf(QWidget* parent = nullptr);

    QAction* action(Tool tool) const;
    // The tool shown as chosen.
    Tool tool() const;
    void setTool(Tool tool);
    QAction* action(SelectionMode mode) const;
    void setMode(SelectionMode mode);  // the mode shown as chosen

    // The File menu's too; the window says what they do.
    QAction* fileNew() const { return fileNew_; }
    QAction* fileOpen() const { return fileOpen_; }
    QAction* fileSave() const { return fileSave_; }
    QAction* undo() const { return undo_; }
    QAction* redo() const { return redo_; }
    QAction* simulate() const { return simulate_; }  // checkable: running or paused
    QAction* reset() const { return reset_; }
    // In the Simulate tab: drops the cloth of the selected panels only. The window enables it while a panel is selected.
    QAction* resetSelected() const { return resetSelected_; }
    QAction* layout(ViewLayout which) const;
    QAction* mesh() const { return mesh_; }  // checkable: the cloth mesh drawn over the panels
    int tabCount() const;
    QToolBar* actionRow() const { return actionRow_; }
    QToolBar* toolbox() const { return toolbox_; }

    // What can be done to the selected panel (the instances: to every selected one); the
    // window enables them while one is selected.
    QAction* instance() const { return instance_; }
    QAction* mirroredInstance() const { return mirroredInstance_; }
    QAction* bake() const { return bake_; }
    QAction* placeFromTable() const { return placeFromTable_; }
    // In the Sew tab: the window enables it while an instance is selected.
    QAction* sewAsSource() const { return sewAsSource_; }

signals:
    // The panel placed in space again where the table has it, as when it was new.
    void placeFromTableRequested();
    void instanceRequested();
    void mirroredInstanceRequested();
    // The selected instances sewn as the panels they follow are.
    void sewAsSourceRequested();
    // Every formula of the panel replaced by the number it comes to now.
    void bakeRequested();
    void toolChosen(twintailor::ui::Tool tool);
    void modeChosen(twintailor::session::SelectionMode mode);
    void layoutChosen(twintailor::ui::ViewLayout layout);

private:
    QToolBar* row(const QString& tab);
    QToolBar* bar(int iconSize);

    QToolBar* actionRow_;
    QToolBar* toolbox_;
    QTabBar* tabs_;
    QStackedWidget* rows_;
    QActionGroup* toolGroup_;
    QActionGroup* modeGroup_;
    QActionGroup* layoutGroup_;
    std::vector<std::pair<Tool, QAction*>> tools_;
    std::vector<std::pair<SelectionMode, QAction*>> modes_;
    std::vector<std::pair<ViewLayout, QAction*>> layouts_;
    QAction* fileNew_;
    QAction* fileOpen_;
    QAction* fileSave_;
    QAction* undo_;
    QAction* redo_;
    QAction* simulate_;
    QAction* reset_;
    QAction* resetSelected_;
    QAction* mesh_;
    QAction* instance_;
    QAction* mirroredInstance_;
    QAction* bake_;
    QAction* placeFromTable_;
    QAction* sewAsSource_;
};

} // namespace twintailor::ui
