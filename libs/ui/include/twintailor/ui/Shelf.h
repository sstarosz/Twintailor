#pragma once

#include <cstdint>
#include <QWidget>

#include "twintailor/session/Tools.h"

class QAction;
class QActionGroup;
class QStackedWidget;
class QTabBar;
class QToolBar;

namespace twintailor::ui {

// The tools and the selection modes are the session's (session/Tools.h), with
// their names and hints: the shelf only shows them.
using session::SelectionMode;
using session::Tool;

// How the two views share the middle of the window: one alone, or both,
// side by side or stacked.
enum class ViewLayout : uint8_t { SpaceOnly, TableOnly, SideBySide, Stacked };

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
    QAction* fileNew() const { return m_fileNew; }
    QAction* fileOpen() const { return m_fileOpen; }
    QAction* fileSave() const { return m_fileSave; }
    QAction* undo() const { return m_undo; }
    QAction* redo() const { return m_redo; }
    QAction* simulate() const { return m_simulate; }  // checkable: running or paused
    QAction* reset() const { return m_reset; }
    // Beside Reset, under the menu: drops the cloth of the selected panels only. The window enables it while a panel is selected.
    QAction* resetSelected() const { return m_resetSelected; }
    QAction* layout(ViewLayout which) const;
    QAction* mesh() const { return m_mesh; }  // checkable: the cloth mesh drawn over the panels
    QToolBar* actionRow() const { return m_actionRow; }
    QToolBar* toolbox() const { return m_toolbox; }

    // What can be done to the selected panel (the instances: to every selected one); the
    // window enables them while one is selected.
    QAction* instance() const { return m_instance; }
    QAction* mirroredInstance() const { return m_mirroredInstance; }
    QAction* splitAtMirror() const { return m_splitAtMirror; }
    QAction* bake() const { return m_bake; }
    QAction* placeFromTable() const { return m_placeFromTable; }
    // In the Sew tab: the window enables it while an instance is selected.
    QAction* sewAsSource() const { return m_sewAsSource; }

signals:
    // The panel placed in space again where the table has it, as when it was new.
    void placeFromTableRequested();
    void instanceRequested();
    void mirroredInstanceRequested();
    void splitAtMirrorRequested();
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

    QToolBar* m_actionRow;
    QToolBar* m_toolbox;
    QTabBar* m_tabs;
    QStackedWidget* m_rows;
    QActionGroup* m_toolGroup;
    QActionGroup* m_modeGroup;
    QActionGroup* m_layoutGroup;
    std::vector<std::pair<Tool, QAction*>> m_tools;
    std::vector<std::pair<SelectionMode, QAction*>> m_modes;
    std::vector<std::pair<ViewLayout, QAction*>> m_layouts;
    QAction* m_fileNew;
    QAction* m_fileOpen;
    QAction* m_fileSave;
    QAction* m_undo;
    QAction* m_redo;
    QAction* m_simulate;
    QAction* m_reset;
    QAction* m_resetSelected;
    QAction* m_mesh;
    QAction* m_instance;
    QAction* m_mirroredInstance;
    QAction* m_splitAtMirror;
    QAction* m_bake;
    QAction* m_placeFromTable;
    QAction* m_sewAsSource;
};

}  // namespace twintailor::ui
