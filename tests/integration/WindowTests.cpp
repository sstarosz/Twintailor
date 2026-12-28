// The Qt window, used through its own widgets the way a person would, without
// a screen (QT_QPA_PLATFORM=offscreen): what the document became is checked.

#include <algorithm>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QIcon>
#include <QFocusEvent>
#include <QGridLayout>
#include <QKeyEvent>
#include <QImage>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QCursor>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QStatusBar>
#include <QSysInfo>
#include <QToolTip>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidgetItemIterator>
#include <QScrollBar>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>
#include <atomic>
#include <chrono>
#include <clocale>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <new>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Text.h"
#include "twintailor/render/Renderer.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"
#include "twintailor/ui/Application.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/AvatarDialog.h"
#include "twintailor/ui/CreaseCard.h"
#include "twintailor/ui/LengthCard.h"
#include "twintailor/ui/MainWindow.h"
#include "twintailor/ui/NameCard.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/ParametersPanel.h"
#include "twintailor/ui/PleatsCard.h"
#include "twintailor/ui/CornerCard.h"
#include "twintailor/ui/PointCard.h"
#include "twintailor/ui/ShapeCard.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "twintailor/ui/ValueLine.h"
#include "Expect.h"
#include "Lines.h"
#include "Memory.h"

using namespace twintailor;
using namespace twintailor::ui;

// How the system's wheel comes into Qt: declared here as Qt's own test headers
// declare it (QtTest/qtestwheel.h).
QT_BEGIN_NAMESPACE
// NOLINTNEXTLINE(readability-redundant-declaration): some versions of Qt declare it, not all
Q_GUI_EXPORT void qt_handleWheelEvent(QWindow* window,
                                      const QPointF& local,
                                      const QPointF& global,
                                      QPoint pixelDelta,
                                      QPoint angleDelta,
                                      Qt::KeyboardModifiers mods,
                                      Qt::ScrollPhase phase);
QT_END_NAMESPACE

namespace {

bool onWindows() { return QSysInfo::kernelType() == "winnt"; }

// A panel's inside filled in amber, the selection's colour, over what it was before.
bool filled(QColor now,
            QColor before) {
    return now != before && now.red() - now.blue() > before.red() - before.blue() + 50;
}

// What a widget shows, drawn four times as large: a thin line or letter has pixels of its own colour wherever it falls
// between the pixels of the screen, which the fonts and the sizes of the docks decide.
QImage closeUp(QWidget* widget) {
    constexpr int larger = 4;
    QImage picture(widget->size() * larger, QImage::Format_ARGB32_Premultiplied);
    picture.setDevicePixelRatio(larger);
    picture.fill(Qt::black);
    widget->render(&picture);
    return picture;
}

// One application for the whole run, as Qt wants. EndsTheApplication deletes it
// when the run ends.
Application& application() {
    static int argc = 1;
    static std::array name = std::to_array("twintailor_window_tests");
    static std::array<char*, 2> argv{name.data(), nullptr};
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    // The off-screen platform finds no fonts of its own and draws every letter a square; with the screen's
    // fonts, words and cards are as wide as the window has them.
    if (!qEnvironmentVariableIsSet("QT_QPA_FONTDIR")) {
        qputenv("QT_QPA_FONTDIR", "C:/Windows/Fonts");
    }
    static Application& app = *new Application(argc, argv.data());
    static const bool themed = (theme::apply(app), true);
    (void)themed;
    // One renderer, never deleted, keeps the graphics driver loaded for the
    // whole run. Every window makes and ends a renderer of its own; were the
    // driver unloaded with the last and loaded again with the next, a thread
    // the driver left running would crash the run (seen with NVIDIA's driver,
    // often when many tests run at once). The program has one window, so it
    // loads the driver once.
    static const render::Renderer* const driverKept = [] {
        auto made = render::Renderer::create({});
        return made ? made->release() : nullptr;
    }();
    (void)driverKept;
    return app;
}

// Deletes the application when every test has run, while all of Qt is still loaded. Left to the end of the
// program, Qt's platform without a screen crashed in its own clean-up once lists had been opened (#268), after
// the run had passed, so that CTest did not see it. Ended here, a crash fails the run.
class EndsTheApplication : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;
    void testRunEnded(const Catch::TestRunStats&) override {
        if (!QApplication::instance()) {
            return;  // no test made it: listing the tests, say
        }
        QApplication::processEvents();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        delete QApplication::instance();
    }
};
CATCH_REGISTER_LISTENER(EndsTheApplication)

// The window with the T-shirt body open, the cloth stepping once a tick.
struct Window {
    QApplication& app = application();  // first: members are made in this order
    MainWindow window{session::Threading::OneStepPerAdvance};
    Window() {
        window.openSample(5);
        window.show();
        waitForTheBody();
    }
    // An avatar is there at once; working out how to collide with it takes a
    // moment, and longer in a build that is not optimised.
    void waitForTheBody() {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!window.session().bodyReady() && std::chrono::steady_clock::now() < limit) {
            window.tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        REQUIRE(window.session().bodyReady());
        window.tick();
    }
    const Document& doc() const { return window.session().document(); }
    PanelId panel(const std::string& name) const {
        for (PanelId p : doc().panels()) {
            if (doc().get(p).name == name) {
                return p;
            }
        }
        FAIL("no panel " << name);
    }
    Param parameter(const std::string& name) const {
        for (Param p : doc().parameters()) {
            if (doc().get(p).name == name) {
                return p;
            }
        }
        FAIL("no parameter " << name);
    }
};

// Types into a field and presses Enter, as a person does.
void type(QLineEdit* field,
          const QString& text) {
    REQUIRE(field != nullptr);
    field->setFocus();
    field->setText(text);
    emit field->editingFinished();
}

void pressEnter(QWidget* field) {
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(field, &enter);
}

// Types into the box that opens on the table over an edge's length, and presses Enter.
void typeOnTable(TableView* table,
                 const QString& text) {
    REQUIRE(table->lengthEditor() != nullptr);
    type(table->lengthEditor(), text);
    pressEnter(table->lengthEditor());
}

// A frame, and the layouts it asked for done, one pass of events after another.
void settle(Window& w) {
    w.window.tick();
    for (int i = 0; i < 5; ++i) {
        QApplication::processEvents();
    }
}

template <class T>
OpId first(const Document& doc,
           PanelId panel) {
    for (OpId op : doc.operations(panel)) {
        if (std::holds_alternative<T>(doc.get(op))) {
            return op;
        }
    }
    throw std::runtime_error("no such operation");
}

}  // namespace

TEST_CASE("the window opens with its shelf, docks and two views",
          "[qt]") {
    const Window w;
    EXPECT((w.window.shelf()->findChild<QTabBar*>()->count() == 2), "the shelf has its Draft and Sew tabs");
    // #32
    const QList<QAction*> row = w.window.shelf()->actionRow()->actions();
    EXPECT((row.indexOf(w.window.shelf()->resetSelected()) == row.indexOf(w.window.shelf()->reset()) + 1),
           "Reset the selected panels sits beside Reset, under the menu");
    EXPECT((w.window.shelf()->resetSelected()->icon().pixmap(24).toImage() != w.window.shelf()->reset()->icon().pixmap(24).toImage()),
           "and the two have pictures of their own");
    for (const char* name : {"Outliner", "Parameters", "Attribute Editor"}) {
        EXPECT((w.window.dock(name) != nullptr), std::string("there is a dock ") + name);
    }
    EXPECT((w.window.outliner()->panelsShown().size() == 2), "the Outliner lists the sample's two panels");
    EXPECT((w.window.parameters()->field(w.parameter("chest"))->text() == "96"), "a parameter shows its unit");
    EXPECT((w.window.space()->isVisible() && w.window.table()->isVisible()), "both views are shown, side by side");
}

TEST_CASE("undo, play and reset sit in a row under the menu; the tools and view layouts in a toolbox at the left; no button is shown twice",
          "[qt]") {
    Window w;
    const Shelf& shelf = *w.window.shelf();
    const auto shownIn = [&](QAction* action) {
        int bars = 0;
        for (const QToolBar* bar : w.window.findChildren<QToolBar*>()) {
            if (bar->actions().contains(action)) {
                ++bars;
            }
        }
        return bars;
    };
    EXPECT((w.window.toolBarArea(shelf.actionRow()) == Qt::TopToolBarArea), "the action row is at the top, above the shelf");
    EXPECT((w.window.toolBarArea(shelf.toolbox()) == Qt::LeftToolBarArea), "the toolbox is at the left edge, beside the docks");
    EXPECT((shelf.actionRow()->geometry().top() < shelf.parentWidget()->geometry().top()), "and the action row is above the shelf");
    EXPECT((shelf.toolbox()->geometry().right() <= w.window.dock("Outliner")->geometry().left()), "the toolbox is left of the Outliner");
    for (QAction* action : {shelf.undo(), shelf.redo(), shelf.simulate(), shelf.reset()}) {
        EXPECT((shelf.actionRow()->actions().contains(action) && shownIn(action) == 1),
               "undo, redo, simulate and reset are in the action row only");
    }
    for (const Tool tool : {Tool::Select, Tool::Move, Tool::Rotate, Tool::Scale}) {
        EXPECT((shelf.toolbox()->actions().contains(shelf.action(tool)) && shownIn(shelf.action(tool)) == 1),
               std::string(nameOf(tool)) + " is in the toolbox only");
    }
    for (const ViewLayout layout : {ViewLayout::SpaceOnly, ViewLayout::TableOnly, ViewLayout::SideBySide, ViewLayout::Stacked}) {
        EXPECT((shelf.toolbox()->actions().contains(shelf.layout(layout))), "the toolbox chooses how the views share the window");
    }
    for (int tool = 0; tool < static_cast<int>(Tool::Measure); ++tool) {
        EXPECT((shownIn(shelf.action(static_cast<Tool>(tool))) == 1),
               std::string(nameOf(static_cast<Tool>(tool))) + " is shown in one place");
    }
}

TEST_CASE("the Draft row is in groups: shapes, edges and lines, folds, whole panels, the body, the panel's formulas and place",
          "[qt]") {
    const Window w;
    Shelf& shelf = *w.window.shelf();
    const QToolBar* draft = nullptr;
    for (const QToolBar* bar : w.window.findChildren<QToolBar*>()) {
        if (bar->actions().contains(shelf.action(Tool::Rectangle))) {
            draft = bar;
        }
    }
    REQUIRE(draft != nullptr);
    std::vector<std::vector<QAction*>> groups(1);
    // NOLINTNEXTLINE(misc-const-correctness): it is kept in a list of pointers that are not const
    for (QAction* action : draft->actions()) {
        if (action->isSeparator()) {
            groups.emplace_back();
        } else {
            groups.back().push_back(action);
        }
    }
    const auto toolsOf = [&](std::initializer_list<Tool> tools) {
        std::vector<QAction*> actions;
        for (const Tool tool : tools) {
            actions.push_back(shelf.action(tool));
        }
        return actions;
    };
    REQUIRE(groups.size() == 6);
    EXPECT((groups[0] == toolsOf({Tool::Rectangle, Tool::Circle, Tool::Ring})), "first the shapes");
    EXPECT((groups[1] == toolsOf({Tool::Point, Tool::Curve, Tool::FreeCurve, Tool::Line, Tool::Length, Tool::Cut, Tool::Split})),
           "then what changes an edge or a line");
    EXPECT((groups[2] == toolsOf({Tool::Dart, Tool::Pleats, Tool::Crease})), "then the folds");
    EXPECT(
        (groups[3] == std::vector<QAction*>{shelf.action(Tool::Mirror), shelf.instance(), shelf.mirroredInstance(), shelf.splitAtMirror()}),
        "then what repeats a whole panel: mirror and the instances, and splitting a mirrored panel into one");
    EXPECT((groups[4] == toolsOf({Tool::Measure, Tool::MeasureAlong})), "then measuring the body");
    EXPECT((groups[5] == std::vector<QAction*>{shelf.bake(), shelf.placeFromTable()}), "and last the panel's formulas and place");
}

TEST_CASE("the toolbox keeps the tools on top and the view layouts at the bottom; the two views share the middle in half",
          "[qt]") {
    Window w;
    const Shelf& shelf = *w.window.shelf();
    const QWidget* scale = shelf.toolbox()->widgetForAction(shelf.action(Tool::Scale));
    const QWidget* first = shelf.toolbox()->widgetForAction(shelf.layout(ViewLayout::SpaceOnly));
    const QWidget* last = shelf.toolbox()->widgetForAction(shelf.layout(ViewLayout::Stacked));
    REQUIRE((scale && first && last));
    EXPECT((scale->geometry().bottom() < shelf.toolbox()->height() / 2), "the tools are in the top half of the toolbox");
    EXPECT((first->geometry().top() > shelf.toolbox()->height() / 2), "the view layouts are in the bottom half");
    EXPECT((shelf.toolbox()->height() - last->geometry().bottom() < 120), "and the last one is close to the bottom");

    const auto half = [&] {
        const double space = w.window.space()->width();
        const double table = w.window.table()->width();
        return std::abs(space - table) < 0.05 * (space + table);
    };
    EXPECT((half()), "side by side: the 3D view and the table are each half");
    w.window.shelf()->layout(ViewLayout::Stacked)->trigger();
    const double up = w.window.space()->height();
    const double down = w.window.table()->height();
    EXPECT((std::abs(up - down) < 0.05 * (up + down)), "stacked: each is half the height");
    w.window.shelf()->layout(ViewLayout::SideBySide)->trigger();
    EXPECT((half()), "and half again when put side by side again");
}

TEST_CASE("the Attribute Editor opens without a horizontal scroll bar, in it or in its list of layers",
          "[qt]") {
    Window w;
    AttributeEditor& editor = *w.window.attributes();
    const auto scrolls = [&](QScrollArea* area) {
        return area->horizontalScrollBar()->isVisible() || area->widget()->minimumSizeHint().width() > area->viewport()->width();
    };
    auto* layers = editor.findChild<QScrollArea*>("layerScroll");
    REQUIRE(layers != nullptr);
    for (const char* name : {"front", "back"}) {
        w.window.select(w.panel(name));
        w.window.tick();
        QApplication::processEvents();
        EXPECT((!scrolls(&editor)), std::string("the editor of ") + name + " fits its width as it opens");
        EXPECT((!scrolls(layers)), std::string("and so does its list of layers (") + name + ")");
    }
    w.window.select(std::nullopt);
    w.window.tick();
    EXPECT((!scrolls(&editor)), "nor does it with nothing selected");
}

// #36
TEST_CASE("the window carries Twintailor's icon where the system does not take it from the program's file",
          "[qt]") {
    const Window w;
    const QIcon icon = w.window.windowIcon();
    if (onWindows()) {
        EXPECT(icon.isNull(), "Windows takes it from the program's file");
        return;
    }
    REQUIRE(!icon.isNull());
    EXPECT((icon.availableSizes().contains(QSize(256, 256))), "large enough for a list of programs");
    EXPECT((icon.pixmap(256, 256).toImage().pixelColor(128, 128).alpha() > 0), "and its picture is read");
}

TEST_CASE("the Attribute Editor has no horizontal scroll bar with every section open, for every panel of every sample",
          "[qt][slow]") {
    Window w;
    AttributeEditor& editor = *w.window.attributes();
    const auto scrolls = [&](QScrollArea* area) {
        return area->horizontalScrollBar()->isVisible() || area->widget()->minimumSizeHint().width() > area->viewport()->width();
    };
    auto* layers = editor.findChild<QScrollArea*>("layerScroll");
    REQUIRE(layers != nullptr);
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        w.window.openSample(i);
        w.window.tick();
        for (const PanelId panel : w.doc().panels()) {
            w.window.select(panel);
            w.window.tick();
            for (QPushButton* header : editor.findChildren<QPushButton*>("sectionHeader")) {
                if (!header->isChecked()) {
                    header->click();
                }
            }
            // Opened sections are laid out, then the scroll area fits what they hold: two rounds of events.
            QApplication::processEvents();
            QApplication::processEvents();
            const std::string which = std::string(session::samples()[i].name) + ", " + w.doc().get(panel).name;
            EXPECT((!scrolls(&editor)), "the editor fits its width with every section open: " + which);
            EXPECT((!scrolls(layers)), "and so does its list of layers: " + which);
        }
    }
}

TEST_CASE("Space starts and stops the simulation, from the 3D view as well; it keeps its state until Reset",
          "[qt]") {
    Window w;
    const QAction* simulate = w.window.shelf()->simulate();
    EXPECT((simulate->shortcut() == QKeySequence("Space")), "Space is the simulation's key");
    w.window.space()->key(QKeyCombination(Qt::Key_Space));
    EXPECT((simulate->isChecked() && simulate->text() == "Pause"), "Space starts it, and the button now says Pause");
    for (int i = 0; i < 10; ++i) {
        w.window.tick();
    }
    const double time = w.window.session().cloth().state->time;
    EXPECT((time > 0.0), "the cloth moves");
    w.window.space()->key(QKeyCombination(Qt::Key_Space));
    EXPECT((!simulate->isChecked() && simulate->text() == "Simulate"), "Space again pauses it");
    for (int i = 0; i < 10; ++i) {
        w.window.tick();
    }
    EXPECT((w.window.session().cloth().state->time == time), "paused, the cloth stands still");
    w.window.space()->key(QKeyCombination(Qt::Key_Space));
    for (int i = 0; i < 10; ++i) {
        w.window.tick();
    }
    EXPECT((w.window.session().cloth().state->time > time), "and starts again where it was");
}

TEST_CASE("Reset is undone from the window, and a redone one stops the cloth",
          "[qt]") {
    Window w;
    const session::Session& session = w.window.session();
    QAction* simulate = w.window.shelf()->simulate();
    simulate->setChecked(true);
    for (int i = 0; i < 20; ++i) {
        w.window.tick();
    }
    simulate->setChecked(false);
    w.window.tick();
    const double time = session.cloth().state->time;
    w.window.shelf()->reset()->trigger();
    w.window.tick();
    EXPECT((!session.clothShown() && w.window.helpLine().contains("Ctrl+Z")), "Reset takes the cloth off, and says how to get it back");
    EXPECT(w.window.shelf()->undo()->isEnabled(), "there is something to undo");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((session.clothShown() && session.cloth().state->time == time && !simulate->isChecked()),
           "undo brings the drape back, standing still");

    simulate->setChecked(true);
    w.window.tick();
    w.window.shelf()->redo()->trigger();
    w.window.tick();
    EXPECT((!session.clothShown() && !session.simulating() && !simulate->isChecked() && simulate->text() == "Simulate"),
           "redone, the cloth is off and the button offers to play");
}

TEST_CASE("a chosen panel's operations show as layers, newest on top",
          "[qt]") {
    const Window w;
    const PanelId front = w.panel("front");
    w.window.outliner()->choose(front);
    EXPECT((w.window.selection().panel == front), "choosing a panel in the Outliner selects it");
    const std::vector<OpId> layers = w.window.attributes()->layersShown();
    REQUIRE(layers.size() == w.doc().operations(front).size());
    EXPECT((std::holds_alternative<Mirror>(w.doc().get(layers.front()))), "a mirror applied last is the top layer");
    EXPECT((std::holds_alternative<Rect>(w.doc().get(layers.back()))), "the base rectangle is at the bottom");
    EXPECT((std::holds_alternative<Bezier>(w.doc().get(layers[1]))), "below the mirror, the newest step");
}

TEST_CASE("every layer shows its fields until it is closed with a click on its name",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    AttributeEditor& editor = *w.window.attributes();
    const OpId rect = first<Rect>(w.doc(), front);
    const OpId armhole = first<Curve>(w.doc(), front);
    EXPECT((editor.isOpen(rect) && editor.isOpen(armhole)), "layers are open by default");
    EXPECT((editor.field(rect, FieldId{0}) != nullptr && editor.field(armhole, FieldId{0}) != nullptr), "and show their fields together");
    editor.toggleLayer(armhole);
    EXPECT((!editor.isOpen(armhole) && editor.field(armhole, FieldId{0}) == nullptr && editor.isOpen(rect)),
           "a click closes that layer only");
    editor.toggleLayer(armhole);
    EXPECT((editor.isOpen(armhole)), "a second click opens it again");
}

TEST_CASE("a layer is switched off with its eye, and undo brings it back",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const OpId armhole = first<Curve>(w.doc(), front);
    emit w.window.attributes()->layerSwitched(armhole, false);
    EXPECT((!w.doc().enabled(armhole)), "the eye switches the layer off");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().enabled(armhole)), "undo switches it on again");
}

TEST_CASE("values are typed with or without their unit; what does not read is refused",
          "[qt]") {
    const Window w;
    const Param chest = w.parameter("chest");
    ValueField* field = w.window.parameters()->field(chest);
    type(field, "104");
    EXPECT((asNumber(w.doc().get(chest).value) == 104.0), "a bare number is centimetres");
    EXPECT((field->text() == "104"), "and is shown with its unit");
    type(field, "1 m");
    EXPECT((asNumber(w.doc().get(chest).value) == 104.0 && field->property("refused").toBool()),
           "what does not read changes nothing and is marked");
    EXPECT((!w.window.helpLine().isEmpty()), "the help line says why");
    type(field, "= length + 30");
    EXPECT((!asNumber(w.doc().get(chest).value).has_value()), "a formula is taken");
    EXPECT((field->text().startsWith("=")), "and shown as one");
}

TEST_CASE(
    "a number field holds the number alone, and its unit is written right after it, where it cannot be typed over; a number typed in another unit is read in it",
    "[qt]") {
    const Window w;
    const Param chest = w.parameter("chest");
    ValueField* field = w.window.parameters()->field(chest);
    // How much of a part of the field, inside its frame, is drawn in the colour of a label: from a share of its
    // width to another.
    const auto unitDrawn = [&](double from = 0.0, double to = 1.0) {
        const QImage picture = field->grab().toImage();
        const int frame = 4 * static_cast<int>(picture.devicePixelRatio());
        int drawn = 0;
        for (int y = frame; y < picture.height() - frame; ++y) {
            for (int x = std::max(frame, static_cast<int>(picture.width() * from));
                 x < std::min(picture.width() - frame, static_cast<int>(picture.width() * to)); ++x) {
                const QColor colour = picture.pixelColor(x, y);
                drawn += std::abs(colour.red() - theme::quiet.red()) + std::abs(colour.green() - theme::quiet.green()) +
                                     std::abs(colour.blue() - theme::quiet.blue()) <
                                 60
                             ? 1
                             : 0;
            }
        }
        return drawn;
    };
    type(field, "104");
    EXPECT((field->text() == "104" && unitDrawn(0.0, 0.8) > 0 && unitDrawn(0.85, 1.0) == 0),
           "the text is the number alone, and its unit is written right after it: 104 cm");
    field->selectAll();
    EXPECT((field->selectedText() == "104"), "all of the text is the number: typing over it leaves the unit");
    type(field, "400 mm");
    EXPECT((asNumber(w.doc().get(chest).value) == 40.0 && field->text() == "40"), "400 mm typed is 40 cm, shown as 40 beside its cm");
    field->setFocus();
    field->setText("400 mm");
    // Past "400 mm", where "cm" would follow it.
    const double past = (field->fontMetrics().horizontalAdvance("400 mm ") + 14.0) / field->width();
    EXPECT((unitDrawn(past, 1.0) == 0), "while a number with a unit of its own is typed, the field's unit is not written beside it");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(field, &escape);
    type(field, "= length + 30");
    EXPECT((field->text().startsWith("=") && unitDrawn() > 0), "a formula is in centimetres too, and says so");
    field->setFixedWidth(400);  // room for the formula and what it comes to, whatever the font
    // Past where " cm" would end after the formula: "= length + 30 (134 cm)" goes on there.
    const double formulaEnd = field->fontMetrics().horizontalAdvance(field->text()) + 8.0;
    const double unitEnd = (formulaEnd + field->fontMetrics().horizontalAdvance(" cm") + 4.0) / field->width();
    const double valueEnd = (formulaEnd + field->fontMetrics().horizontalAdvance(" (" + field->toolTip() + ")") + 12.0) / field->width();
    EXPECT((unitDrawn(unitEnd, valueEnd) > 0 && unitDrawn(valueEnd, 1.0) == 0),
           "what a formula comes to is written right after it, in brackets: = length + 30 (134 cm)");
    field->setFocus();
    field->setText("= length");
    EXPECT((unitDrawn(unitEnd, 1.0) == 0), "while another formula is typed, only its unit is written beside it");
}

TEST_CASE("an open layer's fields show their units; a change that breaks the panel is refused",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    OpId underarm;
    for (const OpId op : w.doc().operations(front)) {
        if (const AddPoint* point = std::get_if<AddPoint>(&w.doc().get(op));
            point && point->at.edge.role == static_cast<uint16_t>(Rect::Edge::Right)) {
            underarm = op;
        }
    }
    w.window.attributes()->openLayer(underarm);
    REQUIRE(w.window.attributes()->isOpen(underarm));
    ValueField* position = w.window.attributes()->field(underarm, FieldId{0});
    REQUIRE(position != nullptr);
    std::printf("      the underarm point's position shows as \"%s\"\n", position->text().toStdString().c_str());
    EXPECT((position->text().startsWith("=")), "it is a formula, shown as one");
    type(position, "50");
    EXPECT((asNumber(std::get<AddPoint>(w.doc().get(underarm)).at.along) == 0.5), "50 in a fraction is 50 %");
    EXPECT((w.window.attributes()->field(underarm, FieldId{0})->text() == "50"), "and is shown so");

    const OpId rect = first<Rect>(w.doc(), front);
    w.window.attributes()->openLayer(rect);
    settle(w);
    // In sight, as a field typed in is.
    for (QWidget* up = w.window.attributes()->field(rect, FieldId{0}); up; up = up->parentWidget()) {
        if (auto* scroll = qobject_cast<QScrollArea*>(up)) {
            scroll->ensureWidgetVisible(w.window.attributes()->field(rect, FieldId{0}));
        }
    }
    settle(w);
    type(w.window.attributes()->field(rect, FieldId{0}), "-5");
    EXPECT((asNumber(std::get<Rect>(w.doc().get(rect)).width) != -5.0), "a width below nothing is refused");
    EXPECT((w.window.helpLine().startsWith("Not changed")), "and the help line says so");
    // #347
    const QLabel* note = w.window.problemNote();
    const QWidget* width = w.window.attributes()->field(rect, FieldId{0});
    EXPECT((note->isVisible() && note->text() == w.window.helpLine().mid(QString("Not changed: ").size())),
           "the sentence is shown beside the field too");
    const QRect field(width->mapTo(&w.window, QPoint(0, 0)), width->size());
    const QRect words = note->geometry();
    EXPECT(
        (words.top() >= field.top() && words.top() - field.bottom() < 30 && words.left() < field.right() && words.right() > field.left()),
        "right under it, kept inside the window");
    type(w.window.attributes()->field(rect, FieldId{0}), "30");
    EXPECT((!note->isVisible()), "the next change takes it away");
}

TEST_CASE("placement is typed in space; the views can be laid out",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    type(w.window.attributes()->spaceField(session::SpaceField::Y), "120");
    EXPECT((w.doc().get(front).arrangement.at.y == 120.0), "y in space is typed in cm");
    type(w.window.attributes()->spaceField(session::SpaceField::Wrap), "160");
    EXPECT((w.doc().get(front).arrangement.wrap == 160.0), "wrap in degrees");

    w.window.shelf()->layout(ViewLayout::Stacked)->trigger();
    EXPECT((w.window.viewLayout() == ViewLayout::Stacked && w.window.space()->isVisible() && w.window.table()->isVisible()),
           "stacked shows both");
    w.window.shelf()->layout(ViewLayout::SpaceOnly)->trigger();
    EXPECT((w.window.space()->isVisible() && !w.window.table()->isVisible()), "3D view only shows the 3D view");
    w.window.shelf()->layout(ViewLayout::TableOnly)->trigger();
    EXPECT((!w.window.space()->isVisible() && w.window.table()->isVisible()), "table only shows the table");
    w.window.shelf()->layout(ViewLayout::SpaceOnly)->trigger();
    EXPECT((w.window.viewLayout() == ViewLayout::SpaceOnly && !w.window.table()->isVisible()),
           "and each stays, whichever view was used last");
    w.window.shelf()->layout(ViewLayout::SideBySide)->trigger();
    EXPECT((w.window.space()->isVisible() && w.window.table()->isVisible()), "side by side brings both back");
}

TEST_CASE("simulate runs the cloth; copy and instance add a panel beside",
          "[qt]") {
    Window w;
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 20; ++i) {
        w.window.tick();
    }
    EXPECT((w.window.session().clothShown() && w.window.session().cloth().state->time > 0.2), "Simulate lets the cloth fall");
    w.window.shelf()->reset()->trigger();
    w.window.tick();
    EXPECT((!w.window.shelf()->simulate()->isChecked()), "Reset stops it");

    const PanelId front = w.panel("front");
    w.window.select(front);
    emit w.window.outliner()->copyRequested(front);
    EXPECT((w.doc().panels().size() == 3 && w.window.selection().panel != front), "Copy adds a panel and selects it");
    w.window.select(front);
    w.window.shelf()->instance()->trigger();
    EXPECT((w.doc().panels().size() == 4 &&
            std::holds_alternative<Instance>(w.doc().get(w.doc().operations(*w.window.selection().panel).front()))),
           "Instance adds one that follows");
    EXPECT((w.window.outliner()->panelsShown().size() == 4), "and the Outliner shows them");
}

// ---- The table's gestures ----

namespace {

// A plain rectangle of numbers, and one whose width is a formula.
struct Table : Window {
    Param widthParameter;
    Table() {
        Document doc;
        widthParameter = doc.add(Parameter{.name = "width", .value = 20_cm});
        const PanelId plain = doc.add(Panel{.name = "plain"});
        doc.add(plain, Rect{.width = 30_cm, .height = 10_cm});
        const PanelId driven = doc.add(Panel{.name = "driven"});
        doc.add(driven, Rect{.width = widthParameter, .height = 10_cm});
        window.open(std::move(doc), "table");
        window.tick();
    }
    TableView* table() const { return window.table(); }
    // Where a panel's corner is on the table: the one farthest along (x, y).
    Vec2 corner(PanelId panel,
                double x,
                double y) const {
        const Pattern& shape = window.session().editor().shapes()[panel];
        const Panel& placed = doc().get(panel);
        Vec2 best{};
        double most = -1e300;
        for (const Vertex& v : shape.vertices) {
            if (const double along = v.position.x * x + v.position.y * y; along > most) {
                most = along, best = v.position;
            }
        }
        const Vec2 on = turned(best, placed.angle);
        return on + placed.at;
    }
    Vec2 middle(PanelId panel) const {
        const std::optional<Bounds> box = bounds(window.session().editor().shapes()[panel]);
        const Panel& placed = doc().get(panel);
        return {placed.at.x + (box->min.x + box->max.x) / 2, placed.at.y + (box->min.y + box->max.y) / 2};
    }
    double width(PanelId panel) const {
        const std::optional<Bounds> box = bounds(window.session().editor().shapes()[panel]);
        return box->max.x - box->min.x;
    }
};

void send(QWidget* widget,
          QEvent::Type type,
          QPointF at,
          Qt::MouseButton button,
          Qt::MouseButtons held,
          Qt::KeyboardModifiers keys) {
    QMouseEvent event(type, at, widget->mapToGlobal(at), button, held, keys);
    QApplication::sendEvent(widget, &event);
}

void click(TableView* table,
           QPointF at,
           Qt::KeyboardModifiers keys = {}) {
    send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, keys);
    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, keys);
}

// Presses, moves there in a few steps, and lets go, as a hand does.
void drag(TableView* table,
          QPointF from,
          QPointF to,
          Qt::KeyboardModifiers keys = {}) {
    send(table, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, keys);
    for (int i = 1; i <= 5; ++i) {
        send(table, QEvent::MouseMove, from + (to - from) * (i / 5.0), Qt::NoButton, Qt::LeftButton, keys);
    }
    send(table, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, keys);
}

QPointF by(QPointF at,
           TableView* table,
           double xCm,
           double yCm) {
    return at + QPointF(xCm * table->scale(), -yCm * table->scale());
}

}  // namespace

// #347
TEST_CASE(
    "a corner that a formula drives, pulled on the table, says why it stays beside the corner; a click on the words puts them away and selects nothing else",
    "[qt]") {
    Window w;
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = wide, .height = 30_cm});
    w.window.open(doc, "front");
    w.window.select(front);
    w.window.shelf()->action(session::SelectionMode::Corner)->trigger();
    settle(w);
    TableView* table = w.window.table();
    const Vec2 corner = evaluate(w.doc())[front].vertices[1].position;  // the bottom right, which `wide` places
    const QPointF at = table->toScreen(corner + w.doc().get(front).at);
    drag(table, at, at + QPointF(30, 0));
    settle(w);
    const QLabel* note = w.window.problemNote();
    REQUIRE(note->isVisible());
    EXPECT((note->text() == w.window.helpLine() && !note->text().isEmpty()), "the help line's words, by the corner");
    const QPointF there = table->mapTo(&w.window, at.toPoint());
    EXPECT((QLineF(there, note->geometry().topLeft()).length() < 40), "just beside the corner it is about, not where the pointer let go");
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), note->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(const_cast<QLabel*>(note), &press);
    EXPECT((!note->isVisible() && w.window.selection().panels() == std::vector<PanelId>{front}),
           "a click on it puts it away, and the panel stays chosen");
    (void)rect;
}

TEST_CASE("a layer that cannot be done says why in red under its panel, with the layer's name",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> wrong = doc.add(front, SetLength{.edge = rect.top(), .length = -5_cm});
    w.window.open(doc, "front");
    settle(w);
    TableView* table = w.window.table();
    const std::vector<QString> said = table->problemsUnder(front);
    REQUIRE(said.size() == 1);
    EXPECT((said.front().startsWith(QString::fromStdString(layerName(wrong, w.doc())))), "it says which layer, by its name");
    table->grab();  // drawn under the panel
}

TEST_CASE("a panel is dragged on the table as one undo step; Ctrl puts it on the grid",
          "[qt]") {
    const Table w;
    const PanelId plain = w.panel("plain");
    const Panel was = w.doc().get(plain);
    const QPointF at = w.table()->toScreen(w.middle(plain));
    drag(w.table(), at, by(at, w.table(), 12, -4));
    EXPECT((w.window.selection().panel == plain), "pressing a panel selects it");
    EXPECT((std::abs(w.doc().get(plain).at.x - (was.at.x + 12)) < 0.2 && std::abs(w.doc().get(plain).at.y - (was.at.y - 4)) < 0.2),
           "it moves with the pointer");
    EXPECT((w.width(plain) == 30.0), "placement is not shape");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(plain).at.x == was.at.x && w.doc().get(plain).at.y == was.at.y), "one undo puts it back");

    drag(w.table(), at, by(at, w.table(), 7.3, 2.1), Qt::ControlModifier);
    // The grid's step at this zoom, as the table draws it.
    double step = 0.1;
    while (step * w.table()->scale() < 12.0) {
        step *= 10.0;
    }
    const double x = w.doc().get(plain).at.x;
    const double y = w.doc().get(plain).at.y;
    EXPECT((std::abs(x / step - std::round(x / step)) < 1e-6 && std::abs(y / step - std::round(y / step)) < 1e-6),
           "Ctrl puts its place on the grid");

    click(w.table(), w.table()->toScreen({-1000, -1000}));
    EXPECT((!w.window.selection().panel), "a click on the empty table selects nothing");
}

TEST_CASE("a corner is dragged on the table; one held by a formula stays and says why",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), 5, 0));
    EXPECT((std::abs(w.width(plain) - 35.0) < 0.2), "dragging the far corner widens the panel");
    EXPECT((std::holds_alternative<AdjustPoint>(w.doc().get(w.doc().operations(plain).back()))), "as a layer that moves the corner");
    EXPECT((w.window.selection().corners.size() == 1), "and the corner is selected");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.width(plain) == 30.0 && w.doc().operations(plain).size() == 1), "one undo takes the whole drag back");

    const PanelId driven = w.panel("driven");
    w.window.select(driven);
    const QPointF held = w.table()->toScreen(w.corner(driven, 1, 1));
    const std::size_t layers = w.doc().operations(driven).size();
    drag(w.table(), held, by(held, w.table(), 5, 0));
    EXPECT((w.doc().operations(driven).size() == layers && w.width(driven) == 20.0), "a corner a formula places does not move");
    EXPECT((w.window.helpLine().contains("width") && w.window.helpLine().contains("Double-click a length")),
           "and the help line says which parameter, and where it is changed");
}

TEST_CASE("Shift held while a corner is dragged keeps it on the axis it first moved along; Ctrl snaps the other",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const Vec2 top = w.corner(plain, 1, 1);
    const QPointF from = w.table()->toScreen(top);

    // The hand drifts upwards as well, but the corner only goes sideways.
    drag(w.table(), from, by(from, w.table(), 6, 2.5), Qt::ShiftModifier);
    EXPECT((std::abs(w.width(plain) - 36.0) < 0.2), "the corner followed the pointer along x");
    EXPECT((std::abs(w.corner(plain, 1, 1).y - top.y) < 1e-9), "its y did not change by even 1e-9 cm");
    EXPECT((w.window.selection().corners.size() == 1), "and it is selected, as after any drag of a corner");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.width(plain) == 30.0 && w.doc().operations(plain).size() == 1), "one undo takes the whole drag back");

    // Mostly upwards, it goes only up.
    drag(w.table(), from, by(from, w.table(), 1.5, 5), Qt::ShiftModifier);
    EXPECT((std::abs(w.corner(plain, 1, 1).x - top.x) < 1e-9 && std::abs(w.corner(plain, 1, 1).y - top.y - 5.0) < 0.2),
           "dragged mostly upwards, it only goes up");
    w.window.shelf()->undo()->trigger();

    // With Ctrl as well the free coordinate is on the grid and the other stays exactly where it was.
    drag(w.table(), from, by(from, w.table(), 7.3, 2.1), Qt::ShiftModifier | Qt::ControlModifier);
    double step = 0.1;
    while (step * w.table()->scale() < 12.0) {
        step *= 10.0;
    }
    const double x = w.corner(plain, 1, 1).x;
    EXPECT((std::abs(x / step - std::round(x / step)) < 1e-6 && std::abs(w.corner(plain, 1, 1).y - top.y) < 1e-9),
           "Ctrl snaps x to the grid; y stays");
}

TEST_CASE("Shift-drag selects corners in a box; dragging one moves them together",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    // A box around the right side's two corners.
    const Vec2 top = w.corner(plain, 1, 1);
    const Vec2 bottom = w.corner(plain, 1, -1);
    drag(w.table(), w.table()->toScreen({top.x - 2, top.y + 2}), w.table()->toScreen({bottom.x + 2, bottom.y - 2}), Qt::ShiftModifier);
    EXPECT((w.window.selection().corners.size() == 2), "the box selects the two corners inside it");
    const QPointF from = w.table()->toScreen(top);
    drag(w.table(), from, by(from, w.table(), 6, 0));
    EXPECT((std::abs(w.width(plain) - 36.0) < 0.2), "both move: the panel is wider all the way down");
    click(w.table(), w.table()->toScreen(w.corner(plain, -1, 1)), Qt::ShiftModifier);
    EXPECT((w.window.selection().corners.size() == 3), "Shift-click adds a corner");
}

TEST_CASE(
    "a box dragged on empty table selects the chosen panel's corners when it touches only that panel; Shift adds; a click chooses nothing",
    "[qt]") {
    Table w;
    Document alone;
    alone.add(alone.add(Panel{.name = "plain"}), Rect{.width = 30_cm, .height = 10_cm});
    w.window.open(std::move(alone), "alone");
    w.window.tick();
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    // Pressed outside the panel, so it is a box and not a drag of the panel.
    drag(w.table(), w.table()->toScreen({topRight.x + 6, topRight.y + 8}), w.table()->toScreen({bottomRight.x - 2, bottomRight.y - 8}));
    EXPECT((w.window.selection().corners.size() == 2 && w.window.selection().panel == plain),
           "a box over the right side selects its two corners, with no Shift");
    const std::size_t layers = w.doc().operations(plain).size();
    EXPECT((layers == 1), "and changes nothing in the document");

    drag(w.table(), w.table()->toScreen({topLeft.x - 6, topLeft.y + 6}), w.table()->toScreen({topLeft.x + 2, topLeft.y - 2}),
         Qt::ShiftModifier);
    EXPECT((w.window.selection().corners.size() == 3), "with Shift a box adds its corner to the ones selected");
    drag(w.table(), w.table()->toScreen({topLeft.x - 6, topLeft.y + 6}), w.table()->toScreen({topLeft.x + 2, topLeft.y - 2}),
         Qt::ShiftModifier);
    EXPECT((w.window.selection().corners.size() == 3), "and a box over one already selected does not take it out");

    drag(w.table(), w.table()->toScreen({topLeft.x - 6, topLeft.y + 6}), w.table()->toScreen({topLeft.x + 2, topLeft.y - 2}));
    EXPECT((w.window.selection().corners.size() == 1), "without Shift a box replaces them");
    click(w.table(), w.table()->toScreen({-1000, -1000}));
    EXPECT((!w.window.selection().panel && w.window.selection().corners.empty()), "a click on empty table chooses nothing");
}

TEST_CASE("a double-click on an edge opens its length for typing",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    // The bottom edge, halfway along.
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    const QPointF at = w.table()->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2});
    send(w.table(), QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    EXPECT((w.table()->lengthEditor()->text() == "30"), "a box opens on the table, with the length in it");
    EXPECT((!w.window.attributes()->hasFocus() && !w.window.attributes()->isAncestorOf(QApplication::focusWidget())),
           "and the Attribute Editor is not where it is typed");
    typeOnTable(w.table(), "42");
    EXPECT((w.width(plain) == 42.0), "and the typed length is the edge's");
    EXPECT((w.table()->lengthEditor() == nullptr), "the box closes");

    send(w.table(), QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(w.table()->lengthEditor(), &escape);
    EXPECT((w.table()->lengthEditor() == nullptr && w.width(plain) == 42.0), "Esc leaves it as it was");
    send(w.table(), QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    typeOnTable(w.table(), "no length");
    EXPECT((w.width(plain) == 42.0 && w.table()->lengthEditor() != nullptr && !w.table()->lengthCard()->problem().isEmpty()),
           "a length that does not read changes nothing, is said on the bar, and the bar stays");
}

TEST_CASE("a double-click on an edge nothing sets gives it a length of its own; as a formula it holds the edge's corners",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    // The top-right corner dragged in: the top edge is no longer the rectangle's width.
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), -5, 0));
    const std::size_t layers = w.doc().operations(plain).size();
    REQUIRE(layers == 2);

    const Vec2 left = w.corner(plain, -1, 1);
    const Vec2 right = w.corner(plain, 1, 1);
    send(w.table(), QEvent::MouseButtonDblClick, w.table()->toScreen({(left.x + right.x) / 2, (left.y + right.y) / 2}), Qt::LeftButton,
         Qt::LeftButton, {});
    REQUIRE(w.doc().operations(plain).size() == layers + 1);
    const OpId set = w.doc().operations(plain).back();
    REQUIRE(std::holds_alternative<SetLength>(w.doc().get(set)));
    const EdgeRef top = std::get<SetLength>(w.doc().get(set)).edge;
    const auto topLength = [&] { return w.window.session().editor().shapes()[plain].length(top); };
    EXPECT((std::abs(topLength() - (right.x - left.x)) < 1e-6), "the new length is as long as the edge was, so the shape did not change");
    typeOnTable(w.table(), "12");
    EXPECT_NEAR((topLength()), (12.0), "the typed length is the edge's");

    w.table()->grab();  // painted again, so that the labels are where they are now
    const auto topLabel =
        std::find_if(w.table()->lengthLabels().begin(), w.table()->lengthLabels().end(), [&](const auto& l) { return l.second == top; });
    REQUIRE(topLabel != w.table()->lengthLabels().end());
    send(w.table(), QEvent::MouseButtonDblClick, topLabel->first.center(), Qt::LeftButton, Qt::LeftButton, {});
    typeOnTable(w.table(), "= width");
    EXPECT_NEAR((topLength()), (20.0), "a formula gives it as well");
    const Vec2 held = w.corner(plain, 1, 3);  // the top-right corner: the top is now shorter than the bottom
    const QPointF where = w.table()->toScreen(held);
    drag(w.table(), where, by(where, w.table(), 3, 0));
    EXPECT((w.doc().operations(plain).size() == layers + 1 && std::abs(w.corner(plain, 1, 3).x - held.x) < 1e-9),
           "an end of an edge a formula sets is not dragged");
    EXPECT((w.window.helpLine().contains("width")), "and the help line says which parameter is why");
}

// ---- The drawing tools on the table ----

namespace {

void choose(Table& w,
            Tool tool) {
    w.window.shelf()->action(tool)->trigger();
}

Vec2 between(Vec2 a,
             Vec2 b,
             double along) {
    return {a.x + (b.x - a.x) * along, a.y + (b.y - a.y) * along};
}

template <class T>
bool lastIs(const Document& doc,
            PanelId panel) {
    const std::vector<OpId> operations = doc.operations(panel);
    return !operations.empty() && std::holds_alternative<T>(doc.get(operations.back()));
}

}  // namespace

TEST_CASE("Q, W, E and R choose Select, Move, Rotate and Scale; only the last three show a gizmo, in both views",
          "[qt]") {
    Table w;
    w.window.select(w.panel("plain"));
    for (const auto& [tool, key] :
         {std::pair{Tool::Select, "Q"}, std::pair{Tool::Move, "W"}, std::pair{Tool::Rotate, "E"}, std::pair{Tool::Scale, "R"}}) {
        EXPECT((w.window.shelf()->action(tool)->shortcut() == QKeySequence(key)),
               std::string(nameOf(tool)) + " is on " + key + ", as in Maya");
    }
    EXPECT((w.window.shelf()->action(Tool::Rectangle)->shortcut().isEmpty()), "Rectangle has no key: R scales");
    w.window.tick();
    EXPECT((!w.table()->gizmo() && !w.window.space()->gizmo()), "Select shows no gizmo");

    // Keys typed in the 3D view reach the shelf, whichever surface it draws on.
    SpaceView& space = *w.window.space();
    space.key(QKeyCombination(Qt::Key_E));
    w.window.tick();
    EXPECT((w.window.shelf()->tool() == Tool::Rotate), "E in the 3D view chooses Rotate");
    EXPECT((w.table()->gizmo() && w.table()->gizmo()->mode == session::GizmoMode::Rotate), "the table shows the rotate gizmo");
    EXPECT((space.gizmo() && space.gizmo()->mode == session::GizmoMode::Rotate), "and so does the 3D view");
    space.key(QKeyCombination(Qt::Key_R));
    EXPECT((w.window.shelf()->tool() == Tool::Scale && space.gizmo()->mode == session::GizmoMode::Scale), "R: Scale");
    space.key(QKeyCombination(Qt::Key_W));
    EXPECT((w.window.shelf()->tool() == Tool::Move && !w.table()->gizmo() && space.gizmo()->mode == session::GizmoMode::Move),
           "W: Move, with its gizmo in 3D only");
    space.key(QKeyCombination(Qt::Key_Q));
    EXPECT((w.window.shelf()->tool() == Tool::Select && !space.gizmo() && !w.table()->gizmo()), "Q: back to Select, no gizmo");
}

TEST_CASE("Shift held while a panel is dragged keeps it on the axis it first moved along; Ctrl snaps the other",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const Panel was = w.doc().get(plain);
    const QPointF at = table->toScreen(w.middle(plain));

    // The hand drifts upwards as well, but the panel only goes sideways.
    drag(table, at, by(at, table, 12, 2.5), Qt::ShiftModifier);
    EXPECT((std::abs(w.doc().get(plain).at.x - (was.at.x + 12)) < 0.2), "the panel followed the pointer along x");
    EXPECT((w.doc().get(plain).at.y == was.at.y), "and its y did not change at all");
    EXPECT((w.window.selection().panel == plain), "it is still selected: Shift on a selected panel is not a click");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(plain).at.x == was.at.x), "one undo puts it back");

    drag(table, at, by(at, table, 2, -9), Qt::ShiftModifier);
    EXPECT((w.doc().get(plain).at.x == was.at.x && std::abs(w.doc().get(plain).at.y - (was.at.y - 9)) < 0.2),
           "dragged mostly down, it only goes down");
    w.window.shelf()->undo()->trigger();

    drag(table, at, by(at, table, 7.3, 2.1), Qt::ShiftModifier | Qt::ControlModifier);
    double step = 0.1;
    while (step * table->scale() < 12.0) {
        step *= 10.0;
    }
    const double x = w.doc().get(plain).at.x;
    EXPECT((std::abs(x / step - std::round(x / step)) < 1e-6 && w.doc().get(plain).at.y == was.at.y),
           "with Ctrl as well, x is on the grid and y stays");
    w.window.shelf()->undo()->trigger();

    // A ring does not move while it turns the panel: the turn is measured about it.
    choose(w, Tool::Rotate);
    const QPointF pivotNow = table->toScreen(table->gizmo()->centre);
    send(table, QEvent::MouseButtonPress, pivotNow + QPointF(session::tableRingPixels, 0.0), Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseMove, pivotNow + QPointF(0.0, -session::tableRingPixels), Qt::NoButton, Qt::LeftButton, {});
    EXPECT((table->gizmoDrawn() && std::abs(table->gizmoDrawn()->centre.x - table->gizmo()->centre.x) < 1e-9),
           "the ring stays at the middle of the panel mid-turn");
    send(table, QEvent::MouseButtonRelease, pivotNow + QPointF(0.0, -session::tableRingPixels), Qt::LeftButton, Qt::NoButton, {});
    w.window.shelf()->undo()->trigger();
    choose(w, Tool::Move);

    // Move shows no gizmo on the table: the panel itself is dragged, and Shift holds it too.
    choose(w, Tool::Move);
    EXPECT((!table->gizmo()), "Move has no gizmo on the table");
    drag(table, at, by(at, table, 3, 9), Qt::ShiftModifier);
    EXPECT((w.doc().get(plain).at.x == was.at.x && std::abs(w.doc().get(plain).at.y - (was.at.y + 9)) < 0.2),
           "with Move, a drag of the panel up with Shift goes up only");
}

TEST_CASE("on the table Move drags the panel itself, the rotate ring turns it, the scale handle scales it",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();

    choose(w, Tool::Move);
    REQUIRE(!table->gizmo());
    const Panel was = w.doc().get(plain);
    const QPointF onPanel = table->toScreen(w.middle(plain)) + QPointF(20.0, 15.0);
    drag(table, onPanel, onPanel + QPointF(40.0, 0.0));
    EXPECT((std::abs(w.doc().get(plain).at.x - (was.at.x + 40.0 / table->scale())) < 0.06), "a drag on the panel moves it");
    EXPECT((w.doc().get(plain).at.y == was.at.y), "as far as the pointer went");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(plain).at.x == was.at.x), "the drag is one step to undo");

    // A quarter turn, from the ring's right to its top, in steps of 15° with Ctrl.
    choose(w, Tool::Rotate);
    REQUIRE(table->gizmo());
    const Vec2 middle = w.middle(plain);
    const QPointF pivot = table->toScreen(middle);
    drag(table, pivot + QPointF(session::tableRingPixels, 0.0), pivot + QPointF(0.0, -session::tableRingPixels), Qt::ControlModifier);
    EXPECT((std::abs(w.doc().get(plain).angle - 90.0) < 1e-6), "the ring turns the panel by the angle swept");
    const Vec2 turnedMiddle = [&] {
        const std::optional<Bounds> box = bounds(w.window.session().editor().shapes()[plain]);
        const Vec2 own = turned(Vec2{(box->min.x + box->max.x) / 2, (box->min.y + box->max.y) / 2}, w.doc().get(plain).angle);
        return w.doc().get(plain).at + own;
    }();
    EXPECT((std::abs(turnedMiddle.x - middle.x) < 1e-6 && std::abs(turnedMiddle.y - middle.y) < 1e-6),
           "about its middle, which stays where it was");
    EXPECT((w.width(plain) == 30.0), "turning is not shape");

    // Turned a quarter, the panel's own x points up the table: so does the scale gizmo's x handle.
    choose(w, Tool::Scale);
    REQUIRE(table->gizmo());
    const QPointF centre = table->toScreen(table->gizmo()->centre);
    const QPointF end = table->toScreen(session::handleEnd(*table->gizmo(), session::TableHandle::AlongX));
    EXPECT((std::abs(end.x() - centre.x()) < 1e-6 && end.y() < centre.y()), "the x handle points up the screen, along the panel's own x");
    const QPointF unit = (end - centre) / session::tableArrowPixels;
    const std::size_t layers = w.doc().operations(plain).size();
    const Rect* shape = std::get_if<Rect>(&w.doc().get(w.doc().operations(plain).front()));
    REQUIRE(shape != nullptr);
    const std::optional<double> heightBefore = asNumber(shape->height);
    drag(table, centre + unit * 60.0, centre + unit * 90.0);
    EXPECT((w.doc().operations(plain).size() == layers), "a rectangle of plain numbers is scaled itself: no layer is added");
    shape = std::get_if<Rect>(&w.doc().get(w.doc().operations(plain).front()));
    REQUIRE(shape != nullptr);
    EXPECT((asNumber(shape->width) == 45.0 && asNumber(shape->height) == heightBefore),
           "half as far again from the middle: the width is 150 % along x, the height as it was");
    EXPECT((std::abs(w.width(plain) - 45.0) < 1e-6), "the panel is half as wide again");
    const std::optional<Bounds> scaledBox = bounds(w.window.session().editor().shapes()[plain]);
    const Vec2 scaledMiddle =
        turned(Vec2{(scaledBox->min.x + scaledBox->max.x) / 2, (scaledBox->min.y + scaledBox->max.y) / 2}, w.doc().get(plain).angle);
    EXPECT((std::abs(w.doc().get(plain).at.x + scaledMiddle.x - middle.x) < 1e-6 &&
            std::abs(w.doc().get(plain).at.y + scaledMiddle.y - middle.y) < 1e-6),
           "scaled about its middle, which stays where it was");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().operations(plain).size() == layers && w.width(plain) == 30.0), "undo takes the layer away");
}

TEST_CASE("Rectangle, Circle and Ring are dragged out; each new panel is selected",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    choose(w, Tool::Rectangle);
    drag(table, table->toScreen({300, 300}), table->toScreen({320, 315}));
    REQUIRE(w.doc().panels().size() == 3);
    const PanelId drawn = w.doc().panels().back();
    EXPECT((w.window.selection().panel == drawn && std::abs(w.width(drawn) - 20.0) < 0.6),
           "a dragged rectangle is a new panel of that size, selected");
    EXPECT((w.window.shelf()->tool() == Tool::Select), "and the shelf goes back to Select, to move it straight away");

    choose(w, Tool::Rectangle);
    click(table, table->toScreen({400, 400}));
    EXPECT((w.doc().panels().size() == 3), "a click without a drag makes nothing");

    choose(w, Tool::Circle);
    drag(table, table->toScreen({400, 300}), table->toScreen({410, 300}));
    REQUIRE(w.doc().panels().size() == 4);
    EXPECT((std::abs(w.width(w.doc().panels().back()) - 20.0) < 1.1), "a circle is dragged from its centre out to its radius");

    choose(w, Tool::Ring);
    drag(table, table->toScreen({500, 300}), table->toScreen({540, 300}));
    EXPECT((w.doc().panels().size() == 5 &&
            first<RingSector>(w.doc(), w.doc().panels().back()) == w.doc().operations(w.doc().panels().back()).front()),
           "Ring is dragged from its centre out to its outer edge");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 4), "each is one undo step");
}

TEST_CASE("Point puts a corner on an edge; Curve bends an edge into an arc whose circle is dragged; Free curve gives it handles",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const std::size_t corners = w.window.session().editor().shapes()[plain].vertices.size();
    choose(w, Tool::Point);
    click(table, table->toScreen(between(bottomLeft, bottomRight, 0.4)));
    EXPECT((lastIs<AddPoint>(w.doc(), plain) && w.window.session().editor().shapes()[plain].vertices.size() == corners + 1),
           "a click on an edge adds a corner there");
    choose(w, Tool::Point);
    click(table, table->toScreen(bottomRight));
    EXPECT((w.window.session().editor().shapes()[plain].vertices.size() == corners + 1 && w.window.helpLine().contains("corner")),
           "on a corner it adds nothing and says why");

    choose(w, Tool::Curve);
    click(table, table->toScreen(between(bottomRight, topRight, 0.5)));
    REQUIRE(lastIs<Curve>(w.doc(), plain));
    EXPECT((w.window.shelf()->tool() == Tool::Select), "a click on an edge bends it into an arc, ready to drag its circle");
    const OpRef<Curve> arc(w.doc().operations(plain).back());
    const double was = *asNumber(w.doc().get(arc).bulge);
    const QPointF middleOnTable =
        table->toScreen(between(bottomRight, topRight, 0.5) + Vec2{was, 0.0});  // the right edge bulges out, to the right
    drag(table, middleOnTable, middleOnTable + QPointF(table->toScreen({3.0, 0.0}).x() - table->toScreen({0.0, 0.0}).x(), 0.0));
    EXPECT((std::abs(*asNumber(w.doc().get(arc).bulge) - (was + 3.0)) < 0.15),
           "dragging the circle in its middle 3 cm out bulges it 3 cm more");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::abs(*asNumber(w.doc().get(arc).bulge) - was) < 1e-9), "one undo takes the drag back");

    choose(w, Tool::FreeCurve);
    click(table, table->toScreen(between(bottomLeft, w.corner(plain, -1, 1), 0.5)));
    EXPECT((lastIs<Bezier>(w.doc(), plain) && w.window.shelf()->tool() == Tool::Select),
           "Free curve makes an edge a free curve, ready to drag its handles");
}

TEST_CASE(
    "Line joins two places, on an edge or inside; Cut takes a line, then a click on the piece that stays, which lights up under the pointer and keeps its place; Split makes two panels",
    "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    choose(w, Tool::Line);
    click(table, table->toScreen(between(bottomLeft, bottomRight, 1.0 / 3.0)));
    EXPECT((w.window.helpLine().contains("where the line ends")), "after the first point the help line says what comes next");
    click(table, table->toScreen(between(topLeft, topRight, 1.0 / 3.0)));
    REQUIRE(lastIs<LineBetween>(w.doc(), plain));
    EXPECT((w.window.session().editor().shapes()[plain].vertices.size() == 6),
           "each end is a corner now, so that the line follows the panel");

    // The pointer coming onto the table, as the mouse moves it with no button held.
    const auto point = [&](QPointF at) { send(table, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, {}); };
    const QPointF inLeftThird = table->toScreen(between(between(bottomLeft, topLeft, 0.5), between(bottomRight, topRight, 0.5), 0.15));
    const QPointF inTheRest = table->toScreen(between(between(bottomLeft, topLeft, 0.5), between(bottomRight, topRight, 0.5), 0.7));
    const QPointF line = table->toScreen(between(between(bottomLeft, bottomRight, 1.0 / 3.0), between(topLeft, topRight, 1.0 / 3.0), 0.5));
    const std::size_t layers = w.doc().operations(plain).size();
    const auto colourAt = [&](QPointF at) {
        const QImage picture = table->grab().toImage();
        return picture.pixelColor((at * picture.devicePixelRatio()).toPoint());
    };
    choose(w, Tool::Cut);
    const QColor plainCloth = colourAt(inLeftThird);
    const QColor plainRest = colourAt(inTheRest + QPointF(0.0, 20.0));
    click(table, line);
    EXPECT((w.doc().operations(plain).size() == layers), "a click on the line cuts nothing yet");
    point(inTheRest);
    EXPECT(
        (filled(colourAt(inTheRest + QPointF(0.0, 20.0)), plainRest) && colourAt(inLeftThird).lightness() < plainCloth.lightness()),
        "with the pointer right of the line, the piece under it, which stays, turns amber, and the cloth left of it, which would go, is dimmed");
    click(table, inTheRest);
    EXPECT((lastIs<Cut>(w.doc(), plain) && std::abs(w.width(plain) - 20.0) < 0.1),
           "a click on the piece that stays cuts the left third away");
    {
        const Vec2 now = w.corner(plain, 1, 1);
        const Vec2 was = topRight;
        INFO("the top right corner was at " << was.x << ", " << was.y << " and is at " << now.x << ", " << now.y);
        EXPECT((std::abs(now.x - was.x) < 0.01 && std::abs(now.y - was.y) < 0.01), "the piece that stays keeps its place on the table");
    }
    w.window.shelf()->undo()->trigger();

    choose(w, Tool::Cut);
    click(table, line);
    point(inLeftThird);
    click(table, inLeftThird);
    EXPECT((lastIs<Cut>(w.doc(), plain) && std::abs(w.width(plain) - 10.0) < 0.1), "and a click on the left third keeps that");
    w.window.shelf()->undo()->trigger();

    choose(w, Tool::Cut);
    click(table, line);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table, &escape);
    click(table, inLeftThird);
    EXPECT((w.doc().operations(plain).size() == layers), "Esc cuts nothing, and the next click on the cloth does not cut either");
    choose(w, Tool::Cut);
    click(table, line);
    click(table, table->toScreen(Vec2{-200.0, -200.0}));
    EXPECT((w.doc().operations(plain).size() == layers), "a click off the panel cuts nothing");

    choose(w, Tool::Split);
    click(table, table->toScreen(between(between(bottomLeft, bottomRight, 1.0 / 3.0), between(topLeft, topRight, 1.0 / 3.0), 0.5)));
    EXPECT((w.doc().panels().size() == 3), "a click on the line splits the panel in two");
    EXPECT((std::abs(w.width(plain) + w.width(w.doc().panels().back()) - 30.0) < 0.1), "the two parts make the whole");
    const Vec2 kept = w.corner(plain, -1, 1);
    const Vec2 part = w.corner(w.doc().panels().back(), 1, 1);
    EXPECT((std::abs(kept.x - topLeft.x) < 0.01 && std::abs(kept.y - topLeft.y) < 0.01 && std::abs(part.x - topRight.x) < 0.01 &&
            std::abs(part.y - topRight.y) < 0.01),
           "both parts lie where they were cut");
}

// #304
TEST_CASE("the Crease tool folds the cloth along a line with a click, and along the same line again the other way",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    choose(w, Tool::Line);
    click(table, table->toScreen(between(bottomLeft, bottomRight, 0.5)));
    click(table, table->toScreen(between(topLeft, topRight, 0.5)));
    REQUIRE(lastIs<LineBetween>(w.doc(), plain));
    const LineRef line = w.window.session().editor().shapes()[plain].lines.front().name;
    const Vec2 middle = between(between(bottomLeft, bottomRight, 0.5), between(topLeft, topRight, 0.5), 0.5);
    const auto fold = [&]() { return w.window.session().editor().shapes()[plain].line(line).fold; };
    EXPECT((!fold()), "a line is only a line");

    choose(w, Tool::Crease);
    click(table, table->toScreen(middle));
    REQUIRE(lastIs<Crease>(w.doc(), plain));
    const std::size_t creaseLayers = w.doc().operations(plain).size();
    REQUIRE(fold().has_value());
    EXPECT((std::abs(fold()->angle - 180.0) < 1e-9), "a click on the line folds the cloth along it, flat towards the front");
    EXPECT((w.window.shelf()->tool() == Tool::Crease), "the tool stays, for the next line");
    {
        // Crease-coloured pixels right of the line, from `above` to `below` pixels round a place on it: its angle is written there or not.
        const QImage picture = closeUp(table);
        const double ratio = picture.devicePixelRatio();
        const auto written = [&](Vec2 place, double above, double below) {
            const QPointF on = table->toScreen(place);
            int drawn = 0;
            for (double y = on.y() - above; y <= on.y() + below; y += 0.5) {
                for (double x = on.x() + 4.0; x <= on.x() + 45.0; x += 0.5) {
                    drawn += picture.pixelColor((QPointF(x, y) * ratio).toPoint()) == theme::crease ? 1 : 0;
                }
            }
            return drawn;
        };
        const Vec2 bottom = between(bottomLeft, bottomRight, 0.5);
        const Vec2 top = between(topLeft, topRight, 0.5);
        EXPECT(
            (written(between(bottom, top, 0.75), 24.0, 0.0) > 0 && written(top, 24.0, -1.0) == 0 && written(bottom, 24.0, 24.0) == 0 &&
             written(middle, 4.0, 4.0) == 0),
            "its angle is written by the line three quarters of the way up, inside the panel, off its ends, where the edges have their lengths");
    }

    click(table, table->toScreen(middle));
    EXPECT((fold() && std::abs(fold()->angle + 180.0) < 1e-9 && lastIs<Crease>(w.doc(), plain) &&
            w.doc().operations(plain).size() == creaseLayers),
           "a second click turns the same layer to fold the other way");
    w.window.shelf()->undo()->trigger();
    EXPECT((fold() && std::abs(fold()->angle - 180.0) < 1e-9), "and undo takes that back");

    click(table, table->toScreen(between(between(bottomLeft, topLeft, 0.5), between(bottomRight, topRight, 0.5), 0.2)));
    EXPECT((fold() && std::abs(fold()->angle - 180.0) < 1e-9), "a click away from every line changes nothing");
}

TEST_CASE("a line starts anywhere inside a panel, a second one starts from where it ends, and Select drags an end",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));

    choose(w, Tool::Line);
    click(table, table->toScreen(bottomLeft + Vec2{7.5, 5.0}));
    click(table, table->toScreen(topRight));
    REQUIRE(lastIs<LineBetween>(w.doc(), plain));
    EXPECT((shape().lines.size() == 1 && w.doc().operations(plain).size() == 2),
           "two clicks make one layer, with no extra corner or point");

    choose(w, Tool::Line);
    click(table, table->toScreen(bottomLeft + Vec2{7.5, 5.0}));
    click(table, table->toScreen(bottomLeft + Vec2{22.0, 5.0}));
    REQUIRE((shape().lines.size() == 2));
    const OpRef<LineBetween> first(w.doc().operations(plain)[1]);
    const OpRef<LineBetween> second(w.doc().operations(plain)[2]);
    EXPECT((w.doc().get(second).from == first.start()), "a click on the end of a line starts the next one from it");

    choose(w, Tool::Cut);
    click(table, table->toScreen(bottomLeft + Vec2{15.0, 5.0}));
    EXPECT((!lastIs<Cut>(w.doc(), plain)), "Cut takes no line that ends inside the panel: it would cut nothing");

    choose(w, Tool::Select);
    w.window.select(plain);
    const QPointF at = table->toScreen(bottomLeft + Vec2{7.5, 5.0});
    drag(table, at, by(at, table, 3, 2));
    const auto fromCorner = [&] { return shape().position(first.start()).x - shape().position(rect.bottomLeft()).x; };
    EXPECT_NEAR((fromCorner()), (10.5), "dragging the end of a line moves it");
    EXPECT((w.doc().operations(plain).size() == 3), "by changing its own offsets: no layer is added");
    EXPECT((shape().line(second.line()).start == shape().position(first.start())), "and the line that starts there goes with it");
    w.window.shelf()->undo()->trigger();
    EXPECT_NEAR((fromCorner()), (7.5), "one undo puts it back");
}

// #336
TEST_CASE("an end of a line is dragged onto a corner, off it again in the edge mode, and onto an edge",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    const auto onTable = [&](Vec2 own) {
        return table->toScreen(own - w.window.session().editor().shapes()[plain].position(rect.bottomLeft()) + bottomLeft);
    };
    choose(w, Tool::Line);
    click(table, table->toScreen(bottomLeft + Vec2{7.5, 5.0}));
    click(table, table->toScreen(bottomLeft + Vec2{12.0, 6.0}));
    REQUIRE(lastIs<LineBetween>(w.doc(), plain));
    const OpRef<LineBetween> line(w.doc().operations(plain).back());
    const auto drawn = [&] { return w.window.session().editor().shapes()[plain].line(line.line()); };
    const std::size_t layers = w.doc().operations(plain).size();

    choose(w, Tool::Select);
    w.window.select(plain);
    drag(table, onTable(drawn().end), table->toScreen(topRight) + QPointF(3, 2));
    EXPECT(
        (w.doc().get(line).to == rect.topRight() && drawn().end == w.window.session().editor().shapes()[plain].position(rect.topRight())),
        "let go near a corner, the end is on it and refers to it");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(line).to != rect.topRight()), "one undo takes it back");
    w.window.shelf()->redo()->trigger();

    // On a corner of the outline a drag there moves the corner; with the line selected it is the line's end.
    w.window.shelf()->action(session::SelectionMode::Edge)->trigger();
    click(table, onTable((drawn().start + drawn().end) * 0.5));
    const Vec2 corner = w.window.session().editor().shapes()[plain].position(rect.topRight());
    drag(table, onTable(drawn().end), by(onTable(drawn().end), table, -8, -6));
    EXPECT((w.window.session().editor().shapes()[plain].position(rect.topRight()) == corner), "the corner stays");
    EXPECT((std::abs(drawn().end.x - (corner.x - 8.0)) < 0.11 && std::abs(drawn().end.y - (corner.y - 6.0)) < 0.11),
           "and the line ends where it was let go");
    EXPECT((w.doc().operations(plain).size() == layers), "and no layer is added");

    const Vec2 onTheRight{corner.x, corner.y - 5.0};
    drag(table, onTable(drawn().end), onTable(onTheRight) + QPointF(-4, 0));
    EXPECT((std::abs(drawn().end.x - corner.x) < 1e-6 && std::abs(drawn().end.y - onTheRight.y) < 0.11),
           "near an edge it goes onto the edge");
    EXPECT((w.doc().operations(plain).size() == layers + 1), "which gets a corner there, once for the whole drag");
}

TEST_CASE("the Length tool takes a line: its label is shown, the distance between its ends is typed, and the sides bend",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };

    choose(w, Tool::Line);
    click(table, table->toScreen(between(bottomLeft, topLeft, 0.5)));
    click(table, table->toScreen(between(bottomRight, topRight, 0.5)));
    REQUIRE((shape().lines.size() == 1));
    const LineRef line = shape().lines.front().name;
    const auto across = [&] { return length(shape().line(line).end - shape().line(line).start); };
    EXPECT_NEAR((across()), (30.0), "the line goes from one side to the other");

    w.window.select(plain);
    table->grab();  // painted, so that the labels are where they are
    REQUIRE(table->lineLabels().size() == 1);
    EXPECT((table->lineLabels().front().second == line), "the line has its length written beside it");

    choose(w, Tool::Length);
    EXPECT((w.window.helpLine().contains("or a line")), "the Length tool says it takes a line too");
    click(table, table->toScreen(between(between(bottomLeft, topLeft, 0.5), between(bottomRight, topRight, 0.5), 0.3)));
    REQUIRE(table->lengthEditor() != nullptr);
    EXPECT((lastIs<SetLineLength>(w.doc(), plain) && w.window.shelf()->action(Tool::Select)->isChecked()),
           "a layer of its own is made, and Select is back");
    EXPECT_NEAR((across()), (30.0), "as long as the line is, so nothing moves yet");
    typeOnTable(table, "40");
    EXPECT_NEAR((across()), (40.0), "the typed distance is the line's");
    EXPECT_NEAR((shape().position(OpRef<Rect>(first<Rect>(w.doc(), plain)).bottomLeft()).x), (0.0), "the corners of the rectangle stay");
    w.window.shelf()->undo()->trigger();
    EXPECT_NEAR((across()), (30.0), "one undo takes it back");
}

TEST_CASE("a trousers leg's knee width: a line from side to side, then its length typed, and the leg is as wide there",
          "[qt]") {
    // A leg as the trousers sample draws it: a rectangle with its hem narrower than its top, so both sides slant.
    Document leg;
    const Param knee = leg.add(Parameter{.name = "knee", .value = 24_cm});
    const PanelId panel = leg.add(Panel{.name = "leg"});
    const OpRef<Rect> body = leg.add(panel, Rect{.width = 25_cm, .height = 92_cm});
    leg.add(panel, SetLength{.edge = body.bottom(), .length = 20_cm});
    Window w;
    w.window.open(std::move(leg), "leg");
    w.window.tick();
    TableView* table = w.window.table();
    w.window.select(panel);
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[w.panel("leg")]; };
    const Vec2 placed = w.doc().get(w.panel("leg")).at;
    // Where the outline crosses a height, on the left and on the right.
    const auto crossing = [&](double height, bool right) {
        double best = right ? -1e300 : 1e300;
        const std::vector<Vec2> loop = outlinePoints(shape());
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec2 a = loop[i];
            const Vec2 b = loop[(i + 1) % loop.size()];
            if ((a.y - height) * (b.y - height) > 0.0 || a.y == b.y) {
                continue;
            }
            const double x = a.x + (b.x - a.x) * (height - a.y) / (b.y - a.y);
            best = right ? std::max(best, x) : std::min(best, x);
        }
        return Vec2{best, height} + placed;
    };
    const double kneeHeight = 30.0;
    const Vec2 outside = crossing(kneeHeight, false);
    const Vec2 inside = crossing(kneeHeight, true);

    w.window.shelf()->action(Tool::Line)->trigger();
    click(table, table->toScreen(outside));
    click(table, table->toScreen(inside));
    REQUIRE((shape().lines.size() == 1));
    const LineRef line = shape().lines.front().name;
    const auto across = [&] { return length(shape().line(line).end - shape().line(line).start); };
    const double drawn = across();
    EXPECT((drawn > 20.0 && drawn < 25.0), "the line goes from the side to the inside of the leg at the knee");

    w.window.shelf()->action(Tool::Length)->trigger();
    click(table, table->toScreen(between(outside, inside, 0.3)));
    REQUIRE(table->lengthEditor() != nullptr);
    typeOnTable(table, "30");
    EXPECT_NEAR((across()), (30.0), "the knee is as wide as typed");
    EXPECT((w.window.session().editor().shapes().ok()), "and the leg is whole");
    EXPECT_NEAR((shape().length(body.top())), (25.0), "the waist is as wide as it was");
    static_cast<void>(knee);
}

TEST_CASE("the Curve tool bends a line, its handle is dragged, and Cut along it leaves a curved edge",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };

    choose(w, Tool::Line);
    click(table, table->toScreen(between(bottomLeft, topLeft, 0.5)));
    click(table, table->toScreen(between(bottomRight, topRight, 0.5)));
    REQUIRE((shape().lines.size() == 1));
    const LineRef line = shape().lines.front().name;
    EXPECT((std::abs(shape().line(line).bulge) < 1e-9), "a line starts straight");

    choose(w, Tool::Curve);
    EXPECT((w.window.helpLine().contains("or a line")), "the Curve tool says it takes a line too");
    click(table, table->toScreen(Vec2{(bottomLeft.x + bottomRight.x) / 2 - 7.0, (bottomLeft.y + topLeft.y) / 2}));
    EXPECT((std::abs(shape().line(line).bulge) > 0.4 && w.window.shelf()->action(Tool::Select)->isChecked()),
           "a click on it bends it a little and Select is back");

    const Vec2 middle = pointOnLine(shape().line(line), 0.5) + w.doc().get(plain).at;
    const QPointF handle = table->toScreen(middle);
    const double usual = shape().line(line).bulge;
    drag(table, handle, by(handle, table, 0, 3));
    const double bulged = shape().line(line).bulge;
    EXPECT((bulged > usual - 3.5 && bulged < usual - 2.5), "dragging the handle in its middle 3 cm up makes the bulge 3 cm less");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::abs(shape().line(line).bulge - usual) < 0.01), "one undo takes the drag back");
    drag(table, handle, by(handle, table, 0, -30));
    EXPECT((shape().lines.size() == 1 && shape().line(line).bulge <= usual + 0.01),
           "pulled out of the panel it stays where it was: the line cannot leave the panel");
    for (const auto& edge : shape().edges) {
        EXPECT((std::isfinite(shape().length(edge.name))), "and the outline is whole");
    }

    choose(w, Tool::Cut);
    click(table, table->toScreen(Vec2{(topLeft.x + topRight.x) / 2, topLeft.y - 1.0}));
    click(table, table->toScreen(Vec2{(topLeft.x + topRight.x) / 2, topLeft.y - 9.5}));  // inside, above the bottom edge
    REQUIRE(lastIs<Cut>(w.doc(), plain));
    const OpRef<Cut> cut(w.doc().operations(plain).back());
    EXPECT((shape().contains(cut.edge()) && shape().edge(cut.edge()).arc.has_value()),
           "cutting along the curved line leaves a curved edge");
}

// #337
TEST_CASE("a corner with a free curve's handle on it is dragged by its corner, and the handle beside it is still taken",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };
    const auto onTable = [&](Vec2 inPanel) { return table->toScreen(inPanel + w.doc().get(plain).at); };
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);

    choose(w, Tool::FreeCurve);
    click(table, table->toScreen(between(topLeft, topRight, 0.5)));
    REQUIRE(shape().edge(rect.top()).cubic.has_value());
    // The top runs from right to left: its first handle belongs to the top right corner. It is pulled to 6 pixels
    // from it, within reach of a press on the corner.
    const auto firstHandle = [&] { return shape().edge(rect.top()).cubic->control1; };
    const QPointF corner = table->toScreen(topRight);
    drag(table, onTable(firstHandle()), corner + QPointF(-6, 0));
    REQUIRE(std::abs(onTable(firstHandle()).x() - (corner.x() - 6)) < 1.0);

    drag(table, corner, by(corner, table, 4, 0));
    EXPECT_NEAR((w.corner(plain, 1, 1).x), (topRight.x + 4.0), "a press on the corner drags the corner, not the handle beside it");
    w.window.shelf()->undo()->trigger();
    REQUIRE(std::abs(w.corner(plain, 1, 1).x - topRight.x) < 1e-6);

    const QPointF handle = onTable(firstHandle());
    drag(table, handle + QPointF(-1, 0), handle + QPointF(-1, 0) + QPointF(0, -20));
    EXPECT((std::abs(w.corner(plain, 1, 1).x - topRight.x) < 1e-6 && onTable(firstHandle()).y() < handle.y() - 15),
           "a press nearer to the handle than to the corner takes the handle");
}

TEST_CASE("after a split the handle of the line, which is now the edge, follows the pointer and stays where it is put",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);
    const Vec2 topLeft = w.corner(plain, -1, 1);
    const Vec2 topRight = w.corner(plain, 1, 1);
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };
    const Vec2 leftMiddle = between(bottomLeft, topLeft, 0.5);
    const Vec2 rightMiddle = between(bottomRight, topRight, 0.5);

    choose(w, Tool::Line);
    click(table, table->toScreen(leftMiddle));
    click(table, table->toScreen(rightMiddle));
    REQUIRE((shape().lines.size() == 1));
    const LineRef line = shape().lines.front().name;
    choose(w, Tool::Split);
    click(table, table->toScreen(between(leftMiddle, rightMiddle, 0.5)));
    REQUIRE((w.doc().panels().size() == 3));
    choose(w, Tool::Select);
    w.window.select(plain);

    // The kept piece is the one above; its bottom edge is the line. Pull the middle up 2 cm, then to 3 cm,
    // measured from the middle of the straight line between its ends (the split may have moved the panel).
    const Vec2 placed = w.doc().get(plain).at;  // the panel's own coordinates, on the table
    const auto middleOnTable = [&] { return pointOnLine(shape().line(line), 0.5) + placed; };
    const Vec2 chord = (shape().line(line).start + shape().line(line).end) * 0.5 + placed;
    for (const double up : {2.0, 3.0}) {
        const Vec2 now = middleOnTable();
        drag(table, table->toScreen(now), table->toScreen({now.x, chord.y + up}));
        INFO("pulled to " << up << " cm: the middle is at " << middleOnTable().y - chord.y << ", the bulge " << shape().line(line).bulge);
        EXPECT((std::abs(middleOnTable().y - chord.y - up) < 0.15), "the middle of the line is where it was pulled to");
        EXPECT((std::abs(shape().line(line).bulge + up) < 0.15), "so its bulge is that far to the left of left-to-right, which is up");
    }
    EXPECT((shape().lines.size() == 1), "no line is made or lost");
}

TEST_CASE("Sew joins two edges once; Mirror reflects a panel across a straight edge",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    const Vec2 top = between(w.corner(plain, -1, 1), w.corner(plain, 1, 1), 0.5);
    const Vec2 otherTop = between(w.corner(driven, -1, 1), w.corner(driven, 1, 1), 0.5);
    choose(w, Tool::Sew);
    click(table, table->toScreen(top));
    EXPECT((w.window.helpLine().contains("sew it to")), "after the first edge the help line asks for the second");
    click(table, table->toScreen(otherTop));
    EXPECT((w.doc().seams().size() == 1), "the second click sews them");
    click(table, table->toScreen(top));
    click(table, table->toScreen(otherTop));
    EXPECT((w.doc().seams().size() == 1 && w.window.helpLine().contains("already sewn")), "the same pair is not sewn twice");

    choose(w, Tool::Mirror);
    click(table, table->toScreen(between(w.corner(plain, 1, -1), w.corner(plain, 1, 1), 0.5)));
    EXPECT((lastIs<Mirror>(w.doc(), plain) && std::abs(w.width(plain) - 60.0) < 0.1),
           "a click on the right edge mirrors the panel across it");
}

TEST_CASE("a length label is double-clicked as a person does it: the first click keeps the panel chosen, so the label is still there",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    w.table()->grab();  // painted once, so that the labels have places
    REQUIRE(!w.table()->lengthLabels().empty());
    const QPointF at = w.table()->lengthLabels().front().first.center();
    send(w.table(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
    send(w.table(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{plain} && !w.table()->lengthLabels().empty()),
           "one click on a label leaves the panel chosen, and its labels shown");
    w.table()->grab();
    send(w.table(), QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
    send(w.table(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((w.table()->lengthEditor() != nullptr), "the second click then opens a box on the table to type that length");
}

// #204
TEST_CASE("in the corner mode a double-click on a corner opens its card; with Shift it is two clicks",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    w.window.shelf()->action(session::SelectionMode::Corner)->trigger();
    const QPointF corner = table->toScreen(w.corner(plain, 1, 1));
    const QPointF other = table->toScreen(w.corner(plain, 1, -1));
    click(table, other);
    w.window.tick();
    send(table, QEvent::MouseButtonPress, corner, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
    send(table, QEvent::MouseButtonRelease, corner, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    send(table, QEvent::MouseButtonDblClick, corner, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
    send(table, QEvent::MouseButtonRelease, corner, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
    w.window.tick();
    EXPECT((!table->cornerCard()->isVisible()), "with Shift, two quick clicks open no card");

    click(table, corner);
    send(table, QEvent::MouseButtonDblClick, corner, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, corner, Qt::LeftButton, Qt::NoButton, {});
    w.window.tick();
    EXPECT((table->cornerCard()->isVisible() && table->cornerCard()->what() && table->cornerCard()->what()->panel == plain),
           "a double-click on a corner opens its card");
    table->cornerCard()->cancel();
}

// #276
TEST_CASE("the corner mode shows the lengths of the chosen panel, while a corner is dragged and after; a double-click on one types it",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    w.window.shelf()->action(session::SelectionMode::Corner)->trigger();
    const Vec2 topRight = w.corner(plain, 1, 1);
    click(table, table->toScreen(topRight));
    w.window.tick();
    REQUIRE(w.window.selection().corners.size() == 1);
    table->grab();
    EXPECT((!table->lengthLabels().empty()), "a chosen corner shows its panel's lengths");

    const QPointF from = table->toScreen(topRight);
    send(table, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, {});
    for (int i = 1; i <= 5; ++i) {
        send(table, QEvent::MouseMove, by(from, table, 0, i), Qt::NoButton, Qt::LeftButton, {});
    }
    table->grab();
    EXPECT((!table->lengthLabels().empty()), "and while the corner is dragged");
    send(table, QEvent::MouseButtonRelease, by(from, table, 0, 5), Qt::LeftButton, Qt::NoButton, {});
    w.window.tick();
    table->grab();
    REQUIRE(!table->lengthLabels().empty());

    const QPointF at = table->lengthLabels().front().first.center();
    send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    w.window.tick();
    table->grab();
    EXPECT((w.window.selection().corners.size() == 1 && !table->lengthLabels().empty()),
           "one click on a label keeps the corner chosen, and the labels shown");
    send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((table->lengthEditor() != nullptr), "the second click opens a box on the table to type that length");
}

TEST_CASE("the Length tool on the shelf gives a clicked edge a length of its own; what it keeps is chosen in its layer",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    choose(w, Tool::Length);
    EXPECT((w.window.helpLine().contains("Click an edge")), "the tool says what to do");
    // The top edge of the 30 by 10 rectangle, which its width shares with the bottom.
    const Vec2 left = w.corner(plain, -1, 1);
    const Vec2 right = w.corner(plain, 1, 1);
    click(w.table(), w.table()->toScreen({(left.x + right.x) / 2, (left.y + right.y) / 2}));
    REQUIRE(lastIs<SetLength>(w.doc(), plain));
    const OpId set = w.doc().operations(plain).back();
    EXPECT((w.table()->lengthEditor() != nullptr), "a box opens on the table to type its length");
    EXPECT((w.window.shelf()->action(Tool::Select)->isChecked()), "the tool is done, and Select is back");
    typeOnTable(w.table(), "40");
    const EdgeRef top = std::get<SetLength>(w.doc().get(set)).edge;
    EXPECT_NEAR((w.window.session().editor().shapes()[plain].length(top)), (40.0), "the top has the typed length");
    EXPECT((w.width(plain) == 40.0), "and the panel is wider at the top than the rectangle was");

    auto* keeps = w.window.attributes()->findChild<QComboBox*>("keeps");
    REQUIRE(keeps != nullptr);
    EXPECT((keeps->count() == 3 && keeps->currentIndex() == 0 && keeps->itemText(1).endsWith(" stays") &&
            keeps->itemData(1, Qt::ToolTipRole).toString().contains("corner")),
           "the layer offers what to keep, in words of corners, and starts with both ends moving");
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    const auto topRightX = [&] { return w.window.session().editor().shapes()[plain].position(rect.topRight()).x; };
    EXPECT_NEAR((topRightX()), (35.0), "with both ends moving, the top-right corner went out 5 cm");
    keeps->setCurrentIndex(1);
    emit keeps->activated(1);
    EXPECT((std::get<SetLength>(w.doc().get(set)).keeping == SetLength::Keeping::Start), "choosing one keeps that end");
    EXPECT_NEAR((topRightX()), (30.0), "and the corner of that end stays where the rectangle had it");
    EXPECT_NEAR((w.window.session().editor().shapes()[plain].length(top)), (40.0), "while the top keeps its length");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::get<SetLength>(w.doc().get(set)).keeping == SetLength::Keeping::Middle), "undo takes the choice back");
}

TEST_CASE("a length is typed on the table with a live preview; Enter keeps it and Escape takes all of it back",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    TableView* table = w.table();
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[plain]; };
    const auto layers = [&] { return w.doc().operations(plain).size(); };
    const auto bar = [&] { return table->lengthCard(); };
    const auto scope = [&] { return bar()->findChild<QComboBox*>("lengthScope"); };
    const auto doubleClickBottom = [&] {
        const Vec2 a = w.corner(plain, -1, -1);
        const Vec2 b = w.corner(plain, 1, -1);
        send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    };
    const auto typeLive = [&](const QString& text) {
        REQUIRE(table->lengthEditor() != nullptr);
        table->lengthEditor()->setText(text);  // each edit is reported at once
    };
    const auto chooseScope = [&](int index) {
        REQUIRE(scope() != nullptr);
        scope()->setCurrentIndex(index);
        emit scope()->activated(index);
    };
    const auto keeping = [&] { return std::get<SetLength>(w.doc().get(w.doc().operations(plain).back())).keeping; };
    const auto clickAnchor = [&](SetLength::Keeping which) {
        const QPointF at = table->anchorPosition(which);
        send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    };

    // The shape's own setting is typed at first, and it shows at once.
    doubleClickBottom();
    REQUIRE(table->lengthEditor() != nullptr);
    EXPECT((scope()->isVisible() && scope()->currentIndex() == 1 && scope()->itemText(1).contains("width")),
           "a rectangle's edge offers 'Edge only' or the shape's width, and the width is chosen");
    EXPECT((bar()->findChild<QLabel*>("lengthCaption")->text() == "Width of bottom edge"), "the caption names what is typed and the edge");
    EXPECT((table->anchorWord(SetLength::Keeping::Middle).isEmpty()), "the shape's setting has no end to keep, so there are no anchors");
    typeLive("26");
    EXPECT_NEAR((shape().length(rect.bottom())), (26.0), "what is typed is shown before Enter");
    EXPECT((layers() == 1), "and it is the rectangle's own width, no layer is added");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table->lengthEditor(), &escape);
    EXPECT((table->lengthEditor() == nullptr && std::abs(shape().length(rect.bottom()) - 30.0) < 1e-9),
           "Escape closes the bar and the width is as it was");
    EXPECT((!w.window.shelf()->undo()->isEnabled() && !w.window.shelf()->redo()->isEnabled()),
           "with nothing left to undo, and nothing to redo: what Escape took back is forgotten");

    // This edge only: a length of its own, with anchors on the edge.
    doubleClickBottom();
    chooseScope(0);
    EXPECT((layers() == 2 && keeping() == SetLength::Keeping::Middle), "'Edge only' gives it a length of its own, both ends moving");
    EXPECT((table->anchorWord(SetLength::Keeping::Start) == "Left" && table->anchorWord(SetLength::Keeping::End) == "Right" &&
            table->anchorWord(SetLength::Keeping::Middle) == "Midpoint"),
           "three anchors on the edge, named as the screen shows them: the bottom runs left to right");
    typeLive("20");
    EXPECT_NEAR((shape().length(rect.bottom())), (20.0), "the typed length is shown at once");
    EXPECT_NEAR((shape().length(rect.top())), (30.0), "and the top is the rectangle's width, so the panel is a trapezoid");
    EXPECT_NEAR((shape().position(rect.bottomLeft()).x), (5.0), "both ends moved in by the same amount");
    clickAnchor(SetLength::Keeping::Start);
    EXPECT((keeping() == SetLength::Keeping::Start && table->lengthEditor() != nullptr),
           "a click on the left anchor keeps that end, and the bar stays open");
    EXPECT_NEAR((shape().position(rect.bottomLeft()).x), (0.0), "the left corner is where it was");
    EXPECT_NEAR((shape().position(rect.bottomRight()).x), (20.0), "the other end took all of it");
    clickAnchor(SetLength::Keeping::End);
    EXPECT((keeping() == SetLength::Keeping::End), "another anchor keeps the other end instead");
    clickAnchor(SetLength::Keeping::Middle);
    EXPECT((keeping() == SetLength::Keeping::Middle), "and the midpoint lets both ends move");

    // Escape takes all of it back: the preview, the anchors and the length that was made.
    QApplication::sendEvent(table->lengthEditor(), &escape);
    EXPECT((table->lengthEditor() == nullptr && layers() == 1 && std::abs(shape().length(rect.bottom()) - 30.0) < 1e-9),
           "Escape takes it all back, the layer that was made too");
    EXPECT((!w.window.shelf()->undo()->isEnabled()), "so nothing is left to undo");

    // Something wrong is said under the field, and Enter waits.
    doubleClickBottom();
    chooseScope(0);
    typeLive("-5");
    EXPECT((!bar()->problem().isEmpty() && std::abs(shape().length(rect.bottom()) - 30.0) < 1e-9),
           "a length that cannot be is said on the bar, and the shape is as it was");
    pressEnter(table->lengthEditor());
    EXPECT((table->lengthEditor() != nullptr), "Enter does not close it while that is so");
    typeLive("no length");
    EXPECT((!bar()->problem().isEmpty()), "a text that is no length is said too");
    typeLive("30 cm");
    EXPECT((bar()->problem().isEmpty()), "typing back what is applied now clears the words, and Enter works again");
    typeLive("-5");
    EXPECT((!bar()->problem().isEmpty()), "and a length that cannot be is said again");
    typeLive("22");
    EXPECT((bar()->problem().isEmpty()), "and the words go when it works");

    // Enter keeps it, as one undo step with the length that was made.
    pressEnter(table->lengthEditor());
    EXPECT((table->lengthEditor() == nullptr && layers() == 2 && std::abs(shape().length(rect.bottom()) - 22.0) < 1e-9),
           "Enter keeps what was typed");
    w.window.shelf()->undo()->trigger();
    EXPECT((layers() == 1 && std::abs(shape().length(rect.bottom()) - 30.0) < 1e-9), "one undo takes the length and its layer back");
    w.window.shelf()->redo()->trigger();
    EXPECT((layers() == 2 && std::abs(shape().length(rect.bottom()) - 22.0) < 1e-9), "and redo brings them");

    // Back to the shape's setting, from the bar.
    doubleClickBottom();
    REQUIRE(table->lengthEditor() != nullptr);
    EXPECT((scope()->currentIndex() == 0), "an edge with a length of its own opens on it");
    chooseScope(1);
    EXPECT((layers() == 1 && scope()->currentIndex() == 1 && table->lengthEditor()->text() == "30"),
           "the shape's setting again: the edge's own length is gone, and the width is in the field");
    QApplication::sendEvent(table->lengthEditor(), &escape);
    EXPECT((layers() == 2 && std::abs(shape().length(rect.bottom()) - 22.0) < 1e-9), "and Escape takes even that back");

    // A click on any part of the bar stays on the bar: the caption, the gaps, the words under the field.
    // Qt hands a click that a part has no use for to what is under it, which is the table: it would
    // leave the bar and choose nothing, and the panel would be deselected.
    doubleClickBottom();
    typeLive("-1");
    REQUIRE(!bar()->problem().isEmpty());
    const std::vector<QWidget*> parts = {bar(), bar()->findChild<QLabel*>("lengthCaption"), bar()->findChild<QLabel*>("lengthProblem"),
                                         bar()->findChild<QFrame*>("lengthNumber")};
    for (QWidget* part : parts) {
        REQUIRE(part != nullptr);
        const QPointF inside = part->rect().center();
        const QPoint corner(2, 2);  // a gap at the edge of the bar
        for (const QPointF at : {inside, QPointF(corner)}) {
            QMouseEvent press(QEvent::MouseButtonPress, at, part->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, {});
            QApplication::sendEvent(part, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, at, part->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, {});
            QApplication::sendEvent(part, &release);
        }
    }
    EXPECT((table->lengthEditor() != nullptr && w.window.selection().panels() == std::vector<PanelId>{plain}),
           "a click on the bar keeps the bar open and the panel chosen");
    typeLive("25");
    pressEnter(table->lengthEditor());
    doubleClickBottom();
    typeLive("26");
    EXPECT_NEAR((shape().length(rect.bottom())), (26.0), "typed");

    // A click elsewhere on the table leaves the bar like Escape.
    click(table, table->toScreen({-1000, -1000}));
    EXPECT((table->lengthEditor() == nullptr && std::abs(shape().length(rect.bottom()) - 25.0) < 1e-9),
           "a click elsewhere leaves it, as it was");
}

// #190
TEST_CASE("a free curve's length is shown on the table as it is typed, before Enter, and Escape takes it back",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "curved"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-5_cm, 8_cm}, .endHandle = {5_cm, 8_cm}});
    w.window.open(std::move(doc), "curve");
    w.window.select(panel);
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[panel]; };
    const double was = shape().length(rect.top());
    const Vec2 middle = midpoint(shape(), shape().edge(rect.top())) + w.doc().get(panel).at;
    send(table, QEvent::MouseButtonDblClick, table->toScreen(middle), Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, table->toScreen(middle), Qt::LeftButton, Qt::NoButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    table->lengthEditor()->setText("45");  // each edit is reported at once
    EXPECT_NEAR((shape().length(rect.top())), (45.0), "the curve is drawn as long as what is typed, before Enter");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table->lengthEditor(), &escape);
    EXPECT_NEAR((shape().length(rect.top())), (was), "Escape puts it back as it was");
}

TEST_CASE("something else done while a length is typed closes the bar, and each stays an undo step of its own",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    TableView* table = w.table();
    const auto bottom = [&] { return w.window.session().editor().shapes()[plain].length(rect.bottom()); };
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    table->lengthEditor()->setText("22");
    const std::size_t panels = w.doc().panels().size();

    w.window.shelf()->mirroredInstance()->trigger();  // a button that leaves the focus on the bar
    EXPECT((table->lengthEditor() == nullptr), "the bar closes");
    EXPECT((bottom() == 22.0 && w.doc().panels().size() == panels + 1), "what was typed stays, and the instance is made");
    w.window.shelf()->undo()->trigger();
    EXPECT((bottom() == 22.0 && w.doc().panels().size() == panels), "one undo for the instance");
    w.window.shelf()->undo()->trigger();
    EXPECT((bottom() == 30.0 && !w.window.shelf()->undo()->isEnabled()), "and one for the length");
}

TEST_CASE("an anchor chosen on an edge that has its own length is part of the edit, and Escape takes it back",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const auto layers = [&] { return w.doc().operations(plain).size(); };
    const auto keeping = [&] { return std::get<SetLength>(w.doc().get(w.doc().operations(plain).back())).keeping; };
    const auto doubleClickBottom = [&] {
        const Vec2 a = w.corner(plain, -1, -1);
        const Vec2 b = w.corner(plain, 1, -1);
        send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    };
    // An own length is made and kept first.
    doubleClickBottom();
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    scope->setCurrentIndex(0);
    emit scope->activated(0);
    table->lengthEditor()->setText("22");
    pressEnter(table->lengthEditor());
    REQUIRE((layers() == 2 && table->lengthEditor() == nullptr));

    // Opened again, the double-click changes nothing: the anchor is the first change of this edit.
    doubleClickBottom();
    REQUIRE(table->lengthEditor() != nullptr);
    const QPointF at = table->anchorPosition(SetLength::Keeping::Start);
    send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((keeping() == SetLength::Keeping::Start), "the anchor is taken");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table->lengthEditor(), &escape);
    EXPECT((keeping() == SetLength::Keeping::Middle && layers() == 2), "Escape takes the anchor back");
    EXPECT((w.window.shelf()->undo()->isEnabled()), "and not the edit before it, which is still there to undo");
    w.window.shelf()->undo()->trigger();
    EXPECT((layers() == 1), "one undo takes back that earlier edit alone, with nothing of the anchor mixed in");
}

TEST_CASE("giving up an edge's own length is refused on the table where the shape would give it none, and the bar stays on the own length",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    const auto layers = [&] { return w.doc().operations(plain).size(); };
    // The top-right corner dragged in: the shape no longer gives the top its length.
    const QPointF corner = table->toScreen(w.corner(plain, 1, 1));
    drag(table, corner, by(corner, table, -5, 0));
    REQUIRE(layers() == 2);
    table->grab();
    const auto label =
        std::find_if(table->lengthLabels().begin(), table->lengthLabels().end(), [&](const auto& l) { return l.second == rect.top(); });
    REQUIRE(label != table->lengthLabels().end());
    send(table, QEvent::MouseButtonDblClick, label->first.center(), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    EXPECT((layers() == 3), "the double-click gives the top a length of its own");
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    REQUIRE((scope != nullptr && scope->isVisible() && scope->currentIndex() == 0));
    scope->setCurrentIndex(1);
    emit scope->activated(1);
    EXPECT((layers() == 3), "the shape's width is refused: it would not give the top a length, and nothing is taken away");
    EXPECT((table->lengthEditor() != nullptr && scope->currentIndex() == 0), "the bar stays, on the edge's own length, and shows it");
    EXPECT((w.window.helpLine().contains("Not changed")), "and the help line says why");
    table->lengthEditor()->setText("12");
    EXPECT_NEAR((w.window.session().editor().shapes()[plain].length(rect.top())), (12.0), "typing still works on it");
}

TEST_CASE("the bar closes when the length it is for is undone",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    scope->setCurrentIndex(0);
    emit scope->activated(0);
    REQUIRE((w.doc().operations(plain).size() == 2 && table->lengthEditor() != nullptr));
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().operations(plain).size() == 1 && table->lengthEditor() == nullptr),
           "undoing the length it is for closes the bar, which has nothing left to type into");
}

TEST_CASE("a longer length moves the end that is not kept, not the whole drawing",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    // Where a corner is on the table: the panel's place and the corner in the panel.
    const auto onTable = [&](const CornerRef& corner) {
        const Vec2 at = w.window.session().editor().shapes()[plain].position(corner);
        return w.doc().get(plain).at + at;
    };
    const Vec2 leftWas = onTable(rect.bottomLeft());
    const Vec2 rightWas = onTable(rect.bottomRight());
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    scope->setCurrentIndex(0);
    emit scope->activated(0);
    const QPointF anchor = table->anchorPosition(SetLength::Keeping::Start);  // the left end
    send(table, QEvent::MouseButtonPress, anchor, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, anchor, Qt::LeftButton, Qt::NoButton, {});

    table->lengthEditor()->setText("40");  // longer than the 30 it was
    EXPECT((std::abs(onTable(rect.bottomLeft()).x - leftWas.x) < 1e-9 && std::abs(onTable(rect.bottomLeft()).y - leftWas.y) < 1e-9),
           "the kept left end has not moved on the table");
    EXPECT_NEAR((onTable(rect.bottomRight()).x), (rightWas.x + 10.0), "only the other end moved, out by the 10 cm more");

    // The same with the right end kept, and with the middle.
    const QPointF right = table->anchorPosition(SetLength::Keeping::End);
    send(table, QEvent::MouseButtonPress, right, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, right, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((std::abs(onTable(rect.bottomRight()).x - rightWas.x) < 1e-9), "keeping the right end, that one stays on the table");
    EXPECT_NEAR((onTable(rect.bottomLeft()).x), (leftWas.x - 10.0), "and the left end goes out");
    const QPointF middle = table->anchorPosition(SetLength::Keeping::Middle);
    send(table, QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, middle, Qt::LeftButton, Qt::NoButton, {});
    EXPECT_NEAR((onTable(rect.bottomLeft()).x), (leftWas.x - 5.0), "with the midpoint kept, both go out by half");
    EXPECT_NEAR((onTable(rect.bottomRight()).x), (rightWas.x + 5.0), "as much");
}

TEST_CASE("a length typed for a sewn panel grows it away from its seam; a new document closes the bar",
          "[qt]") {
    Table w;
    {
        Document doc;
        const PanelId a = doc.add(Panel{.name = "A"});
        const OpRef<Rect> ra = doc.add(a, Rect{.width = 30_cm, .height = 10_cm});
        const PanelId b = doc.add(Panel{.name = "B", .at = {40, 0}});
        const OpRef<Rect> rb = doc.add(b, Rect{.width = 30_cm, .height = 10_cm});
        doc.add(Seam::between({a, ra.right()}, {b, rb.left()}));
        w.window.open(std::move(doc), "sewn");
        w.window.tick();
    }
    const PanelId a = w.panel("A");
    w.window.select(a);
    TableView* table = w.table();
    const OpRef<Rect> ra(first<Rect>(w.doc(), a));
    // The sewn edge, as the table has it: the middle of the right edge.
    const auto sewnMiddle = [&] {
        const Pattern& shape = w.window.session().editor().shapes()[a];
        const Vec2 low = shape.position(ra.bottomRight());
        const Vec2 high = shape.position(ra.topRight());
        return Vec2{w.doc().get(a).at.x + (low.x + high.x) / 2.0, w.doc().get(a).at.y + (low.y + high.y) / 2.0};
    };
    const Vec2 before = sewnMiddle();
    const Vec2 left = w.corner(a, -1, 3);
    const Vec2 right = w.corner(a, 1, 3);  // the top edge
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(left.x + right.x) / 2, (left.y + right.y) / 2}), Qt::LeftButton,
         Qt::LeftButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    scope->setCurrentIndex(0);
    emit scope->activated(0);
    table->lengthEditor()->setText("40");  // both ends of the top go out, the midpoint kept
    EXPECT_NEAR((sewnMiddle().x), (before.x),
                "the sewn edge is where it was on the table: the panel grows away from its seam, as it does for a formula");

    // A new document closes the bar, though the new document has a layer with the number of the one the bar
    // was for: the bar would otherwise type into that other layer.
    REQUIRE(table->lengthEditor() != nullptr);
    const OpId typedInto = table->lengthBeingTyped()->operation;
    Document other;
    const PanelId p = other.add(Panel{.name = "other"});
    const OpRef<Rect> otherRect = other.add(p, Rect{.width = 10_cm, .height = 10_cm});
    while (!other.contains(typedInto)) {
        other.add(p, AdjustPoint{.corner = otherRect.topRight(), .dx = 0_cm, .dy = 0_cm});
    }
    w.window.open(std::move(other), "other");
    EXPECT((table->lengthEditor() == nullptr), "a new document closes the bar");
}

TEST_CASE("a layer's edge is chosen again by clicking it on the table",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    choose(w, Tool::Mirror);
    click(table, table->toScreen(between(w.corner(plain, 1, -1), w.corner(plain, 1, 1), 0.5)));
    REQUIRE(lastIs<Mirror>(w.doc(), plain));
    const OpId mirror = w.doc().operations(plain).back();
    const Reference across = references(w.doc().get(mirror))[0].value;
    const double leftBefore = w.corner(plain, -1, 0).x;  // the rectangle's left edge, which the mirror kept

    emit w.window.attributes()->referenceClicked(mirror, references(w.doc().get(mirror))[0].id);
    EXPECT((table->choosing() && w.window.helpLine().contains("Click an edge")), "clicking the edge's name asks for one on the table");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table, &escape);
    EXPECT((!table->choosing() && references(w.doc().get(mirror))[0].value == across), "Esc drops it and changes nothing");

    emit w.window.attributes()->referenceClicked(mirror, references(w.doc().get(mirror))[0].id);
    // The rectangle as it was before the mirror: its left edge is where the panel's left still is.
    click(table, table->toScreen({leftBefore, w.corner(plain, 1, -1).y + 5.0}));
    EXPECT((!table->choosing() && !(references(w.doc().get(mirror))[0].value == across)), "a click on another edge makes the layer use it");
    EXPECT((std::abs(w.width(plain) - 60.0) < 0.1), "the panel is mirrored across that edge instead");
    w.window.shelf()->undo()->trigger();
    EXPECT((references(w.doc().get(mirror))[0].value == across), "and undo takes the choice back");
}

TEST_CASE("the cloth mesh can be drawn over the panels",
          "[qt]") {
    Table w;
    EXPECT((!w.table()->meshShown()), "it is not shown at first");
    w.window.shelf()->mesh()->setChecked(true);
    for (int i = 0; i < 3 && !w.table()->meshShown(); ++i) {
        w.window.tick();
    }
    EXPECT((w.table()->meshShown()), "the switch on the shelf shows it");
    w.window.shelf()->mesh()->setChecked(false);
    w.window.tick();
    EXPECT((!w.table()->meshShown()), "and hides it again");
}

// ---- The 3D view ----

TEST_CASE("the 3D view draws the body and the cloth with Vulkan, or says why it cannot",
          "[qt]") {
    Window w;
    if (w.window.space()->drawing() == SpaceView::Drawing::Nothing) {
        EXPECT((!w.window.space()->problem().isEmpty()), "without Vulkan the view says why");
        SKIP("No Vulkan on this machine: " << w.window.space()->problem().toStdString());
    }
    for (int i = 0; i < 3; ++i) {
        w.window.tick();
    }
    const render::Picture* picture = w.window.space()->picture();
    REQUIRE(picture != nullptr);
    REQUIRE(picture->width > 0);
    const render::Colour middle = picture->at(picture->width / 2, picture->height / 2);
    const render::Colour corner = picture->at(1, 1);
    EXPECT((std::abs(middle.red - corner.red) + std::abs(middle.green - corner.green) + std::abs(middle.blue - corner.blue) > 0.1F),
           "something is drawn in the middle: the body, framed when the view first shows");

    // Selecting a panel lays amber over it in the picture: it turns warmer than anything was.
    const auto amberPixels = [&] {
        int count = 0;
        const render::Picture* now = w.window.space()->picture();
        for (int y = 0; y < now->height; y += 2) {
            for (int x = 0; x < now->width; x += 2) {
                const render::Colour c = now->at(x, y);
                count += c.red > 0.3F && c.red > c.blue * 1.08F && c.green > c.blue;
            }
        }
        return count;
    };
    const int before = amberPixels();
    w.window.select(w.panel("front"));
    w.window.tick();
    EXPECT((amberPixels() > before + 20), "the selected panel is drawn with amber over it");
}

TEST_CASE("Alt with the mouse turns, pans and dollies the camera; F frames everything",
          "[qt]") {
    Window w;
    SpaceView* space = w.window.space();
    if (space->drawing() == SpaceView::Drawing::Nothing) {
        SKIP("No Vulkan on this machine: " << space->problem().toStdString());
    }
    w.window.tick();
    const render::OrbitCamera framed = space->camera();

    space->press({100, 100}, Qt::LeftButton, Qt::AltModifier);
    space->moveTo({160, 100}, Qt::LeftButton, Qt::AltModifier);
    space->release(Qt::LeftButton);
    EXPECT((std::abs(space->camera().yaw - (framed.yaw - 18.0)) < 1e-9), "Alt and the left button orbit");

    space->press({100, 100}, Qt::LeftButton, {});
    space->moveTo({160, 100}, Qt::LeftButton, {});
    space->release(Qt::LeftButton);
    EXPECT((std::abs(space->camera().yaw - (framed.yaw - 18.0)) < 1e-9), "the left button alone leaves the camera: it is for the cloth");

    const Vec3 target = space->camera().target;
    space->press({100, 100}, Qt::MiddleButton, Qt::AltModifier);
    space->moveTo({100, 140}, Qt::MiddleButton, Qt::AltModifier);
    space->release(Qt::MiddleButton);
    EXPECT((space->camera().target.y > target.y), "Alt and the middle button pan: dragging down moves the view's middle up");

    const double distance = space->camera().distance;
    space->wheel(2.0);
    EXPECT((space->camera().distance < distance), "the wheel comes nearer");
    space->press({100, 100}, Qt::RightButton, Qt::AltModifier);
    space->moveTo({60, 100}, Qt::RightButton, Qt::AltModifier);
    space->release(Qt::RightButton);
    EXPECT((space->camera().distance > distance * 0.88 * 0.88), "Alt and the right button dragged left go farther");

    space->key(Qt::Key_F);
    EXPECT((std::abs(space->camera().distance - framed.distance) < 1e-6 && std::abs(space->camera().target.y - framed.target.y) < 1e-6),
           "F frames everything again, from where the camera looks");
}

TEST_CASE("F frames what is selected, on the table and in 3D, and View > Frame everything does not",
          "[qt]") {
    Window w;
    TableView* table = w.window.table();
    SpaceView* space = w.window.space();
    settle(w);
    const auto pressF = [&] {
        QKeyEvent f(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
        QApplication::sendEvent(table, &f);
    };
    const auto shown = [&] { return table->toTable({table->width() / 2.0, table->height() / 2.0}); };
    const auto corners = [&] { return session::tableCorners(w.doc(), w.window.session().editor().shapes()); };
    pressF();
    const double whole = table->scale();
    const Vec2 wholeMiddle = shown();

    const PanelId front = w.panel("front");
    std::vector<Vec2> points;
    for (const session::TableCorner& corner : corners()) {
        if (corner.panel == front) {
            points.push_back(corner.at);
        }
    }
    const std::optional<Bounds> box = bounds(points);
    REQUIRE(box);
    w.window.select(front);
    settle(w);
    pressF();
    EXPECT((table->scale() > whole), "F with one panel selected comes nearer on the table");
    EXPECT((length(shown() - box->middle()) < 1.0), "with that panel in the middle");

    const std::vector<session::TableCorner> all = corners();
    const session::TableCorner one = *std::ranges::find(all, front, &session::TableCorner::panel);
    emit table->gestured(session::SelectCorners{{{front, one.corner}}, session::Pick::Replace});
    settle(w);
    pressF();
    EXPECT((length(shown() - one.at) < 1e-6), "a selected corner is framed rather than its panel");
    EXPECT((table->scale() * 10.0 <= std::min(table->width(), table->height())), "with 10 cm round it left in view");

    if (space->drawing() != SpaceView::Drawing::Nothing) {
        const double far = space->camera().distance;
        space->key(Qt::Key_F);
        REQUIRE(space->scene()->chosen);
        EXPECT((length(space->camera().target - space->scene()->chosen->middle()) < 1e-6 && space->camera().distance < far),
               "F in 3D frames the selected panel");
    }

    for (QAction* action : w.window.findChildren<QAction*>()) {
        if (action->text() == "Frame everything") {
            action->trigger();
        }
    }
    EXPECT((std::abs(table->scale() - whole) < 1e-9 && length(shown() - wholeMiddle) < 1e-9),
           "View > Frame everything keeps framing everything");

    emit table->gestured(session::SelectCorners{{}, session::Pick::Replace});
    w.window.select(front);
    settle(w);
    pressF();
    REQUIRE(table->scale() > whole);
    w.window.select(std::nullopt);
    settle(w);
    pressF();
    EXPECT((std::abs(table->scale() - whole) < 1e-9), "with nothing selected F frames everything");

    w.window.shelf()->action(session::SelectionMode::Edge)->trigger();
    const std::vector<session::TableEdge> edges = session::tableEdges(w.doc(), w.window.session().editor().shapes());
    const session::TableEdge edge = *std::ranges::find(edges, front, [](const session::TableEdge& e) { return e.side.panel; });
    emit table->gestured(session::SelectEdges{{edge.side}});
    settle(w);
    pressF();
    const std::optional<Bounds> along = bounds(edge.along);
    REQUIRE(along);
    EXPECT((length(shown() - along->middle()) < 1e-6), "a selected edge is framed too");
}

namespace {

// Where a point of the picture is in the view's own coordinates, as press() takes them.
QPointF onView(const SpaceView& space,
               render::PicturePoint at) {
    const double scale = space.inPicture({1.0, 1.0}).x;
    return {at.x / scale, at.y / scale};
}

void click(SpaceView& space,
           QPointF at) {
    space.press(at, Qt::LeftButton, {});
    space.release(Qt::LeftButton);
}

}  // namespace

TEST_CASE("a click in the 3D view selects the panel under it; its gizmo carries it along one axis",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    w.window.select(std::nullopt);
    w.window.tick();
    EXPECT((!space.gizmo().has_value()), "with nothing selected there is no gizmo");

    // The panel nearest the camera, which looks at the body from the front.
    PanelId front = w.doc().panels().front();
    for (const PanelId p : w.doc().panels()) {
        if (w.doc().get(p).arrangement.at.z > w.doc().get(front).arrangement.at.z) {
            front = p;
        }
    }
    const Arrangement before = w.doc().get(front).arrangement;
    const Vec3 centre = before.at;
    const std::optional<render::PicturePoint> middle = render::pictureOf(space.view(), centre);
    REQUIRE(middle.has_value());

    click(space, onView(space, *middle));
    w.window.tick();
    EXPECT((w.window.selection().panel == front), "clicking the panel in 3D selects it");
    EXPECT((!space.gizmo().has_value()), "with Select, the selected panel shows no gizmo");
    w.window.shelf()->action(Tool::Move)->trigger();
    const std::optional<render::Gizmo> gizmo = space.gizmo();
    REQUIRE(gizmo.has_value());

    // Take the x arrow a little way out from the middle and pull it outwards.
    const render::PicturePoint tip = *render::pictureOf(space.view(), centre + Vec3{1.0, 0.0, 0.0});
    const double dx = tip.x - middle->x;
    const double dy = tip.y - middle->y;
    const double length = std::hypot(dx, dy);
    REQUIRE(length > 0.0);
    const auto out = [&](double pixels) {
        return render::PicturePoint{middle->x + dx / length * pixels * gizmo->pixel, middle->y + dy / length * pixels * gizmo->pixel};
    };
    REQUIRE(render::handleAt(*gizmo, space.view(), out(40.0)) == render::GizmoHandle::AlongX);
    const double yaw = space.camera().yaw;
    space.press(onView(space, out(40.0)), Qt::LeftButton, {});
    for (int step = 1; step <= 5; ++step) {
        space.moveTo(onView(space, out(40.0 + 20.0 * step)), Qt::LeftButton, {});
        w.window.tick();
    }
    space.release(Qt::LeftButton);
    w.window.tick();
    const Arrangement after = w.doc().get(front).arrangement;
    EXPECT((after.at.x > before.at.x + 1.0), "pulling the x arrow moves the panel along x");
    EXPECT((after.at.y == before.at.y && after.at.z == before.at.z), "and not along y or z");
    EXPECT((w.window.selection().panel == front), "the panel stays selected");
    EXPECT((space.camera().yaw == yaw), "the camera stays where it was");

    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((w.doc().get(front).arrangement.at.x == before.at.x), "the whole drag is one step to undo");

    click(space, {2.0, 2.0});
    w.window.tick();
    EXPECT((!w.window.selection().panel.has_value()), "a click on nothing clears the selection");
}

namespace {

// The panel nearest the camera, which looks at the body from the front, and
// where the middle of it is drawn.
std::pair<PanelId, render::PicturePoint> frontPanel(const Window& w) {
    const SpaceView& space = *w.window.space();
    PanelId front = w.doc().panels().front();
    for (const PanelId p : w.doc().panels()) {
        if (w.doc().get(p).arrangement.at.z > w.doc().get(front).arrangement.at.z) {
            front = p;
        }
    }
    const Vec3 at = w.doc().get(front).arrangement.at;
    const std::optional<render::PicturePoint> middle = render::pictureOf(space.view(), at);
    REQUIRE(middle.has_value());
    return {front, *middle};
}

void dragBy(Window& w,
            QPointF from,
            QPointF by) {
    SpaceView& space = *w.window.space();
    space.press(from, Qt::LeftButton, {});
    for (int step = 1; step <= 5; ++step) {
        space.moveTo(from + by * (step / 5.0), Qt::LeftButton, {});
        w.window.tick();
    }
}

}  // namespace

TEST_CASE("in 3D the rotate gizmo turns the selected panel in space; the scale gizmo scales its shape",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const auto [front, middle] = frontPanel(w);
    w.window.select(front);
    w.window.shelf()->action(Tool::Rotate)->trigger();
    w.window.tick();
    REQUIRE((space.gizmo() && space.gizmo()->mode == session::GizmoMode::Rotate));
    const double pixel = space.gizmo()->pixel;
    const Arrangement before = w.doc().get(front).arrangement;

    // The outer ring, from its right a quarter of the way round clockwise, in steps of 15° with Ctrl.
    const auto onRing = [&](double degrees) {
        const double radians = degrees * std::numbers::pi / 180.0;
        return render::PicturePoint{middle.x + render::gizmoViewRingPixels * pixel * std::cos(radians),
                                    middle.y - render::gizmoViewRingPixels * pixel * std::sin(radians)};
    };
    REQUIRE(render::handleAt(*space.gizmo(), space.view(), onRing(0.0)) == render::GizmoHandle::AboutView);
    space.press(onView(space, onRing(0.0)), Qt::LeftButton, {});
    for (int step = 1; step <= 6; ++step) {
        space.moveTo(onView(space, onRing(-15.0 * step)), Qt::LeftButton, Qt::ControlModifier);
        w.window.tick();
    }
    space.release(Qt::LeftButton);
    w.window.tick();
    const Arrangement after = w.doc().get(front).arrangement;
    // The line of sight through the panel's anchor, from it to the eye.
    const Vec3 sight = normalized(space.camera().eye() - before.at);
    const Vec3 expected = sim::inSpace(sim::turnedAbout(before, sight, -90.0), {1.0, 0.0, 0.0});
    EXPECT((length(sim::inSpace(after, {1.0, 0.0, 0.0}) - expected) < 1e-6), "the panel turns a quarter about the line of sight");
    EXPECT((after.at.x == before.at.x && after.at.y == before.at.y && after.at.z == before.at.z),
           "about its anchor, which stays where it is");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((w.doc().get(front).arrangement == before), "the whole drag is one step to undo");

    // The ball between the rings: dragged to the right, the panel turns about the screen's up, freely.
    const render::PicturePoint ball{middle.x + 40.0 * pixel, middle.y - 40.0 * pixel};
    REQUIRE(render::handleAt(*space.gizmo(), space.view(), ball) == render::GizmoHandle::Free);
    space.press(onView(space, ball), Qt::LeftButton, {});
    for (int step = 1; step <= 5; ++step) {
        space.moveTo(onView(space, {ball.x + 12.0 * pixel * step, ball.y}), Qt::LeftButton, {});
        w.window.tick();
    }
    space.release(Qt::LeftButton);
    w.window.tick();
    const Arrangement rolled = w.doc().get(front).arrangement;
    EXPECT((std::abs(rolled.turn - before.turn) > 20.0), "dragged 60 pixels to the right, the panel turns about the vertical, freely");
    EXPECT((rolled.at.x == before.at.x && rolled.at.y == before.at.y && rolled.at.z == before.at.z), "about its anchor");
    w.window.shelf()->undo()->trigger();
    w.window.tick();

    // The scale gizmo's x handle, along the panel's own x, pulled out half as far again.
    w.window.shelf()->action(Tool::Scale)->trigger();
    w.window.tick();
    REQUIRE((space.gizmo() && space.gizmo()->mode == session::GizmoMode::Scale));
    const render::Gizmo scale = *space.gizmo();
    const render::PicturePoint tip = *render::pictureOf(space.view(), scale.centre + scale.ownX);
    const double dx = tip.x - middle.x;
    const double dy = tip.y - middle.y;
    const double length = std::hypot(dx, dy);
    const auto out = [&](double pixels) {
        return render::PicturePoint{middle.x + dx / length * pixels * pixel, middle.y + dy / length * pixels * pixel};
    };
    REQUIRE(render::handleAt(scale, space.view(), out(40.0)) == render::GizmoHandle::AlongX);
    const std::size_t layers = w.doc().operations(front).size();
    space.press(onView(space, out(40.0)), Qt::LeftButton, {});
    for (int step = 1; step <= 4; ++step) {
        space.moveTo(onView(space, out(40.0 + 5.0 * step)), Qt::LeftButton, {});
        w.window.tick();
    }
    space.release(Qt::LeftButton);
    w.window.tick();
    const std::vector<OpId> operations = w.doc().operations(front);
    REQUIRE(operations.size() == layers + 1);
    const Scale* added = nullptr;
    for (const OpId op : operations) {
        if (const Scale* s = std::get_if<Scale>(&w.doc().get(op))) {
            added = s;
        }
    }
    REQUIRE(added != nullptr);
    EXPECT((std::abs(*asNumber(added->x) - 1.5) < 0.03 && asNumber(added->y) == 1.0),
           "a Scale layer of about 150 % along the panel's own x");
    EXPECT((w.doc().get(front).arrangement.at.x == before.at.x), "scaling is shape: the panel's place stays");
}

TEST_CASE("in 3D the selected panel is carried by dragging it; draped cloth is pulled instead",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const auto [front, middle] = frontPanel(w);
    // A spot on the panel a little off its middle, away from the gizmo's square.
    const QPointF onPanel = onView(space, {middle.x - 30.0 * space.inPicture({1, 1}).x, middle.y + 30.0 * space.inPicture({1, 1}).x});
    click(space, onPanel);
    w.window.tick();
    REQUIRE(w.window.selection().panel == front);

    const Arrangement before = w.doc().get(front).arrangement;
    dragBy(w, onPanel, {40.0, 0.0});
    space.release(Qt::LeftButton);
    w.window.tick();
    EXPECT((w.doc().get(front).arrangement == before), "with Select, dragging the panel only selects it");
    w.window.shelf()->action(Tool::Move)->trigger();
    dragBy(w, onPanel, {40.0, 0.0});
    space.release(Qt::LeftButton);
    w.window.tick();
    EXPECT((w.doc().get(front).arrangement.at.x != before.at.x), "with Move, dragging the selected panel carries it");
    EXPECT((w.window.selection().panel == front), "and it stays selected");

    // Drape it, then drag the playing cloth: the cloth is held, the document stays.
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    REQUIRE(w.window.session().clothShown());
    const std::string pattern = toText(w.doc());
    // Off the middle again, so that the press is on the cloth and not on the gizmo.
    const render::PicturePoint nowMiddle = frontPanel(w).second;
    const double scale = space.inPicture({1, 1}).x;
    dragBy(w, onView(space, {nowMiddle.x - 30.0 * scale, nowMiddle.y + 30.0 * scale}), {0.0, -40.0});
    EXPECT((w.window.session().pulling()), "while the button is held the cloth is held");
    space.release(Qt::LeftButton);
    w.window.tick();
    EXPECT((!w.window.session().pulling()), "let go, it is not");
    EXPECT((toText(w.doc()) == pattern), "pulling the cloth changes nothing in the document");
}

TEST_CASE(
    "with the cloth paused a drag in 3D with Move carries the panel, and with Select does nothing; it is pulled while it plays, whatever the tool",
    "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const PanelId front = frontPanel(w).first;
    w.window.select(front);
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();
    const session::Session& session = w.window.session();
    REQUIRE((session.clothShown() && !session.simulating()));
    EXPECT((w.window.helpLine().contains("Paused") && w.window.helpLine().contains("Select (Q) selects")),
           "pausing says what a drag does now");

    // Real mouse events on the surface the picture is drawn on. Without Vulkan
    // (as in CI) there is no surface: the view is then told what it would pass on.
    auto* surface = space.findChild<QWidget*>("spacePicture");
    REQUIRE((surface != nullptr) == (space.drawing() == SpaceView::Drawing::Picture));
    bool held = false;                         // whether the cloth was held at some point of the last drag
    std::optional<render::PicturePoint> near;  // where the drag starts near: the front panel's middle unless set
    const auto drag = [&] {
        // Off the middle, so that the press is on the cloth and not on a gizmo.
        const render::PicturePoint middle = near ? *near : frontPanel(w).second;
        const double scale = space.inPicture({1, 1}).x;
        const QPointF from = onView(space, {middle.x - 30.0 * scale, middle.y + 30.0 * scale});
        held = false;
        if (surface) {
            send(surface, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, {});
        } else {
            space.press(from, Qt::LeftButton, {});
        }
        for (int step = 1; step <= 5; ++step) {
            const QPointF to = from + QPointF(8.0 * step, -4.0 * step);
            if (surface) {
                send(surface, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, {});
            } else {
                space.moveTo(to, Qt::LeftButton, {});
            }
            w.window.tick();
            held = held || session.pulling();
        }
        if (surface) {
            send(surface, QEvent::MouseButtonRelease, from + QPointF(40.0, -20.0), Qt::LeftButton, Qt::NoButton, {});
        } else {
            space.release(Qt::LeftButton);
        }
        w.window.tick();
    };
    const auto moved = [&](const sim::Placement& was) {
        double most = 0.0;
        for (std::size_t p = 0; p < was.size(); ++p) {
            for (std::size_t i = 0; i < was[p].size(); ++i) {
                most = std::max(most, length(session.cloth().state->positions[p][i] - was[p][i]));
            }
        }
        return most;
    };

    sim::Placement positions = session.cloth().state->positions;
    double time = session.cloth().state->time;
    // Move (W): the selected panel is carried, drape and all.
    w.window.shelf()->action(Tool::Move)->trigger();
    w.window.tick();
    const Arrangement before = w.doc().get(front).arrangement;
    drag();
    const Arrangement after = w.doc().get(front).arrangement;
    EXPECT((!held && !session.simulating() && session.cloth().state->time == time), "with Move the cloth stays paused too");
    EXPECT((after.at.x > before.at.x + 1.0 && after.at.y > before.at.y), "and the panel moved in space as it was dragged, right and up");
    EXPECT((moved(positions) > 1.0), "its drape went with it");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((w.doc().get(front).arrangement == before && moved(positions) < 1e-9), "one undo puts panel and drape back");

    // Select (Q): the paused cloth stands still.
    w.window.shelf()->action(Tool::Select)->trigger();
    w.window.tick();
    const std::string pattern = toText(w.doc());
    positions = session.cloth().state->positions;
    time = session.cloth().state->time;
    drag();
    EXPECT((!held && session.cloth().state->time == time && moved(positions) < 1e-9), "with Select the paused cloth is not pulled");
    EXPECT((!session.simulating() && toText(w.doc()) == pattern), "it stays paused, and the document as it was");

    // Playing: a drag pulls the cloth, whatever the tool.
    for (const Tool tool : {Tool::Select, Tool::Move}) {
        w.window.shelf()->action(tool)->trigger();
        w.window.shelf()->simulate()->setChecked(true);
        w.window.tick();
        EXPECT((w.window.helpLine().contains("pull")), "playing says that a drag pulls");
        drag();
        EXPECT((held && toText(w.doc()) == pattern), "while the cloth plays a drag pulls it");
        w.window.shelf()->simulate()->setChecked(false);
        w.window.tick();
    }

    // The back panel, behind the body, with the front one out of the way: reached only through a see-through body.
    // Pressed higher up, on the chest: lower down, the front's pulls above can have carried the back's hem
    // round the side, in front of the body, where nothing hides it.
    const PanelId back = w.panel("back");
    near = render::PicturePoint{frontPanel(w).second.x, frontPanel(w).second.y - 60.0 * space.inPicture({1, 1}).x};
    const Outliner& outliner = *w.window.outliner();
    REQUIRE(outliner.panelsShown().front() == front);
    const QTreeWidgetItem* row = outliner.topLevelItem(3)->child(0);
    const QPointF eye(outliner.columnViewportPosition(Outliner::eyeColumn) + outliner.columnWidth(Outliner::eyeColumn) / 2.0,
                      outliner.visualItemRect(row).center().y());
    send(outliner.viewport(), QEvent::MouseButtonPress, eye, Qt::LeftButton, Qt::LeftButton, {});
    send(outliner.viewport(), QEvent::MouseButtonRelease, eye, Qt::LeftButton, Qt::NoButton, {});
    REQUIRE(!session.panelShown(front));
    w.window.select(back);
    w.window.shelf()->action(Tool::Move)->trigger();
    w.window.tick();
    const Arrangement backBefore = w.doc().get(back).arrangement;
    drag();
    EXPECT((w.doc().get(back).arrangement == backBefore), "a solid body is in the way of a drag");
    w.window.showBodySeeThrough(true);
    w.window.select(back);
    w.window.tick();
    time = session.cloth().state->time;
    drag();
    EXPECT((w.doc().get(back).arrangement.at.x > backBefore.at.x + 1.0 && !held && session.cloth().state->time == time),
           "through a see-through body Move carries the paused panel behind it");
    w.window.shelf()->undo()->trigger();
    w.window.shelf()->action(Tool::Select)->trigger();
    w.window.tick();
    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    drag();
    EXPECT((held && session.cloth().state->time > time), "and playing, a drag pulls it");
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();

    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    w.window.shelf()->reset()->trigger();
    w.window.tick();
    EXPECT((!w.window.helpLine().contains("Playing")), "after Reset the help line no longer says that it plays");
}

TEST_CASE("H hides the selected panels in 3D, and H again shows them; there is no Pull tool",
          "[qt]") {
    Table w;
    w.window.activateWindow();
    QApplication::processEvents();
    REQUIRE(w.window.isActiveWindow());
    const PanelId plain = w.panel("plain");
    const session::Session& session = w.window.session();
    w.window.select(plain);
    w.table()->setFocus();
    REQUIRE(session.panelShown(plain));
    QTest::keyClick(w.table(), 'h');
    EXPECT((!session.panelShown(plain)), "H hides the selected panel in 3D");
    QTest::keyClick(w.table(), 'h');
    EXPECT((session.panelShown(plain)), "and H again shows it");
    for (int tool = 0; tool <= static_cast<int>(Tool::MeasureAlong); ++tool) {
        EXPECT((w.window.shelf()->action(static_cast<Tool>(tool))->shortcut() != QKeySequence(Qt::Key_H)), "no tool takes H");
    }
}

// #77
TEST_CASE("Shift+H deactivates the selected panels and the table draws them faded; Shift+H again activates them",
          "[qt]") {
    Table w;
    w.window.activateWindow();
    QApplication::processEvents();
    REQUIRE(w.window.isActiveWindow());
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    const session::Session& session = w.window.session();
    w.table()->fit();
    // How bright the table is just inside the plain panel's corner.
    const auto brightness = [&] {
        QApplication::processEvents();
        const QImage picture = w.table()->grab().toImage();
        const QPointF at = w.table()->toScreen(w.corner(plain, -1, -1)) + QPointF(8, -8);
        return qGray(picture.pixel((at * picture.devicePixelRatio()).toPoint()));
    };
    emit w.table()->gestured(session::SelectPanels{{plain, driven}, session::Pick::Replace});
    w.window.tick();
    emit w.table()->gestured(session::SelectPanels{{}, session::Pick::Replace});
    w.window.tick();
    const int bright = brightness();
    emit w.table()->gestured(session::SelectPanels{{plain, driven}, session::Pick::Replace});
    w.window.tick();
    w.table()->setFocus();
    QTest::keyClick(w.table(), Qt::Key_H, Qt::ShiftModifier);
    EXPECT((!session.panelActive(plain) && !session.panelActive(driven)), "Shift+H deactivates both selected panels");
    EXPECT((session.panelShown(plain)), "and does not hide them");
    emit w.table()->gestured(session::SelectPanels{{}, session::Pick::Replace});
    w.window.tick();
    EXPECT(brightness() < bright - 30, "the table draws a deactivated panel faded");
    emit w.table()->gestured(session::SelectPanels{{plain, driven}, session::Pick::Replace});
    w.window.tick();
    w.table()->setFocus();
    QTest::keyClick(w.table(), Qt::Key_H, Qt::ShiftModifier);
    EXPECT((session.panelActive(plain) && session.panelActive(driven)), "and Shift+H again activates them");
}

// #211
TEST_CASE("Shift+F freezes the selected panels, the row's snowflake one of them, and the table draws them frosted",
          "[qt]") {
    Table w;
    w.window.activateWindow();
    QApplication::processEvents();
    REQUIRE(w.window.isActiveWindow());
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    const session::Session& session = w.window.session();
    w.table()->fit();
    const auto select = [&](std::vector<PanelId> panels) {
        emit w.table()->gestured(session::SelectPanels{std::move(panels), session::Pick::Replace});
        w.window.tick();
    };
    const auto justInside = [&] {
        select({});
        QApplication::processEvents();
        const QImage picture = w.table()->grab().toImage();
        const QPointF at = w.table()->toScreen(w.corner(plain, -1, -1)) + QPointF(8, -8);
        return picture.pixel((at * picture.devicePixelRatio()).toPoint());
    };
    const QRgb cloth = justInside();
    select({plain, driven});
    w.table()->setFocus();
    QTest::keyClick(w.table(), Qt::Key_F, Qt::ShiftModifier);
    EXPECT((session.panelFrozen(plain) && session.panelFrozen(driven)), "Shift+F freezes both selected panels");
    EXPECT((justInside() != cloth), "the table draws them frosted");
    select({plain, driven});
    w.table()->setFocus();
    QTest::keyClick(w.table(), Qt::Key_F, Qt::ShiftModifier);
    EXPECT((!session.panelFrozen(plain) && !session.panelFrozen(driven) && justInside() == cloth), "and Shift+F again unfreezes them");

    Outliner& outliner = *w.window.outliner();
    const QTreeWidgetItem* row = nullptr;
    for (QTreeWidgetItemIterator it(&outliner); *it; ++it) {
        if ((*it)->text(0) == "plain") {
            row = *it;
        }
    }
    REQUIRE(row != nullptr);
    const QPointF flake(outliner.columnViewportPosition(Outliner::freezeColumn) + outliner.columnWidth(Outliner::freezeColumn) / 2.0,
                        outliner.visualItemRect(row).center().y());
    REQUIRE(outliner.viewport()->rect().contains(flake.toPoint()));
    const auto click = [&] {
        send(outliner.viewport(), QEvent::MouseButtonPress, flake, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseButtonRelease, flake, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    click();
    EXPECT((session.panelFrozen(plain) && !session.panelFrozen(driven)), "a click on a row's snowflake freezes that panel");
    EXPECT(row->toolTip(Outliner::freezeColumn).startsWith("Frozen."), "the snowflake says so");
    click();
    EXPECT(!session.panelFrozen(plain), "and another click unfreezes it");
}

TEST_CASE("the button of an Outliner's row under the pointer is lit, and no other",
          "[qt]") {
    const Table w;
    Outliner& outliner = *w.window.outliner();
    QTreeWidgetItem* row = nullptr;
    for (QTreeWidgetItemIterator it(&outliner); *it; ++it) {
        if ((*it)->text(0) == "plain") {
            row = *it;
        }
    }
    REQUIRE(row != nullptr);
    const auto middle = [&](int column) {
        return QPointF(outliner.columnViewportPosition(column) + outliner.columnWidth(column) / 2.0,
                       outliner.visualItemRect(row).center().y());
    };
    const auto lookOf = [&](int column) {
        return outliner.viewport()
            ->grab(QRect(outliner.columnViewportPosition(column), outliner.visualItemRect(row).top(), outliner.columnWidth(column),
                         outliner.visualItemRect(row).height()))
            .toImage();
    };
    const std::array buttons{Outliner::eyeColumn, Outliner::activeColumn, Outliner::freezeColumn};
    send(outliner.viewport(), QEvent::MouseMove, middle(0), Qt::NoButton, Qt::NoButton, {});
    std::vector<QImage> plain;
    for (const int column : buttons) {
        plain.push_back(lookOf(column));
    }
    for (const int over : buttons) {
        send(outliner.viewport(), QEvent::MouseMove, middle(over), Qt::NoButton, Qt::NoButton, {});
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            EXPECT((lookOf(buttons[i]) == plain[i]) == (buttons[i] != over),
                   "the one under the pointer looks different, the others do not");
        }
    }
    send(outliner.viewport(), QEvent::MouseMove, middle(0), Qt::NoButton, Qt::NoButton, {});
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        EXPECT(lookOf(buttons[i]) == plain[i], "and none does once the pointer is off them");
    }
}

// #207
TEST_CASE("a length label on the table keeps clear of the panels' names: the right front of the T-shirt and trousers, selected and fitted",
          "[qt]") {
    Window w;
    w.window.openSample(7);
    w.window.tick();
    const PanelId front = w.panel("right front");
    w.window.select(front);
    w.window.tick();
    TableView& table = *w.window.table();
    table.fit();
    table.grab();  // painted: the labels and names are where they are seen
    REQUIRE((!table.lengthLabels().empty() && !table.nameBoxes().empty()));
    for (const auto& [label, edge] : table.lengthLabels()) {
        for (const auto& [name, panel] : table.nameBoxes()) {
            EXPECT((!label.intersects(name)), "a length label is not drawn over " + w.doc().get(panel).name);
        }
    }
}

TEST_CASE(
    "a press on the cloth in 3D gives the spot a blue dot there and on the table, paused or playing, without a pull; it stays until another spot is pressed",
    "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    TableView& table = *w.window.table();
    const session::Session& session = w.window.session();
    const auto [front, middle] = frontPanel(w);
    table.fit();
    const double scale = space.inPicture({1, 1}).x;

    // Where the table has the spot of the cloth under a place of the 3D view, and whether the dot is painted there.
    const auto onTable = [&](QPointF at) {
        const std::optional<render::ClothHit> hit = render::clothAt(*space.scene(), space.view(), space.inPicture(at));
        REQUIRE((hit && hit->panel == front));
        const std::optional<Vec2> flat = render::flatOf(session.shownMesh(), *hit);
        REQUIRE(flat.has_value());
        const Panel& panel = w.doc().get(front);
        return table.toScreen(turned(*flat, panel.angle) + panel.at);
    };
    const auto dotted = [&](QPointF at) {
        const QImage picture = table.grab().toImage();
        const double ratio = picture.devicePixelRatio();
        const auto blue = [&](double x) {
            return picture.pixelColor(static_cast<int>(std::lround(x * ratio)), static_cast<int>(std::lround(at.y() * ratio))) ==
                   theme::clothSpot;
        };
        return blue(at.x()) && blue(at.x() - 5.0) && blue(at.x() + 5.0);  // plain blue, with no pale rim, 5 pixels round
    };
    const auto dotsIn3D = [&] {
        return std::ranges::count_if(space.scene()->markers,
                                     [](const render::Marker& m) { return m.colour.blue > 0.9F && m.colour.red < 0.2F; });
    };

    // Paused, with nothing played yet: a click (no drag) with Select.
    const QPointF first = onView(space, {middle.x - 30.0 * scale, middle.y + 30.0 * scale});
    const QPointF firstOnTable = onTable(first);
    EXPECT((!dotted(firstOnTable) && dotsIn3D() == 0), "nothing pressed, no dot");
    click(space, first);
    w.window.tick();
    EXPECT((dotted(firstOnTable) && dotsIn3D() == 1), "a click on the cloth puts a dot on it in 3D and on the table, without a pull");

    // Playing: the dot stays with the spot of the cloth.
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();
    EXPECT((dotted(firstOnTable) && dotsIn3D() == 1), "the cloth moved, and the dot is still on the same spot");

    // Another spot pressed takes the dot.
    const QPointF second = onView(space, {middle.x + 30.0 * scale, middle.y - 30.0 * scale});
    const QPointF secondOnTable = onTable(second);
    click(space, second);
    w.window.tick();
    EXPECT((dotted(secondOnTable) && !dotted(firstOnTable) && dotsIn3D() == 1), "another spot pressed takes the dot");
}

TEST_CASE("the 3D gizmo follows cloth that has fallen; moving and turning work about where it stands",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const session::Session& session = w.window.session();
    const PanelId front = frontPanel(w).first;
    w.window.select(front);
    w.window.shelf()->action(Tool::Move)->trigger();
    w.window.showBody(false);  // so that the cloth falls
    w.window.tick();
    REQUIRE(space.gizmo().has_value());
    const Vec3 first = space.gizmo()->centre;

    // How far the nearest particle of the panel is from a point.
    const auto fromCloth = [&](Vec3 at) {
        double least = 1e9;
        for (std::size_t p = 0; p < session.shownMesh().panels.size(); ++p) {
            if (session.shownMesh().panels[p].panel == front) {
                for (const Vec3& particle : session.shownPositions()[p]) {
                    least = std::min(least, length(particle - at));
                }
            }
        }
        return least;
    };
    const auto onGizmo = [&](Vec3 point) { return *render::pictureOf(space.view(), point); };

    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 90; ++i) {
        w.window.tick();  // past the seams being drawn shut, and falling
    }

    // Playing: a handle that is held does not run away with the falling cloth.
    const Vec3 falling = space.gizmo()->centre;
    EXPECT((falling.y < first.y - 5.0 && fromCloth(falling) < 1e-9), "while the cloth falls the gizmo falls with it");
    const QPointF middle = onView(space, onGizmo(falling));
    space.press(middle, Qt::LeftButton, {});
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    EXPECT((length(space.gizmo()->centre - falling) < 1e-9), "held, it stays where it was taken hold of");
    space.release(Qt::LeftButton);
    w.window.tick();
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();

    const Vec3 fallen = space.gizmo()->centre;
    EXPECT((fromCloth(fallen) < 1e-9), "paused, the gizmo is on the panel's cloth");
    w.window.shelf()->action(Tool::Rotate)->trigger();
    w.window.tick();
    EXPECT((length(space.gizmo()->centre - fallen) < 1e-9), "and so after a change of tool");

    // The x arrow carries panel, drape and gizmo.
    w.window.shelf()->action(Tool::Move)->trigger();
    w.window.tick();
    const render::PicturePoint at = onGizmo(fallen);
    const render::PicturePoint tip = onGizmo(fallen + Vec3{1.0, 0.0, 0.0});
    const double dx = tip.x - at.x;
    const double dy = tip.y - at.y;
    const double apart = std::hypot(dx, dy);
    const double pixel = space.gizmo()->pixel;
    const auto out = [&](double pixels) { return onView(space, {at.x + dx / apart * pixels * pixel, at.y + dy / apart * pixels * pixel}); };
    const Arrangement before = w.doc().get(front).arrangement;
    space.press(out(40.0), Qt::LeftButton, {});
    for (int step = 1; step <= 5; ++step) {
        space.moveTo(out(40.0 + 20.0 * step), Qt::LeftButton, {});
        w.window.tick();
    }
    const double moved = w.doc().get(front).arrangement.at.x - before.at.x;
    EXPECT((moved > 1.0 && length(space.gizmo()->centre - (fallen + Vec3{moved, 0.0, 0.0})) < 1e-6), "the gizmo goes with the hand");
    space.release(Qt::LeftButton);
    w.window.tick();
    const Vec3 carried = space.gizmo()->centre;
    EXPECT((length(carried - (fallen + Vec3{moved, 0.0, 0.0})) < 1e-6 && fromCloth(carried) < 1e-6),
           "and is still on the cloth when let go");

    // A turn is about the gizmo: the cloth under it stays where it is.
    w.window.shelf()->action(Tool::Rotate)->trigger();
    w.window.tick();
    const render::PicturePoint centre = onGizmo(carried);
    const auto onRing = [&](double degrees) {
        const double radians = degrees * std::numbers::pi / 180.0;
        return onView(space, {centre.x + render::gizmoViewRingPixels * pixel * std::cos(radians),
                              centre.y - render::gizmoViewRingPixels * pixel * std::sin(radians)});
    };
    const sim::Placement drape = session.cloth().state->positions;
    space.press(onRing(0.0), Qt::LeftButton, {});
    for (int step = 1; step <= 6; ++step) {
        space.moveTo(onRing(-15.0 * step), Qt::LeftButton, Qt::ControlModifier);
        w.window.tick();
    }
    space.release(Qt::LeftButton);
    w.window.tick();
    double turned = 0.0;
    for (std::size_t p = 0; p < drape.size(); ++p) {
        for (std::size_t i = 0; i < drape[p].size(); ++i) {
            turned = std::max(turned, length(session.cloth().state->positions[p][i] - drape[p][i]));
        }
    }
    EXPECT((turned > 5.0), "the panel's drape turned");
    EXPECT((fromCloth(carried) < 1e-6 && length(space.gizmo()->centre - carried) < 1e-6),
           "about the gizmo, which stays on its spot of the cloth");
}

namespace {

// A skirt cut at an angle along a line: three layers, the cut using the line.
struct Hem {
    Document doc;
    PanelId skirt;
    OpId rect, line, cut;
    Hem() {
        skirt = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> r = doc.add(skirt, Rect{.width = 70_cm, .height = 60_cm});
        const OpRef<Line> l = doc.add(skirt, Line{.from = r.bottomLeft(), .angle = 25_deg});
        const OpRef<Cut> c = doc.add(skirt, Cut{.along = l.line(), .keep = Cut::Side::Left});
        rect = r.id, line = l.id, cut = c.id;
    }
};

std::size_t indexOf(const Document& doc,
                    PanelId panel,
                    OpId op) {
    const std::vector<OpId> made = doc.operations(panel);
    return static_cast<std::size_t>(std::ranges::find(made, op) - made.begin());
}

}  // namespace

TEST_CASE("layers are dragged to a new place, are removed, show their problem, and undo brings them back",
          "[qt]") {
    Window w;
    const Hem hem;
    w.window.open(hem.doc, "hem");
    w.window.select(hem.skirt);
    AttributeEditor& editor = *w.window.attributes();
    EXPECT((editor.problemShown(hem.cut).isEmpty()), "a working cut shows no problem");

    emit editor.layerMoved(hem.line, 2);
    EXPECT((indexOf(w.doc(), hem.skirt, hem.line) == 2), "dropped above the cut, the line is applied after it");
    EXPECT((!editor.problemShown(hem.cut).isEmpty()), "the cut, before its line now, says what is wrong");
    w.window.shelf()->undo()->trigger();
    EXPECT((indexOf(w.doc(), hem.skirt, hem.line) == 1 && editor.problemShown(hem.cut).isEmpty()), "undo puts it back");

    emit editor.layerMoved(hem.line, 0);
    EXPECT((indexOf(w.doc(), hem.skirt, hem.line) == 1), "nothing goes below the base shape");
    emit editor.layerMoved(hem.rect, 2);
    EXPECT((indexOf(w.doc(), hem.skirt, hem.rect) == 0), "and the base shape does not move");

    emit editor.layerRemoved(hem.line);
    EXPECT((!w.doc().contains(hem.line)), "the bin removes the layer");
    EXPECT((!editor.problemShown(hem.cut).isEmpty()), "the cut without its line shows its problem");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().contains(hem.line)), "undo brings the layer back");
}

TEST_CASE("a layer dragged by its name leaves a gap where it will land, and moves when let go",
          "[qt]") {
    Window w;
    const Hem hem;
    w.window.open(hem.doc, "hem");
    w.window.select(hem.skirt);
    QApplication::processEvents();
    AttributeEditor& editor = *w.window.attributes();
    const auto row = [&](OpId layer) { return editor.findChild<QWidget*>(QString("layer%1").arg(layer.value)); };
    const auto centre = [&](QWidget* r) { return r->mapToGlobal(QPoint(r->width() / 2, r->height() / 2)); };
    REQUIRE((row(hem.line) && row(hem.cut)));
    auto* name = row(hem.line)->findChild<QPushButton*>("layerName");
    REQUIRE(name != nullptr);
    const auto at = [&](QPoint global) { return QPointF(name->mapFromGlobal(global)); };
    const QPoint start = centre(name);
    const QPoint above = centre(row(hem.cut)) + QPoint(0, -row(hem.cut)->height());

    send(name, QEvent::MouseButtonPress, at(start), Qt::LeftButton, Qt::LeftButton, {});
    send(name, QEvent::MouseMove, at(start + QPoint(0, -20)), Qt::NoButton, Qt::LeftButton, {});
    send(name, QEvent::MouseMove, at(above), Qt::NoButton, Qt::LeftButton, {});
    EXPECT((row(hem.line)->graphicsEffect() != nullptr), "while dragging, its row stays behind as a dim gap");
    for (const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(300); std::chrono::steady_clock::now() < until;) {
        QApplication::processEvents();  // the rows slide
    }
    EXPECT((row(hem.line)->y() < row(hem.cut)->y()), "and the gap has moved above the cut already");

    EXPECT((indexOf(w.doc(), hem.skirt, hem.line) == 1), "but nothing is changed yet");
    send(name, QEvent::MouseButtonRelease, at(above), Qt::LeftButton, Qt::NoButton, {});
    QApplication::processEvents();
    EXPECT((indexOf(w.doc(), hem.skirt, hem.line) == 2), "letting go applies it");
    EXPECT((editor.layersShown().front() == hem.line), "and the line is the top layer");
}

TEST_CASE("a step is looked back at; the table changes nothing meanwhile, and Escape shows all steps",
          "[qt]") {
    Window w;
    const Hem hem;
    w.window.open(hem.doc, "hem");
    w.window.select(hem.skirt);
    AttributeEditor& editor = *w.window.attributes();

    editor.viewStep(hem.line);
    EXPECT((w.window.viewedStep() == hem.line), "Alt+click looks back to that step");
    const std::uint64_t version = w.window.session().editor().version();
    w.window.table()->gestured(session::MovePanel{hem.skirt, {10.0, 0.0}, session::DragPhase::Begin});
    EXPECT((w.window.session().editor().version() == version), "while looking back, the table moves nothing");

    editor.viewStep(hem.line);
    EXPECT((!w.window.viewedStep().has_value()), "a second click shows all steps again");
    editor.viewStep(hem.line);
    auto* leave = w.window.findChild<QShortcut*>();
    REQUIRE(leave != nullptr);
    EXPECT((leave->isEnabled()), "while looking back, Escape is taken");
    emit leave->activated();
    EXPECT((!w.window.viewedStep().has_value()), "and shows all steps");
    EXPECT((!leave->isEnabled()), "then Escape is left to the others");
    editor.viewStep(hem.cut);
    EXPECT((!w.window.viewedStep().has_value()), "the last step is the panel as it is");
}

TEST_CASE("an open layer offers its choices: the side a cut keeps, a mirror applied last, an instance mirrored and its source",
          "[qt]") {
    Window w;
    Hem hem;
    const PanelId other = hem.doc.add(Panel{.name = "other"});
    hem.doc.add(other, Rect{.width = 20_cm, .height = 20_cm});
    const PanelId copy = hem.doc.add(Panel{.name = "copy"});
    const OpId follows = hem.doc.add(copy, Instance{.source = hem.skirt}).id;
    w.window.open(hem.doc, "hem");
    AttributeEditor& editor = *w.window.attributes();

    w.window.select(hem.skirt);
    editor.openLayer(hem.cut);
    auto* keep = editor.findChild<QComboBox*>("keep");
    REQUIRE(keep != nullptr);
    emit keep->activated(1);
    EXPECT((std::get<Cut>(w.doc().get(hem.cut)).keep == Cut::Side::Right), "the cut now keeps the right side");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::get<Cut>(w.doc().get(hem.cut)).keep == Cut::Side::Left), "and undo keeps the left again");
    EXPECT((editor.findChild<QComboBox*>("keep")->currentIndex() == 0), "and the list shows it");

    w.window.select(copy);
    editor.openLayer(follows);
    auto* mirrored = editor.findChild<QCheckBox*>("mirrored");
    REQUIRE(mirrored != nullptr);
    mirrored->click();
    EXPECT((std::get<Instance>(w.doc().get(follows)).mirrored), "the instance follows its source mirrored");
    auto* exact = editor.findChild<QCheckBox*>("exactCopy");
    REQUIRE(exact != nullptr);
    EXPECT((!exact->isChecked()), "a new instance is no exact copy: it can be drafted further");
    exact->click();
    EXPECT((std::get<Instance>(w.doc().get(follows)).exact && std::get<Instance>(w.doc().get(follows)).mirrored),
           "ticked, it is an exact copy, and still mirrored");
    w.window.shelf()->undo()->trigger();
    EXPECT((!std::get<Instance>(w.doc().get(follows)).exact), "and undo takes it back");
    auto* source = editor.findChild<QComboBox*>("panelReference");
    REQUIRE(source != nullptr);
    const int otherRow = source->findText("other");
    REQUIRE(otherRow >= 0);
    EXPECT((source->findText("copy") < 0), "a panel is not offered as its own source");
    emit source->activated(otherRow);
    EXPECT((std::get<Instance>(w.doc().get(follows)).source == other), "the instance now follows the other panel");
}

TEST_CASE("a mirror can be applied in its place instead of last",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const OpId mirror = first<Mirror>(w.doc(), front);
    w.window.attributes()->openLayer(mirror);
    auto* last = w.window.attributes()->findChild<QCheckBox*>("appliedLast");
    REQUIRE(last != nullptr);
    REQUIRE(last->isChecked());
    last->click();
    EXPECT((!std::get<Mirror>(w.doc().get(mirror)).appliedLast), "unticked, the mirror runs in its place");
}

TEST_CASE("a panel's seams are listed and turned round in the Attribute Editor, deleted in the Outliner, and undone",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const AttributeEditor& editor = *w.window.attributes();
    const std::vector<SeamId> seams = editor.seamsShown();
    REQUIRE(!seams.empty());
    for (const SeamId id : seams) {
        EXPECT((w.doc().get(id).sews(front)), "only seams that touch the panel");
    }

    const SeamId seam = seams.front();
    const Seam was = w.doc().get(seam);
    auto* card = editor.findChild<QWidget*>(QString("seam%1").arg(seam.value));
    REQUIRE(card != nullptr);
    auto* twist = card->findChild<QToolButton*>("reversed");
    REQUIRE(twist != nullptr);
    twist->click();
    const Seam twisted = w.doc().get(seam);
    EXPECT((twisted.a == was.a && twisted.b.size() == was.b.size() && twisted.b.front() == was.b.back().turned()),
           "the twist button turns its second side round");

    const std::vector<SeamId> listed = w.window.outliner()->seamsShown();
    EXPECT((std::ranges::find(listed, seam) != listed.end()), "the Outliner lists the seam");
    emit w.window.outliner()->seamDeleteRequested(seam);
    EXPECT((!w.doc().contains(seam)), "Delete in the Outliner takes the seam away");
    EXPECT((editor.seamsShown().size() == seams.size() - 1), "and the Attribute Editor no longer lists it");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().contains(seam) && w.doc().get(seam) == twisted), "undo brings it back as it was");
}

TEST_CASE("a seam's row in the Outliner lights the seam on the table and in 3D; selecting a panel lets it go",
          "[qt]") {
    Window w;
    Outliner& outliner = *w.window.outliner();
    const std::vector<SeamId> listed = outliner.seamsShown();
    REQUIRE(listed.size() >= 2);
    w.window.select(w.panel("front"));
    // A click with the mouse on the row of the nth seam.
    const auto clickSeam = [&](int n) {
        QTreeWidgetItem* seams = outliner.topLevelItem(4);
        seams->setExpanded(true);
        const QTreeWidgetItem* row = seams->child(n);
        REQUIRE(row != nullptr);
        outliner.scrollToItem(row);
        const QPointF at = outliner.visualItemRect(row).center();
        send(outliner.viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    const auto amberLines = [&] {
        int count = 0;
        for (const render::Lines& lines : w.window.space()->scene()->lines) {
            count += lines.lift > 0.0F && lines.colour.red == 1.0F && lines.colour.blue < 0.5F;
        }
        return count;
    };

    EXPECT((amberLines() == 0 && w.window.table()->litSeamEdges().empty()), "no seam is lit before one is chosen");
    clickSeam(1);
    EXPECT((w.window.selection().seams == std::vector<SeamId>{listed[1]} && !w.window.selection().panel),
           "the seam is selected instead of the panel");
    EXPECT(w.window.table()->litSeamEdges().size() == 2, "its two edges are lit on the table");
    QApplication::processEvents();  // a card just made is shown once the events waiting are handled
    const auto* card = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(listed[1].value));
    EXPECT((card && card->isVisible()), "and the Attribute Editor shows its card");
    EXPECT(amberLines() == 2, "and it is amber in 3D: its edges, and the lines between them");
    EXPECT((outliner.currentItem() && outliner.currentItem()->parent() == outliner.topLevelItem(4) &&
            outliner.topLevelItem(4)->indexOfChild(outliner.currentItem()) == 1),
           "its row stays chosen");

    outliner.choose(w.panel("front"));
    w.window.tick();
    EXPECT((w.window.selection().seams.empty() && w.window.selection().panel == w.panel("front")), "a panel's row lets the seam go");
    EXPECT((amberLines() == 0 && w.window.table()->litSeamEdges().empty()), "and nothing of it stays lit");

    clickSeam(0);
    EXPECT(w.window.selection().seams == std::vector<SeamId>{listed[0]}, "another seam");
    const QPointF empty(w.window.table()->width() - 3.0, w.window.table()->height() - 3.0);
    click(w.window.table(), empty);
    EXPECT(w.window.selection().seams.empty(), "a click on the empty table lets it go");
    clickSeam(0);
    w.window.select(std::nullopt);
    EXPECT(w.window.selection().seams.empty(), "as a click on nothing in 3D does");

    clickSeam(0);
    QKeyEvent erase(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QApplication::sendEvent(&outliner, &erase);
    w.window.tick();
    EXPECT((!w.doc().contains(listed[0]) && w.window.selection().seams.empty()),
           "Delete on its row takes it away, and the selection with it");
    w.window.shelf()->undo()->trigger();
    EXPECT(w.doc().contains(listed[0]), "undo brings it back");
}

TEST_CASE("a panel's eye hides it in 3D and its other button takes it out of the simulation, leaving the selection alone",
          "[qt]") {
    Window w;
    Outliner& outliner = *w.window.outliner();
    const PanelId front = w.panel("front");
    const PanelId back = w.panel("back");
    w.window.select(back);
    // A click with the mouse on a button of a row: the body's (-1) or the nth panel's.
    const auto press = [&](int n, int column, QEvent::Type type = QEvent::MouseButtonPress) {
        const QTreeWidgetItem* row = n < 0 ? outliner.topLevelItem(1) : outliner.topLevelItem(3)->child(n);
        REQUIRE(row != nullptr);
        const QPointF at(outliner.columnViewportPosition(column) + outliner.columnWidth(column) / 2.0,
                         outliner.visualItemRect(row).center().y());
        REQUIRE(outliner.viewport()->rect().contains(at.toPoint()));
        send(outliner.viewport(), type, at, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseMove, at + QPointF(0, 30), Qt::NoButton, Qt::LeftButton, {});  // a hand that slips
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    const auto surfacesOf = [&](PanelId panel) {
        std::vector<render::Surface> found;
        for (const render::Surface& surface : w.window.space()->scene()->surfaces) {
            if (surface.panel == panel) {
                found.push_back(surface);
            }
        }
        return found;
    };
    REQUIRE(outliner.panelsShown().front() == front);

    press(0, Outliner::eyeColumn);
    EXPECT((!w.window.session().panelShown(front) && surfacesOf(front).empty() && !surfacesOf(back).empty()),
           "the eye hides that panel in 3D");
    EXPECT(w.window.selection().panel == back, "and the selection is as it was");
    EXPECT(w.window.session().panelActive(front), "it is still simulated");
    press(0, Outliner::eyeColumn, QEvent::MouseButtonDblClick);
    EXPECT((w.window.session().panelShown(front) && surfacesOf(front).size() == 1), "a second quick click shows it again");
    EXPECT(w.window.selection().panel == back, "still the same selection");

    press(0, Outliner::activeColumn);
    EXPECT((!w.window.session().panelActive(front) && w.window.session().panelShown(front)), "the other button deactivates it");
    REQUIRE(surfacesOf(front).size() == 1);
    EXPECT(surfacesOf(front)[0].colour.alpha < 1.0F, "it is seen through");
    EXPECT(w.window.selection().panel == back, "and the selection is as it was");
    const float stoodAt = surfacesOf(front)[0].points[0].y;
    const float fellFrom = surfacesOf(back)[0].points[0].y;
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 30; ++i) {
        w.window.tick();
    }
    EXPECT(surfacesOf(front)[0].points[0].y == stoodAt, "simulating, it stands where it was");
    EXPECT(surfacesOf(back)[0].points[0].y != fellFrom, "while the other moves");

    w.window.select(front);
    w.window.tick();
    EXPECT((outliner.topLevelItem(3)->child(0)->toolTip(Outliner::activeColumn).startsWith("Deactivated")),
           "its row still says so after the rows are made again");
    press(0, Outliner::activeColumn);
    EXPECT((w.window.session().panelActive(front) && surfacesOf(front)[0].colour.alpha == 1.0F), "active again");

    press(-1, Outliner::eyeColumn);
    EXPECT(!w.window.session().bodyPresent(), "the body's eye works as before");
    EXPECT(w.window.selection().panel == front, "and leaves the selection too");
}

TEST_CASE(
    "every selected panel is lit in the Outliner and amber in 3D; Ctrl- or Shift-click picks more of them there, and the eye or the activation of one "
    "does the same to them all (#334)",
    "[qt]") {
    Table w;
    Document row;
    for (int i = 0; i < 4; ++i) {
        const PanelId panel = row.add(Panel{.name = std::string(1, static_cast<char>('a' + i)), .at = {40.0 * i, 0.0}});
        row.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
    w.window.open(std::move(row), "row");
    w.window.tick();
    TableView* table = w.table();
    Outliner& outliner = *w.window.outliner();
    SpaceView& space = *w.window.space();
    const session::Session& worked = w.window.session();
    const PanelId a = w.panel("a");
    const PanelId b = w.panel("b");
    const PanelId c = w.panel("c");
    const PanelId d = w.panel("d");
    REQUIRE(outliner.panelsShown() == std::vector<PanelId>{a, b, c, d});
    const auto sorted = [](std::vector<PanelId> panels) {
        std::ranges::sort(panels, {}, &PanelId::value);
        return panels;
    };
    const auto selected = [&] { return sorted(w.window.selection().panels()); };
    // A press and release with the mouse on the nth panel's row: on its name, or on one of its buttons.
    const auto press = [&](int n, Qt::KeyboardModifiers keys, int column = 0) {
        const QTreeWidgetItem* item = outliner.topLevelItem(3)->child(n);
        REQUIRE(item != nullptr);
        const QPointF at(column == 0 ? outliner.visualItemRect(item).center().x()
                                     : outliner.columnViewportPosition(column) + outliner.columnWidth(column) / 2.0,
                         outliner.visualItemRect(item).center().y());
        REQUIRE(outliner.viewport()->rect().contains(at.toPoint()));
        send(outliner.viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, keys);
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, keys);
        w.window.tick();
    };
    const auto colourOf = [&](PanelId panel) {
        for (const render::Surface& surface : space.scene()->surfaces) {
            if (surface.panel == panel) {
                return std::array{surface.colour.red, surface.colour.green, surface.colour.blue};
            }
        }
        FAIL("the panel is not drawn in 3D");
    };

    // Selected on the table: shown by the other two.
    click(table, table->toScreen(w.middle(a)));
    click(table, table->toScreen(w.middle(b)), Qt::ControlModifier);
    w.window.tick();
    EXPECT((outliner.panelsLit() == std::vector<PanelId>{a, b}), "two panels selected on the table are two lit rows in the Outliner");
    EXPECT((colourOf(a) == colourOf(b) && colourOf(a) != colourOf(c)), "and both are amber in 3D");

    // Picked in the Outliner.
    press(2, Qt::ControlModifier);
    EXPECT((selected() == std::vector<PanelId>{a, b, c} && w.window.selection().panel == c),
           "Ctrl-click on a row adds its panel; it is the one shown");
    EXPECT((outliner.panelsLit() == std::vector<PanelId>{a, b, c} && colourOf(c) == colourOf(a)), "three lit rows, three amber panels");
    press(0, Qt::ControlModifier);
    EXPECT((selected() == std::vector<PanelId>{b, c} && outliner.panelsLit() == std::vector<PanelId>{b, c}),
           "Ctrl-click on a lit row takes its panel out");
    press(0, {});
    EXPECT((selected() == std::vector<PanelId>{a} && outliner.panelsLit() == std::vector<PanelId>{a}),
           "a plain click selects only that panel");
    press(2, Qt::ShiftModifier);
    EXPECT((selected() == std::vector<PanelId>{a, b, c} && w.window.selection().panel == c),
           "Shift-click adds every row from the current one to the clicked one");
    EXPECT((outliner.panelsLit() == std::vector<PanelId>{a, b, c}), "and they are lit");

    // One click for all of them.
    press(1, {}, Outliner::eyeColumn);
    EXPECT((!worked.panelShown(a) && !worked.panelShown(b) && !worked.panelShown(c) && worked.panelShown(d)),
           "the eye of one selected panel hides them all, and no other");
    EXPECT((selected() == std::vector<PanelId>{a, b, c}), "and the selection is as it was");
    press(3, {}, Outliner::eyeColumn);
    EXPECT((!worked.panelShown(d) && selected() == std::vector<PanelId>{a, b, c}), "the eye of a panel that is not selected hides only it");
    press(3, {}, Outliner::eyeColumn);
    press(0, {}, Outliner::eyeColumn);
    EXPECT((worked.panelShown(a) && worked.panelShown(b) && worked.panelShown(c)), "the eye of one shows them all again");
    press(2, {}, Outliner::activeColumn);
    EXPECT((!worked.panelActive(a) && !worked.panelActive(b) && !worked.panelActive(c) && worked.panelActive(d)),
           "the activation of one deactivates them all");
    press(2, {}, Outliner::activeColumn);
    EXPECT((worked.panelActive(a) && worked.panelActive(b) && worked.panelActive(c)), "and activates them all again");
    press(2, {});
    EXPECT((selected() == std::vector<PanelId>{c} && outliner.panelsLit() == std::vector<PanelId>{c}),
           "a plain click on the current row of several selects only it");

    // Picked in the 3D view.
    const auto in3d = [&](PanelId panel, Qt::KeyboardModifiers keys) {
        const std::optional<render::PicturePoint> middle = render::pictureOf(space.view(), w.doc().get(panel).arrangement.at);
        REQUIRE(middle.has_value());
        REQUIRE(render::panelAt(*space.scene(), space.view(), *middle) == panel);
        space.press(onView(space, *middle), Qt::LeftButton, keys);
        space.release(Qt::LeftButton);
        w.window.tick();
    };
    in3d(a, Qt::ControlModifier);
    EXPECT((selected() == std::vector<PanelId>{a, c} && w.window.selection().panel == a),
           "Ctrl-click on a panel in 3D adds it; it is the one shown");
    EXPECT((outliner.panelsLit() == std::vector<PanelId>{a, c} && colourOf(a) == colourOf(c) && colourOf(a) != colourOf(b)),
           "lit in the Outliner and amber in 3D");
    in3d(d, Qt::ShiftModifier);
    EXPECT((selected() == std::vector<PanelId>{a, c, d}), "Shift-click adds one, as Ctrl-click does");
    in3d(a, Qt::ControlModifier);
    EXPECT((selected() == std::vector<PanelId>{c, d}), "Ctrl-click on a selected panel takes it out");
    space.press({2, 2}, Qt::LeftButton, Qt::ControlModifier);
    space.release(Qt::LeftButton);
    EXPECT((selected() == std::vector<PanelId>{c, d}), "Ctrl-click on nothing leaves the selection as it was");
    in3d(d, {});
    EXPECT((selected() == std::vector<PanelId>{d}), "a plain click selects only that panel");
}

TEST_CASE("View > See-through body and the button on the body's row draw the body see-through, and back",
          "[qt]") {
    Window w;
    Outliner& outliner = *w.window.outliner();
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.tick();
    auto* action = w.window.findChild<QAction*>("seeThroughBody");
    REQUIRE(action != nullptr);
    EXPECT((action->text() == "See-through body" && action->isCheckable() && !action->isChecked()), "in the View menu, off at first");
    // The body's surface as the view has it: the one that is no panel's.
    const auto body = [&] {
        for (const render::Surface& surface : w.window.space()->scene()->surfaces) {
            if (!surface.panel) {
                return surface;
            }
        }
        FAIL("no body in the scene");
    };
    int drawn = 0;
    QObject::connect(w.window.space(), &SpaceView::drawn, [&] { ++drawn; });
    EXPECT((body().colour.alpha == 1.0F), "solid");

    // A click with the mouse on the row's button.
    const auto press = [&] {
        const QTreeWidgetItem* row = outliner.topLevelItem(1);
        const QPointF at(outliner.columnViewportPosition(Outliner::seeThroughColumn) +
                             outliner.columnWidth(Outliner::seeThroughColumn) / 2.0,
                         outliner.visualItemRect(row).center().y());
        REQUIRE(outliner.viewport()->rect().contains(at.toPoint()));
        send(outliner.viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseMove, at + QPointF(0, 30), Qt::NoButton, Qt::LeftButton, {});  // a hand that slips
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    press();
    EXPECT((w.window.session().bodySeeThrough() && action->isChecked()), "the button and the menu are one thing");
    EXPECT((body().colour.alpha < 1.0F && body().nearestOnly), "the body is see-through in 3D");
    EXPECT((outliner.bodySeeThroughHint().startsWith("See-through")), "and its row says so");
    EXPECT((w.window.selection().panel == front), "the selection is as it was");
    EXPECT((w.window.session().bodyPresent()), "the body is still shown, and in the simulation");
    if (w.window.space()->drawing() != SpaceView::Drawing::Nothing) {
        EXPECT(drawn > 0, "and the 3D view is drawn again");
    }

    drawn = 0;
    action->trigger();
    EXPECT((!w.window.session().bodySeeThrough() && body().colour.alpha == 1.0F), "the menu makes it solid again");
    EXPECT((outliner.bodySeeThroughHint().startsWith("Solid")), "and the row says that");
    if (w.window.space()->drawing() != SpaceView::Drawing::Nothing) {
        EXPECT(drawn > 0, "drawn again");
    }

    action->trigger();
    w.window.open(Document{}, "new");
    w.window.tick();
    EXPECT((!w.window.session().bodySeeThrough() && !action->isChecked() && body().colour.alpha == 1.0F),
           "it is saved with a pattern: a new one shows the body solid");
}

TEST_CASE("a seam's eye hides its lines in 3D, and the eye on Seams hides them all; the selection stays",
          "[qt]") {
    Window w;
    Outliner& outliner = *w.window.outliner();
    const std::vector<SeamId> listed = outliner.seamsShown();
    REQUIRE(listed.size() >= 2);
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.tick();
    QTreeWidgetItem* seams = outliner.topLevelItem(4);
    seams->setExpanded(true);
    // A click with the mouse on the eye of a row.
    const auto pressEye = [&](QTreeWidgetItem* row) {
        REQUIRE(row != nullptr);
        outliner.scrollToItem(row);
        const QPointF at(outliner.columnViewportPosition(Outliner::eyeColumn) + outliner.columnWidth(Outliner::eyeColumn) / 2.0,
                         outliner.visualItemRect(row).center().y());
        REQUIRE(outliner.viewport()->rect().contains(at.toPoint()));
        send(outliner.viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    const auto seamLines = [&] {
        int count = 0;
        for (const render::Lines& lines : w.window.space()->scene()->lines) {
            count += lines.lift > 0.0F;
        }
        return count;
    };
    const int all = seamLines();
    REQUIRE(all == 2 * static_cast<int>(listed.size()));

    pressEye(seams->child(0));
    EXPECT((!w.window.session().seamShown(listed[0]) && seamLines() == all - 2), "that seam's lines are gone");
    EXPECT((w.window.selection().panel == front && w.window.selection().seams.empty()), "and the selection is as it was");
    pressEye(seams->child(0));
    EXPECT((w.window.session().seamShown(listed[0]) && seamLines() == all), "and back");

    pressEye(seams);
    EXPECT((w.window.session().hiddenSeams().size() == listed.size() && seamLines() == 0), "the eye on Seams hides them all");
    EXPECT(seams->isExpanded(), "without folding the list away");
    pressEye(seams->child(1));
    EXPECT(seamLines() == 2, "one can be shown by itself");
    pressEye(seams);
    EXPECT(seamLines() == 0, "with any shown, the eye on Seams hides them");
    pressEye(seams);
    EXPECT((w.window.session().hiddenSeams().empty() && seamLines() == all), "with all hidden, it shows them");

    pressEye(seams->child(0));
    w.window.select(w.panel("back"));
    w.window.tick();
    EXPECT(outliner.topLevelItem(4)->child(0)->toolTip(Outliner::eyeColumn).startsWith("Hidden"),
           "its row still says so after the rows are made again");
}

TEST_CASE("a seam whose edges differ in length shows its lengths in orange; an even one does not",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId wide = doc.add(Panel{.name = "wide"});
    const OpRef<Rect> wideRect = doc.add(wide, Rect{.width = 30_cm, .height = 10_cm});
    const PanelId narrow = doc.add(Panel{.name = "narrow"});
    const OpRef<Rect> narrowRect = doc.add(narrow, Rect{.width = 20_cm, .height = 10_cm});
    const SeamId uneven = doc.add(Seam::between({wide, wideRect.top()}, {narrow, narrowRect.top()}));
    const SeamId even = doc.add(Seam::between({wide, wideRect.left()}, {narrow, narrowRect.right()}));
    w.window.open(std::move(doc), "seams");
    w.window.tick();
    w.window.select(wide);
    const auto colourOf = [&](SeamId seam) {
        auto* card = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
        REQUIRE(card != nullptr);
        auto* lengths = card->findChild<QLabel*>("seamLengths");
        REQUIRE(lengths != nullptr);
        return lengths->styleSheet();
    };
    EXPECT((colourOf(uneven).contains(theme::uneven.name())), "30 cm sewn to 20 cm is shown in orange");
    EXPECT((!colourOf(even).contains(theme::uneven.name())), "10 cm sewn to 10 cm is not");
}

TEST_CASE("a change of a number updates the docks in place: seam cards, layer summaries and Outliner rows are not made again",
          "[qt]") {
    Window w;
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 60_cm});
    const PanelId wide = doc.add(Panel{.name = "wide"});
    const OpRef<Rect> wideRect = doc.add(wide, Rect{.width = waist / 2, .height = 10_cm});
    const PanelId narrow = doc.add(Panel{.name = "narrow"});
    const OpRef<Rect> narrowRect = doc.add(narrow, Rect{.width = 20_cm, .height = 10_cm});
    const SeamId seam = doc.add(Seam::between({wide, wideRect.top()}, {narrow, narrowRect.top()}));
    w.window.open(std::move(doc), "numbers");
    w.window.tick();
    w.window.select(wide);

    // Each of them is marked, to tell whether it is the same one afterwards:
    // a new widget can be given the old one's address, so addresses prove nothing.
    bool cardRemade = false;
    const auto* card = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
    REQUIRE(card != nullptr);
    QObject::connect(card, &QObject::destroyed, [&] { cardRemade = true; });
    const auto* lengths = card->findChild<QLabel*>("seamLengths");
    REQUIRE(lengths != nullptr);
    const QString lengthsBefore = lengths->text();
    const auto summary = [&]() -> QLabel* {
        for (QLabel* label : w.window.attributes()->findChildren<QLabel*>()) {
            if (label->text().contains(QChar(0x00D7))) {
                return label;  // "30 × 10 cm": the Rectangle's layer
            }
        }
        return nullptr;
    };
    bool summaryRemade = false;
    REQUIRE(summary() != nullptr);
    QObject::connect(summary(), &QObject::destroyed, [&] { summaryRemade = true; });
    const QString summaryBefore = summary()->text();
    const QList<QTreeWidgetItem*> rows = w.window.outliner()->findItems("wide", Qt::MatchExactly | Qt::MatchRecursive);
    REQUIRE(rows.size() == 1);
    rows[0]->setData(0, Qt::UserRole + 99, 12345);

    emit w.window.parameters()->valueTyped(waist, "64 cm");
    w.window.tick();

    EXPECT((!cardRemade), "the seam's card is the same one");
    const QWidget* cardNow = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
    const QLabel* lengthsNow = cardNow ? cardNow->findChild<QLabel*>("seamLengths") : nullptr;
    EXPECT((lengthsNow != nullptr && lengthsNow->text() != lengthsBefore && lengthsNow->text().contains("32")),
           "and shows the new lengths");
    EXPECT((!summaryRemade), "the layer's row is the same one");
    EXPECT((summary() != nullptr && summary()->text() != summaryBefore && summary()->text().contains("32")),
           "and its summary shows the new number, not the old");
    const QList<QTreeWidgetItem*> rowsAfter = w.window.outliner()->findItems("wide", Qt::MatchExactly | Qt::MatchRecursive);
    EXPECT((rowsAfter.size() == 1 && rowsAfter[0]->data(0, Qt::UserRole + 99).toInt() == 12345), "the Outliner's row is the same one");

    // What does change the docks' structure still does: a new name is a new row.
    w.window.outliner()->rename(wide, "bodice");
    EXPECT((w.window.outliner()->findItems("bodice", Qt::MatchExactly | Qt::MatchRecursive).size() == 1), "a rename shows in the Outliner");
}

// #333
TEST_CASE("on and off are told apart in the Outliner: an off panel's row is drawn in the off colour, and its switch dim",
          "[qt]") {
    Table w;
    Outliner& outliner = *w.window.outliner();
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    const auto rowOf = [&](PanelId panel) -> const QTreeWidgetItem* {
        const QTreeWidgetItem* panels = outliner.topLevelItem(3);
        for (int i = 0; i < panels->childCount(); ++i) {
            if (panels->child(i)->text(0) == QString::fromStdString(w.doc().get(panel).name)) {
                return panels->child(i);
            }
        }
        FAIL("the panel has no row");
    };
    // How bright a switch is drawn: the mean grey of its icon's opaque pixels.
    const auto brightness = [&](const QTreeWidgetItem* row, int column) {
        const QImage picture = row->icon(column).pixmap(16, 16).toImage();
        double sum = 0.0;
        int count = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                if (const QRgb pixel = picture.pixel(x, y); qAlpha(pixel) > 128) {
                    sum += qGray(pixel), ++count;
                }
            }
        }
        REQUIRE(count > 0);
        return sum / count;
    };
    emit outliner.panelActiveChanged(plain, false);
    emit outliner.panelShownChanged(driven, false);
    w.window.tick();
    REQUIRE((!w.window.session().panelActive(plain) && !w.window.session().panelShown(driven)));
    EXPECT((rowOf(plain)->foreground(0).color() == theme::switchedOff), "a deactivated panel's row is drawn in the off colour");
    EXPECT((rowOf(driven)->foreground(0).color() == theme::switchedOff), "so is a hidden one's");
    EXPECT((brightness(rowOf(plain), Outliner::activeColumn) + 40 < brightness(rowOf(driven), Outliner::activeColumn)),
           "an activation that is off is dimmer than one that is on");
    EXPECT((brightness(rowOf(driven), Outliner::eyeColumn) + 40 < brightness(rowOf(plain), Outliner::eyeColumn)),
           "and so is an eye that is shut");
    emit outliner.panelActiveChanged(plain, true);
    w.window.tick();
    EXPECT((rowOf(plain)->foreground(0).color() != theme::switchedOff), "activated again, its row is drawn as before");
}

TEST_CASE("a panel is renamed, made base only and deleted in the Outliner",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.outliner()->rename(front, "  bodice ");
    EXPECT((w.doc().get(front).name == "bodice"), "a name typed in the Outliner renames the panel, trimmed");
    w.window.outliner()->rename(front, "   ");
    EXPECT((w.doc().get(front).name == "bodice"), "an empty name is refused and the old one stays");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(front).name == "front"), "undo brings the old name back");

    emit w.window.outliner()->baseOnlyChanged(front, true);
    EXPECT((w.doc().get(front).construction), "ticked in the menu, the panel is a base only");
    emit w.window.outliner()->baseOnlyChanged(front, false);
    EXPECT((!w.doc().get(front).construction), "unticked, it is cut from cloth again");

    const std::size_t before = w.doc().panels().size();
    emit w.window.outliner()->deleteRequested(front);
    EXPECT((w.doc().panels().size() == before - 1 && !w.window.selection().panel), "Delete removes the panel and the selection");
}

TEST_CASE("a panel's particle distance is set in the Attribute Editor, for that panel only; its counts are shown",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    const PanelId back = w.panel("back");
    EXPECT((w.window.dock("Cloth") == nullptr), "there is no Cloth tab any more");
    w.window.select(front);
    w.window.tick();
    auto* editor = w.window.attributes();
    EXPECT((editor->meshShown().contains("particles") && editor->meshShown().contains("stitches")),
           "the panel's particles, triangles and stitches are shown");
    const QString before = editor->meshShown();

    type(editor->particleDistance(), "1");
    EXPECT((w.doc().get(front).particleDistance == 1.0 && !w.doc().get(back).particleDistance),
           "typing 1 sets the selected panel's distance, not the other's");
    w.window.tick();
    EXPECT((editor->meshShown() != before), "its counts follow the finer mesh");

    type(editor->particleDistance(), "0.1");
    EXPECT((w.doc().get(front).particleDistance == 1.0 && editor->particleDistance()->property("refused").toBool()),
           "a distance out of range is refused, with the field marked");
    w.window.shelf()->undo()->trigger();
    EXPECT((!w.doc().get(front).particleDistance), "undo gives the default back");
}

TEST_CASE("a number of a panel's place that is refused leaves its field marked",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const double before = w.doc().get(front).arrangement.at.y;
    ValueField* field = w.window.attributes()->spaceField(session::SpaceField::Y);
    type(field, "1 / 0");
    EXPECT((w.doc().get(front).arrangement.at.y == before && field->property("refused").toBool()),
           "a formula that comes to no number changes nothing, and the field says so");
}

TEST_CASE("the shelf gives a mirrored instance and bakes the selected panel",
          "[qt]") {
    Window w;
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpId rect = doc.add(band, Rect{.width = waist / 2, .height = 4_cm}).id;
    w.window.open(doc, "band");
    w.window.select(band);
    EXPECT((w.window.shelf()->bake()->isEnabled()), "with a panel selected the shelf offers it");

    w.window.shelf()->mirroredInstance()->trigger();
    REQUIRE(w.window.selection().panel.has_value());
    const PanelId mirrored = *w.window.selection().panel;
    EXPECT((!(mirrored == band)), "the new panel is selected");
    const auto& follows = std::get<Instance>(w.doc().get(w.doc().operations(mirrored).front()));
    EXPECT((follows.source == band && follows.mirrored), "it follows the band, mirrored");
    EXPECT((w.doc().get(mirrored).at.x > w.doc().get(band).at.x), "and stands to its right on the table");

    w.window.select(band);
    w.window.shelf()->bake()->trigger();
    const Field width = fields(w.doc().get(rect))[0];
    EXPECT((asNumber(width.value) && *asNumber(width.value) == 35.0), "the width formula is baked into its number");
    w.window.shelf()->undo()->trigger();
    EXPECT((!asNumber(fields(w.doc().get(rect))[0].value)), "undo brings the formula back");
}

// #338
TEST_CASE(
    "the shelf splits a mirrored panel at its mirror, only when one is selected: the other half is selected, and one undo makes it whole",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 25_cm, .height = 60_cm});
    const OpRef<Mirror> mirror = doc.add(front, Mirror{.across = rect.left()});
    const PanelId band = doc.add(Panel{.name = "band", .at = {80, 0}});
    doc.add(band, Rect{.width = 30_cm, .height = 4_cm});
    w.window.open(doc, "split");
    QAction* split = w.window.shelf()->splitAtMirror();
    w.window.select(band);
    EXPECT((!split->isEnabled()), "a panel that is not mirrored cannot be split");
    w.window.select(front);
    REQUIRE(split->isEnabled());
    split->trigger();
    REQUIRE(w.window.selection().panel.has_value());
    const PanelId other = *w.window.selection().panel;
    EXPECT((!(other == front) && w.doc().instanceOf(other) && w.doc().instanceOf(other)->mirrored && !w.doc().enabled(mirror.id)),
           "the other half is a mirrored instance, selected");
    EXPECT((!split->isEnabled()), "and neither half is mirrored any more");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 2 && w.doc().enabled(mirror.id)), "undo makes the front whole again");
}

TEST_CASE("the shelf instances every selected panel with its seams, and sews an instance as its source later",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 60_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {40, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 60_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    w.window.open(doc, "legs");
    const Shelf& shelf = *w.window.shelf();
    EXPECT((!shelf.sewAsSource()->isEnabled()), "nothing is selected");
    w.window.select(front);
    EXPECT((!shelf.sewAsSource()->isEnabled()), "a panel with its own shape is selected");

    emit w.window.table()->gestured(session::SelectPanels{{front, back}, session::Pick::Replace});
    shelf.mirroredInstance()->trigger();
    REQUIRE((w.doc().panels().size() == 4 && w.doc().seams().size() == 2));
    const std::vector<PanelId> made = w.window.selection().panels();
    REQUIRE(made.size() == 2);
    EXPECT((w.doc().instanceOf(made[0]) && w.doc().instanceOf(made[1]) && w.doc().instanceOf(made[1])->mirrored),
           "two mirrored instances, both selected");
    EXPECT((w.window.helpLine() == "1 seam sewn as on the panels they follow."), "the help line says what was sewn");
    EXPECT((shelf.sewAsSource()->isEnabled()), "an instance is selected");
    shelf.undo()->trigger();
    EXPECT((w.doc().panels().size() == 2 && w.doc().seams().size() == 1), "one undo takes the instances and their seam");

    shelf.redo()->trigger();
    emit w.window.table()->gestured(session::SewEdges{{front, frontRect.left()}, {back, backRect.right()}});
    w.window.select(made[0]);
    shelf.sewAsSource()->trigger();
    EXPECT((w.doc().seams().size() == 4), "the seam made on the sources afterwards is copied");
    EXPECT((w.window.helpLine().startsWith("1 seam sewn as on ")), "and the help line says so");
    shelf.undo()->trigger();
    EXPECT((w.doc().seams().size() == 3), "one undo takes it back");
}

TEST_CASE("a parameter is renamed, refused a name that cannot be typed, and removed with its problem shown",
          "[qt]") {
    Window w;
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param hip = doc.add(Parameter{.name = "hip", .value = waist + 20_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpId rect = doc.add(band, Rect{.width = waist / 2, .height = 4_cm}).id;
    w.window.open(doc, "band");
    ParametersPanel& parameters = *w.window.parameters();

    QLineEdit* name = parameters.nameField(waist);
    REQUIRE(name != nullptr);
    name->setText("waist_girth");
    name->setModified(true);
    emit name->editingFinished();
    EXPECT((w.doc().get(waist).name == "waist_girth"), "the parameter is renamed");
    EXPECT((formatExpr(fields(w.doc().get(rect))[0].value, w.doc()).contains("waist_girth")), "and formulas show the new name");

    name = parameters.nameField(waist);
    name->setText("2 waist");
    name->setModified(true);
    emit name->editingFinished();
    EXPECT((w.doc().get(waist).name == "waist_girth"), "a name that cannot be typed in a formula is refused");
    EXPECT((w.window.helpLine().contains("can't be a parameter name")), "and the help line says why");

    name = parameters.nameField(waist);
    name->setText("hip");
    name->setModified(true);
    emit name->editingFinished();
    EXPECT((w.doc().get(waist).name == "waist_girth"), "a name another parameter has is refused");

    emit parameters.removeRequested(waist);
    EXPECT((!w.doc().contains(waist)), "the bin removes the parameter");
    EXPECT((!parameters.problemShown(hip).isEmpty()), "a parameter that used it shows its problem in red");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().contains(waist) && parameters.problemShown(hip).isEmpty()), "undo brings it back, and the problem goes");
}

TEST_CASE("Add operation offers a shape for an empty panel, then changes; one needing an edge asks for it",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId piece = doc.add(Panel{.name = "piece"});
    w.window.open(doc, "piece");
    w.window.select(piece);
    AttributeEditor& editor = *w.window.attributes();
    const std::vector<session::Offer> shapes = editor.offered();
    EXPECT((std::ranges::find(shapes, session::Offer::Rectangle) != shapes.end() &&
            std::ranges::find(shapes, session::Offer::Curve) == shapes.end()),
           "an empty panel is offered shapes, not changes");

    editor.addOperation(session::Offer::Rectangle);
    REQUIRE(w.doc().operations(piece).size() == 1);
    EXPECT((std::holds_alternative<Rect>(w.doc().get(w.doc().operations(piece).front()))), "the rectangle is the panel's shape");
    const std::vector<session::Offer> changes = editor.offered();
    EXPECT((std::ranges::find(changes, session::Offer::Curve) != changes.end()), "then it is offered changes");

    editor.addOperation(session::Offer::Curve);
    const OpId curve = w.doc().operations(piece).back();
    EXPECT((std::holds_alternative<Curve>(w.doc().get(curve))), "a curve is added on top");
    EXPECT((editor.isOpen(curve)), "and its layer is open");
    EXPECT((w.window.helpLine().contains("Click an edge")), "its edge is chosen next on the table");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().operations(piece).size() == 1), "undo takes it away");
}

namespace {

// Presses a field, moves the mouse sideways in steps with the button held, and lets go.
// The mouse moved sideways in steps while its button is held on a field, as the system sends it: the pointer goes
// with the mouse, unless the field hides it and holds it still, and then each move starts from where it is held.
void pullField(QWidget& field,
               std::span<const double> steps,
               Qt::KeyboardModifiers keys = {}) {
    QPoint pointer = field.mapToGlobal(QPoint(10, 5));
    QCursor::setPos(field.screen(), pointer);
    const auto send = [&](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons held) {
        QMouseEvent event(type, field.mapFromGlobal(QPointF(at)), QPointF(at), button, held, keys);
        QApplication::sendEvent(&field, &event);
    };
    send(QEvent::MouseButtonPress, pointer, Qt::LeftButton, Qt::LeftButton);
    for (const double step : steps) {
        const QPoint to = pointer + QPoint(static_cast<int>(std::lround(step)), 0);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        pointer = field.cursor().shape() == Qt::BlankCursor ? QCursor::pos() : to;
    }
    send(QEvent::MouseButtonRelease, pointer, Qt::LeftButton, Qt::NoButton);
}

void dragField(QWidget& field,
               double pixels) {
    const std::array<double, 5> steps{pixels / 5.0, pixels / 5.0, pixels / 5.0, pixels / 5.0, pixels / 5.0};
    pullField(field, steps);
}

}  // namespace

// #21
TEST_CASE("a field that holds a number only shows it without a document, takes no formula, and stops a pull at its limits",
          "[qt]") {
    Window w;
    ValueField alone(Unit::Length);
    alone.show(2.5);
    EXPECT((alone.text() == "2.5" && !alone.property("formula").toBool()), "a plain number is shown with no document and no shapes");
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.tick();
    ValueField* distance = w.window.attributes()->particleDistance();
    type(distance, "= 1 + 1");
    EXPECT((!w.doc().get(front).particleDistance && distance->property("refused").toBool()),
           "a formula typed is refused, and the field marked");
    EXPECT((distance->toolTip().contains("cannot be a formula") && w.window.helpLine().contains("cannot be a formula")),
           "why is said on the field and in the help line");
    type(distance, "15 mm");
    EXPECT((w.doc().get(front).particleDistance == 1.5), "a number typed in another unit is taken");

    dragField(*distance, -3000.0);
    EXPECT((w.doc().get(front).particleDistance == finestParticleDistance), "a pull stops at the finest distance");
    ValueField* order = w.window.attributes()->wearOrder();
    dragField(*order, 3000.0);
    EXPECT((w.doc().get(front).wearOrder == outermostWearOrder), "a wear order pulled stops at the outermost, a whole number");
}

// #5
TEST_CASE(
    "a number dragged has no edge of the screen: the pointer is hidden and held still while the number moves, shows again where it was pressed, and it is one undo step",
    "[qt]") {
    Table w;
    ValueField& field = *w.window.parameters()->field(w.widthParameter);
    const auto width = [&] { return *asNumber(w.doc().get(w.widthParameter).value); };
    const double was = width();
    dragField(field, 200.0);
    const double perPixel = (width() - was) / 200.0;
    REQUIRE(perPixel > 0.0);
    w.window.shelf()->undo()->trigger();
    REQUIRE(width() == was);

    // Further than every screen together is wide, in steps of 100 pixels.
    const QPoint pressed = field.mapToGlobal(QPoint(10, 5));
    const auto send = [&](QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons held) {
        QMouseEvent event(type, field.mapFromGlobal(QPointF(at)), QPointF(at), button, held, Qt::NoModifier);
        QApplication::sendEvent(&field, &event);
    };
    QCursor::setPos(field.screen(), pressed);
    send(QEvent::MouseButtonPress, pressed, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, pressed + QPoint(100, 0), Qt::NoButton, Qt::LeftButton);
    const QPoint held = QCursor::pos();
    EXPECT((field.cursor().shape() == Qt::BlankCursor && held == pressed + QPoint(100, 0)),
           "once the number moves the pointer is hidden, held where it is");
    const int screens = field.screen()->virtualGeometry().width();
    int way = 100;
    while (way <= screens + 1000) {
        send(QEvent::MouseMove, QCursor::pos() + QPoint(100, 0), Qt::NoButton, Qt::LeftButton);
        way += 100;
    }
    EXPECT((QCursor::pos() == held), "after each move the pointer is put back where it is held");
    send(QEvent::MouseButtonRelease, QCursor::pos(), Qt::LeftButton, Qt::NoButton);
    EXPECT((std::abs(width() - was - way * perPixel) <= perPixel * 2.0),
           "the number followed the whole way, further than the screens are wide");
    EXPECT((field.cursor().shape() != Qt::BlankCursor && QCursor::pos() == held), "let go, the pointer shows again where it was held");
    w.window.shelf()->undo()->trigger();
    EXPECT((width() == was), "and one undo takes all of it back");
}

TEST_CASE("a change on the table, in a dock or in 3D, and undo, pause the cloth, and the help line says how to go on (#137)",
          "[qt]") {
    Table w;
    const session::Session& session = w.window.session();
    QAction* simulate = w.window.shelf()->simulate();
    const PanelId plain = w.panel("plain");
    const auto frames = [&] {
        for (int i = 0; i < 5; ++i) {
            w.window.tick();
        }
    };
    const auto play = [&] {
        simulate->setChecked(true);
        frames();
        REQUIRE((session.simulating() && session.clothShown() && !w.window.helpLine().contains("paused")));
    };
    // Play is up, no time passes, and the help line says what happened and what to do.
    const auto paused = [&] {
        w.window.tick();  // undo and redo bring back the drape of that state, with its time
        const double time = session.cloth().state->time;
        frames();
        return !simulate->isChecked() && simulate->text() == "Simulate" && !session.simulating() && session.cloth().state->time == time &&
               w.window.helpLine().contains("paused the cloth") && w.window.helpLine().contains("Space");
    };

    play();
    const QPointF at = w.table()->toScreen(w.middle(plain));
    click(w.table(), at);
    frames();
    EXPECT((w.window.selection().panel == plain && simulate->isChecked()), "selecting leaves it playing");

    // A drag on the table pauses it as it begins, and it stays paused as it goes on.
    send(w.table(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
    send(w.table(), QEvent::MouseMove, by(at, w.table(), 6, 0), Qt::NoButton, Qt::LeftButton, {});
    EXPECT(paused(), "as the drag begins");
    send(w.table(), QEvent::MouseMove, by(at, w.table(), 12, 0), Qt::NoButton, Qt::LeftButton, {});
    EXPECT(paused(), "as it goes on");
    send(w.table(), QEvent::MouseButtonRelease, by(at, w.table(), 12, 0), Qt::LeftButton, Qt::NoButton, {});
    EXPECT(paused(), "and once it is let go");

    play();
    w.window.shelf()->undo()->trigger();
    EXPECT(paused(), "undo");  // Play is a step: playing, there is nothing to redo

    play();
    type(w.window.parameters()->field(w.widthParameter), "25");
    EXPECT(paused(), "a number typed");
    play();
    dragField(*w.window.parameters()->field(w.widthParameter), 30.0);
    EXPECT(paused(), "a number dragged");

    play();
    emit w.window.space()->gestured(session::MoveInSpace{plain, {0, 3, 0}, session::DragPhase::Begin});
    emit w.window.space()->gestured(session::MoveInSpace{plain, {0, 3, 0}, session::DragPhase::End});
    EXPECT(paused(), "a panel carried in 3D");

    play();
    emit w.window.outliner()->panelActiveChanged(plain, false);
    EXPECT(paused(), "a panel deactivated");
    emit w.window.outliner()->panelActiveChanged(plain, true);

    play();
    emit w.window.outliner()->panelShownChanged(plain, false);
    w.window.showBodySeeThrough(true);
    frames();
    EXPECT(simulate->isChecked(), "what only changes the view leaves it playing");

    // Paused by hand, the help line says what a drag in 3D does, as ever.
    simulate->setChecked(false);
    EXPECT(w.window.helpLine().startsWith("Paused:"), "paused by hand");
}

TEST_CASE("a number is dragged sideways to change it, as one undo step; a formula is not dragged",
          "[qt]") {
    Window w;
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param hip = doc.add(Parameter{.name = "hip", .value = waist + 20_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    doc.add(band, Rect{.width = waist / 2, .height = 4_cm});
    w.window.open(doc, "band");
    const ParametersPanel& parameters = *w.window.parameters();

    dragField(*parameters.field(waist), 50.0);
    EXPECT_NEAR(*asNumber(w.doc().get(waist).value), 75.0, "fifty pixels right add 5 cm (0.1 cm a pixel)");
    EXPECT_NEAR(w.window.session().editor().shapes()[hip], 95.0, "and what follows it follows");
    w.window.shelf()->undo()->trigger();
    EXPECT_NEAR(*asNumber(w.doc().get(waist).value), 70.0, "one undo takes back the whole drag");

    dragField(*parameters.field(hip), 50.0);
    EXPECT((!asNumber(w.doc().get(hip).value).has_value()), "a formula stays a formula: it is typed, not dragged");
}

TEST_CASE("a layer's number pulled past its limit reads the limit, with no problem (#341)",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const auto rect = doc.add(band, Rect{.width = 30_cm, .height = 20_cm});
    const OpId pleats = doc.add(band, Pleats{.edge = rect.bottom(), .count = 3, .depth = 2_cm, .hold = 0.95}).id;
    w.window.open(doc, "band");
    w.window.select(band);
    w.window.attributes()->openLayer(pleats);
    settle(w);
    ValueField* hold = w.window.attributes()->field(pleats, FieldId{6});
    REQUIRE((hold != nullptr && hold->text() == "95"));

    dragField(*hold, 80.0);  // 8 % more than there is room for
    settle(w);
    hold = w.window.attributes()->field(pleats, FieldId{6});
    EXPECT((hold->text() == "100"), "it stops at the limit itself");
    EXPECT((!hold->refused() && !w.window.helpLine().contains("Not changed")), "and nothing is said to be wrong");
}

// #340
TEST_CASE("the pointer on a layer's card lights on the table what the layer does, until it leaves the card",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const OpId moved = doc.add(front, AdjustPoint{.corner = rect.topRight(), .dx = 2_cm, .dy = 0_cm}).id;
    const OpId bent = doc.add(front, Curve{.edge = rect.bottom(), .bulge = 3_cm}).id;
    w.window.open(doc, "front");
    w.window.select(front);
    settle(w);
    const auto cardOf = [&](OpId layer) { return w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(layer.value)); };
    const auto point = [&](QWidget* card) {
        QEnterEvent in(QPointF(10, 5), QPointF(10, 5), card->mapToGlobal(QPointF(10, 5)));
        QApplication::sendEvent(card, &in);
        settle(w);
    };
    const auto leave = [&](QWidget* card) {
        QEvent out(QEvent::Leave);
        QApplication::sendEvent(card, &out);
        settle(w);
    };
    REQUIRE((cardOf(moved) != nullptr && cardOf(bent) != nullptr));
    const session::LitByLayer& lit = w.window.table()->litLayer();

    point(cardOf(moved));
    EXPECT((lit.corners.size() == 1 && lit.corners.front().corner == rect.topRight() && lit.edges.empty()),
           "on the Adjust point's card, its corner is lit and nothing else");
    leave(cardOf(moved));
    EXPECT((lit.corners.empty() && lit.edges.empty()), "off the card, nothing is lit");

    point(cardOf(bent));
    EXPECT((lit.edges.size() == 1 && lit.edges.front().side == PanelEdge{front, rect.bottom()}), "on the Curve's card, its edge is lit");
    w.window.shelf()->action(session::SelectionMode::Edge)->trigger();  // a change of the window keeps it lit
    settle(w);
    EXPECT((lit.edges.size() == 1), "it stays lit while the pointer is on the card");
}

TEST_CASE("Formula to number takes a formula out of a field, and Ctrl+Z gives it back (#343)",
          "[qt]") {
    Window w;
    Document doc;
    const Param neck = doc.add(Parameter{.name = "neck_width", .value = 14_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpId rect = doc.add(band, Rect{.width = neck / 2, .height = 4_cm}).id;
    w.window.open(doc, "band");
    w.window.select(band);
    w.window.attributes()->openLayer(rect);
    settle(w);
    const auto plainOn = [&](ValueField* field) {
        QContextMenuEvent asked(QContextMenuEvent::Mouse, QPoint(10, 5), field->mapToGlobal(QPoint(10, 5)));
        QApplication::sendEvent(field, &asked);
        QWidget* menu = QApplication::activePopupWidget();
        REQUIRE(menu != nullptr);
        auto* plain = menu->findChild<QAction*>("formulaToNumber");
        if (plain) {
            plain->trigger();
        }
        menu->close();
        settle(w);
        return plain != nullptr;
    };
    const auto width = [&] { return asNumber(fields(w.doc().get(rect))[0].value); };

    REQUIRE(plainOn(w.window.attributes()->field(rect, FieldId{0})));
    EXPECT((width() == 7.0), "the field has the number the formula had");
    EXPECT((asNumber(w.doc().get(neck).value) == 14.0), "and the parameter is left alone");
    EXPECT((!plainOn(w.window.attributes()->field(rect, FieldId{0}))), "a number has no formula to take out");
    w.window.shelf()->undo()->trigger();
    EXPECT((!width().has_value()), "undo gives the formula back");
}

// #457
TEST_CASE("a card's field too narrow for a long parameter name shows it whole in its tooltip, before the card's own words",
          "[qt]") {
    application();
    ValueField field(Unit::Length);
    field.setToolTip("Type a length.");
    field.resize(60, 24);
    field.QWidget::show();
    field.setText("= shoulder_seam_length / 2");
    const auto tipOver = [&] {
        QHelpEvent asked(QEvent::ToolTip, QPoint(10, 5), field.mapToGlobal(QPoint(10, 5)));
        QApplication::sendEvent(&field, &asked);
        const QString shown = QToolTip::isVisible() ? QToolTip::text() : field.toolTip();
        QToolTip::hideText();
        return shown;
    };
    EXPECT((tipOver() == "= shoulder_seam_length / 2\nType a length."),
           "cut by the field, the formula is in the tooltip whole, then the card's words");
    field.setText("12");
    EXPECT((tipOver() == "Type a length."), "a number that fits leaves the card's words alone");
}

TEST_CASE(
    "a field driven by a parameter holds its name whole in the tooltip with what a number typed there changes, the Parameters dock says how many fields use each, and the field's menu puts another parameter in",
    "[qt]") {
    Window w;
    Document doc;
    const Param seam = doc.add(Parameter{.name = "shoulder_seam_length", .value = 14_cm});
    const Param neck = doc.add(Parameter{.name = "neck_width", .value = 16_cm});
    doc.add(Parameter{.name = "sleeve_angle", .value = 20, .unit = Unit::Angle});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpId rect = doc.add(band, Rect{.width = seam, .height = Expr(neck) / 4}).id;
    doc.add(doc.add(Panel{.name = "yoke"}), Rect{.width = seam, .height = 6_cm});
    w.window.open(doc, "band");
    w.window.select(band);
    w.window.attributes()->openLayer(rect);
    settle(w);
    ValueField* width = w.window.attributes()->field(rect, FieldId{0});
    const ValueField* height = w.window.attributes()->field(rect, FieldId{1});
    REQUIRE((width != nullptr && height != nullptr));

    EXPECT((width->toolTip() == "= shoulder_seam_length (14 cm)\nA number typed here changes shoulder_seam_length."),
           "the tooltip holds the 20-letter name whole, what it comes to, and what a number typed changes");
    EXPECT((height->toolTip() == "= neck_width / 4 (4 cm)"), "a formula over a parameter is only shown whole");
    EXPECT((width->statusTip().isEmpty()), "the help line is left alone");
    QStringList uses;
    for (const QLabel* label : w.window.parameters()->findChildren<QLabel*>("parameterUses")) {
        uses << label->text();
    }
    EXPECT((uses == QStringList{"2 uses", "1 use", "unused"}), "the Parameters dock says how many fields use each parameter");

    const auto menuOf = [&](ValueField* field) {
        QContextMenuEvent asked(QContextMenuEvent::Mouse, QPoint(10, 5), field->mapToGlobal(QPoint(10, 5)));
        QApplication::sendEvent(field, &asked);
        QWidget* menu = QApplication::activePopupWidget();
        REQUIRE(menu != nullptr);
        return menu;
    };
    QWidget* menu = menuOf(width);
    const QMenu* others = menu->findChild<QMenu*>("useParameter");
    REQUIRE(others != nullptr);
    QStringList offered;
    for (const QAction* action : others->actions()) {
        offered << action->text();
    }
    EXPECT((offered == QStringList{"neck_width"}), "Use another parameter offers the other lengths, not the angle");
    others->actions().front()->trigger();
    menu->close();
    settle(w);
    EXPECT((asParameter(fields(w.doc().get(rect))[0].value) == neck), "chosen, neck_width drives the width");
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((asParameter(fields(w.doc().get(rect))[0].value) == seam), "and Ctrl+Z puts shoulder_seam_length back");
}

TEST_CASE("a parameter is duplicated by the button beside it, as one undo step (#342)",
          "[qt]") {
    Window w;
    Document doc;
    const Param depth = doc.add(Parameter{.name = "neck_depth", .value = 8_cm});
    doc.add(doc.add(Panel{.name = "band"}), Rect{.width = 20_cm, .height = depth});
    w.window.open(doc, "band");
    auto* copy = w.window.parameters()->findChild<QToolButton*>("duplicateParameter");
    REQUIRE(copy != nullptr);
    copy->click();
    const Param made = w.parameter("neck_depth_copy");
    EXPECT((asNumber(w.doc().get(made).value) == 8.0), "with the same value");
    EXPECT((w.window.parameters()->field(made)->text() == "8"), "and a row of its own");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().parameters().size() == 1), "one undo step");
}

namespace {

// Presses one key on a widget, with the text it types.
void press(QWidget& widget,
           Qt::Key key,
           const QString& text = {}) {
    QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier, text);
    QApplication::sendEvent(&widget, &down);
    QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, text);
    QApplication::sendEvent(&widget, &up);
}

// Clicks a field open (everything selected, so typing replaces it) and types keys.
void typeKeys(ValueField& field,
              const QString& keys) {
    dragField(field, 0.0);
    REQUIRE(field.hasFocus());
    for (QChar key : keys) {
        press(field, static_cast<Qt::Key>(key.unicode()), QString(key));
    }
}

// The band with a waist, in an active window, as on a desktop.
struct Band {
    Window w;
    Param waist;
    Band() {
        Document doc;
        waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
        const PanelId band = doc.add(Panel{.name = "band"});
        doc.add(band, Rect{.width = waist / 2, .height = 4_cm});
        w.window.open(doc, "band");
        w.window.activateWindow();
        QApplication::processEvents();
        REQUIRE(w.window.isActiveWindow());
    }
    ValueField& field() const { return *w.window.parameters()->field(waist); }
    double value() const { return *asNumber(w.doc().get(waist).value); }
};

}  // namespace

// The tool keys and Space are shortcuts of the whole window (Shelf), so a box
// that is typed in has to take them itself. QTest hands a key to Qt's
// shortcuts first, as the system's keys go; an event sent to a widget skips them.
TEST_CASE("Space and the tool keys typed into a field are only typed: the cloth stays paused and the tool as it was",
          "[qt]") {
    Table w;
    w.window.activateWindow();
    QApplication::processEvents();
    REQUIRE(w.window.isActiveWindow());
    Shelf& shelf = *w.window.shelf();
    QString keys = " ";  // Space, then every tool's key
    for (int tool = 0; tool < static_cast<int>(Tool::Measure); ++tool) {
        keys += shelf.action(static_cast<Tool>(tool))->shortcut().toString().toLower();
    }
    for (const session::SelectionMode mode :
         {session::SelectionMode::Corner, session::SelectionMode::Edge, session::SelectionMode::Seam, session::SelectionMode::Panel}) {
        keys += shelf.action(mode)->shortcut().toString();
    }
    REQUIRE(
        (keys.contains('q') && keys.contains('s') && keys.contains('2') && keys.contains('3') && keys.contains('4') && keys.size() > 12));

    // Where nothing is typed in, these keys do reach the shortcuts: without that the rest would show nothing.
    w.table()->setFocus();
    QTest::keyClick(w.table(), 's');
    QTest::keyClick(w.table(), ' ');
    REQUIRE((shelf.tool() == Tool::Sew && shelf.simulate()->isChecked()));
    QTest::keyClick(w.table(), '2');
    REQUIRE(shelf.action(session::SelectionMode::Corner)->isChecked());
    QTest::keyClick(w.table(), '3');
    REQUIRE(shelf.action(session::SelectionMode::Edge)->isChecked());
    QTest::keyClick(w.table(), '4');
    REQUIRE(shelf.action(session::SelectionMode::Seam)->isChecked());
    QTest::keyClick(w.table(), '1');
    REQUIRE(shelf.action(session::SelectionMode::Panel)->isChecked());
    shelf.simulate()->setChecked(false);
    choose(w, Tool::Select);

    // Types the keys one at a time into the box that has the focus, then leaves it with Escape.
    const auto typeInto = [&](QLineEdit* box, const std::string& where) {
        INFO(where);
        REQUIRE(box != nullptr);
        REQUIRE(QApplication::focusWidget() == box);
        box->selectAll();
        const Tool tool = shelf.tool();
        QString typed;
        for (const QChar key : keys) {
            QTest::keyClick(box, key.toLatin1());
            typed += key;
            INFO("typed \"" << typed.toStdString() << "\"");
            REQUIRE(QApplication::focusWidget() == box);
            EXPECT(box->text() == typed, "the box holds what was typed");
            EXPECT((!shelf.simulate()->isChecked() && !w.window.session().simulating()), "the cloth stays paused");
            EXPECT(shelf.tool() == tool, "the tool is as it was");
            EXPECT(shelf.action(session::SelectionMode::Panel)->isChecked(), "and the selection mode");
        }
        QTest::keyClick(box, Qt::Key_Escape);
        QApplication::processEvents();
    };

    ValueField* value = w.window.parameters()->field(w.widthParameter);
    dragField(*value, 0.0);  // a click without a drag opens it
    typeInto(value, "a parameter's value");

    QLineEdit* name = w.window.parameters()->nameField(w.widthParameter);
    name->setFocus(Qt::MouseFocusReason);
    typeInto(name, "a parameter's name");

    Outliner& outliner = *w.window.outliner();
    QTreeWidgetItemIterator row(&outliner);
    while (*row != nullptr && (*row)->text(0) != "plain") {
        ++row;
    }
    REQUIRE(*row != nullptr);
    outliner.setFocus();
    outliner.setCurrentItem(*row);
    QTest::keyClick(&outliner, Qt::Key_F2);
    QApplication::processEvents();
    typeInto(qobject_cast<QLineEdit*>(QApplication::focusWidget()), "the Outliner's rename box");

    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    w.table()->grab();
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(w.table(), QEvent::MouseButtonDblClick, w.table()->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton,
         {});
    send(w.table(), QEvent::MouseButtonRelease, w.table()->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::NoButton, {});
    typeInto(w.table()->lengthEditor(), "the box for a length on the table");

    EXPECT((w.panel("plain") == plain && w.doc().get(w.widthParameter).name == "width"), "Escape left the names as they were");
}

// On a desktop the window is active, and Qt gives a clicked widget focus
// before the press reaches it; a field that took that focus typed instead of
// dragging. Off-screen the window is not active unless asked, which hid this.
TEST_CASE("a number is dragged in an active window too; a click without a drag opens it for typing",
          "[qt]") {
    const Band b;
    dragField(b.field(), 50.0);
    EXPECT_NEAR(b.value(), 75.0, "the press starts a drag, not typing");
    EXPECT((!b.field().hasFocus()), "and the field is not open for typing after it");

    dragField(b.field(), 0.0);
    EXPECT((b.field().hasFocus() && !b.field().selectedText().isEmpty() && b.field().text() == b.field().selectedText()),
           "a click without a drag opens the number for typing, selected without its unit");
    EXPECT_NEAR(b.value(), 75.0, "and changes nothing");
}

TEST_CASE("Enter takes a typed number and closes the field, so the next press drags again",
          "[qt]") {
    const Band b;
    typeKeys(b.field(), "80");
    press(b.field(), Qt::Key_Return);
    EXPECT_NEAR(b.value(), 80.0, "Enter takes what was typed");
    EXPECT((!b.field().hasFocus()), "and closes the field");
    EXPECT((b.field().text() == "80"), "which shows the number with its unit");
    dragField(b.field(), 50.0);
    EXPECT_NEAR(b.value(), 85.0, "the next press drags");
}

TEST_CASE("Escape puts back what was shown and closes the field, changing nothing",
          "[qt]") {
    const Band b;
    typeKeys(b.field(), "90");
    press(b.field(), Qt::Key_Escape);
    EXPECT_NEAR(b.value(), 70.0, "what was typed is not taken");
    EXPECT((b.field().text() == "70" && !b.field().hasFocus()), "the value is shown again and the field is closed");
    EXPECT((!b.field().property("refused").toBool()), "nothing is marked as refused");
    dragField(b.field(), 50.0);
    EXPECT_NEAR(b.value(), 75.0, "the next press drags");
}

// A mark is only restyled when it changes; this checks that the marks still
// follow the value. That less restyling happens is not measured here: a
// custom QStyle cannot be put on a field while the window uses a style sheet.
TEST_CASE("a field's refused mark stays until the value is shown again",
          "[qt]") {
    const Band b;
    ValueField& field = b.field();
    type(&field, "not a number");
    EXPECT((field.property("refused").toBool()), "what does not read is marked");
    field.clearFocus();
    EXPECT((field.property("refused").toBool()), "and stays marked when the field is left");
    dragField(field, 50.0);
    EXPECT_NEAR(b.value(), 75.0, "a drag still changes the number");
    EXPECT((!field.property("refused").toBool() && field.text() == "75"), "and the value shown again clears the mark");
}

TEST_CASE("the body is hidden in 3D and taken out of the simulation together; the table's grid can be hidden",
          "[qt]") {
    Window w;
    w.window.showBody(false);
    EXPECT((!w.window.session().bodyPresent()), "the body is hidden");
    const render::Scene& scene = *w.window.space()->scene();
    bool anyBody = false;
    for (const render::Surface& surface : scene.surfaces) {
        anyBody = anyBody || !surface.panel.has_value();
    }
    EXPECT((!anyBody), "and not drawn in 3D");
    w.window.tick();
    EXPECT((w.window.outliner()->bodyShown() == "avatarV1.obj"), "the Outliner still names it");
    emit w.window.outliner()->bodyShownChanged(true);  // a click on its eye
    EXPECT((w.window.session().bodyPresent()), "and shows it again from there");
    emit w.window.outliner()->bodyShownChanged(false);
    EXPECT((!w.window.session().bodyPresent()), "or hides it again");
    emit w.window.outliner()->bodyShownChanged(true);

    w.window.table()->setGridShown(false);
    EXPECT((!w.window.table()->gridShown()), "the grid can be hidden");
}

// ---- The table's floor ----

namespace {

// The columns of the table's picture where a grid line crosses its second row
// (the grid's own colours, as TableView draws them).
std::vector<int> gridColumns(TableView* table) {
    const QImage picture = table->grab().toImage();
    std::vector<int> columns;
    for (int x = 0; x < picture.width(); ++x) {
        const QColor at = picture.pixelColor(x, 2);
        if (at == QColor(32, 34, 39) || at == QColor(44, 47, 54)) {
            columns.push_back(x);
        }
    }
    return columns;
}

}  // namespace

TEST_CASE("the table's floor is kept, and drawn again when the view or the grid changes",
          "[qt]") {
    const Table w;
    TableView* table = w.table();
    const std::vector<int> before = gridColumns(table);
    EXPECT((before.size() > 5), "the grid's lines are drawn");
    EXPECT((gridColumns(table) == before), "painted again without a change, the same picture");

    QWheelEvent zoom(QPointF(100, 100), table->mapToGlobal(QPointF(100, 100)), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier,
                     Qt::NoScrollPhase, false);
    QApplication::sendEvent(table, &zoom);
    const std::vector<int> zoomed = gridColumns(table);
    EXPECT((!zoomed.empty() && zoomed != before), "zoomed, the lines are where the new view puts them, not where they were");

    table->setGridShown(false);
    EXPECT((gridColumns(table).empty()), "a hidden grid is not painted from the picture that had it");
    table->setGridShown(true);
    EXPECT((gridColumns(table) == zoomed), "shown again, it is as it was");
}

// ---- Lengths, seam ends, placing from the table, hints ----

TEST_CASE("the selected panel's lengths are labelled on the table; a double-click on one opens it for typing",
          "[qt]") {
    Table w;
    const PanelId driven = w.panel("driven");
    w.window.select(driven);
    w.table()->grab();  // paints it
    REQUIRE(w.table()->lengthLabels().size() == 4);
    const OpRef<Rect> rect(first<Rect>(w.doc(), driven));
    const auto label = std::find_if(w.table()->lengthLabels().begin(), w.table()->lengthLabels().end(),
                                    [&](const auto& l) { return l.second == rect.bottom(); });
    REQUIRE(label != w.table()->lengthLabels().end());
    send(w.table(), QEvent::MouseButtonDblClick, label->first.center(), Qt::LeftButton, Qt::LeftButton, {});
    EXPECT((w.table()->lengthEditor() != nullptr && w.table()->lengthEditor()->text() == "20"),
           "the second click opens the box on the table, with the number of width, the parameter the length is");
    typeOnTable(w.table(), "26");
    EXPECT((w.width(driven) == 26.0 && asNumber(w.doc().get(w.parameter("width")).value) == 26.0), "a number typed there is width's value");
    EXPECT((asParameter(w.doc().get(rect).width) == w.parameter("width")), "and the edge keeps its name");

    w.window.select(std::nullopt);
    w.table()->grab();  // paints it
    EXPECT((w.table()->lengthLabels().empty()), "with nothing selected nothing is labelled");
}

TEST_CASE("the ends of a seam's edges that meet are linked; turning a side round crosses the links",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    choose(w, Tool::Sew);
    // The two top edges, each clicked toward the other end of the table: not reversed.
    click(table, table->toScreen(between(w.corner(plain, -1, 1), w.corner(plain, 1, 1), 0.3)));
    click(table, table->toScreen(between(w.corner(driven, -1, 1), w.corner(driven, 1, 1), 0.7)));
    REQUIRE(w.doc().seams().size() == 1);
    REQUIRE(table->seamLinks().size() == 2);
    const Vec2 wentTo = table->seamLinks()[0].second;
    emit w.window.attributes()->seamTurned(w.doc().seams().front());
    REQUIRE(table->seamLinks().size() == 2);
    EXPECT((!(table->seamLinks()[0].second == wentTo)), "turned round, each end goes to the other end");
}

TEST_CASE("a seam the cloth could not close says so on its card, which keeps its height, until the cloth is reset",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {30, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 30, 5}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 30, -5}, .turn = 180});
    const SeamId seam = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    w.window.open(std::move(doc), "open seam");
    w.window.select(front);
    w.window.tick();
    EXPECT((w.window.attributes()->openShown(seam).isEmpty()), "with no cloth the card says nothing of it");
    settle(w);
    const auto card = [&] {
        const auto* found = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
        REQUIRE(found != nullptr);
        return found;
    };
    const auto state = [&] { return card()->findChild<QLabel*>("seamState")->text(); };
    const int high = card()->height();

    const session::Session& session = w.window.session();
    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    REQUIRE(session.clothShown());
    // One stitched point pulled under the floor and held there, where the one sewn to it cannot follow.
    const sim::Stitch stitch = session.cloth().state->mesh->stitches.front();
    emit w.window.space()->clothPulled(session.cloth().state->mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0},
                                       session::DragPhase::Begin);
    for (int i = 0; i < 600; ++i) {
        w.window.tick();
    }
    const QString said = w.window.attributes()->openShown(seam);
    EXPECT((said.startsWith("Left open: ") && said.endsWith(" cm apart. Move the panels closer, then Reset.")), said.toStdString());
    settle(w);
    EXPECT((state().endsWith(" cm open") && card()->toolTip().startsWith(said)),
           "on the card in few words, the whole of it in its tooltip");
    EXPECT((card()->height() == high), "and the card is no higher");

    w.window.select(back);
    EXPECT((w.window.attributes()->openShown(seam) == said), "the other panel's card of the same seam says it too, at once");
    w.window.shelf()->reset()->trigger();
    w.window.tick();
    EXPECT((w.window.attributes()->openShown(seam).isEmpty() && state() == "even"), "after Reset there is nothing to say");
}

TEST_CASE("a T-shirt side seam is sewn straight by two clicks, wherever the second is; the links show it before the second",
          "[qt]") {
    Window w;  // the T-shirt body
    TableView* table = w.window.table();
    const PanelId front = w.panel("front");
    const PanelId back = w.panel("back");
    // The sample's first seam is a side seam; it is taken away, to be sewn by hand.
    Document doc = w.doc();
    const SeamId sample = doc.seams().front();
    const Seam side = doc.get(sample);
    const PanelEdge sideA{front, side.a.front().from.edge};
    const PanelEdge sideB{back, side.b.front().from.edge};
    REQUIRE((side == Seam::between(sideA, sideB)));
    doc.remove(sample);
    doc.place(back, doc.get(front).at + Vec2{90.0, 0.0});  // clear of the front
    w.window.open(std::move(doc), "to sew");
    w.window.tick();
    table->fit();
    // A place on a sewn edge, on the table: `up` of the way from its lower end.
    const auto onEdge = [&](const PanelEdge& which, double up) {
        const Pattern& shape = w.window.session().editor().shapes()[which.panel];
        const Edge& edge = shape.edge(which.edge);
        Vec2 low = shape.vertices[edge.start].position;
        Vec2 high = shape.vertices[edge.end].position;
        if (low.y > high.y) {
            std::swap(low, high);
        }
        const Panel& placed = w.doc().get(which.panel);
        return placed.at + low + (high - low) * up;
    };
    const auto near = [](Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-6; };
    // Whether the links join the two lower ends, and the two upper.
    const auto lowToLow = [&](const std::vector<std::pair<Vec2, Vec2>>& links) {
        if (links.size() != 2) {
            return false;
        }
        return std::ranges::any_of(
                   links, [&](const auto& link) { return near(link.first, onEdge(sideA, 0)) && near(link.second, onEdge(sideB, 0)); }) &&
               std::ranges::any_of(
                   links, [&](const auto& link) { return near(link.first, onEdge(sideA, 1)) && near(link.second, onEdge(sideB, 1)); });
    };

    // The 3D view's green lines: a seam being sewn has one along its second side.
    const auto greenLines = [&] {
        return std::ranges::count_if(w.window.space()->scene()->lines, [](const render::Lines& lines) {
            return lines.colour.green > lines.colour.red + 0.3F && lines.colour.green > lines.colour.blue + 0.2F;
        });
    };
    const auto greenBefore = greenLines();
    w.window.shelf()->action(Tool::Sew)->trigger();
    click(table, table->toScreen(onEdge(sideA, 0.15)));
    REQUIRE(w.window.shelf()->undo()->isEnabled());
    w.window.shelf()->undo()->trigger();
    send(table, QEvent::MouseMove, table->toScreen(onEdge(sideB, 0.15)), Qt::NoButton, Qt::NoButton, {});
    EXPECT((table->previewLinks().empty() && w.doc().seams().size() == 3), "Ctrl+Z takes the first edge back, and nothing of the pattern");
    click(table, table->toScreen(onEdge(sideA, 0.15)));
    EXPECT((table->previewLinks().empty()), "over no second edge there are no links to show");
    send(table, QEvent::MouseMove, table->toScreen(onEdge(sideB, 0.85)), Qt::NoButton, Qt::NoButton, {});
    EXPECT(lowToLow(table->previewLinks()),
           "near the other's upper end, hem goes to hem: the second edge runs the way that sews them straight");
    const std::optional<Seam> shown = table->sewingNow();
    EXPECT((shown && shown->sewsAs(side)), "and that is the seam the 3D view is shown");
    EXPECT(greenLines() == greenBefore + 1, "which lines its second side in green");
    send(table, QEvent::MouseMove, table->toScreen(onEdge(sideB, 0.15)), Qt::NoButton, Qt::NoButton, {});
    EXPECT(lowToLow(table->previewLinks()), "near its hem, the same");
    EXPECT((table->stitchLines().empty()), "and no stitch lines: the links say what meets");
    const QImage painted = table->grab().toImage();  // painted with the preview
    const auto colourAt = [&](Vec2 at) { return painted.pixelColor((table->toScreen(at) * painted.devicePixelRatio()).toPoint()); };
    EXPECT((colourAt(onEdge(sideA, 0.3)) == theme::seam && colourAt(onEdge(sideB, 0.3)) == theme::seamSecond),
           "the first edge is drawn blue and the second green");
    click(table, table->toScreen(onEdge(sideB, 0.15)));
    REQUIRE(w.doc().seams().size() == 4);
    const Seam sewn = w.doc().get(w.doc().seams().back());
    EXPECT((sewn.sewsAs(side)), "sewn as the sample has it: no twist");
    EXPECT((table->previewLinks().empty() && (!table->sewingNow() || table->sewingNow()->b.empty())), "sewn, the preview is gone");
    EXPECT(greenLines() == greenBefore, "from the 3D view too");

    w.window.shelf()->undo()->trigger();
    w.window.shelf()->action(Tool::Sew)->trigger();
    click(table, table->toScreen(onEdge(sideA, 0.85)));
    click(table, table->toScreen(onEdge(sideB, 0.15)));
    REQUIRE(w.doc().seams().size() == 4);
    EXPECT((w.doc().get(w.doc().seams().back()).sewsAs(side)),
           "the first clicked near its upper end, the second near its hem: straight all the same");
}

// #126
TEST_CASE(
    "every parameter name of every sample is seen whole in the Parameters dock of a window 1500 pixels wide; a value box is as wide as its number",
    "[qt]") {
    Window w;
    w.window.resize(1500, 900);
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        w.window.openSample(i);
        w.window.tick();
        QApplication::processEvents();
        for (const Param parameter : w.doc().parameters()) {
            const QLineEdit* name = w.window.parameters()->nameField(parameter);
            REQUIRE(name != nullptr);
            const int needs = name->fontMetrics().horizontalAdvance(name->text());
            EXPECT((needs <= name->contentsRect().width() - 4),
                   std::string(session::samples()[i].name) + ": " + name->text().toStdString() + " is seen whole");
            const QWidget* value = w.window.parameters()->field(parameter);
            EXPECT((value->width() <= value->sizeHint().width()), "its value box is no wider than a number needs");
        }
    }
}

TEST_CASE("a long list of parameters scrolls in the Parameters dock and leaves the Outliner its height",
          "[qt]") {
    Window w;
    w.window.resize(1500, 900);
    w.window.tick();
    QApplication::processEvents();
    const int outlinerBefore = w.window.dock("Outliner")->height();

    Document doc = w.doc();
    for (int i = 0; i < 40; ++i) {
        doc.add(Parameter{.name = "many_" + std::to_string(i), .value = 10_cm});
    }
    w.window.open(std::move(doc), "many parameters");
    w.window.tick();
    QApplication::processEvents();

    EXPECT((w.window.dock("Outliner")->height() >= outlinerBefore - 1), "the Outliner keeps its height");
    const auto* scroll = qobject_cast<const QScrollArea*>(w.window.dock("Parameters")->widget());
    REQUIRE(scroll != nullptr);
    QApplication::processEvents();  // the scroll area lays out what the dock holds after it
    EXPECT((scroll->verticalScrollBar()->isVisible() && scroll->verticalScrollBar()->maximum() > 0), "the parameters scroll");
    EXPECT((!scroll->horizontalScrollBar()->isVisible()), "and only up and down");
}

TEST_CASE("a parameter's name that does not fit shows its start, and whole in its tooltip",
          "[qt]") {
    Window w;
    w.window.resize(900, 700);  // narrow docks
    const Param armhole = w.parameter("armhole_depth");
    QLineEdit* name = w.window.parameters()->nameField(armhole);
    REQUIRE(name != nullptr);
    name->setFixedWidth(40);  // too narrow for the name, whatever the font
    // At the start: the cursor is before the first letter, and the box is scrolled so that it is in sight at the left.
    const auto atStart = [&] {
        name->grab();  // painted, so that it is scrolled as it will be seen
        return name->cursorPosition() == 0 && name->inputMethodQuery(Qt::ImCursorRectangle).toRectF().left() < name->width() / 3.0;
    };
    EXPECT((atStart()), "the start of the name is shown");
    EXPECT((name->toolTip().startsWith("armhole_depth")), "and the whole name is in the tooltip");

    name->end(false);  // typing at its end scrolls it
    // Then left. Off screen no window has the focus, so the box is told as Qt would tell it.
    QFocusEvent left(QEvent::FocusOut, Qt::MouseFocusReason);
    QApplication::sendEvent(name, &left);
    EXPECT((atStart()), "left, it shows its start again");

    name->setFocus();
    name->selectAll();
    name->insert("a_much_longer_name_for_the_depth");  // as typed: the box knows it was changed
    emit name->editingFinished();
    name->clearFocus();
    REQUIRE(w.doc().get(armhole).name == "a_much_longer_name_for_the_depth");
    EXPECT((w.window.parameters()->nameField(armhole)->toolTip().startsWith("a_much_longer_name_for_the_depth")),
           "renamed, the tooltip follows");
    EXPECT((atStart()), "and the new name shows its start");
}

TEST_CASE("a panel is placed in space again where the table has it",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const double was = w.doc().get(plain).arrangement.at.x;
    emit w.window.attributes()->placeTyped({plain, session::SpaceField::X}, "250");
    REQUIRE(w.doc().get(plain).arrangement.at.x == 250.0);
    REQUIRE(w.window.shelf()->placeFromTable()->isEnabled());
    w.window.shelf()->placeFromTable()->trigger();
    EXPECT((w.doc().get(plain).arrangement.placed && std::abs(w.doc().get(plain).arrangement.at.x - was) < 1e-9),
           "it stands where it stood when it was new");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(plain).arrangement.at.x == 250.0), "and undo puts it back");
}

TEST_CASE("an empty table says how to start; the grid's step is written in its corner",
          "[qt]") {
    Window w;
    w.window.open(Document{}, "empty");
    EXPECT((w.window.helpLine().contains("table is empty")), "an empty document says how to draw the first panel");

    const QString near = w.window.table()->gridKey();
    EXPECT((near.startsWith("grid ") && near.endsWith("cm")), "the grid's step, with its unit");
    QWheelEvent away(QPointF(50, 50), w.window.table()->mapToGlobal(QPointF(50, 50)), {}, {0, -2400}, Qt::NoButton, Qt::NoModifier,
                     Qt::NoScrollPhase, false);
    QApplication::sendEvent(w.window.table(), &away);
    EXPECT((w.window.table()->gridKey() != near), "zoomed far out, the grid's lines are farther apart and it says so");
}

// ---- Delete, copy, paste and duplicate; the origin ----

namespace {

// A key sent to a widget, as the keyboard does to the one that has the focus.
void pressKey(QWidget* widget,
              Qt::Key key,
              Qt::KeyboardModifiers keys = {}) {
    QKeyEvent down(QEvent::KeyPress, key, keys);
    QApplication::sendEvent(widget, &down);
}

void moveOver(TableView* table,
              QPointF at) {
    send(table, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, {});
}

bool canUndo(Window& w) { return w.window.shelf()->undo()->isEnabled(); }

}  // namespace

TEST_CASE("Delete on the table takes the selected panel, or the corners the Point tool added; each is one undo step",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    const Vec2 bottomLeft = w.corner(plain, -1, -1);
    const Vec2 bottomRight = w.corner(plain, 1, -1);

    pressKey(table, Qt::Key_Delete);
    EXPECT((w.doc().panels().size() == 2 && w.window.helpLine().contains("Nothing is selected")),
           "with nothing selected, Delete says so and removes nothing");

    w.window.select(plain);
    const OpId shape = w.doc().operations(plain).front();
    w.window.attributes()->toggleLayer(shape);  // closed by hand
    click(table, table->toScreen(w.corner(plain, 1, 1)));
    REQUIRE(w.window.selection().corners.size() == 1);
    pressKey(table, Qt::Key_Delete);
    EXPECT((w.doc().panels().size() == 2 && w.window.helpLine().contains("1. Rectangle")),
           "a corner of the rectangle is refused, and the help line names its layer");
    EXPECT((w.window.attributes()->isOpen(shape)), "and that layer is opened");
    EXPECT((!canUndo(w)), "nothing was changed");

    choose(w, Tool::Point);
    click(table, table->toScreen(between(bottomLeft, bottomRight, 0.4)));
    REQUIRE(lastIs<AddPoint>(w.doc(), plain));
    click(table, table->toScreen(between(bottomLeft, bottomRight, 0.4)));
    REQUIRE(w.window.selection().corners.size() == 1);
    pressKey(table, Qt::Key_Delete);
    EXPECT((!lastIs<AddPoint>(w.doc(), plain) && w.doc().operations(plain).size() == 1 && w.doc().panels().size() == 2),
           "Delete takes the corner the Point tool added, and keeps the panel");
    w.window.shelf()->undo()->trigger();
    EXPECT((lastIs<AddPoint>(w.doc(), plain)), "one undo brings the corner back");

    click(table, table->toScreen(w.middle(plain)));
    REQUIRE((w.window.selection().panel == plain && w.window.selection().corners.empty()));
    pressKey(table, Qt::Key_Delete);
    EXPECT((w.doc().panels().size() == 1 && !w.window.selection().panel), "with no corner selected, Delete takes the panel");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 2 && lastIs<AddPoint>(w.doc(), w.panel("plain"))), "and one undo brings it back with its layers");
}

TEST_CASE("Ctrl+C remembers a panel, Ctrl+V pastes it under the pointer, Ctrl+D duplicates it beside; the copy follows the same parameter",
          "[qt]") {
    const Table w;
    TableView* table = w.table();
    const PanelId driven = w.panel("driven");

    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    EXPECT((w.doc().panels().size() == 2 && w.window.helpLine().contains("Nothing has been copied")), "pasting before copying says so");

    click(table, table->toScreen(w.middle(driven)));
    REQUIRE(w.window.selection().panel == driven);
    pressKey(table, Qt::Key_C, Qt::ControlModifier);
    EXPECT((w.doc().panels().size() == 2 && w.window.helpLine().contains("Copied")), "Ctrl+C changes no document and says what was copied");

    moveOver(table, table->toScreen({200, 150}));
    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(w.doc().panels().size() == 3);
    const PanelId pasted = w.doc().panels().back();
    EXPECT((w.window.selection().panel == pasted), "the pasted panel is selected");
    EXPECT((std::abs(w.middle(pasted).x - 200.0) < 0.1 && std::abs(w.middle(pasted).y - 150.0) < 0.1), "with its middle under the pointer");
    // #138
    moveOver(table, table->toScreen({230, 170}));
    EXPECT((std::abs(w.middle(pasted).x - 230.0) < 0.1 && std::abs(w.middle(pasted).y - 170.0) < 0.1), "it follows the pointer");
    click(table, table->toScreen({230, 170}));
    moveOver(table, table->toScreen({260, 170}));
    EXPECT((std::abs(w.middle(pasted).x - 230.0) < 0.1 && w.window.selection().panel == pasted),
           "a click puts it down, and it stays selected");
    moveOver(table, table->toScreen({-100, 150}));
    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(w.doc().panels().size() == 4);
    EXPECT((std::abs(w.middle(w.doc().panels().back()).x + 100.0) < 0.1), "pasting again puts another copy where the pointer is now");
    click(table, table->toScreen({-100, 150}));

    type(w.window.parameters()->field(w.widthParameter), "30 cm");
    EXPECT((w.width(driven) == 30.0 && w.width(pasted) == 30.0), "the copy follows the parameter, as the original does");

    w.window.shelf()->undo()->trigger();  // the parameter
    w.window.shelf()->undo()->trigger();  // the second paste
    EXPECT((w.doc().panels().size() == 3), "each paste is one undo step");

    moveOver(table, table->toScreen({-100, 150}));
    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(w.doc().panels().size() == 4);
    moveOver(table, table->toScreen({-80, 150}));
    pressKey(table, Qt::Key_Escape);
    EXPECT((w.doc().panels().size() == 3), "Escape while it follows the pointer takes the paste back");
    moveOver(table, table->toScreen({-60, 150}));
    EXPECT((w.doc().panels().size() == 3), "and nothing follows the pointer any more");

    click(table, table->toScreen(w.middle(driven)));
    pressKey(table, Qt::Key_D, Qt::ControlModifier);
    REQUIRE(w.doc().panels().size() == 4);
    const PanelId beside = w.doc().panels().back();
    EXPECT((w.window.selection().panel == beside && w.doc().get(beside).name == "driven copy 2" &&
            w.doc().get(beside).at.x > w.doc().get(driven).at.x + 20.0),
           "Ctrl+D puts a copy of the selected panel beside it, selected");
}

TEST_CASE("a pasted panel is refused once the copied one is gone, and nothing is copied in a new document",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    click(table, table->toScreen(w.middle(plain)));
    pressKey(table, Qt::Key_C, Qt::ControlModifier);
    pressKey(table, Qt::Key_Delete);
    REQUIRE(w.doc().panels().size() == 1);
    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    EXPECT((w.doc().panels().size() == 1 && w.window.helpLine().contains("gone")),
           "the copied panel is gone: the help line says so, and nothing is pasted");

    click(table, table->toScreen(w.middle(w.panel("driven"))));
    pressKey(table, Qt::Key_C, Qt::ControlModifier);
    w.window.open(Document{}, "another");
    pressKey(w.window.table(), Qt::Key_V, Qt::ControlModifier);
    EXPECT((w.doc().panels().empty() && w.window.helpLine().contains("Nothing has been copied")),
           "another document starts with nothing copied");

    pressKey(w.window.table(), Qt::Key_C, Qt::ControlModifier);
    EXPECT((w.window.helpLine().contains("Nothing to copy")), "Ctrl+C with no panel selected says so");
}

TEST_CASE("Delete, Ctrl+C, Ctrl+V and Ctrl+D work in the 3D view on the selected panel, as on the table",
          "[qt]") {
    Window w;
    SpaceView* space = w.window.space();
    const PanelId front = w.panel("front");
    const std::size_t panels = w.doc().panels().size();
    w.window.select(front);

    space->key(QKeyCombination(Qt::ControlModifier, Qt::Key_C));
    EXPECT((w.doc().panels().size() == panels && w.window.helpLine().contains("Copied")), "Ctrl+C remembers the panel");
    space->key(QKeyCombination(Qt::ControlModifier, Qt::Key_V));
    EXPECT((w.doc().panels().size() == panels + 1 && w.window.selection().panel != front), "Ctrl+V pastes a copy, selected");
    w.window.select(front);
    space->key(QKeyCombination(Qt::ControlModifier, Qt::Key_D));
    EXPECT((w.doc().panels().size() == panels + 2 && w.window.selection().panel != front), "Ctrl+D duplicates the selected panel");

    w.window.select(front);
    space->key(QKeyCombination(Qt::Key_Delete));
    EXPECT((w.doc().panels().size() == panels + 1 && !w.window.selection().panel), "Delete removes the selected panel");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == panels + 2 && w.doc().contains(front)), "one undo brings it back");

    w.window.select(std::nullopt);
    space->key(QKeyCombination(Qt::Key_Delete));
    EXPECT((w.doc().panels().size() == panels + 2 && w.window.helpLine().contains("Nothing is selected")),
           "with nothing selected it says so");
}

TEST_CASE("a wear order typed in the Attribute Editor is given to every selected panel, and one not whole is refused",
          "[qt]") {
    const Table w;
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    TableView* table = w.table();
    click(table, table->toScreen(w.middle(plain)));
    click(table, table->toScreen(w.middle(driven)), Qt::ControlModifier);
    REQUIRE(w.window.selection().panels().size() == 2);
    auto* editor = w.window.attributes();
    type(editor->wearOrder(), "1");
    EXPECT((w.doc().get(plain).wearOrder == 1 && w.doc().get(driven).wearOrder == 1),
           "typing 1 puts both selected panels over cloth next to the body");
    type(editor->wearOrder(), "1.5");
    EXPECT((w.doc().get(driven).wearOrder == 1 && editor->wearOrder()->property("refused").toBool()),
           "half an order is refused, with the field marked");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(plain).wearOrder == 0 && w.doc().get(driven).wearOrder == 0), "one undo gives both back");
}

// #24
TEST_CASE("a particle distance typed or dragged is given to every selected panel in one undo step, and the counts are of them all",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    TableView* table = w.table();
    auto* editor = w.window.attributes();
    const auto of = [&](PanelId panel) { return w.doc().get(panel).particleDistance; };
    click(table, table->toScreen(w.middle(plain)));
    w.window.tick();
    EXPECT((!editor->meshShown().contains("panels")), "of one panel, the counts are its own");
    type(editor->particleDistance(), "3");
    REQUIRE(of(plain) == 3.0);

    click(table, table->toScreen(w.middle(driven)), Qt::ControlModifier);
    REQUIRE(w.window.selection().panels().size() == 2);
    w.window.tick();
    EXPECT((editor->meshShown().startsWith("2 panels")), "two are counted together");
    EXPECT((editor->particleDistance()->text() == "2 to 3"), "and the field says that their distances differ");

    type(editor->particleDistance(), "1");
    EXPECT((of(plain) == 1.0 && of(driven) == 1.0), "a number typed is given to both");
    EXPECT((editor->particleDistance()->text() == "1"), "and the field shows the one number again");
    w.window.shelf()->undo()->trigger();
    EXPECT((of(plain) == 3.0 && !of(driven)), "one undo gives both back");

    type(editor->particleDistance(), "2");
    dragField(*editor->particleDistance(), 3000.0);
    EXPECT((of(plain) == coarsestParticleDistance && of(driven) == coarsestParticleDistance), "a pull goes for both, to the limit");
    w.window.shelf()->undo()->trigger();
    EXPECT((of(plain) == 2.0 && of(driven) == 2.0), "and is one undo step");
}

TEST_CASE("the line under a field whose values differ gives one of them, or a number between, to every selected panel",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    TableView* table = w.table();
    auto* editor = w.window.attributes();
    ValueField* field = editor->particleDistance();
    const auto of = [&](PanelId panel) { return w.doc().get(panel).particleDistance.value_or(defaultParticleDistance); };
    click(table, table->toScreen(w.middle(plain)));
    type(field, "1");
    const std::vector<ValueLine*> lines = [&] {
        std::vector<ValueLine*> found;
        // NOLINTNEXTLINE(misc-const-correctness): it is kept in a list of pointers that are not const
        for (ValueLine* each : editor->findChildren<ValueLine*>()) {
            if (each->parentWidget() == field->parentWidget()) {
                found.push_back(each);
            }
        }
        return found;
    }();
    REQUIRE(lines.size() == 1);
    ValueLine* line = lines.front();
    line->resize(218, 18);
    EXPECT((line->isHidden() && !field->property("mixed").toBool()), "one panel has one number, and no line");
    click(table, table->toScreen(w.middle(driven)), Qt::ControlModifier);
    REQUIRE((!line->isHidden() && field->text() == "1 to 2" && field->property("mixed").toBool()));
    EXPECT((!field->property("formula").toBool()), "a range is no formula");
    EXPECT((line->said(1.0) == "1 cm: plain" && line->said(2.0) == "2 cm: driven" && line->said(1.5) == "1.5 cm"),
           "a dot says which panels have its number");

    const auto step = w.window.session().editor().step();
    const auto press = [&](double value) { send(line, QEvent::MouseButtonPress, line->at(value), Qt::LeftButton, Qt::LeftButton, {}); };
    const auto pull = [&](double value) { send(line, QEvent::MouseMove, line->at(value), Qt::NoButton, Qt::LeftButton, {}); };
    const auto letGo = [&](double value) { send(line, QEvent::MouseButtonRelease, line->at(value), Qt::LeftButton, Qt::NoButton, {}); };
    press(1.0);
    letGo(1.0);
    EXPECT((of(plain) == 1.0 && of(driven) == 1.0), "a click on the first dot gives the smallest to all");
    EXPECT((line->isHidden() && field->text() == "1" && !field->property("mixed").toBool()), "and the field is the ordinary one again");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.window.session().editor().step() == step && of(driven) == 2.0 && !line->isHidden()), "in one undo step");

    press(2.0);
    letGo(2.0);
    EXPECT((of(plain) == 2.0 && of(driven) == 2.0), "the last dot gives the largest");
    w.window.shelf()->undo()->trigger();

    press(1.2);
    pull(1.4);
    EXPECT((of(plain) == 1.4 && of(driven) == 1.4 && !line->isHidden() && field->text() == "1.4"),
           "a pull along the line gives the numbers between, and the line stays while it lasts");
    pull(1.7);
    letGo(1.7);
    EXPECT((of(plain) == 1.7 && of(driven) == 1.7 && line->isHidden()), "until it is let go");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.window.session().editor().step() == step && of(plain) == 1.0 && of(driven) == 2.0), "a pull is one undo step");
}

TEST_CASE("the grain and the wear order of several panels are shown and given on a line as well",
          "[qt]") {
    const Table w;
    const PanelId plain = w.panel("plain");
    const PanelId driven = w.panel("driven");
    TableView* table = w.table();
    auto* editor = w.window.attributes();
    click(table, table->toScreen(w.middle(plain)));
    type(editor->grain(), "45");
    type(editor->wearOrder(), "3");
    click(table, table->toScreen(w.middle(driven)), Qt::ControlModifier);
    EXPECT((editor->grain()->text() == "0 to 45" && editor->wearOrder()->text() == "0 to 3"), "each field shows its range");
    for (ValueLine* line : editor->findChildren<ValueLine*>()) {
        if (line->isHidden()) {
            continue;
        }
        line->resize(218, 18);
        const bool grain = line->parentWidget() == editor->grain()->parentWidget();
        const QPointF at = line->at(grain ? 45.0 : 1.2);
        send(line, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(line, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    }
    EXPECT((w.doc().grainOf(plain) == 45.0 && w.doc().grainOf(driven) == 45.0), "a dot gives its grain to both");
    EXPECT((w.doc().get(plain).wearOrder == 1 && w.doc().get(driven).wearOrder == 1), "between the dots a wear order is a whole number");
}

TEST_CASE("Shift- or Ctrl-click adds a panel to the selection or takes it out; a box selects the panels it touches",
          "[qt]") {
    Table w;
    Document row;
    for (int i = 0; i < 3; ++i) {
        const PanelId panel = row.add(Panel{.name = std::string(1, static_cast<char>('a' + i)), .at = {40.0 * i, 0.0}});
        row.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
    w.window.open(std::move(row), "row");
    w.window.tick();
    TableView* table = w.table();
    const PanelId a = w.panel("a");
    const PanelId b = w.panel("b");
    const PanelId c = w.panel("c");
    const auto at = [&](PanelId panel) { return table->toScreen(w.middle(panel)); };
    const auto where = [&](double x, double y) { return table->toScreen({x, y}); };

    click(table, at(a));
    click(table, at(b), Qt::ControlModifier);
    EXPECT((w.window.selection().panel == b && w.window.selection().panels().size() == 2), "Ctrl-click adds a panel; it is the one shown");
    click(table, at(b), Qt::ControlModifier);
    EXPECT((w.window.selection().panel == a && w.window.selection().panels().size() == 1), "Ctrl-click on a selected panel takes it out");
    drag(table, at(a), by(at(a), table, 0, 12), Qt::ControlModifier);
    EXPECT((w.window.selection().panel == a && w.doc().get(a).at.y > 5.0), "Ctrl-drag on a selected panel moves it and keeps it selected");
    w.window.shelf()->undo()->trigger();
    click(table, at(b));
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{b}), "a plain click selects only that panel");
    click(table, at(a), Qt::ShiftModifier);
    EXPECT((w.window.selection().panels().size() == 2), "Shift-click adds a panel, as Ctrl-click does");
    click(table, at(a));
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{a}), "a plain click on one of several selected panels selects only it");
    click(table, at(b));

    // A box on empty table, with a panel chosen, is for its corners; with Ctrl it is for panels.
    drag(table, where(-5, 14), where(45, -4), Qt::ControlModifier);
    EXPECT((w.window.selection().panels().size() == 2 && w.window.selection().panel != c),
           "a box with Ctrl adds the panels it touches (a and b)");
    drag(table, where(75, 14), where(85, -4), Qt::ControlModifier);
    EXPECT((w.window.selection().panels().size() == 3), "another box with Ctrl adds the next");
    click(table, where(-1000, -1000));
    EXPECT((w.window.selection().panels().empty()), "a click on empty table chooses nothing");
    drag(table, where(-5, 14), where(45, -4));
    EXPECT((w.window.selection().panels().size() == 2 && w.window.selection().panel != c),
           "with nothing chosen, a plain box selects the panels it touches");
    drag(table, where(-20, 30), where(-10, 20));
    EXPECT((w.window.selection().panels().empty()), "a box over nothing chooses nothing, as a click on empty table does");

    // Several panels at once: copy, paste and delete.
    w.window.select(a);
    click(table, at(c), Qt::ControlModifier);
    REQUIRE(w.window.selection().panels().size() == 2);
    pressKey(table, Qt::Key_C, Qt::ControlModifier);
    EXPECT((w.window.helpLine().contains("Copied 2 panels")), "Ctrl+C says how many panels it copied");
    moveOver(table, where(300, 100));
    pressKey(table, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(w.doc().panels().size() == 5);
    EXPECT((w.window.selection().panels().size() == 2 && w.window.selection().panel == w.doc().panels()[3]),
           "Ctrl+V pastes both, selected");
    EXPECT((std::abs(w.doc().get(w.doc().panels()[4]).at.x - w.doc().get(w.doc().panels()[3]).at.x - 80.0) < 0.1),
           "as far apart as the originals");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 3), "the paste is one undo step");

    w.window.select(a);
    click(table, at(c), Qt::ControlModifier);
    pressKey(table, Qt::Key_Delete);
    EXPECT((w.doc().panels().size() == 1 && w.doc().contains(b) && w.window.selection().panels().empty()),
           "Delete takes both selected panels");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 3), "one undo brings both back");
}

namespace {

// Three panels, 20 by 10 cm each, at x = 0, 40 and 80.
void openRow(Table& w) {
    Document row;
    for (int i = 0; i < 3; ++i) {
        const PanelId panel = row.add(Panel{.name = std::string(1, static_cast<char>('a' + i)), .at = {40.0 * i, 0.0}});
        row.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
    w.window.open(std::move(row), "row");
    w.window.tick();
}

// Where a panel's own middle is on the table, turned and placed.
Vec2 tableMiddle(const Table& w,
                 PanelId panel) {
    const std::optional<Bounds> box = bounds(w.window.session().editor().shapes()[panel]);
    const Panel& placed = w.doc().get(panel);
    const Vec2 own = turned(Vec2{(box->min.x + box->max.x) / 2, (box->min.y + box->max.y) / 2}, placed.angle);
    return placed.at + own;
}

}  // namespace

TEST_CASE("several selected panels are dragged together, as one undo step; a click on one selects it alone",
          "[qt]") {
    Table w;
    openRow(w);
    TableView* table = w.table();
    const PanelId a = w.panel("a");
    const PanelId b = w.panel("b");
    const PanelId c = w.panel("c");
    const auto at = [&](PanelId panel) { return table->toScreen(w.middle(panel)); };
    const Panel aWas = w.doc().get(a);
    const Panel bWas = w.doc().get(b);
    const Panel cWas = w.doc().get(c);

    drag(table, table->toScreen({-5, 14}), table->toScreen({45, -4}));
    REQUIRE(w.window.selection().panels().size() == 2);
    drag(table, at(a), by(at(a), table, 12, -4));
    EXPECT((std::abs(w.doc().get(a).at.x - aWas.at.x - 12.0) < 0.2 && std::abs(w.doc().get(a).at.y - aWas.at.y + 4.0) < 0.2),
           "the panel dragged moves with the pointer");
    EXPECT((std::abs(w.doc().get(b).at.x - bWas.at.x - 12.0) < 0.2 && std::abs(w.doc().get(b).at.y - bWas.at.y + 4.0) < 0.2),
           "and the other selected panel moves as far");
    EXPECT((w.doc().get(c).at.x == cWas.at.x && w.doc().get(c).at.y == cWas.at.y), "one that is not selected stays");
    EXPECT((w.window.selection().panels().size() == 2), "the drag leaves them selected");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(a).at.x == aWas.at.x && w.doc().get(b).at.x == bWas.at.x && w.doc().get(b).at.y == bWas.at.y),
           "one undo puts both back");

    drag(table, at(b), by(at(b), table, 7.3, 2.1), Qt::ControlModifier);
    EXPECT((w.window.selection().panels().size() == 2 && w.doc().get(b).at.x != bWas.at.x && w.doc().get(a).at.x != aWas.at.x),
           "Ctrl-dragging one of them moves both too, and keeps them selected");
    w.window.shelf()->undo()->trigger();

    // Shift holds the group to the axis the pointer first moved along.
    drag(table, at(a), by(at(a), table, 3, 9), Qt::ShiftModifier);
    EXPECT((w.doc().get(a).at.x == aWas.at.x && w.doc().get(b).at.x == bWas.at.x && std::abs(w.doc().get(a).at.y - aWas.at.y - 9.0) < 0.2 &&
            std::abs(w.doc().get(b).at.y - bWas.at.y - 9.0) < 0.2),
           "with Shift they all go up, and not sideways at all");
    EXPECT((w.window.selection().panels().size() == 2), "and stay selected");
    w.window.shelf()->undo()->trigger();

    // Move has no gizmo on the table: dragging one of them moves them all.
    choose(w, Tool::Move);
    REQUIRE(!table->gizmo());
    drag(table, at(a), by(at(a), table, 4, 0));
    EXPECT((std::abs(w.doc().get(a).at.x - aWas.at.x - 4.0) < 0.2 && std::abs(w.doc().get(b).at.x - bWas.at.x - 4.0) < 0.2),
           "with Move, dragging one moves both");
    w.window.shelf()->undo()->trigger();
    choose(w, Tool::Select);

    click(table, at(a));
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{a} && w.doc().get(a).at.x == aWas.at.x),
           "a click on a selected panel selects only it, and moves nothing");
}

TEST_CASE("several selected panels are turned and scaled together about the middle of the group, and duplicated with Ctrl+D",
          "[qt]") {
    Table w;
    openRow(w);
    TableView* table = w.table();
    const PanelId a = w.panel("a");
    const PanelId b = w.panel("b");
    drag(table, table->toScreen({-5, 14}), table->toScreen({45, -4}));
    REQUIRE(w.window.selection().panels().size() == 2);
    const Vec2 aMiddle = tableMiddle(w, a);
    const Vec2 bMiddle = tableMiddle(w, b);

    choose(w, Tool::Rotate);
    REQUIRE(table->gizmo());
    const QPointF pivot = table->toScreen(table->gizmo()->centre);
    drag(table, pivot + QPointF(session::tableRingPixels, 0.0), pivot + QPointF(0.0, -session::tableRingPixels), Qt::ControlModifier);
    EXPECT((std::abs(w.doc().get(a).angle - 90.0) < 1e-6 && std::abs(w.doc().get(b).angle - 90.0) < 1e-6), "both turn by the angle swept");
    const Vec2 aNow = tableMiddle(w, a);
    const Vec2 bNow = tableMiddle(w, b);
    EXPECT((std::abs(std::hypot(bNow.x - aNow.x, bNow.y - aNow.y) - std::hypot(bMiddle.x - aMiddle.x, bMiddle.y - aMiddle.y)) < 1e-6),
           "they stay as far apart as they were");
    EXPECT((std::abs((aNow.x + bNow.x) / 2 - 30.0) < 1e-6 && std::abs((aNow.y + bNow.y) / 2 - 5.0) < 1e-6),
           "turned about the middle of the group, which stays where it was");
    EXPECT((std::abs(aNow.x - 30.0) < 1e-6 && std::abs(aNow.y + 15.0) < 1e-6),
           "a quarter turn counter-clockwise: the left panel is now below");
    EXPECT((w.width(a) == 20.0), "turning is not shape");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(a).angle == 0.0 && w.doc().get(b).angle == 0.0 && std::abs(tableMiddle(w, a).x - aMiddle.x) < 1e-9),
           "one undo turns both back");

    choose(w, Tool::Scale);
    REQUIRE(table->gizmo());
    const QPointF centre = table->toScreen(table->gizmo()->centre);
    const QPointF end = table->toScreen(session::handleEnd(*table->gizmo(), session::TableHandle::AlongX));
    const QPointF unit = (end - centre) / session::tableArrowPixels;
    const std::size_t layers = w.doc().operations(a).size();
    drag(table, centre + unit * 60.0, centre + unit * 90.0);
    EXPECT((w.doc().operations(a).size() == layers && w.width(a) == 20.0 && w.window.helpLine().contains("evenly")),
           "pulled out one way, they are refused with a sentence, and nothing changes");

    // The middle of the gizmo scales evenly: 50 pixels to the right is half as big again.
    drag(table, centre, centre + QPointF(50.0, 0.0));
    EXPECT((std::abs(w.width(a) - 30.0) < 0.1 && std::abs(w.width(b) - 30.0) < 0.1 && w.doc().operations(a).size() == layers),
           "both are half as big again, and no layer is added");
    const Vec2 groupMiddle = *session::middleOfPanels(w.doc(), w.window.session().editor().shapes(), {a, b});
    EXPECT((std::abs(groupMiddle.x - 30.0) < 1e-6 && std::abs(groupMiddle.y - 5.0) < 1e-6), "the middle of the group stays where it was");
    EXPECT((w.doc().panels().size() == 3), "so far, three panels");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.width(a) == 20.0 && w.width(b) == 20.0), "one undo puts both back");

    pressKey(table, Qt::Key_D, Qt::ControlModifier);
    EXPECT((w.doc().panels().size() == 5 && w.window.selection().panels().size() == 2), "Ctrl+D copies both, and the copies are selected");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().panels().size() == 3), "one undo takes both copies away");
}

TEST_CASE("a box dragged with one panel selected takes its corners if it touches only that panel, and panels otherwise",
          "[qt]") {
    Table w;
    openRow(w);
    TableView* table = w.table();
    const PanelId a = w.panel("a");
    const PanelId b = w.panel("b");
    w.window.select(a);
    // Pressed outside, over a's right side and not touching b (which starts at x = 40).
    drag(table, table->toScreen({15, 14}), table->toScreen({25, -4}));
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{a} && w.window.selection().corners.size() == 2),
           "touching only the selected panel: its two corners");
    // Touching the selected panel and the next one: panels, a and b, whatever was selected.
    drag(table, table->toScreen({15, 14}), table->toScreen({45, -4}));
    EXPECT((w.window.selection().panels().size() == 2 && w.window.selection().corners.empty()),
           "touching a second panel too: both panels are selected");
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{b, a} || w.window.selection().panels() == std::vector<PanelId>{a, b}),
           "and only those two");
}

namespace {

// The picture's pixel at a place in the widget, which the picture may have in more pixels.
QColor pixelAt(const QImage& picture,
               QPointF at) {
    const double ratio = picture.devicePixelRatio();
    return picture.pixelColor(static_cast<int>(std::lround(at.x() * ratio)), static_cast<int>(std::lround(at.y() * ratio)));
}

bool reddish(const QColor& c) { return c.red() > c.green() + 30 && c.red() > c.blue() + 30; }
bool greenish(const QColor& c) { return c.green() > c.red() + 30 && c.green() > c.blue() + 30; }

}  // namespace

TEST_CASE("the origin is drawn on the grid, x in red and y in green, and moves with the view; without the grid it is not drawn",
          "[qt]") {
    Window w;
    w.window.open(Document{}, "empty");  // nothing to frame: the origin is in the middle of the table
    TableView* table = w.window.table();
    const QPointF origin = table->toScreen({0, 0});
    REQUIRE(table->rect().contains(origin.toPoint()));

    const auto xAxisAt = [&](QPointF at) { return pixelAt(table->grab().toImage(), QPointF(at.x() + 60, std::round(at.y()))); };
    const auto yAxisAt = [&](QPointF at) { return pixelAt(table->grab().toImage(), QPointF(std::round(at.x()), at.y() + 60)); };
    EXPECT((reddish(xAxisAt(origin))), "the line through (0, 0) along x is red");
    EXPECT((greenish(yAxisAt(origin))), "the line through (0, 0) along y is green");
    const QColor beside = pixelAt(table->grab().toImage(), origin + QPointF(60, 60));
    EXPECT((!reddish(beside) && !greenish(beside)), "the floor beside the axes is not coloured");

    // Panned with the right button: the axes follow the origin and leave where they were.
    send(table, QEvent::MouseButtonPress, {300, 300}, Qt::RightButton, Qt::RightButton, {});
    send(table, QEvent::MouseMove, {340, 340}, Qt::NoButton, Qt::RightButton, {});
    send(table, QEvent::MouseButtonRelease, {340, 340}, Qt::RightButton, Qt::NoButton, {});
    const QPointF moved = table->toScreen({0, 0});
    REQUIRE((std::abs(moved.x() - origin.x() - 40.0) < 1e-6 && std::abs(moved.y() - origin.y() - 40.0) < 1e-6));
    EXPECT((reddish(xAxisAt(moved)) && greenish(yAxisAt(moved))), "after panning, the axes are through the origin's new place");
    EXPECT((!reddish(pixelAt(table->grab().toImage(), QPointF(origin.x() + 60, std::round(origin.y()))))), "and no longer where they were");

    table->setGridShown(false);
    EXPECT((!reddish(xAxisAt(moved)) && !greenish(yAxisAt(moved))), "with the grid hidden the table is bare");
}

// ---- Files, the avatar, and random input ----

TEST_CASE("every sample saves and opens unchanged; a file that cannot be read says why",
          "[qt]") {
    Window w;
    // A folder of its own to write in, beside the program: a place that is
    // certainly writable (some machines keep programs from writing in the
    // system's temp folder), and gone again when the test is done.
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-samples-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("sample.twintail");
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        w.window.openSample(i);
        const std::string before = toText(w.doc());
        REQUIRE(w.window.saveAs(path));
        REQUIRE(w.window.openFile(path));
        EXPECT((toText(w.doc()) == before), std::string(session::samples()[i].name) + " saves and opens unchanged");
        EXPECT((w.window.session().editor().shapes().errors.empty()), "and evaluates without a problem");
    }
    const std::string kept = toText(w.doc());
    EXPECT((!w.window.openFile(folder.filePath("no such file.twintail")) && !w.window.helpLine().isEmpty()),
           "a missing file is refused, with why");
    EXPECT((toText(w.doc()) == kept), "and the open document stays");
    EXPECT((!w.window.saveAs(folder.filePath("no such folder/x.twintail")) && !w.window.helpLine().isEmpty()),
           "a place that cannot be written says why");
}

TEST_CASE("each sample opens on its avatar, found from any folder; one that cannot be read leaves the body",
          "[qt]") {
    Window w;
    const auto avatarName = [&] { return w.doc().avatar() ? w.doc().avatar()->name : std::string(); };
    EXPECT((avatarName() == "avatarV1.obj"), "the T-shirt is draped on the project's avatar");
    EXPECT((w.window.session().bodySurface().triangles.size() > 1000), "its surface is there");
    EXPECT((w.window.session().bodyReady()), "and ready to collide with soon after");
    EXPECT((w.window.outliner()->bodyShown() == "avatarV1.obj"), "the Outliner names it");

    const QString started = QDir::currentPath();
    QDir::setCurrent(QDir::tempPath());  // as when the program is started from its build folder
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        w.window.openSample(i);
        const char* avatar = session::samples()[i].avatar;
        EXPECT((avatar != nullptr && avatarName() == avatar), std::string(session::samples()[i].name) + " opens on its avatar");
        EXPECT((!w.window.isWindowModified()), "and is saved as it opens, avatar and all");
    }
    QDir::setCurrent(started);

    const std::shared_ptr<const Avatar> before = w.doc().avatar();
    EXPECT((!w.window.loadAvatar("no/such/avatar.obj") && !w.window.helpLine().isEmpty()), "a missing avatar file is refused, with why");
    EXPECT((w.doc().avatar() == before && !w.window.isWindowModified()), "and the body stays");
}

// ---- Unsaved changes ----

namespace {

// Whether a file dialog has been open for a moment. Closed while its thread that reads the folder still starts, on Windows
// it waits 5 seconds for that thread, which waits for it.
bool openForAMoment(QFileDialog* files) {
    static QPointer<QFileDialog> seen;
    static QElapsedTimer since;
    if (seen != files) {
        seen = files;
        since.start();
    }
    return since.elapsed() > 150;
}

// Answers the window's questions as they come, as a person would: clicks `with`
// in a message box, and closes a file dialog without choosing a file.
class Answering {
public:
    explicit Answering(QMessageBox::StandardButton with) {
        QObject::connect(&m_timer, &QTimer::timeout, [this, with] {
            QWidget* modal = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(modal)) {
                m_questions.push_back(box->text());
                if (QAbstractButton* button = box->button(with)) {
                    button->click();
                } else {
                    box->reject();  // a box without that button: the test sees what did not happen
                }
            } else if (auto* files = qobject_cast<QFileDialog*>(modal); files && openForAMoment(files)) {
                ++m_fileDialogs;
                m_fileFilters = files->nameFilters();
                files->reject();
            }
        });
        m_timer.start(0);
    }
    const QStringList& questions() const { return m_questions; }
    int fileDialogs() const { return m_fileDialogs; }
    const QStringList& fileFilters() const { return m_fileFilters; }  // of the last file dialog

private:
    QStringList m_questions;
    int m_fileDialogs = 0;
    QStringList m_fileFilters;
    QTimer m_timer;
};

void choose(Window& w,
            const char* menuItem) {
    auto* action = w.window.findChild<QAction*>(menuItem);
    REQUIRE(action != nullptr);
    action->trigger();
}

void setChest(Window& w,
              const QString& to) {
    type(w.window.parameters()->field(w.parameter("chest")), to);
}

}  // namespace

TEST_CASE("a changed pattern shows '*' and is asked about before New, Open, a sample and closing; Cancel keeps all of it",
          "[qt][slow]") {
    Window w;
    EXPECT((!w.window.isWindowModified() && w.window.windowTitle().startsWith("6. T-shirt body[*]")), "a sample just opened is saved");

    setChest(w, "100 cm");
    EXPECT(w.window.isWindowModified(), "a change shows the '*'");
    w.window.shelf()->undo()->trigger();
    EXPECT((!w.window.isWindowModified()), "undone, there is nothing to save");
    w.window.shelf()->redo()->trigger();
    EXPECT(w.window.isWindowModified(), "redone, there is");

    const std::string changed = toText(w.doc());
    for (const char* item : {"fileNew", "fileOpen", "fileSample0"}) {
        const Answering answer(QMessageBox::Cancel);
        choose(w, item);
        EXPECT((answer.questions().size() == 1 && answer.questions().front().startsWith("Save the changes to 6. T-shirt body before")),
               std::string(item) + " asks first");
        EXPECT((answer.fileDialogs() == 0 && toText(w.doc()) == changed && w.window.isWindowModified()),
               std::string(item) + " cancelled changes nothing");
    }
    {
        const Answering answer(QMessageBox::Cancel);
        EXPECT((!w.window.close()), "closing is cancelled");
        EXPECT((answer.questions().size() == 1 && w.window.isVisible() && toText(w.doc()) == changed),
               "and the window stays with its pattern");
    }
    {
        // Save, in a pattern that has no file yet, asks for one; that cancelled, everything is kept.
        const Answering answer(QMessageBox::Save);
        choose(w, "fileNew");
        EXPECT((answer.questions().size() == 1 && answer.fileDialogs() == 1), "Save asks where");
        EXPECT((toText(w.doc()) == changed && w.window.isWindowModified()), "and with no file chosen nothing is left behind");
    }
    {
        const Answering answer(QMessageBox::Discard);
        choose(w, "fileSample0");
        EXPECT((answer.questions().size() == 1 && w.window.windowTitle().startsWith(session::samples()[0].name)),
               "Don't Save opens the sample");
        EXPECT((!w.window.isWindowModified()), "which is saved");
    }
    {
        const Answering answer(QMessageBox::Cancel);
        choose(w, "fileNew");
        EXPECT((answer.questions().empty() && w.doc().panels().empty() && w.window.windowTitle().startsWith("untitled[*]")),
               "with nothing unsaved, New asks nothing");
        EXPECT((!w.window.isWindowModified()), "and an empty pattern is saved");
        EXPECT((w.window.close() && answer.questions().empty()), "nor does closing it");
    }
}

TEST_CASE("a saved pattern is offered by Open, opens, and is saved where it is",
          "[qt][slow]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-opened-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("mine.twintail");
    setChest(w, "104 cm");
    const std::string text = toText(w.doc(), w.window.session().state());
    {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(text.data(), static_cast<qint64>(text.size())) == static_cast<qint64>(text.size()));
    }
    {
        const Answering answer(QMessageBox::Discard);
        choose(w, "fileOpen");
        EXPECT((answer.fileDialogs() == 1 && answer.fileFilters() == QStringList{"Patterns (*.twintail)"}), "Open offers pattern files");
    }
    w.window.openSample(0);
    REQUIRE(w.window.openFile(path));
    EXPECT((asNumber(w.doc().get(w.parameter("chest")).value) == 104.0 && w.window.windowTitle().startsWith("mine[*]")),
           "it opens as it was saved");

    setChest(w, "108 cm");
    choose(w, "fileSave");
    QFile saved(path);
    REQUIRE(saved.open(QIODevice::ReadOnly));
    EXPECT((!w.window.isWindowModified() && QString::fromUtf8(saved.readAll()).contains("108")), "Save writes to the same file");
}

TEST_CASE("saved as a file, the pattern takes its name and loses the '*'; Save in the question writes it before going on",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-saving-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("mine.twintail");
    setChest(w, "100 cm");
    REQUIRE(w.window.saveAs(path));
    EXPECT((!w.window.isWindowModified() && w.window.windowTitle().startsWith("mine[*]")), "saved, and named after its file");

    setChest(w, "104 cm");
    EXPECT(w.window.isWindowModified(), "changed again");
    {
        const Answering answer(QMessageBox::Cancel);
        choose(w, "fileSave");
        EXPECT((!w.window.isWindowModified() && answer.fileDialogs() == 0 && answer.questions().empty()),
               "Save writes to the same file without asking");
    }
    setChest(w, "108 cm");
    {
        const Answering answer(QMessageBox::Save);
        choose(w, "fileNew");
        EXPECT((answer.questions().size() == 1 && answer.fileDialogs() == 0 && w.doc().panels().empty()),
               "saved to its file, then the new pattern");
    }
    REQUIRE(w.window.openFile(path));
    w.window.tick();
    EXPECT((w.window.parameters()->field(w.parameter("chest"))->text() == "108"), "what was saved is in the file");
    EXPECT((!w.window.isWindowModified() && w.window.windowTitle().startsWith("mine[*]")), "and a file just opened is saved");

    // A file that cannot be written keeps the '*', and the pattern.
    setChest(w, "110 cm");
    EXPECT((!w.window.saveAs(folder.filePath("no such folder/x.twintail")) && w.window.isWindowModified()), "not saved, still unsaved");
    const Answering answer(QMessageBox::Discard);
    EXPECT((w.window.close() && !w.window.isVisible()), "Don't Save closes");
    QCoreApplication::processEvents();
    EXPECT((answer.questions().size() == 1), "asked once");
}

// ---- The avatar in the document ----

namespace {

// A cube 20 cm across standing on the floor, as an OBJ file in `folder`.
QString cubeFile(const QTemporaryDir& folder) {
    const QString path = folder.filePath("cube.obj");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("v -10 0 -10\nv 10 0 -10\nv 10 20 -10\nv -10 20 -10\nv -10 0 10\nv 10 0 10\nv 10 20 10\nv -10 20 10\n"
               "f 5 6 7 8\nf 2 1 4 3\nf 6 2 3 7\nf 1 5 8 4\nf 8 7 3 4\nf 1 2 6 5\n");
    return path;
}

}  // namespace

TEST_CASE("another avatar is an undo step; Ctrl+Z brings back the one before, and the drape on it",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-avatars-XXXXXX");
    REQUIRE(folder.isValid());
    const QString cube = cubeFile(folder);
    const std::size_t points = w.window.session().bodySurface().points.size();
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 20; ++i) {
        w.window.tick();
    }
    const double time = w.window.session().cloth().state->time;

    REQUIRE(w.window.loadAvatar(cube));
    EXPECT((!w.window.shelf()->simulate()->isChecked()), "Play is up: on another body the cloth starts again");
    w.waitForTheBody();
    EXPECT((w.window.session().bodySurface().points.size() == 8 && w.window.outliner()->bodyShown() == "cube.obj"), "the cube is the body");
    EXPECT((!w.window.session().clothShown() && w.window.isWindowModified()), "the pattern has changed");

    REQUIRE(w.window.loadAvatar(cube));
    w.window.shelf()->undo()->trigger();
    w.waitForTheBody();
    EXPECT((w.window.session().bodySurface().points.size() == points && w.window.outliner()->bodyShown() == "avatarV1.obj"),
           "one undo goes back, the cube loaded twice being one step");
    EXPECT((w.window.session().clothShown() && w.window.session().cloth().state->time == time), "with the drape that hung on that body");
    EXPECT((w.window.isWindowModified()), "which was never saved");
    REQUIRE(w.window.saveAs(folder.filePath("draped.twintail")));
    REQUIRE(w.window.loadAvatar(cube));
    w.waitForTheBody();
    w.window.shelf()->undo()->trigger();
    w.waitForTheBody();
    EXPECT((!w.window.isWindowModified()), "saved, then changed and undone, the pattern and its drape are the saved ones");

    // Undone while the cloth plays, it stands still: Play is up.
    w.window.shelf()->redo()->trigger();
    w.waitForTheBody();
    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((!w.window.shelf()->simulate()->isChecked() && !w.window.session().simulating()), "Play is up after an undo of the avatar");
}

TEST_CASE("Play pressed while a new avatar is worked out says so, and the cloth starts by itself when it is ready",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-waiting-XXXXXX");
    REQUIRE(folder.isValid());
    // A box 4 m across, under the panels: large, so that working it out takes a moment.
    const QString path = folder.filePath("large.obj");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("v -200 0 -200\nv 200 0 -200\nv 200 60 -200\nv -200 60 -200\nv -200 0 200\nv 200 0 200\nv 200 60 200\nv -200 60 200\n"
               "f 5 6 7 8\nf 2 1 4 3\nf 6 2 3 7\nf 1 5 8 4\nf 8 7 3 4\nf 1 2 6 5\n");
    file.close();
    auto* bar = w.window.statusBar()->findChild<QProgressBar*>("bodyProgress");
    REQUIRE(bar != nullptr);
    EXPECT(!bar->isVisible(), "no bar while there is nothing to wait for");
    REQUIRE(w.window.loadAvatar(path));
    w.window.tick();
    REQUIRE(!w.window.session().bodyReady());
    EXPECT((bar->isVisible() && bar->value() >= 0 && bar->value() <= 100 && bar->text().startsWith("Preparing the avatar")),
           "a bar in the status line shows how far it is");

    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    EXPECT((w.window.shelf()->simulate()->isChecked() && w.window.session().simulating()), "Play stays down");
    EXPECT(!w.window.session().clothShown(), "the cloth waits");
    EXPECT((w.window.helpLine().contains("avatar") && !w.window.helpLine().startsWith("Playing")), "and the help line says what for");
    w.waitForTheBody();
    EXPECT(!bar->isVisible(), "ready: the bar goes");
    for (int i = 0; i < 10; ++i) {
        w.window.tick();
    }
    EXPECT((w.window.session().clothShown() && w.window.session().cloth().state->time > 0.0), "then it plays, with no second press");
    EXPECT(w.window.helpLine().startsWith("Playing"), "and says so");

    // Pressed again while the next is worked out, and let go: nothing starts.
    w.window.shelf()->undo()->trigger();  // the Play
    w.window.shelf()->undo()->trigger();  // the avatar
    w.waitForTheBody();
    w.window.shelf()->redo()->trigger();
    w.window.tick();
    REQUIRE(!w.window.session().bodyReady());
    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    w.window.shelf()->simulate()->setChecked(false);
    w.waitForTheBody();
    w.window.tick();
    EXPECT((!w.window.session().simulating() && !w.window.helpLine().startsWith("Playing")), "taken back, it stays back");
}

TEST_CASE("the file holds the avatar: it opens on its body wherever it is, with the OBJ file gone",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-onefile-XXXXXX");
    REQUIRE(folder.isValid());
    const QString cube = cubeFile(folder);
    const QString onCube = folder.filePath("on a cube.twintail");
    const QString onAvatar = folder.filePath("on the avatar.twintail");
    REQUIRE(w.window.saveAs(onAvatar));
    const Avatar project = *w.doc().avatar();
    REQUIRE(w.window.loadAvatar(cube));
    REQUIRE(w.window.saveAs(onCube));
    REQUIRE(QFile::remove(cube));

    REQUIRE(w.window.openFile(onAvatar));
    w.waitForTheBody();
    EXPECT((w.doc().avatar() && *w.doc().avatar() == project), "the project's avatar, every point of it, out of the file");
    EXPECT((w.window.session().bodySurface().triangles.size() == project.surface.triangles.size()), "and it is the body");
    REQUIRE(w.window.openFile(onCube));
    w.waitForTheBody();
    EXPECT((w.window.session().bodySurface().points.size() == 8 && w.window.outliner()->bodyShown() == "cube.obj"),
           "the other opens on the cube, whose OBJ file is gone");
    EXPECT((!w.window.isWindowModified()), "and is saved as it opens");

    // A new pattern, and a file from before avatars were saved, take the body that is shown.
    const std::shared_ptr<const Avatar> shown = w.doc().avatar();
    choose(w, "fileNew");
    EXPECT((w.doc().avatar() == shown && !w.window.isWindowModified()), "New keeps the body");
    Document old;
    old.add(old.add(Panel{.name = "old"}), Rect{.width = 10_cm, .height = 10_cm});
    const QString older = folder.filePath("older.twintail");
    REQUIRE(save(old, older.toStdString()).empty());
    REQUIRE(w.window.openFile(older));
    EXPECT((w.doc().avatar() == shown && !w.window.isWindowModified()), "so does a file that names none, and it opens saved");
}

// ---- Choosing how an avatar's file is read ----

namespace {

// A box in metres, off the middle and off the floor, as an OBJ file in `folder`:
// 0.5 wide, 1.75 high, 0.3 deep.
QString metresFile(const QTemporaryDir& folder) {
    const QString path = folder.filePath("metres.obj");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("v 1 -0.5 2\nv 1.5 -0.5 2\nv 1.5 1.25 2\nv 1 1.25 2\nv 1 -0.5 2.3\nv 1.5 -0.5 2.3\nv 1.5 1.25 2.3\nv 1 1.25 2.3\n"
               "f 5 6 7 8\nf 2 1 4 3\nf 6 2 3 7\nf 1 5 8 4\nf 8 7 3 4\nf 1 2 6 5\n");
    return path;
}

// The dialog that is open after choosing a file, and its parts.
struct Choosing {
    AvatarDialog* dialog;
    ValueField *scale, *height;
    QComboBox *unit, *up, *facing;
    QPushButton *ok, *cancel;
    explicit Choosing(Window& w) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // one that was closed is gone
        dialog = w.window.findChild<AvatarDialog*>("avatarImport");
        REQUIRE(dialog != nullptr);
        REQUIRE(dialog->isVisible());
        scale = dialog->findChild<ValueField*>("avatarScale");
        height = dialog->findChild<ValueField*>("avatarHeight");
        unit = dialog->findChild<QComboBox*>("avatarUnit");
        up = dialog->findChild<QComboBox*>("avatarUp");
        facing = dialog->findChild<QComboBox*>("avatarFacing");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        REQUIRE((scale && height && unit && up && facing && buttons));
        ok = buttons->button(QDialogButtonBox::Ok);
        cancel = buttons->button(QDialogButtonBox::Cancel);
    }
    // As a person picks from a list.
    static void pick(QComboBox* list,
                     const QString& text) {
        const int at = list->findText(text);
        REQUIRE(at >= 0);
        list->setCurrentIndex(at);
    }
    QStringList facings() const {
        QStringList all;
        for (int i = 0; i < facing->count(); ++i) {
            all << facing->itemText(i);
        }
        return all;
    }
};

// How high and how low points reach, in cm.
template <class Points>
std::pair<double, double> reachOf(const Points& points) {
    double low = 1e30;
    double high = -1e30;
    for (const auto& p : points) {
        low = std::min<double>(low, p.y), high = std::max<double>(high, p.y);
    }
    return {low, high};
}
std::pair<double, double> reach(const Document& doc) {
    REQUIRE(doc.avatar());
    return reachOf(doc.avatar()->surface.points);
}
// The body the 3D view is given to draw.
std::pair<double, double> shown(Window& w) { return reachOf(w.window.session().shownBody().points); }

}  // namespace

TEST_CASE("choosing an avatar's file shows it in 3D beside a dialog with a guess; Cancel changes nothing, OK is one undo step",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-import-XXXXXX");
    REQUIRE(folder.isValid());
    const QString file = metresFile(folder);
    const std::shared_ptr<const Avatar> before = w.doc().avatar();
    const double was = shown(w).second;
    w.window.shelf()->simulate()->setChecked(true);
    const std::uint64_t played = w.window.session().editor().step();

    w.window.chooseAvatar(file);
    {
        const Choosing choosing(w);
        EXPECT((choosing.unit->currentText() == "m" && choosing.scale->text() == "100" && choosing.height->text() == "175"),
               "1.75 high: metres, as it is, a body of 175 cm");
        EXPECT((choosing.up->currentText() == "Y" && choosing.facing->currentText() == "Z"), "y up, facing +z");
        EXPECT((w.window.session().previewingBody() && w.window.session().shownBody().points.size() == 8),
               "the file's body is shown in 3D");
        EXPECT_NEAR(shown(w).first, 0.0, "standing on the floor");
        EXPECT_NEAR(shown(w).second, 175.0, "as tall as it would be");
        EXPECT((w.doc().avatar() == before && !w.window.isWindowModified()), "and nothing is put on while it is chosen");
        EXPECT(!w.window.shelf()->simulate()->isChecked(), "the cloth waits");
        choosing.cancel->click();
    }
    EXPECT((!w.window.session().previewingBody() && shown(w).second == was), "cancelled: the avatar is shown again");
    EXPECT((w.doc().avatar() == before && !w.window.isWindowModified() && w.window.session().editor().step() == played), "nothing at all");
    EXPECT(w.window.shelf()->simulate()->isChecked(), "and the cloth plays on");

    w.window.chooseAvatar(file);
    Choosing(w).ok->click();
    w.waitForTheBody();
    EXPECT((w.window.outliner()->bodyShown() == "metres.obj" && w.window.isWindowModified()), "put on");
    EXPECT((!w.window.session().previewingBody() && w.window.session().bodySurface().points.size() == 8), "it is the body");
    EXPECT(!w.window.shelf()->simulate()->isChecked(), "on another body the cloth starts again");
    EXPECT_NEAR(reach(w.doc()).first, 0.0, "standing on the floor");
    EXPECT_NEAR(reach(w.doc()).second, 175.0, "175 cm tall");
    EXPECT((w.doc().avatar()->readAs.unit == 100.0 && w.doc().avatar()->readAs.moved != Vec3{}), "and how its file was read is kept");
    double middle = 0.0;
    for (const Vec3& p : w.doc().avatar()->surface.points) {
        middle += p.x;
    }
    EXPECT_NEAR(middle, 0.0, "in the middle");

    w.window.shelf()->undo()->trigger();
    w.waitForTheBody();
    EXPECT((w.doc().avatar() == before && w.window.session().editor().step() == played), "one step back, to the Play before it");
}

TEST_CASE("in the avatar dialog the unit is how the file is read; a scale or a height resizes the body and leaves the unit",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-scale-XXXXXX");
    REQUIRE(folder.isValid());
    const std::shared_ptr<const Avatar> before = w.doc().avatar();
    w.window.chooseAvatar(metresFile(folder));
    const Choosing choosing(w);

    type(choosing.height, "180");
    EXPECT((choosing.height->text() == "180" && choosing.scale->text() == "102.9" && choosing.unit->currentText() == "m"),
           "a height typed: the scale follows, the unit stays");
    EXPECT_NEAR(shown(w).second, 180.0, "and the 3D view with it");
    type(choosing.scale, "200");
    EXPECT((choosing.height->text() == "350" && choosing.scale->text() == "200" && choosing.unit->currentText() == "m"), "a scale typed");
    EXPECT_NEAR(shown(w).second, 350.0, "shown");
    type(choosing.scale, "100 %");
    Choosing::pick(choosing.unit, "cm");
    EXPECT((choosing.scale->text() == "100" && choosing.height->text() == "1.75"), "another unit: the file read in it");
    EXPECT((!choosing.height->refused() && !choosing.scale->refused()), "a small body is a body all the same");
    EXPECT_NEAR(shown(w).second, 1.75, "shown as small as that");
    Choosing::pick(choosing.unit, "inch");
    EXPECT(choosing.height->text() == "4.45", "inches");
    Choosing::pick(choosing.unit, "mm");
    type(choosing.height, "175 cm");
    EXPECT((choosing.unit->currentText() == "mm" && choosing.scale->text() == "100000"), "whatever the unit, the height can be typed");
    Choosing::pick(choosing.unit, "m");
    type(choosing.scale, "100");

    for (ValueField* field : {choosing.height, choosing.scale}) {
        for (const char* wrong : {"tall", "-3", "0", "1000000000000"}) {
            type(field, wrong);
            EXPECT(field->refused(), std::string("refused: ") + wrong);
            choosing.ok->click();
            EXPECT((choosing.dialog->isVisible() && w.doc().avatar() == before), "and OK waits");
        }
        EXPECT_NEAR(shown(w).second, 175.0, "what is shown stays");
        type(field, field == choosing.height ? "168 cm" : "100 %");
        EXPECT(!field->refused(), "until a number is typed");
        type(choosing.scale, "100 %");
        type(choosing.height, "175 cm");
    }

    EXPECT((choosing.facings() == QStringList{"Z", "X", "-Z", "-X"}), "with y up, a body faces along the floor");
    Choosing::pick(choosing.up, "Z");
    EXPECT((choosing.facings() == QStringList{"Y", "X", "-Y", "-X"}), "with z up, too");
    EXPECT(choosing.facing->currentText() == "-Y", "facing as such files usually do");
    EXPECT(choosing.height->text() == "30", "the scale stays, so the height is the other side's");
    EXPECT_NEAR(shown(w).second, 30.0, "shown lying down");
    type(choosing.height, "170");
    Choosing::pick(choosing.facing, "X");
    choosing.ok->click();
    w.waitForTheBody();
    REQUIRE(w.doc().avatar());
    const AvatarImport& read = w.doc().avatar()->readAs;
    EXPECT((read.up == Axis::Z && read.facing == Axis::X && read.unit == 100.0), "the axes and the unit as chosen");
    EXPECT_NEAR(read.rescale, 170.0 / 30.0, "the scale that makes it 170 cm");
    EXPECT_NEAR(reach(w.doc()).first, 0.0, "on the floor");
    EXPECT_NEAR(reach(w.doc()).second, 170.0, "that tall");
}

TEST_CASE("while an avatar is chosen only the dialog and the 3D camera take the hand; closing it gives the window back",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-held-XXXXXX");
    REQUIRE(folder.isValid());
    const QString file = metresFile(folder);
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.shelf()->layout(ViewLayout::TableOnly)->trigger();
    const std::string pattern = toText(w.doc());
    auto* open = w.window.findChild<QAction*>("fileNew");
    REQUIRE(open != nullptr);

    w.window.chooseAvatar(file);
    EXPECT(w.window.viewLayout() == ViewLayout::SideBySide, "the 3D view is brought up: the body is seen there");
    EXPECT((!w.window.table()->isEnabled() && !w.window.menuBar()->isEnabled() && !w.window.outliner()->isEnabled() &&
            !w.window.parameters()->isEnabled() && !w.window.attributes()->isEnabled()),
           "the table, the menus and the docks wait");
    EXPECT((!open->isEnabled() && !w.window.shelf()->simulate()->isEnabled() && !w.window.shelf()->action(Tool::Move)->isEnabled()),
           "and so do their keys");
    EXPECT(w.window.space()->isEnabled(), "the 3D view does not");
    EXPECT(!w.window.space()->gizmo(), "with nothing to take hold of");
    w.window.tick();
    EXPECT(!w.window.shelf()->undo()->isEnabled(), "a frame changes nothing of that");
    // What the 3D view reports meanwhile is not acted on.
    emit w.window.space()->panelClicked(std::nullopt, session::Pick::Replace);
    emit w.window.space()->gestured(session::MoveInSpace{front, {10, 0, 0}, session::DragPhase::Begin});
    for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Space, Qt::Key_W}) {
        emit w.window.space()->keyed(QKeyCombination(key));
    }
    EXPECT((toText(w.doc()) == pattern && w.window.selection().panel == front && !w.window.shelf()->simulate()->isChecked()),
           "the pattern and the choice stay");

    emit w.window.space()->keyed(QKeyCombination(Qt::Key_Escape));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT((!w.window.findChild<AvatarDialog*>("avatarImport") && !w.window.session().previewingBody()), "Escape in the 3D view cancels");
    EXPECT((w.window.table()->isEnabled() && w.window.menuBar()->isEnabled() && w.window.outliner()->isEnabled() &&
            w.window.parameters()->isEnabled() && open->isEnabled() && w.window.shelf()->simulate()->isEnabled()),
           "and the window is given back");
    EXPECT(!w.window.shelf()->undo()->isEnabled(), "as it was: nothing to undo");
    EXPECT(w.window.viewLayout() == ViewLayout::TableOnly, "in the layout it had");

    // Choosing another file, or another document, ends the choosing first.
    w.window.chooseAvatar(file);
    w.window.chooseAvatar(file);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT(w.window.findChildren<AvatarDialog*>().size() == 1, "one dialog at a time");
    w.window.openSample(0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT((!w.window.findChild<AvatarDialog*>("avatarImport") && !w.window.session().previewingBody() && open->isEnabled() &&
            w.window.table()->isEnabled()),
           "another document: no dialog, no preview, and the window is usable");
    w.window.chooseAvatar(file);
    EXPECT((w.window.close() && !w.window.session().previewingBody()), "and it closes");
}

TEST_CASE("each file dialog starts in the folder of the last file of its kind, also the next time the program runs",
          "[qt][slow]") {
    application();  // the folders below are beside the program
    QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-folder-XXXXXX");
    REQUIRE(folder.isValid());
    const QString settings = folder.filePath("settings.ini");
    for (const char* name : {"patterns", "bodies", "exports"}) {
        REQUIRE(QDir(folder.path()).mkdir(name));
    }
    const auto sub = [&](const char* name) { return QDir(folder.filePath(name)).canonicalPath(); };
    const QString patterns = sub("patterns");
    const QString bodies = sub("bodies");
    const QString exports = sub("exports");
    const QString cube = bodies + "/cube.obj";
    REQUIRE(QFile::copy(cubeFile(folder), cube));
    const QString assets = QDir(QCoreApplication::applicationDirPath() + "/assets").canonicalPath();
    // Opens a menu item's file dialog and returns the folder it starts in and the name it offers, choosing nothing.
    struct Start {
        QString folder, name;
    };
    const auto startOf = [](Window& w, const char* menuItem) {
        Start start;
        QTimer look;
        QObject::connect(&look, &QTimer::timeout, [&] {
            if (auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget()); files && openForAMoment(files)) {
                start.folder = files->directory().canonicalPath();
                if (!files->selectedFiles().isEmpty()) {
                    start.name = QFileInfo(files->selectedFiles().front()).fileName();
                }
                files->reject();
            }
        });
        look.start(0);
        choose(w, menuItem);
        return start;
    };
    {
        Window w;
        w.window.keepSettingsIn(settings);
        EXPECT(startOf(w, "bodyAvatar").folder == assets, "at first, where the program's avatars are");

        w.window.chooseAvatar(cube);
        Choosing(w).cancel->click();
        EXPECT(startOf(w, "bodyAvatar").folder == bodies, "then where the last avatar was chosen, also if it was not put on");
        w.window.chooseAvatar("no/such/folder/avatar.obj");
        EXPECT(startOf(w, "bodyAvatar").folder == bodies, "a folder that is not there is not kept");

        REQUIRE(w.window.saveAs(patterns + "/shirt.twintail"));
        EXPECT(startOf(w, "fileOpen").folder == patterns, "Open starts where the pattern was saved");
        const Start again = startOf(w, "fileSaveAs");
        EXPECT((again.folder == patterns && again.name == "shirt.twintail"), "and so does Save as, with the pattern's name");
        const Start beside = startOf(w, "fileExportObj");
        EXPECT((beside.folder == patterns && beside.name == "shirt.obj"), "a first export is offered beside the pattern");
        REQUIRE(w.window.exportObj(exports + "/shirt.obj"));
        EXPECT(startOf(w, "fileExportObj").folder == exports, "then where the last one went");
        EXPECT((startOf(w, "fileOpen").folder == patterns && startOf(w, "bodyAvatar").folder == bodies), "each kind its own");
    }
    {
        Window w;
        w.window.keepSettingsIn(settings);
        EXPECT((startOf(w, "fileOpen").folder == patterns && startOf(w, "fileExportObj").folder == exports &&
                startOf(w, "bodyAvatar").folder == bodies),
               "the next run starts there too");
        // A new pattern's first Save is offered in the patterns' folder.
        choose(w, "fileNew");
        const Start first = startOf(w, "fileSave");
        EXPECT((first.folder == patterns && first.name == "untitled.twintail"), "with its name");
        REQUIRE(w.window.openFile(patterns + "/shirt.twintail"));
        EXPECT(startOf(w, "fileOpen").folder == patterns, "opening keeps it");
    }
    {
        Window w;
        EXPECT(startOf(w, "bodyAvatar").folder == assets, "a window that keeps no settings reads none");
        w.window.chooseAvatar(cube);
        Choosing(w).cancel->click();
        EXPECT(startOf(w, "bodyAvatar").folder == bodies, "and remembers for as long as it runs");
    }
    REQUIRE(QDir(bodies).removeRecursively());
    Window w;
    w.window.keepSettingsIn(settings);
    EXPECT(startOf(w, "bodyAvatar").folder == assets, "a folder that has gone since is not offered");
}

TEST_CASE("View > Instances in violet marks instances in 3D, is off at first and is remembered",
          "[qt]") {
    application();  // the folder below is beside the program
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-violet-XXXXXX");
    REQUIRE(folder.isValid());
    const QString settings = folder.filePath("settings.ini");
    // How many panels the 3D view draws violet; the trousers' left leg and left waistband are three instances.
    const auto violet = [](Window& w) {
        int count = 0;
        for (const render::Surface& surface : w.window.space()->scene()->surfaces) {
            if (surface.panel && surface.colour.blue > surface.colour.green + 0.1F) {
                ++count;
            }
        }
        return count;
    };
    {
        Window w;
        w.window.keepSettingsIn(settings);
        w.window.openSample(6);
        w.window.tick();
        auto* action = w.window.findChild<QAction*>("markInstances");
        REQUIRE(action != nullptr);
        EXPECT((!action->isChecked() && violet(w) == 0), "at first the legs look alike");
        choose(w, "markInstances");
        EXPECT((action->isChecked() && violet(w) == 3), "switched on, the instances are violet at once");
    }
    {
        Window w;
        w.window.keepSettingsIn(settings);
        w.window.openSample(6);
        w.window.tick();
        EXPECT(violet(w) == 3, "the next run has them violet too");
        choose(w, "markInstances");
        EXPECT((violet(w) == 0 && !w.window.isWindowModified()), "off again; the pattern is as it was saved");
    }
    Window w;
    w.window.keepSettingsIn(settings);
    EXPECT(!w.window.findChild<QAction*>("markInstances")->isChecked(), "and off is remembered");
}

TEST_CASE("an avatar file that cannot be read opens no dialog and says why",
          "[qt]") {
    Window w;
    const std::shared_ptr<const Avatar> before = w.doc().avatar();
    w.window.chooseAvatar("no/such/avatar.obj");
    EXPECT((!w.window.findChild<AvatarDialog*>("avatarImport") && !w.window.helpLine().isEmpty()), "no dialog, and why");
    EXPECT((w.doc().avatar() == before && !w.window.isWindowModified()), "and the body stays");
}

TEST_CASE("the '*' follows what the file holds: looking leaves it saved; the body's looks, hiding, freezing and the cloth do not",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    const session::Session& session = w.window.session();
    w.window.select(front);
    w.window.shelf()->action(Tool::Move)->trigger();
    w.window.shelf()->mesh()->setChecked(true);
    w.window.shelf()->layout(ViewLayout::SpaceOnly)->trigger();
    w.window.tick();
    EXPECT((!w.window.isWindowModified()), "selecting, tools, the mesh and the views are not in the file");

    w.window.showBodySeeThrough(true);
    EXPECT(w.window.isWindowModified(), "the body see-through is");
    w.window.showBodySeeThrough(false);
    EXPECT((!w.window.isWindowModified()), "and solid again it is as saved");
    w.window.showBody(false);
    EXPECT(w.window.isWindowModified(), "so is a hidden body");
    w.window.showBody(true);
    emit w.window.outliner()->panelShownChanged(front, false);
    EXPECT(w.window.isWindowModified(), "a hidden panel");
    emit w.window.outliner()->panelShownChanged(front, true);
    emit w.window.outliner()->panelActiveChanged(front, false);
    EXPECT(w.window.isWindowModified(), "a frozen one");
    emit w.window.outliner()->panelActiveChanged(front, true);
    const SeamId seam = w.doc().seams().front();
    emit w.window.outliner()->seamShownChanged(seam, false);
    EXPECT(w.window.isWindowModified(), "a hidden seam");
    emit w.window.outliner()->seamShownChanged(seam, true);
    EXPECT((!w.window.isWindowModified()), "each put back, nothing has changed");

    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();
    EXPECT((session.clothShown() && w.window.isWindowModified()), "cloth that has fallen is a change");
    {
        const Answering answer(QMessageBox::Cancel);
        EXPECT((!w.window.close() && answer.questions().size() == 1), "asked about before it is lost");
    }
    w.window.shelf()->reset()->trigger();
    w.window.tick();
    EXPECT((!w.window.isWindowModified()), "reset, the garment is as saved");

    emit w.window.space()->gestured(session::MoveInSpace{front, {5.0, 0.0, 0.0}, session::DragPhase::Begin});
    emit w.window.space()->gestured(session::MoveInSpace{front, {5.0, 0.0, 0.0}, session::DragPhase::End});
    w.window.tick();
    EXPECT(w.window.isWindowModified(), "where a panel stands is part of the pattern");
    w.window.shelf()->undo()->trigger();
    EXPECT((!w.window.isWindowModified()), "and undone it is as saved");
}

TEST_CASE("a file opens as it was left: the drape, what is frozen and hidden, and the body's looks",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-left-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("left.twintail");
    const session::Session& session = w.window.session();
    const PanelId front = w.panel("front");
    const PanelId back = w.panel("back");
    const SeamId seam = w.doc().seams().front();
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 90; ++i) {
        w.window.tick();
    }
    emit w.window.outliner()->panelActiveChanged(back, false);  // frozen as it hangs
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->simulate()->setChecked(false);
    emit w.window.outliner()->panelShownChanged(front, false);
    emit w.window.outliner()->seamShownChanged(seam, false);
    w.window.showBodySeeThrough(true);
    w.window.tick();
    const sim::Placement hung = session.cloth().state->positions;
    const double time = session.cloth().state->time;
    REQUIRE(w.window.saveAs(path));
    w.window.tick();
    EXPECT((!w.window.isWindowModified()), "all of it is saved");

    w.window.openSample(6);
    w.window.tick();
    EXPECT((!session.clothShown() && !session.bodySeeThrough() && session.hiddenPanels().empty() && !w.window.isWindowModified()),
           "another pattern shows nothing of it");
    const auto asLeft = [&] {
        EXPECT((session.clothShown() && !session.simulating() && !w.window.shelf()->simulate()->isChecked()),
               "the cloth is there, standing still");
        REQUIRE((session.clothShown() && session.cloth().state->positions.size() == hung.size()));
        double off = 0.0;
        for (std::size_t p = 0; p < hung.size(); ++p) {
            REQUIRE(session.cloth().state->positions[p].size() == hung[p].size());
            for (std::size_t i = 0; i < hung[p].size(); ++i) {
                off = std::max(off, length(session.cloth().state->positions[p][i] - hung[p][i]));
            }
        }
        EXPECT((off == 0.0 && session.cloth().state->time == time), "every particle where it was left");
        EXPECT((!session.panelActive(back) && !session.panelShown(front) && !session.seamShown(seam)), "frozen and hidden as left");
        EXPECT((session.bodySeeThrough() && w.window.findChild<QAction*>("seeThroughBody")->isChecked()),
               "the body see-through, and the menu says so");
        EXPECT((!w.window.isWindowModified()), "and it is saved");
    };
    REQUIRE(w.window.openFile(path));
    asLeft();
    w.waitForTheBody();
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    asLeft();
    // Played on, it carries on from there; the frozen panel stays.
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 10; ++i) {
        w.window.tick();
    }
    std::size_t frozen = 0;
    while (!(session.cloth().state->mesh->panels[frozen].panel == back)) {
        ++frozen;
    }
    double most = 0.0;
    for (std::size_t i = 0; i < hung[frozen].size(); ++i) {
        most = std::max(most, length(session.cloth().state->positions[frozen][i] - hung[frozen][i]));
    }
    EXPECT((session.cloth().state->time > time && most == 0.0 && w.window.isWindowModified()),
           "it runs on from there, but for the frozen panel");
}

TEST_CASE("what is typed in a field is saved, without Enter; what cannot be taken stops the save",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-typed-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("typed.twintail");
    REQUIRE(w.window.saveAs(path));
    w.window.activateWindow();
    QCoreApplication::processEvents();
    // Typed by keys into the chest's field, and left there.
    const auto typeAndStay = [&](const QString& text) {
        QLineEdit* field = w.window.parameters()->field(w.parameter("chest"));
        field->setFocus();
        field->selectAll();
        for (const QChar c : text) {
            QKeyEvent key(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
            QApplication::sendEvent(field, &key);
        }
        REQUIRE((QApplication::focusWidget() == field && field->text() == text));
    };
    const auto inFile = [&] {
        std::variant<SavedScene, FileError> read = twintailor::open(path.toStdString());
        REQUIRE(std::holds_alternative<SavedScene>(read));
        const Document& doc = std::get<SavedScene>(read).document;
        return asNumber(doc.get(doc.parameters().front()).value);
    };
    REQUIRE(w.doc().get(w.doc().parameters().front()).name == "chest");

    typeAndStay("104");
    EXPECT(inFile() == 96.0, "typed, not yet taken");
    choose(w, "fileSave");
    EXPECT((inFile() == 104.0 && !w.window.isWindowModified()), "Save takes it first");

    typeAndStay("-5");
    choose(w, "fileSave");
    EXPECT((inFile() == 104.0 && w.window.helpLine().startsWith("Not changed")), "what is refused stops the save, with why");

    typeAndStay("108");
    const Answering answer(QMessageBox::Cancel);
    EXPECT((!w.window.close() && answer.questions().size() == 1), "closing takes it too, and so asks about it");
    EXPECT((asNumber(w.doc().get(w.parameter("chest")).value) == 108.0), "the pattern has it");
}

TEST_CASE("names with any letters are saved and opened as they are; a save that fails leaves the old file",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-names-XXXXXX");
    REQUIRE(folder.isValid());
    const QString letters = QString::fromUtf8("zażółć 衣");
    REQUIRE(QDir(folder.path()).mkdir(letters));
    const QString path = folder.filePath(letters + "/" + letters + ".twintail");
    const QString cube = folder.filePath(letters + "/" + letters + ".obj");
    REQUIRE(QFile::copy(cubeFile(folder), cube));

    REQUIRE(w.window.loadAvatar(cube));
    w.waitForTheBody();
    EXPECT((w.window.outliner()->bodyShown() == letters + ".obj"), "the avatar is read, and named as its file is");
    REQUIRE(w.window.saveAs(path));
    EXPECT((QFile::exists(path) && QDir(folder.filePath(letters)).entryList(QDir::Files).size() == 2),
           "a file of exactly that name, and nothing else");
    w.window.openSample(0);
    REQUIRE(w.window.openFile(path));
    w.waitForTheBody();
    EXPECT((w.window.windowTitle().startsWith(letters) && w.window.outliner()->bodyShown() == letters + ".obj"), "and it opens");

    const auto bytes = [&] {
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    const QByteArray old = bytes();
    w.window.openSample(5);
    REQUIRE(QDir(folder.filePath(letters)).mkdir(letters + ".twintail.saving"));  // in the way of the new file
    EXPECT((!w.window.saveAs(path) && w.window.helpLine().contains("could not")), "the save fails, and says so");
    EXPECT((bytes() == old), "the old file is as it was");
    REQUIRE(QDir(folder.filePath(letters)).rmdir(letters + ".twintail.saving"));
    EXPECT((w.window.saveAs(path) && bytes() != old), "out of the way, it is written");
    EXPECT((QDir(folder.filePath(letters)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() == 2), "with nothing left beside it");
}

// ---- Recovery copies ----

TEST_CASE("unsaved work is copied, and what a run that stopped left is offered at the next start",
          "[qt]") {
    application();
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-recovery-XXXXXX");
    REQUIRE(folder.isValid());
    const QString recovery = folder.filePath("recovery");
    const QString mine = folder.filePath("mine.twintail");
    const auto runs = [&] { return QDir(recovery).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(); };
    const auto copies = [&] {
        int found = 0;
        for (const QString& run : QDir(recovery).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            found += session::hasRecovery((recovery + "/" + run).toStdString());
        }
        return found;
    };
    // A run that changes the saved pattern and stops without being closed.
    const auto stopUnsaved = [&](const QString& chest) {
        Window w;
        const Answering nothing(QMessageBox::Cancel);
        w.window.keepRecoveryIn(recovery, 0.0);
        REQUIRE(w.window.saveAs(mine));
        w.window.tick();
        w.window.finishRecoveryCopy();
        EXPECT((copies() == 0), "saved work needs no copy");
        setChest(w, chest);
        w.window.shelf()->simulate()->setChecked(true);
        for (int i = 0; i < 3; ++i) {
            w.window.tick();
        }
        w.window.shelf()->simulate()->setChecked(false);
        w.window.tick();
        w.window.finishRecoveryCopy();
        w.window.tick();
        w.window.finishRecoveryCopy();
        EXPECT((copies() == 1), "unsaved work is copied");
    };

    stopUnsaved("104 cm");
    EXPECT((copies() == 1), "the copy stays when the program stops");
    {
        Window w;
        const Answering later(QMessageBox::Cancel);
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((later.questions().size() == 1 && later.questions().front().contains("mine")), "the next start offers it, by name");
        EXPECT((w.window.windowTitle().startsWith("6. T-shirt body") && !w.window.isWindowModified()),
               "Not Now leaves the window as it was");
        EXPECT((w.window.close() && copies() == 1), "and keeps the copy for the start after");
    }
    {
        Window w;
        const Answering recover(QMessageBox::Open);
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((recover.questions().size() == 1 && w.window.windowTitle().startsWith("mine[*]")), "opened, under its name");
        EXPECT((w.window.isWindowModified() && asNumber(w.doc().get(w.parameter("chest")).value) == 104.0),
               "with the work that was not saved");
        EXPECT((w.window.session().clothShown() && w.window.session().cloth().state->time > 0.0), "cloth and all");
        EXPECT((copies() == 1 && runs() == 1), "the copy is this run's now");
        choose(w, "fileSave");
        w.window.tick();
        EXPECT((recover.fileDialogs() == 0 && !w.window.isWindowModified() && copies() == 0),
               "Save writes it to its own file, and the copy goes");
        EXPECT((w.window.close() && runs() == 0), "a closed run leaves nothing");
    }
    std::variant<SavedScene, FileError> saved = twintailor::open(mine.toStdString());
    REQUIRE(std::holds_alternative<SavedScene>(saved));
    EXPECT((std::get<SavedScene>(saved).state.drape.has_value()), "the recovered work is in the file");

    stopUnsaved("108 cm");
    {
        Window w;
        const Answering drop(QMessageBox::Discard);
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((drop.questions().size() == 1 && copies() == 0 && asNumber(w.doc().get(w.parameter("chest")).value) == 96.0),
               "Delete throws it away");

        // While a run is going its copy is its own.
        setChest(w, "100 cm");
        w.window.tick();
        w.window.finishRecoveryCopy();
        REQUIRE(copies() == 1);
        Window other;
        other.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((drop.questions().size() == 1), "another window is not offered the copy of one that is running");

        // Undone back to what is saved, there is nothing to copy.
        w.window.shelf()->undo()->trigger();
        w.window.tick();
        EXPECT((copies() == 0), "and undone, the copy goes");
        setChest(w, "100 cm");
        w.window.tick();
        w.window.finishRecoveryCopy();
        REQUIRE(copies() == 1);
        EXPECT((w.window.close() && copies() == 0), "closed with Don't Save, it is thrown away");
        w.window.tick();
        w.window.finishRecoveryCopy();
        EXPECT((copies() == 0), "and not written again");
    }
    {
        Window w;
        w.window.keepRecoveryIn(recovery, 3600.0);
        setChest(w, "100 cm");
        w.window.tick();
        w.window.finishRecoveryCopy();
        EXPECT((copies() == 1), "a change is copied at once, however long a failed copy would wait");
    }
}

TEST_CASE("a run that ends in an error leaves a crash report with what was done, offered at the next start",
          "[qt]") {
    application();
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-report-XXXXXX");
    REQUIRE(folder.isValid());
    const QString recovery = folder.filePath("recovery");
    const QDir reports(folder.filePath("crash-reports"));
    const auto made = [&] { return reports.entryList(QDir::Dirs | QDir::NoDotAndDotDot); };
    const auto logOf = [&](const QString& report) {
        QFile file(reports.filePath(report + "/actions.log"));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    };
    {
        Window w;  // closed as it should be
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((w.window.close()), "closed");
    }
    {
        Window w;  // stopped with unsaved work, but as it should
        w.window.keepRecoveryIn(recovery, 0.0);
        setChest(w, "104 cm");
        w.window.tick();
        w.window.finishRecoveryCopy();
    }
    {
        Window w;
        const Answering drop(QMessageBox::Discard);
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((made().isEmpty() && drop.questions().size() == 1 && !drop.questions().front().contains("crash report")),
               "no report for a run that ended as it should");
        w.window.openSample(5);
        setChest(w, "104 cm");
        w.window.shelf()->simulate()->setChecked(true);
        w.window.tick();
        w.window.cannotGoOn("something broke");
    }
    {
        Window w;
        const Answering later(QMessageBox::Cancel);
        w.window.keepRecoveryIn(recovery, 0.0);
        REQUIRE(made().size() == 1);
        const QString log = logOf(made().front());
        INFO(log.toStdString());
        EXPECT((log.startsWith("Twintailor ") && log.contains("Open sample 6") && log.contains("SetField") && log.contains("Play") &&
                log.contains("Error: something broke")),
               "the version, what was done and the error");
        EXPECT((QFile::exists(reports.filePath(made().front() + "/pattern.twintail"))), "with the pattern");
        EXPECT((later.questions().size() == 1 && later.questions().front().contains("crash report") &&
                later.questions().front().contains(made().front())),
               "the question about the copy says where the report is");
        EXPECT((w.window.helpLine().contains("did not close properly") && w.window.helpLine().contains(made().front())),
               "and so does the help line");
        EXPECT((w.window.close()), "closed");
    }
    {
        Window w;
        const Answering drop(QMessageBox::Discard);
        w.window.keepRecoveryIn(recovery, 0.0);
        EXPECT((made().size() == 1 && drop.questions().size() == 1 && !drop.questions().front().contains("crash report")),
               "said and made once");
        EXPECT((!w.window.helpLine().contains("crash report")), "and the help line leaves it");
    }
}

// ---- Errors nothing else handles ----

namespace {

// As the program has it (main.cpp): errors out of events go to the window.
struct Handling {
    explicit Handling(MainWindow& window) {
        application().handleErrors([&window](const QString& error) { window.cannotGoOn(error); });
    }
    ~Handling() { application().handleErrors({}); }
    Handling(const Handling&) = delete;
    Handling& operator=(const Handling&) = delete;
};

// Types into a field and presses Enter, as a key event that Qt delivers.
void enter(QLineEdit* field,
           const QString& text) {
    REQUIRE(field != nullptr);
    field->setFocus();
    field->setText(text);
    QKeyEvent pressed(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(field, &pressed);
}

// From now on every change typed into `field` ends in an error, after the window has made it.
void breakAfter(QLineEdit* field) {
    QObject::connect(field, &QLineEdit::editingFinished, field, [] { throw std::runtime_error("something broke"); });
}

}  // namespace

TEST_CASE("an error in a change nothing handles copies the unsaved work at once, says so, and the window is to end",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-broken-XXXXXX");
    REQUIRE(folder.isValid());
    const QString recovery = folder.filePath("recovery");
    w.window.keepRecoveryIn(recovery, 3600.0);  // no frame passes here, so only the error makes a copy
    int ended = 0;
    QObject::connect(&w.window, &MainWindow::mustEnd, [&] { ++ended; });
    const Handling handling(w.window);
    const Param chest = w.parameter("chest");
    QLineEdit* field = w.window.parameters()->field(chest);
    breakAfter(field);

    enter(field, "104 cm");
    REQUIRE(asNumber(w.doc().get(chest).value) == 104.0);
    const QStringList runs = QDir(recovery).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    REQUIRE(runs.size() == 1);
    const std::expected<session::Recovery, std::string> copy = session::readRecovery((recovery + "/" + runs.front()).toStdString());
    REQUIRE(copy);
    EXPECT((asNumber(copy->scene.document.get(chest).value) == 104.0), "the copy is there at once, with the change just made");
    EXPECT((ended == 0), "and nothing ends before it is said");

    QCoreApplication::processEvents();
    const QList<QMessageBox*> boxes = w.window.findChildren<QMessageBox*>("cannotGoOn");
    REQUIRE(boxes.size() == 1);
    const QString said = boxes.front()->text();
    INFO(said.toStdString());
    EXPECT((boxes.front()->isVisible() && said.contains("something broke") && said.contains("was copied") &&
            said.contains("Start Twintailor again")),
           "what happened, and where the work is");

    enter(field, "108 cm");  // another error: told once is enough
    QCoreApplication::processEvents();
    EXPECT((w.window.findChildren<QMessageBox*>("cannotGoOn").size() == 1), "only the first is told");
    EXPECT((!w.window.close() && ended == 0), "the window does not close as if all were well");
    boxes.front()->button(QMessageBox::Close)->click();
    EXPECT((ended == 1), "closing the message ends the program");
    EXPECT((session::hasRecovery((recovery + "/" + runs.front()).toStdString())), "and the copy stays for the next start");
}

TEST_CASE("an error with nothing unsaved, or with no copy to be had, says which",
          "[qt]") {
    application();
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-broken-XXXXXX");
    REQUIRE(folder.isValid());
    const auto said = [](Window& w) {
        QCoreApplication::processEvents();
        const auto* box = w.window.findChild<QMessageBox*>("cannotGoOn");
        REQUIRE(box != nullptr);
        return box->text();
    };
    {
        Window w;
        w.window.keepRecoveryIn(folder.filePath("saved"), 3600.0);
        w.window.cannotGoOn("something broke");
        EXPECT((said(w).contains("Nothing was unsaved")), "nothing to copy");
    }
    {
        Window w;
        setChest(w, "100 cm");
        w.window.cannotGoOn("something broke");
        EXPECT((said(w).contains("No recovery copy") && said(w).contains("lost")), "nowhere to copy to");
    }
    {
        Window w;
        const QString recovery = folder.filePath("blocked");
        w.window.keepRecoveryIn(recovery, 3600.0);
        setChest(w, "100 cm");
        const QStringList runs = QDir(recovery).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        REQUIRE(runs.size() == 1);
        REQUIRE(QDir(recovery + "/" + runs.front()).mkdir("pattern-1.twintail.saving"));  // in the way of the copy
        w.window.cannotGoOn("something broke");
        EXPECT((said(w).contains("could not be copied") && said(w).contains("earlier copy")), "the copy failed, and why");
    }
}

TEST_CASE("every sample meshes; random clicks, drags and keys on both views and the shelf find no crash",
          "[qt][slow]") {
    Window w;
    w.window.shelf()->mesh()->setChecked(true);
    std::mt19937 random(12345);
    const auto below = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    const int rounds = qEnvironmentVariableIsSet("FUZZ") ? qEnvironmentVariableIntValue("FUZZ") : 60;
    const std::vector<QAction*> tools = [&] {
        std::vector<QAction*> found;
        for (const Tool tool : {Tool::Select, Tool::Move, Tool::Rotate, Tool::Scale, Tool::Rectangle, Tool::Circle, Tool::Ring, Tool::Point,
                                Tool::Curve, Tool::FreeCurve, Tool::Line, Tool::Length, Tool::Mirror, Tool::Cut, Tool::Split, Tool::Sew}) {
            found.push_back(w.window.shelf()->action(tool));
        }
        return found;
    }();
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        w.window.openSample(i);
        w.window.tick();
        std::size_t problems = 0;
        for (const sim::PanelMesh& mesh : w.window.session().mesh()->panels) {
            problems += static_cast<std::size_t>(!mesh.problem.empty());
        }
        EXPECT((problems == 0 && !w.window.session().mesh()->panels.empty()),
               std::string(session::samples()[i].name) + ": every cloth panel meshes");

        w.window.shelf()->simulate()->setChecked(true);  // the cloth moves while everything below happens
        SpaceView& space = *w.window.space();
        TableView* table = w.window.table();
        for (int round = 0; round < rounds; ++round) {
            if (round % 7 == 0) {
                tools[static_cast<std::size_t>(below(static_cast<int>(tools.size())))]->trigger();
            }
            if (round % 2 == 0) {
                const QPointF at(below(std::max(table->width(), 1)), below(std::max(table->height(), 1)));
                send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton,
                     round % 4 == 0 ? Qt::ShiftModifier : Qt::NoModifier);
                send(table, QEvent::MouseMove, at + QPointF(below(60) - 30, below(60) - 30), Qt::NoButton, Qt::LeftButton, {});
                send(table, QEvent::MouseButtonRelease, at + QPointF(below(60) - 30, below(60) - 30), Qt::LeftButton, Qt::NoButton, {});
                if (round % 5 == 0) {
                    send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
                }
            } else {
                const QPointF at(below(std::max(space.width(), 1)), below(std::max(space.height(), 1)));
                const Qt::KeyboardModifiers keys = round % 3 == 0 ? Qt::AltModifier : Qt::NoModifier;
                space.press(at, round % 5 == 0 ? Qt::MiddleButton : Qt::LeftButton, keys);
                space.moveTo(at + QPointF(below(80) - 40, below(80) - 40), Qt::LeftButton, keys);
                space.release(Qt::LeftButton);
            }
            if (round % 11 == 0) {
                QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(table, &escape);
            }
            if (round % 13 == 0) {
                w.window.shelf()->undo()->trigger();
            }
            if (round % 17 == 0) {
                w.window.shelf()->redo()->trigger();
            }
            w.window.tick();
        }
        w.window.shelf()->simulate()->setChecked(false);
        INFO(session::samples()[i].name << ": " << w.doc().panels().size() << " panels, "
                                        << w.window.session().editor().shapes().errors.size() << " problems");
        SUCCEED("survived the random input");
    }
}

TEST_CASE("the layers scroll on their own, apart from the rest of the Attribute Editor",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const AttributeEditor& editor = *w.window.attributes();
    auto* list = editor.findChild<QScrollArea*>("layerScroll");
    REQUIRE(list != nullptr);
    const OpId rect = first<Rect>(w.doc(), front);
    const auto* row = editor.findChild<QWidget*>(QString("layer%1").arg(OpId(rect).value));
    REQUIRE(row != nullptr);
    EXPECT((list->widget()->isAncestorOf(row)), "the layer rows are inside the list's own scroll area");
    EXPECT((list->minimumHeight() > 0), "which keeps some height of its own");
}

TEST_CASE("the choice of what a length keeps can be changed through the list's own keys, on the T-shirt, the cloth running",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const OpRef<Rect> body(first<Rect>(w.doc(), front));
    // As the Length tool does it: a click on the shoulder.
    emit w.window.table()->gestured(session::EditLength{front, body.top(), true});
    REQUIRE(std::holds_alternative<SetLength>(w.doc().get(w.doc().operations(front).back())));
    const OpId set = w.doc().operations(front).back();
    w.window.attributes()->openLayer(set);
    w.window.shelf()->simulate()->setChecked(true);
    w.window.tick();
    // The keys of a closed list choose the next or the previous entry, and report it the way a mouse pick does.
    // The list is made again by that report, so the one that is asked is looked up every time.
    for (const int key : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Up, Qt::Key_Up, Qt::Key_Down}) {
        auto* keeps = w.window.attributes()->findChild<QComboBox*>("keeps");
        REQUIRE(keeps != nullptr);
        const int was = static_cast<int>(std::get<SetLength>(w.doc().get(set)).keeping);
        QKeyEvent pressed(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(keeps, &pressed);
        w.window.tick();
        EXPECT((static_cast<int>(std::get<SetLength>(w.doc().get(set)).keeping) == was + (key == Qt::Key_Down ? 1 : -1)),
               "the key chose the next or the previous entry");
    }
}

TEST_CASE("the list in the length bar is opened and an entry chosen with the mouse, as a person does",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const auto layers = [&] { return w.doc().operations(plain).size(); };
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    REQUIRE(scope != nullptr);
    // The entry is picked in the list's own window: a press and a release on it.
    const auto pick = [&](int row) {
        // A click on the list gives it the focus, which the field loses, and opens it.
        scope->setFocus(Qt::MouseFocusReason);
        const QPointF on = scope->rect().center();
        QMouseEvent open(QEvent::MouseButtonPress, on, scope->mapToGlobal(on), Qt::LeftButton, Qt::LeftButton, {});
        QApplication::sendEvent(scope, &open);
        QApplication::processEvents();
        EXPECT((table->lengthEditor() != nullptr), "opening the list does not close the bar");
        // Qt ignores a release on a list that has only just opened, for about a double-click's time.
        std::this_thread::sleep_for(std::chrono::milliseconds(QApplication::doubleClickInterval() + 100));
        QApplication::processEvents();
        const QAbstractItemView* view = scope->view();
        REQUIRE(view != nullptr);
        const QPoint at = view->visualRect(view->model()->index(row, 0)).center();
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), view->viewport()->mapToGlobal(QPointF(at)), Qt::LeftButton, Qt::LeftButton,
                          {});
        QApplication::sendEvent(view->viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), view->viewport()->mapToGlobal(QPointF(at)), Qt::LeftButton,
                            Qt::NoButton, {});
        QApplication::sendEvent(view->viewport(), &release);
        QApplication::processEvents();
    };
    pick(0);
    EXPECT((table->lengthEditor() != nullptr && scope->currentIndex() == 0 && layers() == 2),
           "choosing 'Edge only' in the list gives the edge a length of its own, and the bar stays");
    pick(1);
    EXPECT((table->lengthEditor() != nullptr && scope->currentIndex() == 1 && layers() == 1),
           "choosing the shape's setting in the list gives it up again, and the bar stays");
    EXPECT((w.window.selection().panels() == std::vector<PanelId>{plain}), "and the panel is still chosen");
}

TEST_CASE("the length in the bar is typed or dragged sideways, as in the Attribute Editor",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    TableView* table = w.table();
    const auto bottom = [&] { return w.window.session().editor().shapes()[plain].length(rect.bottom()); };
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(table->lengthEditor() != nullptr);
    QLineEdit* field = table->lengthEditor();
    EXPECT((field->text() == "30"), "the number is shown with its unit, as in the Attribute Editor");

    // A press on the number and a pull sideways, as a hand does it: the number follows, and is shown at once.
    const auto pull = [&](int pixels, Qt::KeyboardModifiers keys = {}) {
        const double fifth = pixels / 5.0;
        const std::array<double, 5> steps{fifth, fifth, fifth, fifth, fifth};
        pullField(*field, steps, keys);
    };
    pull(40);
    EXPECT_NEAR((bottom()), (34.0), "pulling right makes it more: a tenth of a centimetre a pixel");
    EXPECT((field->text() == "34" && table->lengthEditor() != nullptr && w.window.selection().panels() == std::vector<PanelId>{plain}),
           "the field shows it, the bar stays, the panel stays chosen");
    pull(-30);
    EXPECT_NEAR((bottom()), (31.0), "pulling left makes it less");
    pull(5, Qt::ShiftModifier);
    EXPECT_NEAR((bottom()), (36.0), "Shift pulls ten times as far");
    pull(10, Qt::AltModifier);
    EXPECT_NEAR((bottom()), (36.1), "Alt pulls a tenth as far");

    // What is typed is where a pull starts from.
    field->setText("20");
    EXPECT_NEAR((bottom()), (20.0), "typing shows at once");
    pull(10);
    EXPECT_NEAR((bottom()), (21.0), "a pull goes on from what was typed");

    // A plain click only places the cursor.
    const double before = bottom();
    const QPointF at(field->width() / 2.0, field->height() / 2.0);
    QMouseEvent press(QEvent::MouseButtonPress, at, field->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, {});
    QApplication::sendEvent(field, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, field->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, {});
    QApplication::sendEvent(field, &release);
    EXPECT_NEAR((bottom()), (before), "a click without a pull changes nothing");

    // Only a number as a person writes it is pulled, not what strtod would take.
    for (const char* odd : {"nan", "0x10", "1e3"}) {
        field->setText(odd);
        const QString oddText = field->text();
        pull(30);
        EXPECT((field->text() == oddText), std::string("'") + odd + "' is not pulled");
    }

    // A formula is not pulled.
    field->setText("= width");
    const QString formula = field->text();
    pull(30);
    EXPECT((field->text() == formula), "a formula stays as it is when pulled");

    // Escape takes all of it back, pulls too.
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(field, &escape);
    EXPECT((table->lengthEditor() == nullptr && std::abs(bottom() - 30.0) < 1e-9 && !w.window.shelf()->undo()->isEnabled()),
           "and Escape takes it all back");
}

TEST_CASE("carrying a panel in 3D does not paint the table again, for nothing on it moved; moving it on the table does",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.tick();
    QCoreApplication::processEvents();  // the table painted as it is now
    int paints = 0;
    QObject::connect(w.window.table(), &TableView::painted, [&](double) { ++paints; });
    const double xBefore = w.doc().get(front).arrangement.at.x;
    for (int i = 1; i <= 5; ++i) {
        emit w.window.space()->gestured(session::MoveInSpace{
            front, {static_cast<double>(i), 0.0, 0.0}, i == 1 ? session::DragPhase::Begin : session::DragPhase::Continue});
        w.window.tick();
        QCoreApplication::processEvents();
    }
    emit w.window.space()->gestured(session::MoveInSpace{front, {5.0, 0.0, 0.0}, session::DragPhase::End});
    w.window.tick();
    QCoreApplication::processEvents();
    EXPECT_NEAR(w.doc().get(front).arrangement.at.x, xBefore + 5.0, "the panel was carried 5 cm in space");
    EXPECT((paints == 0), "and the table, where nothing moved, was not painted again: at 4K that is 3 ms of every frame of the carry");

    emit w.window.table()->gestured(session::MovePanel{front, {5.0, 0.0}, session::DragPhase::Begin});
    emit w.window.table()->gestured(session::MovePanel{front, {5.0, 0.0}, session::DragPhase::End});
    QCoreApplication::processEvents();
    EXPECT((paints > 0), "a panel moved on the table is painted where it is now");
}

TEST_CASE("the window ticks once for every picture its screen shows, after it was stopped too",
          "[qt]") {
    // Off screen the screen says 60 Hz, which was the fixed tick before: this
    // checks that the window follows its screen; the rule for other rates is
    // checked in FrameTimesTests, and 240 Hz on the owner's screen by hand.
    Window w;
    const int every = session::FrameTimes::tickMilliseconds(w.window.screen()->refreshRate());
    EXPECT((w.window.tickMilliseconds() == every), "the timer ticks at the screen's rate");
    w.window.setTicking(false);
    w.window.setTicking(true);
    EXPECT((w.window.tickMilliseconds() == every), "and again when it is started again");
}

TEST_CASE("View > Developer shows how long the views' frames, a frame's work and each part of the cloth's steps take; it is off at first",
          "[qt]") {
    Window w;
    auto* dock = w.window.findChild<QDockWidget*>("Developer");
    auto* developer = w.window.findChild<QAction*>("showDeveloper");
    REQUIRE((dock != nullptr && developer != nullptr));
    EXPECT((dock->isHidden() && !developer->isChecked()), "it is off at first, for users have no need of it");
    EXPECT((developer->shortcut() == QKeySequence("Ctrl+Shift+D")), "Ctrl+Shift+D switches it on");

    // The table drawn again and again, as during a drag; a panel dragged on it; the cloth running.
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 6; ++i) {
        // Painted twice in a row: pictures with a tick between them are not one motion where the 3D view draws slowly.
        w.window.table()->grab();
        w.window.table()->grab();
        w.window.tick();
    }
    const PanelId front = w.panel("front");
    const std::optional<Bounds> box = bounds(w.window.session().editor().shapes()[front]);
    REQUIRE(box.has_value());
    const Panel& placed = w.doc().get(front);
    const QPointF middle =
        w.window.table()->toScreen({placed.at.x + (box->min.x + box->max.x) / 2, placed.at.y + box->min.y + (box->max.y - box->min.y) / 4});
    drag(w.window.table(), middle, middle + QPointF(30, 0));
    for (int i = 0; i < 90; ++i) {
        w.window.tick();  // steps of the cloth, before the dock is shown: they are kept all the same
    }
    developer->trigger();
    auto* line = dock->findChild<QLabel*>("frameTimes");
    auto* latest = dock->findChild<QLabel*>("latestStep");
    REQUIRE((line != nullptr && latest != nullptr));
    const std::string shown = line->text().toStdString();
    INFO(shown);
    EXPECT((!dock->isHidden()), "switched on, the dock is shown");
    EXPECT((w.window.dockWidgetArea(dock) == Qt::BottomDockWidgetArea), "along the bottom of the window");
    auto* chart = dock->findChild<QWidget*>("stepChart");
    REQUIRE(chart != nullptr);
    EXPECT((chart->width() > 2 * chart->height()), "so that the chart of the steps is long");
    EXPECT((!shown.contains("table still") && shown.contains("  ·  table ") && shown.contains(" ms a frame")),
           "how far apart the table's pictures are");
    EXPECT((shown.contains("tick ") && shown.contains("table painting ")), "what a frame's work takes");
    EXPECT((shown.contains("change ")), "a drag's change of the document too");
    EXPECT((shown.contains("cloth step ") && shown.contains(" particles, ")), "and the cloth's step and size");
    EXPECT((latest->text().startsWith("Latest step: ") && latest->text().contains(" sub-steps")), "what the latest step looked at");
    const auto labels = dock->findChildren<QLabel*>();
    EXPECT((std::ranges::any_of(labels, [](const QLabel* l) { return l->text() == "Find the pairs"; })), "each part of a step has its row");
    auto* fold = dock->findChild<QPushButton*>("fold: Search cloth near cloth");
    auto* parts = dock->findChild<QWidget*>("part: Find the pairs");
    REQUIRE((fold != nullptr && parts != nullptr));
    EXPECT((fold->text().startsWith("Search cloth near cloth") && parts->isHidden()), "the search is one row at first");
    fold->click();
    EXPECT((!parts->isHidden()), "a click on it shows its parts");
    fold->click();
    EXPECT((parts->isHidden()), "and another puts them away");

    dock->findChild<QPushButton*>("copyTimes")->click();
    const QString copied = QApplication::clipboard()->text();
    EXPECT((copied.contains("Cloth steps, the last ") && copied.contains("Search cloth near cloth") && copied.contains("Find the pairs")),
           "Copy as text puts every part on the clipboard");
    auto* reset = dock->findChild<QPushButton*>("resetTimes");
    REQUIRE(reset != nullptr);
    reset->click();
    INFO(dock->findChild<QLabel*>("frameTimes")->text().toStdString());
    EXPECT((dock->findChild<QLabel*>("frameTimes")->text().startsWith("3D still")),
           "Reset forgets the frames kept, to time a new case from nothing");
    EXPECT((dock->findChild<QLabel*>("latestStep")->text() == "No cloth steps yet."), "and the steps");

    auto* watch = dock->findChild<QComboBox*>("watch");
    auto* scale = dock->findChild<QLabel*>("watchScale");
    REQUIRE((watch != nullptr && scale != nullptr));
    EXPECT((w.window.session().clothWatched() == sim::Watched::Nothing), "the cloth has its own colours at first");
    watch->setCurrentIndex(static_cast<int>(sim::Watched::Stretch));
    emit watch->activated(watch->currentIndex());
    EXPECT((w.window.session().clothWatched() == sim::Watched::Stretch), "chosen, the stretch is watched");
    // The cloth stays paused, and answers from its own thread.
    const std::uint64_t steps = w.window.session().cloth().steps;
    for (int i = 0; i < 2000 && w.window.session().cloth().watching != sim::Watched::Stretch; ++i) {
        w.window.tick();
        QTest::qWait(2);
    }
    QTest::qWait(300);  // the dock is written four times a second
    w.window.tick();
    INFO(scale->text().toStdString() << ", watching " << static_cast<int>(w.window.session().cloth().watching));
    EXPECT((scale->text() == "10 % longer"), "and the scale says what the hottest colour is");
    EXPECT((w.window.session().cloth().steps == steps), "of the cloth as it is paused, with no step more");
    developer->trigger();
    EXPECT((dock->isHidden()), "switched off, it is gone");
    EXPECT((w.window.session().clothWatched() == sim::Watched::Nothing), "and nothing is watched");
    developer->trigger();
    EXPECT((w.window.session().clothWatched() == sim::Watched::Stretch), "shown again, it is what is chosen");
    developer->trigger();
    w.window.shelf()->simulate()->setChecked(false);
}

TEST_CASE("the status bar's help line gives way to the pointer's place; nothing overlaps",
          "[qt]") {
    Window w;
    auto* help = w.window.findChild<QLabel*>("helpLine");
    auto* pointer = w.window.findChild<QLabel*>("pointerAt");
    REQUIRE((help != nullptr && pointer != nullptr));
    pointer->setText("x -248.72 cm   y 56.09 cm");
    const auto at = [&](int width) {
        w.window.resize(width, 800);
        QApplication::processEvents();
        w.window.statusBar()->layout()->activate();
        INFO("width " << width << ": help " << help->geometry().left() << ".." << help->geometry().right() << ", pointer "
                      << pointer->geometry().left() << ".." << pointer->geometry().right());
        EXPECT((help->geometry().right() < pointer->geometry().left()), "the two stand side by side");
        EXPECT((pointer->width() >= pointer->sizeHint().width()), "the pointer's place is shown whole");
    };
    at(2400);  // as wide as the owner's window
    EXPECT((help->fontMetrics().horizontalAdvance(help->text()) <= help->width()), "with room, the hint is shown whole");
    at(pointer->sizeHint().width() + help->fontMetrics().horizontalAdvance(help->text()) / 2 + 100);
    EXPECT((help->fontMetrics().horizontalAdvance(help->text()) > help->width()), "with less, the Select tool's hint is what is cut");
    EXPECT((help->toolTip() == help->text()), "and it is whole in its tooltip");
}

// ---- Export ----

namespace {

std::size_t trianglesOf(const sim::ClothMesh& mesh,
                        const std::string& without = {},
                        const Document* doc = nullptr) {
    std::size_t triangles = 0;
    for (const sim::PanelMesh& panel : mesh.panels) {
        if (!doc || doc->get(panel.panel).name != without) {
            triangles += panel.triangles.size();
        }
    }
    return triangles;
}

}  // namespace

// ---- The owner's notes: lists and names in the docks ----

namespace {

// A key pressed on a widget, as Qt delivers it.
void pressKey(QWidget* widget,
              int key,
              const QString& text = {}) {
    QKeyEvent pressed(QEvent::KeyPress, key, Qt::NoModifier, text);
    QApplication::sendEvent(widget, &pressed);
}

// Typed letter by letter over what is selected.
void typeKeys(QWidget* widget,
              const QString& text) {
    for (const QChar letter : text) {
        pressKey(widget, 0, QString(letter));
    }
}

// The wheel turned one notch towards the user with the pointer over a widget, as
// when a dock is scrolled down. It goes in where the system's events do: only
// such a one does Qt hand on from a widget that does not take it, and give the
// focus to a widget that asks for it by the wheel.
void wheelDown(QWidget* widget) {
    const QWidget* top = widget->window();
    const QPoint at = widget->mapTo(top, widget->rect().center());
    REQUIRE(top->childAt(at) == widget);  // seen, and under the pointer
    qt_handleWheelEvent(top->windowHandle(), at, top->mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoModifier, Qt::NoScrollPhase);
    QApplication::processEvents();
}

// Two panels with every list the Attribute Editor has: an instance's source, a cut's side, what a set length keeps.
struct Lists : Window {
    PanelId cut, instance;
    OpId set;
    Lists() {
        Document doc;
        cut = doc.add(Panel{.name = "cut"});
        const OpRef<Rect> rect = doc.add(cut, Rect{.width = 30_cm, .height = 40_cm});
        // Under the cut and the set length, layers enough that their list has to be scrolled.
        for (int i = 0; i < 10; ++i) {
            doc.add(cut, Scale{.x = 1.0, .y = 1.0});
        }
        const OpRef<LineBetween> line = lineOnEdges(doc, cut, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
        doc.add(cut, Cut{.along = line.line()});
        set = doc.add(cut, SetLength{.edge = rect.bottom(), .length = 25_cm});
        instance = doc.add(Panel{.name = "instance", .at = {50, 0}});
        doc.add(instance, Instance{.source = cut});
        window.open(std::move(doc), "lists");
        window.activateWindow();  // as on a desktop: only there can a part of it have the focus
        window.tick();
        QApplication::processEvents();
        REQUIRE(window.isActiveWindow());
    }
    // A list of the panel shown now.
    QComboBox* list(const char* name) {
        auto* found = window.attributes()->findChild<QComboBox*>(name);
        REQUIRE(found != nullptr);
        return found;
    }
};

}  // namespace

TEST_CASE("the wheel over a list of the Attribute Editor scrolls the dock and changes nothing, until the list is clicked",
          "[qt]") {
    Lists w;
    for (const char* name : {"keeps", "keep", "panelReference"}) {
        INFO(name);
        w.window.select(std::string_view(name) == "panelReference" ? w.instance : w.cut);
        settle(w);
        QComboBox* list = w.list(name);
        EXPECT((list->focusPolicy() != Qt::WheelFocus), "the wheel does not give it the focus");
        const auto* around = w.window.attributes()->findChild<QScrollArea*>("layerScroll");
        // An instance has one short card: nothing to scroll, but still nothing to change.
        if (std::string_view(name) != "panelReference") {
            REQUIRE(around->verticalScrollBar()->maximum() > 0);
        }
        around->verticalScrollBar()->setValue(0);
        w.window.table()->setFocus();
        const std::uint64_t version = w.window.session().editor().version();
        const int chosen = list->currentIndex();
        // Over a list that could go further down: the wheel would choose the next entry.
        if (chosen + 1 >= list->count()) {
            list->insertItem(list->count(), "one more");
        }
        wheelDown(list);
        w.window.tick();
        EXPECT((w.window.session().editor().version() == version && w.list(name)->currentIndex() == chosen), "nothing is changed");
        if (std::string_view(name) != "panelReference") {
            EXPECT((around->verticalScrollBar()->value() > 0), "and the layers scroll on");
        }
    }

    // Clicked, it has the focus and takes the wheel, as any list.
    w.window.select(w.cut);
    settle(w);
    w.window.attributes()->findChild<QScrollArea*>("layerScroll")->verticalScrollBar()->setValue(0);
    QComboBox* keeps = w.list("keeps");
    keeps->setFocus(Qt::MouseFocusReason);
    REQUIRE(keeps->hasFocus());
    wheelDown(keeps);
    w.window.tick();
    EXPECT((std::get<SetLength>(w.doc().get(w.set)).keeping == SetLength::Keeping::Start), "the next entry is chosen");
}

TEST_CASE("the wheel over the length bar changes nothing, not over its list and not over its words",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    TableView* table = w.table();
    const Vec2 a = w.corner(plain, -1, -1);
    const Vec2 b = w.corner(plain, 1, -1);
    send(table, QEvent::MouseButtonDblClick, table->toScreen({(a.x + b.x) / 2, (a.y + b.y) / 2}), Qt::LeftButton, Qt::LeftButton, {});
    auto* scope = table->lengthCard()->findChild<QComboBox*>("lengthScope");
    REQUIRE((scope != nullptr && scope->isVisible()));
    scope->setCurrentIndex(0);
    settle(w);  // the table has its place and its zoom
    const std::uint64_t version = w.window.session().editor().version();
    const double zoom = table->scale();
    wheelDown(scope);
    w.window.tick();
    EXPECT((scope->currentIndex() == 0 && w.window.session().editor().version() == version), "nothing is chosen and nothing changed");
    EXPECT((table->scale() == zoom), "nor is the table zoomed under the bar");
    wheelDown(table->lengthCard()->findChild<QLabel*>("lengthCaption"));
    EXPECT((table->scale() == zoom), "nor over the rest of the bar");
    EXPECT((table->lengthEditor() != nullptr), "which stays");
}

TEST_CASE("no card of the Attribute Editor is wider than the dock; what a length keeps is said in few words",
          "[qt]") {
    Window w;
    choose(w, "fileSample6");
    w.waitForTheBody();
    AttributeEditor& editor = *w.window.attributes();
    // A name as long as a person might give: the instances' list of sources holds it.
    const PanelId front = w.panel("right front");
    emit w.window.outliner()->renamed(front, "right front of the long summer trousers");
    std::size_t setLengths = 0;
    for (PanelId panel : w.doc().panels()) {
        w.window.select(panel);
        for (const OpId op : w.doc().operations(panel)) {
            editor.openLayer(op);
        }
        settle(w);
        const auto* layers = editor.findChild<QScrollArea*>("layerScroll");
        INFO(w.doc().get(panel).name << ": the layers want " << layers->widget()->minimumSizeHint().width() << " px, the dock shows "
                                     << layers->viewport()->width());
        EXPECT((layers->widget()->minimumSizeHint().width() <= layers->viewport()->width()), "every card fits in the dock");
        EXPECT((layers->horizontalScrollBar()->maximum() == 0), "so nothing is scrolled to sideways");
        for (const QComboBox* list : layers->findChildren<QComboBox*>("keeps")) {
            ++setLengths;
            REQUIRE(list->count() == 3);
            EXPECT((list->itemText(0) == "both ends move evenly" && list->itemText(1).endsWith(" stays") &&
                    !list->itemText(1).contains("Rectangle")),
                   "the corner without the layer it comes from");
            EXPECT((list->itemData(1, Qt::ToolTipRole).toString().contains(" of ")), "which the tooltip says");
        }
        // Each list opened, as a person opens it.
        for (QComboBox* list : layers->findChildren<QComboBox*>()) {
            list->showPopup();
            QApplication::processEvents();
            EXPECT((list->view()->isVisible() && list->view()->width() >= list->view()->sizeHintForColumn(0)),
                   "opened, the list shows its entries whole");
            list->hidePopup();
        }
    }
    EXPECT((setLengths >= 4), "the trousers' set lengths were among them");
}

TEST_CASE("Enter in a parameter's name renames it and leaves the box; Escape keeps the old name and leaves it",
          "[qt]") {
    Window w;
    w.window.activateWindow();  // as on a desktop: only there can a part of it have the focus
    QApplication::processEvents();
    REQUIRE(w.window.isActiveWindow());
    const Param chest = w.parameter("chest");
    QLineEdit* name = w.window.parameters()->nameField(chest);
    REQUIRE(name != nullptr);
    const auto begin = [&](const QString& typed) {
        name->setFocus(Qt::MouseFocusReason);
        name->selectAll();
        typeKeys(name, typed);
        REQUIRE((name->hasFocus() && name->text() == typed));
    };

    begin("bust");
    pressKey(name, Qt::Key_Return);
    w.window.tick();
    EXPECT((w.doc().get(chest).name == "bust"), "Enter renames");
    EXPECT((!name->hasFocus() && name->text() == "bust"), "and leaves the box");

    begin("waist2");
    pressKey(name, Qt::Key_Escape);
    w.window.tick();
    EXPECT((w.doc().get(chest).name == "bust" && name->text() == "bust"), "Escape keeps the old name");
    EXPECT((!name->hasFocus()), "and leaves the box too");

    begin("2 wrong");
    pressKey(name, Qt::Key_Enter);
    w.window.tick();
    EXPECT((w.doc().get(chest).name == "bust" && name->text() == "bust" && !name->hasFocus()),
           "a name that is refused leaves the old one, and the box");
    EXPECT((w.window.helpLine().contains("letters")), "with why");
}

TEST_CASE("Enter in the Outliner's rename box renames and closes it; Escape closes it with the old name",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    Outliner& outliner = *w.window.outliner();
    const auto begin = [&](const QString& typed) {
        QTreeWidgetItem* row = nullptr;
        for (QTreeWidgetItemIterator at(&outliner); *at; ++at) {
            if ((*at)->text(0) == QString::fromStdString(w.doc().get(front).name)) {
                row = *at;
            }
        }
        REQUIRE(row != nullptr);
        outliner.setCurrentItem(row);
        w.window.tick();
        emit outliner.itemDoubleClicked(outliner.currentItem(), 0);  // what a double click on the name does
        auto* box = outliner.viewport()->findChild<QLineEdit*>();
        REQUIRE(box != nullptr);
        box->selectAll();
        typeKeys(box, typed);
        return QPointer<QLineEdit>(box);
    };
    const auto settle = [&] {
        for (int i = 0; i < 3; ++i) {
            QApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
        w.window.tick();
    };

    QPointer<QLineEdit> box = begin("bodice");
    pressKey(box, Qt::Key_Return);
    settle();
    EXPECT((w.doc().get(front).name == "bodice"), "Enter renames");
    EXPECT((box.isNull()), "and the box is gone");

    box = begin("skirt");
    pressKey(box, Qt::Key_Escape);
    settle();
    EXPECT((w.doc().get(front).name == "bodice" && box.isNull()), "Escape keeps the old name, and the box is gone");
}

TEST_CASE("File > Export OBJ writes the garment, says how many panels went where, and why when it cannot",
          "[qt][slow]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-export-XXXXXX");
    REQUIRE(folder.isValid());
    auto* item = w.window.findChild<QAction*>("fileExportObj");
    REQUIRE(item != nullptr);
    EXPECT((item->isEnabled() && item->shortcut() == QKeySequence("Ctrl+E")), "in the File menu, with Ctrl+E");
    {
        const Answering answer(QMessageBox::Cancel);
        item->trigger();
        EXPECT((answer.fileDialogs() == 1 && answer.questions().empty()), "it asks where to; cancelled, nothing else happens");
    }

    const QString path = folder.filePath(QString::fromUtf8("koszulka 衣.obj"));
    REQUIRE(w.window.exportObj(path));
    const auto read = sim::loadObj(path.toStdString());
    REQUIRE(read.has_value());
    EXPECT(read->triangles.size() == trianglesOf(w.window.session().shownMesh()), "every triangle of the garment");
    EXPECT((w.window.helpLine().contains("2 panels") && w.window.helpLine().contains(QDir::toNativeSeparators(path))), "and says so");
    EXPECT(!w.window.isWindowModified(), "exporting leaves the pattern saved");

    const PanelId hidden = w.doc().panels().front();
    emit w.window.outliner()->panelShownChanged(hidden, false);
    REQUIRE(w.window.exportObj(path));
    EXPECT(sim::loadObj(path.toStdString()).value().triangles.size() ==
               trianglesOf(w.window.session().shownMesh(), w.doc().get(hidden).name, &w.doc()),
           "a hidden panel is not written");
    EXPECT((w.window.helpLine().contains("1 panel ") && w.window.helpLine().contains("1 hidden")), "and that is said");

    EXPECT(!w.window.exportObj(folder.filePath("no such folder/x.obj")), "a place that cannot be written");
    EXPECT(w.window.helpLine().startsWith("Could not write"), "says why");

    emit w.window.outliner()->panelShownChanged(w.doc().panels().back(), false);
    const auto bytes = [&] {
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    const QByteArray old = bytes();
    EXPECT((!w.window.exportObj(path) && w.window.helpLine().contains("hidden") && bytes() == old),
           "with nothing to write, the file is left as it was");
}

TEST_CASE("Export OBJ replaces a file that another program holds for a moment; one that stays held is left, and why is said",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-held-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("shirt.obj");
    const auto bytes = [&] {
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    REQUIRE(w.window.exportObj(path));
    const QByteArray whole = bytes();
    const auto putOldInItsPlace = [&] {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        REQUIRE(file.write("old") == 3);
    };

    putOldInItsPlace();
    std::ifstream held(filePath(path.toStdString()), std::ios::binary);
    REQUIRE(held.is_open());
    std::thread other([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        held.close();
    });
    const bool exported = w.window.exportObj(path);
    other.join();
    EXPECT(exported, "it is exported once the file is let go");
    EXPECT(bytes() == whole, "the whole garment is in the file");

    if (!onWindows()) {
        return;  // a file that is read can still be replaced
    }
    putOldInItsPlace();
    const std::ifstream kept(filePath(path.toStdString()), std::ios::binary);
    REQUIRE(kept.is_open());
    EXPECT(!w.window.exportObj(path), "a file that stays held is not replaced");
    EXPECT(w.window.helpLine().startsWith("Could not write"), "and why is said");
    EXPECT(bytes() == "old", "the old file is as it was");
    EXPECT(QDir(folder.path()).entryList(QDir::Files).size() == 1, "nothing is left beside it");
}

TEST_CASE("Export OBJ writes the pattern as it is, also with only the table shown; with nothing to export it is greyed",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-export-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("wide.obj");
    w.window.shelf()->layout(ViewLayout::TableOnly)->trigger();
    w.window.tick();
    const std::size_t before = trianglesOf(w.window.session().shownMesh());
    setChest(w, "120 cm");
    w.window.tick();
    REQUIRE(w.window.exportObj(path));
    const std::size_t written = sim::loadObj(path.toStdString()).value().triangles.size();
    EXPECT(written > before, "the wider chest is in the file");
    EXPECT(written == trianglesOf(sim::meshOf(w.doc(), evaluate(w.doc()))), "as the pattern is now");

    const Answering answer(QMessageBox::Discard);
    choose(w, "fileNew");
    EXPECT(!w.window.findChild<QAction*>("fileExportObj")->isEnabled(), "an empty table has nothing to export");
    w.window.shelf()->undo()->trigger();
    choose(w, "fileSample0");
    EXPECT(w.window.findChild<QAction*>("fileExportObj")->isEnabled(), "a garment has");
}

TEST_CASE("Help > About names the version, the commit and the licences",
          "[qt]") {
    const Window w;
    auto* item = w.window.findChild<QAction*>("helpAbout");
    REQUIRE(item != nullptr);
    item->trigger();
    auto* about = w.window.findChild<QMessageBox*>("about");
    REQUIRE(about != nullptr);
    EXPECT(about->isVisible(), "it is shown, and the window goes on");
    const QString text = about->text();
    EXPECT(text.startsWith("Twintailor " TWINTAILOR_PROJECT_VERSION), "the version CMakeLists.txt names");
    EXPECT(text.contains(QRegularExpression(R"(^\S+ [0-9.]+(\+\d+)? \(\w+\), built \d\d-\d\d-20\d\d \d\d:\d\d\n)")),
           "how many commits after it, the commit, and when it was built");
    EXPECT((text.contains("MIT") && text.contains("LGPL 3") && text.contains("THIRD-PARTY.md")),
           "the licences, and where the rest is said");
    about->close();
}

// The README's walk through "A first garment": what it tells a new user to do must work.
TEST_CASE("the README's first garment: the trousers drape, take a wider waist, and export",
          "[qt]") {
    Window w;
    choose(w, "fileSample6");
    w.waitForTheBody();
    const session::Session& session = w.window.session();
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 400; ++i) {
        w.window.tick();
    }
    EXPECT((session.clothShown() && !session.cloth().state->sewing && session.cloth().open.empty()), "every seam closes");

    type(w.window.parameters()->field(w.parameter("waist")), "80");
    for (int i = 0; i < 400; ++i) {
        w.window.tick();
    }
    EXPECT(w.window.parameters()->field(w.parameter("waist"))->text() == "80", "a waist of 80 cm is taken");
    EXPECT((session.editor().shapes().errors.empty() && session.cloth().open.empty()), "and the trousers still close");

    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-readme-XXXXXX");
    REQUIRE(folder.isValid());
    EXPECT(w.window.exportObj(folder.filePath("trousers.obj")), "and it is exported");
}

// Numbers start again in every pattern, so its first panel and shape have those of the last one's.
TEST_CASE("a layer of another pattern that has the same number is shown as what it is",
          "[qt]") {
    Window w;
    // Opens a pattern of one panel with this shape, selects the panel and says what its layer's card is called.
    const auto cardOf = [&](auto shape) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "panel"});
        const OpId layer = doc.add(panel, shape);
        w.window.open(std::move(doc), "pattern");
        w.window.select(panel);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        const auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(layer.value));
        REQUIRE(card != nullptr);
        const auto* name = card->findChild<QPushButton*>("layerName");
        REQUIRE(name != nullptr);
        return name->text();
    };
    EXPECT(cardOf(RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 30_cm}) == "Ring", "three numbers");
    // The same numbers name a shape with two now: its card is made for it, and no third number is read.
    EXPECT(cardOf(Rect{.width = 40_cm, .height = 20_cm}) == "Rectangle", "two numbers");
    EXPECT(cardOf(Circle{.radius = 10_cm}) == "Circle", "and another two, called by their own name");
}

namespace {

// Types into a field of an active window and stays in it: no Enter, as a hand
// that goes for something else with the mouse.
void startTyping(Window& w,
                 QLineEdit* field,
                 const QString& text) {
    REQUIRE(field != nullptr);
    w.window.activateWindow();
    QApplication::processEvents();
    field->setFocus();
    REQUIRE(field->hasFocus());
    field->selectAll();
    QTest::keyClicks(field, text);
}

// A click in the middle of a widget, as the mouse makes it.
void clickOn(QWidget* widget) {
    REQUIRE(widget != nullptr);
    const QPointF at = widget->rect().center();
    send(widget, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
    send(widget, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
    QApplication::processEvents();
}

QToolButton* buttonOfLayer(Window& w,
                           OpId layer,
                           const char* button) {
    const auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(layer.value));
    REQUIRE(card != nullptr);
    return card->findChild<QToolButton*>(button);
}

QToolButton* addParameterButton(Window& w) {
    for (QToolButton* button : w.window.parameters()->findChildren<QToolButton*>()) {
        if (button->toolTip() == "Add a parameter") {
            return button;
        }
    }
    FAIL("no button adds a parameter");
}

// The kind '+' offers: the menu it opened is closed and the kind chosen.
void addKind(Window& w,
             const QString& kind) {
    auto* kinds = w.window.parameters()->findChild<QMenu*>("parameterKinds");
    REQUIRE(kinds != nullptr);
    EXPECT((kinds->isVisible()), "'+' asks what kind of parameter it is");
    for (QAction* action : kinds->actions()) {
        if (action->text() == kind) {
            kinds->close();
            action->trigger();
            QApplication::processEvents();
            return;
        }
    }
    FAIL("'+' offers no such kind");
}

}  // namespace

// #344
TEST_CASE("a parameter is made in Parameters as a length or a share, and shows its unit",
          "[qt]") {
    Window w;
    const std::size_t parameters = w.doc().parameters().size();
    clickOn(addParameterButton(w));
    addKind(w, "A share, in %");
    REQUIRE(w.doc().parameters().size() == parameters + 1);
    const Param share = w.doc().parameters().back();
    EXPECT((w.doc().get(share).unit == Unit::Fraction), "a share is made");
    EXPECT((w.window.parameters()->field(share)->unit() == Unit::Fraction && w.window.parameters()->field(share)->text() == "50"),
           "and shown in %: half is 50");
    clickOn(addParameterButton(w));
    addKind(w, "A length, in cm");
    EXPECT((w.doc().get(w.doc().parameters().back()).unit == Unit::Length), "a length is made too");
}

TEST_CASE("a number typed in a layer is taken before a click on another layer's eye or bin does anything",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const OpId rect = first<Rect>(w.doc(), front);
    const OpId armhole = first<Curve>(w.doc(), front);
    const auto width = [&] { return asNumber(std::get<Rect>(w.doc().get(rect)).width); };

    startTyping(w, w.window.attributes()->field(rect, FieldId{0}), "33");
    clickOn(buttonOfLayer(w, armhole, "eye"));
    EXPECT((!w.doc().enabled(armhole) && width() == 33.0), "the width is taken and the layer switched off");
    EXPECT((w.window.attributes()->field(rect, FieldId{0})->text() == "33"), "and the field shows it");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().enabled(armhole) && width() == 33.0), "the width was taken first: one undo switches the layer on and leaves it");

    startTyping(w, w.window.attributes()->field(rect, FieldId{0}), "34");
    settle(w);  // the rows the undo made again are laid out over a few events
    clickOn(buttonOfLayer(w, armhole, "remove"));
    EXPECT((!w.doc().contains(armhole) && width() == 34.0), "the width is taken and the layer removed");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().contains(armhole) && width() == 34.0), "one undo brings the layer back and leaves the width");
}

// Not every change comes from a click: rows may be made again under a field that is typed in.
TEST_CASE("rows made again while a number is typed in one report it afterwards, and nothing is lost",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    const OpId rect = first<Rect>(w.doc(), front);
    const OpId armhole = first<Curve>(w.doc(), front);
    startTyping(w, w.window.attributes()->field(rect, FieldId{0}), "33");
    emit w.window.attributes()->layerSwitched(armhole, false);
    QApplication::processEvents();
    EXPECT((!w.doc().enabled(armhole) && asNumber(std::get<Rect>(w.doc().get(rect)).width) == 33.0),
           "the layer is off and the width taken");
    EXPECT((w.window.attributes()->field(rect, FieldId{0})->text() == "33"), "the new row shows it");

    const Param chest = w.parameter("chest");
    const std::size_t parameters = w.doc().parameters().size();
    startTyping(w, w.window.parameters()->field(chest), "104");
    emit w.window.parameters()->addRequested(Unit::Length);
    QApplication::processEvents();
    EXPECT((w.doc().parameters().size() == parameters + 1 && asNumber(w.doc().get(chest).value) == 104.0),
           "a parameter is added and the chest taken");
}

TEST_CASE("a parameter typed but not entered is kept when '+' or a bin is clicked",
          "[qt]") {
    Window w;
    const Param chest = w.parameter("chest");
    const std::size_t parameters = w.doc().parameters().size();
    startTyping(w, w.window.parameters()->field(chest), "104");
    clickOn(addParameterButton(w));
    addKind(w, "A length, in cm");
    EXPECT((w.doc().parameters().size() == parameters + 1), "'+' adds a parameter");
    EXPECT((asNumber(w.doc().get(chest).value) == 104.0), "and the chest typed before it is kept");

    const Param added = w.doc().parameters().back();
    startTyping(w, w.window.parameters()->field(chest), "110");
    const QList<QToolButton*> bins = w.window.parameters()->findChildren<QToolButton*>("removeParameter");
    REQUIRE(!bins.isEmpty());
    clickOn(bins.back());
    EXPECT((!w.doc().contains(added) && asNumber(w.doc().get(chest).value) == 110.0), "a bin removes its parameter and the chest is kept");
}

TEST_CASE("Escape or a tool chosen while a panel is dragged on the table puts it back, with nothing to undo",
          "[qt]") {
    for (const bool escape : {true, false}) {
        Table w;
        const PanelId plain = w.panel("plain");
        const Vec2 was = w.doc().get(plain).at;
        const QPointF at = w.table()->toScreen(w.middle(plain));
        send(w.table(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(w.table(), QEvent::MouseMove, by(at, w.table(), 8, 0), Qt::NoButton, Qt::LeftButton, {});
        REQUIRE(w.doc().get(plain).at.x != was.x);
        if (escape) {
            pressKey(w.table(), Qt::Key_Escape);
        } else {
            choose(w, Tool::Rectangle);
        }
        const char* how = escape ? "Escape" : "a tool chosen";
        EXPECT((w.doc().get(plain).at == was), std::string(how) + " puts the panel back");
        // The button is still down: the rest of the drag is over.
        send(w.table(), QEvent::MouseMove, by(at, w.table(), 12, 3), Qt::NoButton, Qt::LeftButton, {});
        send(w.table(), QEvent::MouseButtonRelease, by(at, w.table(), 12, 3), Qt::LeftButton, Qt::NoButton, {});
        EXPECT((w.doc().get(plain).at == was), std::string(how) + " ends the drag");
        EXPECT((!w.window.shelf()->undo()->isEnabled() && !w.window.shelf()->redo()->isEnabled()),
               std::string(how) + " leaves nothing to undo or redo");
    }
}

TEST_CASE("Escape in the 3D view, or a tool chosen, while the gizmo is dragged puts the panel back",
          "[qt]") {
    for (const bool escape : {true, false}) {
        Window w;
        SpaceView& space = *w.window.space();
        const PanelId front = frontPanel(w).first;
        w.window.select(front);
        w.window.shelf()->action(Tool::Move)->trigger();
        w.window.tick();
        const Arrangement was = w.doc().get(front).arrangement;
        REQUIRE(space.gizmo().has_value());
        // The square in the middle of the gizmo.
        const std::optional<render::PicturePoint> middle = render::pictureOf(space.view(), space.gizmo()->centre);
        REQUIRE(middle.has_value());
        const QPointF at = onView(space, *middle);
        space.press(at, Qt::LeftButton, {});
        space.moveTo(at + QPointF(40.0, 0.0), Qt::LeftButton, {});
        w.window.tick();
        REQUIRE(!(w.doc().get(front).arrangement == was));
        if (escape) {
            space.key(QKeyCombination(Qt::Key_Escape));
        } else {
            w.window.shelf()->action(Tool::Rotate)->trigger();
        }
        space.moveTo(at + QPointF(60.0, 10.0), Qt::LeftButton, {});
        space.release(Qt::LeftButton);
        w.window.tick();
        const char* how = escape ? "Escape" : "a tool chosen";
        EXPECT((w.doc().get(front).arrangement == was), std::string(how) + " puts the panel back and ends the drag");
        EXPECT((!w.window.shelf()->undo()->isEnabled()), std::string(how) + " leaves nothing to undo");
        EXPECT((w.window.selection().panel == front), "the panel stays selected");
    }
}

TEST_CASE("another button pressed and let go while the cloth is pulled changes nothing; its own button lets it go",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const PanelId front = frontPanel(w).first;
    w.window.select(front);
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    const session::Session& session = w.window.session();
    REQUIRE(session.clothShown());
    // Real mouse events on the surface the picture is drawn on; without Vulkan there is none.
    auto* surface = space.findChild<QWidget*>("spacePicture");
    const auto press = [&](QPointF at, Qt::MouseButton button, Qt::MouseButtons held) {
        if (surface) {
            send(surface, QEvent::MouseButtonPress, at, button, held, {});
        } else {
            space.press(at, button, {});
        }
    };
    const auto move = [&](QPointF at, Qt::MouseButtons held) {
        if (surface) {
            send(surface, QEvent::MouseMove, at, Qt::NoButton, held, {});
        } else {
            space.moveTo(at, held, {});
        }
        w.window.tick();
    };
    const auto release = [&](QPointF at, Qt::MouseButton button, Qt::MouseButtons held) {
        if (surface) {
            send(surface, QEvent::MouseButtonRelease, at, button, held, {});
        } else {
            space.release(button);
        }
        w.window.tick();
    };
    const render::PicturePoint middle = frontPanel(w).second;
    const double scale = space.inPicture({1, 1}).x;
    const QPointF from = onView(space, {middle.x - 30.0 * scale, middle.y + 30.0 * scale});
    press(from, Qt::LeftButton, Qt::LeftButton);
    move(from + QPointF(20.0, -10.0), Qt::LeftButton);
    REQUIRE(session.pulling());
    press(from + QPointF(20.0, -10.0), Qt::RightButton, Qt::LeftButton | Qt::RightButton);
    release(from + QPointF(20.0, -10.0), Qt::RightButton, Qt::LeftButton);
    EXPECT(session.pulling(), "the other button leaves the cloth held");
    move(from + QPointF(40.0, -20.0), Qt::LeftButton);
    release(from + QPointF(40.0, -20.0), Qt::LeftButton, Qt::NoButton);
    EXPECT((!session.pulling()), "its own button lets it go");

    press(from, Qt::LeftButton, Qt::LeftButton);
    move(from + QPointF(20.0, -10.0), Qt::LeftButton);
    press(from + QPointF(20.0, -10.0), Qt::RightButton, Qt::LeftButton | Qt::RightButton);
    release(from + QPointF(20.0, -10.0), Qt::LeftButton, Qt::RightButton);
    release(from + QPointF(20.0, -10.0), Qt::RightButton, Qt::NoButton);
    EXPECT((!session.pulling()), "also when the other button is let go last");
}

TEST_CASE("Escape in the 3D view while the cloth is pulled takes the pull back",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const PanelId front = frontPanel(w).first;
    w.window.select(front);
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->action(Tool::Select)->trigger();
    w.window.tick();
    const session::Session& session = w.window.session();
    const std::uint64_t step = session.editor().step();
    const render::PicturePoint middle = frontPanel(w).second;
    const double scale = space.inPicture({1, 1}).x;
    const QPointF from = onView(space, {middle.x - 30.0 * scale, middle.y + 30.0 * scale});
    space.press(from, Qt::LeftButton, {});
    for (int i = 1; i <= 4; ++i) {
        space.moveTo(from + QPointF(10.0 * i, -5.0 * i), Qt::LeftButton, {});
        w.window.tick();
    }
    REQUIRE((session.pulling() && session.editor().step() != step));
    space.key(QKeyCombination(Qt::Key_Escape));
    w.window.tick();
    EXPECT((!session.pulling() && session.editor().step() == step), "the cloth is let go and the pull is no step to undo");
    space.moveTo(from + QPointF(60.0, -30.0), Qt::LeftButton, {});
    space.release(Qt::LeftButton);
    w.window.tick();
    EXPECT((!session.pulling() && session.editor().step() == step), "the rest of the drag is over");
}

TEST_CASE("an instance's list of sources follows a rename of another panel",
          "[qt]") {
    Window w;
    const PanelId back = w.panel("back");
    w.window.select(w.panel("front"));
    w.window.shelf()->instance()->trigger();
    const auto listed = [&] {
        QApplication::processEvents();  // rows that were just made are shown
        QStringList entries;
        for (const QComboBox* list : w.window.attributes()->findChildren<QComboBox*>("panelReference")) {
            if (list->parentWidget() && list->isVisible()) {
                for (int i = 0; i < list->count(); ++i) {
                    entries << list->itemText(i);
                }
            }
        }
        return entries;
    };
    REQUIRE(listed().contains("back"));
    w.window.outliner()->rename(back, "yoke");
    REQUIRE(w.doc().get(back).name == "yoke");
    EXPECT((listed().contains("yoke") && !listed().contains("back")), "the list offers the panel by its new name");
}

TEST_CASE("Save waits while the length bar shows what cannot be used, and says why",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-length-XXXXXX");
    REQUIRE(folder.isValid());
    const QString file = folder.filePath("length.twintail");
    REQUIRE(w.window.saveAs(file));
    const auto savedWidth = [&] {
        const std::variant<SavedScene, FileError> read = twintailor::open(file.toStdString());
        const Document& saved = std::get<SavedScene>(read).document;
        return *asNumber(std::get<Rect>(saved.get(first<Rect>(saved, plain))).width);
    };
    w.window.select(plain);
    const OpRef<Rect> rect(first<Rect>(w.doc(), plain));
    emit w.table()->gestured(session::EditLength{plain, rect.bottom()});
    QLineEdit* field = w.table()->lengthEditor();
    REQUIRE(field != nullptr);
    field->setText("42");
    field->setText("42 +");
    REQUIRE(!w.table()->lengthCard()->problem().isEmpty());
    choose(static_cast<Window&>(w), "fileSave");
    EXPECT((savedWidth() == 30.0), "nothing is saved");
    EXPECT((w.window.helpLine().contains("cannot be used") && w.window.helpLine().contains("Esc")),
           "the help line says why, and what to do");
    EXPECT((w.table()->lengthEditor() && w.table()->lengthEditor()->text() == "42 +"), "the bar stays as it was typed");
    field->setText("45");
    choose(static_cast<Window&>(w), "fileSave");
    EXPECT((savedWidth() == 45.0 && w.window.helpLine() == "Saved."), "put right, it is saved");
}

TEST_CASE("a length is dragged from the number typed, whatever sign the system writes decimals with",
          "[qt]") {
    application();
    // The C library reads numbers the way the system's language writes them, once a program asks it to.
    struct Locale {
        std::string was = std::setlocale(LC_ALL, nullptr);
        ~Locale() { std::setlocale(LC_ALL, was.c_str()); }
    };
    const Locale restored;
    if (!std::setlocale(LC_ALL, "de-DE") && !std::setlocale(LC_ALL, "de_DE.UTF-8")) {
        SKIP("This machine has no German locale.");
    }
    ValueField field(Unit::Length);
    field.setDragWhileTyping(true);
    field.resize(100, 24);
    field.setText("12.5 cm");
    double dragged = 0.0;
    QObject::connect(&field, &ValueField::dragged, [&](double value, session::DragPhase) { dragged = value; });
    send(&field, QEvent::MouseButtonPress, {10, 10}, Qt::LeftButton, Qt::LeftButton, {});
    send(&field, QEvent::MouseMove, {20, 10}, Qt::NoButton, Qt::LeftButton, {});
    send(&field, QEvent::MouseButtonRelease, {20, 10}, Qt::LeftButton, Qt::NoButton, {});
    EXPECT((std::abs(dragged - 13.5) < 1e-9), "ten pixels on from 12.5 cm");
}

TEST_CASE("the 3D view says why it could not draw, once until it draws again",
          "[qt]") {
    const Window w;
    SpaceView& space = *w.window.space();
    const auto fail = [&] {
        space.couldNotDraw("The graphics card is gone");
        QApplication::processEvents();
    };
    fail();
    EXPECT((w.window.helpLine() == "The graphics card is gone. Save your work and start Twintailor again."), "why, and what to do");
    EXPECT((space.problem() == "The graphics card is gone"), "the view keeps why");
    emit w.window.table()->told("Something else.");  // words that draw nothing
    const QString other = w.window.helpLine();
    fail();
    EXPECT((w.window.helpLine() == other), "tried again with the next picture, it is not said again");
    emit space.drawn(1.0);
    EXPECT(space.problem().isEmpty(), "a picture drawn: there is no problem");
    fail();
    EXPECT(w.window.helpLine().startsWith("The graphics card is gone"), "failing after that is news");
}

// A field that is open for typing is dragged from the number in it, if it is a plain one in its own unit.
TEST_CASE("only a plain number in the field's own unit is dragged from what is typed",
          "[qt]") {
    application();
    // The number a pull of ten pixels to the right gives, from `typed`; none if it gives nothing.
    const auto pulled = [](Unit unit, const char* typed) {
        ValueField field(unit);
        field.setDragWhileTyping(true);
        field.setDragStep(1.0);
        field.resize(100, 24);
        field.setText(typed);
        std::optional<double> value;
        QObject::connect(&field, &ValueField::dragged, [&](double to, session::DragPhase) { value = to; });
        send(&field, QEvent::MouseButtonPress, {10, 10}, Qt::LeftButton, Qt::LeftButton, {});
        send(&field, QEvent::MouseMove, {20, 10}, Qt::NoButton, Qt::LeftButton, {});
        send(&field, QEvent::MouseButtonRelease, {20, 10}, Qt::LeftButton, Qt::NoButton, {});
        return value;
    };
    const auto from = [&](Unit unit, const char* typed, double number) {
        const std::optional<double> value = pulled(unit, typed);
        INFO("'" << typed << "'");
        REQUIRE(value.has_value());
        CHECK(std::abs(*value - (number + 10.0)) < 1e-9);
    };
    from(Unit::Length, "5", 5.0);
    from(Unit::Length, "-5", -5.0);
    from(Unit::Length, "+5", 5.0);
    from(Unit::Length, ".5", 0.5);
    from(Unit::Length, "-.5", -0.5);
    from(Unit::Length, "5.", 5.0);
    from(Unit::Length, "  12.5  ", 12.5);
    from(Unit::Length, "12.5 cm", 12.5);
    from(Unit::Length, "12.5cm", 12.5);
    from(Unit::Fraction, "50 %", 0.5);  // a share's value: the half that "50 %" says
    from(Unit::Angle, "34°", 34.0);
    from(Unit::Angle, "-14 °", -14.0);
    from(Unit::None, "7", 7.0);
    // Whatever the unit, a number as the program writes it is pulled, and selected without its unit.
    for (const Unit unit : {Unit::Length, Unit::Angle, Unit::Fraction, Unit::None}) {
        const std::string written = formatValue(unit == Unit::Fraction ? 0.25 : 12.5, unit);
        INFO("'" << written << "'");
        CHECK(pulled(unit, written.c_str()).has_value());
        ValueField field(unit);
        field.setText(QString::fromStdString(written));
        field.selectNumber();
        CHECK(field.selectedText() == (unit == Unit::Fraction ? "25" : "12.5"));
    }
    for (const char* odd : {"",    "-",   "+",    ".",        "+-5", "-+5",  "--5", "++5", "5 mm", "5 cm x", "5 5",
                            "5..", "inf", "-inf", "infinity", "nan", "0x10", "1e3", "= 5", "2*3",  "width"}) {
        INFO("'" << odd << "'");
        CHECK(!pulled(Unit::Length, odd).has_value());
    }
}

TEST_CASE("a layer whose whole formula was a parameter can still be looked at once the parameter is removed",
          "[qt]") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 20_cm});
    Window w;
    w.window.open(std::move(doc), "test");
    emit w.window.parameters()->removeRequested(width);
    w.window.select(panel);
    const FieldId id = fields(w.doc().get(rect))[0].id;
    EXPECT((w.doc().parameters().empty() && w.window.attributes()->field(rect, id) != nullptr), "its field is there");
    EXPECT(w.window.attributes()->field(rect, id)->text().contains("<removed>"), "it says that its parameter is gone");
    startTyping(w, w.window.attributes()->field(rect, id), "30");
    pressEnter(w.window.attributes()->field(rect, id));
    EXPECT_NEAR(w.window.session().editor().shapes()[panel].length(rect.bottom()), 30.0, "it takes another value");
    w.window.shelf()->undo()->trigger();
    w.window.shelf()->undo()->trigger();
    EXPECT((w.window.attributes()->field(rect, id)->text() == "= width"), "and undo brings the parameter back");
}

TEST_CASE("a number typed for a panel is taken for it when another panel comes to be shown without a click",
          "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    const PanelId back = w.panel("back");
    w.window.select(front);
    AttributeEditor* editor = w.window.attributes();
    // Opens a section of the Attribute Editor by its header, as a click does.
    const auto open = [&](const QString& title) {
        for (QPushButton* header : editor->findChildren<QPushButton*>("sectionHeader")) {
            if (header->text().endsWith(title)) {
                header->click();
            }
        }
    };
    const auto x = [&](PanelId panel) { return w.doc().get(panel).arrangement.at.x; };
    const double backX = x(back);
    ValueField* field = editor->spaceField(session::SpaceField::X);
    open("In space");
    startTyping(w, field, "250");
    w.window.select(back);  // not by a click, which would take the number first
    QApplication::processEvents();
    EXPECT((x(front) == 250.0 && x(back) == backX), "the number goes to the panel it was typed for");
    EXPECT((!field->hasFocus() && field->text() == fieldText(backX, Unit::Length)), "and the field shows the other panel's");

    open("Particles");
    startTyping(w, editor->particleDistance(), "2.5");
    w.window.select(front);
    QApplication::processEvents();
    EXPECT((w.doc().get(back).particleDistance == 2.5 && !w.doc().get(front).particleDistance), "so does a particle distance");

    startTyping(w, field, "1 / 0");
    w.window.select(back);
    QApplication::processEvents();
    EXPECT((x(front) == 250.0 && x(back) == backX), "what cannot be taken changes neither panel");
    EXPECT((w.window.helpLine().startsWith("Not changed") && !field->refused()),
           "it is said, and the field, which shows the other panel, is not marked");

    startTyping(w, editor->grain(), "1 / 0");
    w.window.select(front);
    QApplication::processEvents();
    EXPECT((w.doc().get(back).grain == std::nullopt && w.window.helpLine().startsWith("Not changed")),
           "nor does a grain that is no number");
}

namespace {

// The header of a section of the Attribute Editor, by the title after its arrow.
QPushButton* sectionHeader(Window& w,
                           const QString& title) {
    for (QPushButton* header : w.window.attributes()->findChildren<QPushButton*>("sectionHeader")) {
        if (header->text().endsWith(title)) {
            return header;
        }
    }
    FAIL("no section " << title.toStdString());
}

}  // namespace

// #257
TEST_CASE("a closed section of the Attribute Editor gives up its room: closed, the Layers header sits directly under the section above",
          "[qt]") {
    Window w;
    w.window.select(w.panel("front"));
    QWidget* layers = sectionHeader(w, "Layers")->parentWidget();
    // The foot of what is shown above the Layers section.
    const auto above = [&] {
        int foot = 0;
        for (const QPushButton* header : w.window.attributes()->findChildren<QPushButton*>("sectionHeader")) {
            const QWidget* section = header->parentWidget();
            if (section != layers && section->isVisible() && section->y() < layers->y()) {
                foot = std::max(foot, section->y() + section->height());
            }
        }
        return foot;
    };
    for (const int height : {700, 1300}) {
        INFO("a window " << height << " high");
        w.window.resize(1400, height);
        settle(w);
        sectionHeader(w, "Layers")->click();
        settle(w);
        EXPECT((layers->y() == above()), "closed, it sits directly under the section above");
        EXPECT((sectionHeader(w, "Layers")->y() == 0 && layers->height() == sectionHeader(w, "Layers")->height()),
               "and is its header only");
        for (const QPushButton* header : w.window.attributes()->findChildren<QPushButton*>("sectionHeader")) {
            const QWidget* section = header->parentWidget();
            if (section->isVisible()) {
                EXPECT((section->height() <= section->sizeHint().height()), "no other section is stretched into the room");
            }
        }
        sectionHeader(w, "Layers")->click();
        settle(w);
        EXPECT((layers->y() + layers->height() == layers->parentWidget()->height()), "opened again, it reaches the foot of the editor");
    }
}

// #256
TEST_CASE("the eye of a layer is at the same place on screen before and after switching it off, with a seam that the layer breaks",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId cut = doc.add(Panel{.name = "cut"});
    const OpRef<Rect> rect = doc.add(cut, Rect{.width = 30_cm, .height = 40_cm});
    // Under the cut, layers enough that their list has to be scrolled.
    for (int i = 0; i < 10; ++i) {
        doc.add(cut, Scale{.x = 1.0, .y = 1.0});
    }
    const OpRef<LineBetween> line = lineOnEdges(doc, cut, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
    const OpRef<Cut> half = doc.add(cut, Cut{.along = line.line()});
    // On the cut, a step that has a problem without it, shown above it.
    doc.add(cut, AddPoint{.at = {half.edge(), 0.5}});
    const PanelId other = doc.add(Panel{.name = "other", .at = {50, 0}});
    const OpRef<Rect> band = doc.add(other, Rect{.width = 30_cm, .height = 10_cm});
    const SeamId seam = doc.add(Seam::between({cut, half.edge()}, {other, band.top()}));
    w.window.open(std::move(doc), "broken");
    w.window.select(cut);
    settle(w);

    auto* list = w.window.attributes()->findChild<QScrollArea*>("layerScroll");
    const auto card = [&] {
        const auto* found = w.window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
        REQUIRE(found != nullptr);
        return found;
    };
    const int high = card()->height();
    const OpId layer = half;
    const auto eye = [&] { return buttonOfLayer(w, layer, "eye")->mapToGlobal(QPoint()); };
    for (const bool scrolled : {false, true}) {
        INFO((scrolled ? "the list scrolled" : "the list at its top"));
        if (scrolled) {
            list->verticalScrollBar()->setValue(30);
            settle(w);
            REQUIRE(list->verticalScrollBar()->value() == 30);
        }
        const QPoint before = eye();
        clickOn(buttonOfLayer(w, layer, "eye"));
        settle(w);
        REQUIRE(!w.doc().enabled(layer));
        REQUIRE(!w.window.session().editor().shapes().errors.empty());
        const auto sewn = std::ranges::find(w.window.session().editor().shapes().seams, seam, &SeamResult::seam);
        REQUIRE((sewn != w.window.session().editor().shapes().seams.end() && !sewn->sewn()));
        EXPECT((eye() == before), "switched off, the eye is where it was");
        EXPECT((card()->height() == high), "the broken seam's card keeps its height");
        EXPECT((card()->findChild<QLabel*>("seamLengths")->text() == "Broken" && card()->toolTip().startsWith("Broken: ")),
               "it says that it is broken, and its tooltip why");
        w.window.shelf()->undo()->trigger();
        settle(w);
        EXPECT((w.doc().enabled(layer) && eye() == before), "and stays through undo");
        w.window.shelf()->redo()->trigger();
        settle(w);
        EXPECT((!w.doc().enabled(layer) && eye() == before), "and through redo");
        clickOn(buttonOfLayer(w, layer, "eye"));
        settle(w);
        REQUIRE(w.doc().enabled(layer));
        EXPECT((eye() == before), "and switched on again, too");
    }
}

// #256: three layers only, so the list has nothing to scroll.
TEST_CASE("a layer with a problem keeps its height and says why in its tooltip, so the eye of the layer below stays",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = {rect.top(), 0.5}});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = point.after(rect.top()), .bulge = 3_cm});
    w.window.open(std::move(doc), "short");
    w.window.select(panel);
    settle(w);
    const OpId layer = point;
    const auto eye = [&] { return buttonOfLayer(w, layer, "eye")->mapToGlobal(QPoint()); };
    const auto above = [&] {
        const auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(OpId(curve).value));
        REQUIRE(card != nullptr);
        return card;
    };
    const auto summary = [&] {
        const auto* label = above()->findChild<QLabel*>("layerSummary");
        REQUIRE(label != nullptr);
        return label;
    };
    const QPoint before = eye();
    const int high = above()->height();
    const QString value = summary()->text();
    for (int round = 0; round < 2; ++round) {
        clickOn(buttonOfLayer(w, layer, "eye"));
        settle(w);
        const QString wrong = w.window.attributes()->problemShown(curve);
        REQUIRE((!w.doc().enabled(layer) && !wrong.isEmpty()));
        EXPECT((eye() == before && above()->height() == high), "switched off, the eye is where it was");
        EXPECT((!summary()->pixmap().isNull() && summary()->text().isEmpty()), "the layer above has a warning sign where its value was");
        EXPECT((above()->toolTip() == wrong), "and its tooltip says what is wrong");
        EXPECT((above()->findChild<QPushButton*>("layerName")->toolTip().startsWith(wrong)), "its name's tooltip too");
        clickOn(buttonOfLayer(w, layer, "eye"));
        settle(w);
        REQUIRE((w.doc().enabled(layer) && w.window.attributes()->problemShown(curve).isEmpty()));
        EXPECT((eye() == before && above()->height() == high), "and switched on again, too");
        EXPECT((summary()->text() == value && summary()->pixmap().isNull() && above()->toolTip().isEmpty()),
               "with its value back and nothing to say");
    }
}

// #256
TEST_CASE("switching any layer of any sample off and on moves no layer, with every section open",
          "[qt][slow]") {
    Window w;
    AttributeEditor& editor = *w.window.attributes();
    // Where each layer's eye is on screen, top first.
    const auto eyes = [&] {
        std::vector<QPoint> at;
        for (const OpId layer : editor.layersShown()) {
            at.push_back(buttonOfLayer(w, layer, "eye")->mapToGlobal(QPoint()));
        }
        return at;
    };
    std::size_t switched = 0;
    for (std::size_t sample = 0; sample < session::samples().size(); ++sample) {
        w.window.openSample(sample);
        w.waitForTheBody();
        for (const PanelId panel : w.doc().panels()) {
            w.window.select(panel);
            for (const char* title : {"In space", "On the table", "Particles"}) {
                if (sectionHeader(w, title)->parentWidget()->height() == sectionHeader(w, title)->height()) {
                    sectionHeader(w, title)->click();
                }
            }
            settle(w);
            const std::vector<OpId> made = w.doc().operations(panel);
            for (std::size_t i = 1; i < made.size(); ++i) {
                INFO(session::samples()[sample].name << ", " << w.doc().get(panel).name << ", layer " << i + 1);
                const std::vector<QPoint> before = eyes();
                emit editor.layerSwitched(made[i], false);
                settle(w);
                if (w.doc().enabled(made[i])) {
                    continue;  // refused
                }
                ++switched;
                EXPECT((eyes() == before), "switched off, every eye is where it was");
                if (std::holds_alternative<Dart>(w.doc().get(made[i]))) {
                    const QList<QLabel*> said = editor.findChildren<QLabel*>("seamLengths");
                    EXPECT(
                        (std::ranges::any_of(said, [](const QLabel* lengths) { return lengths->isVisible() && lengths->text() == "Off"; })),
                        "a dart switched off keeps the seam of its legs in the list, off with its layer and not broken");
                }
                emit editor.layerSwitched(made[i], true);
                settle(w);
                EXPECT((eyes() == before), "and switched on again");
            }
        }
    }
    EXPECT((switched > 50), "the samples have layers to switch");
}

// #157: this program's own operator new, so that memory can run out on purpose.
namespace {

std::atomic<std::size_t> noPieceOf{0};  // from this size on nothing can be had; 0: all can

// While there is one, nothing as large as `from` bytes can be had.
struct NoMemory {
    explicit NoMemory(std::size_t from) { noPieceOf = from; }
    ~NoMemory() { noPieceOf = 0; }
    NoMemory(const NoMemory&) = delete;
    NoMemory& operator=(const NoMemory&) = delete;
};

}  // namespace

void* operator new(std::size_t size) {
    if (const std::size_t from = noPieceOf.load(std::memory_order_relaxed); from != 0 && size >= from) {
        throw std::bad_alloc();
    }
    if (void* made = std::malloc(size ? size : 1)) {
        return made;
    }
    throw std::bad_alloc();
}
// NOLINTBEGIN(readability-inconsistent-declaration-parameter-name): what is freed is named _Block by Windows
void operator delete(void* made) noexcept { giveBack(made); }
void operator delete(void* made,
                     std::size_t) noexcept {
    giveBack(made);
}
// NOLINTEND(readability-inconsistent-declaration-parameter-name)

// #157
TEST_CASE("a pattern or an avatar too large for memory is said in the help line; the pattern stays as it was, and the program goes on",
          "[qt]") {
    Window w;
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-memory-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("shirt.twintail");
    REQUIRE(w.window.saveAs(path));  // with the avatar in it: a large file
    const auto bytes = [&](const QString& which) {
        QFile file(which);
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    const QByteArray saved = bytes(path);
    setChest(w, "120 cm");
    const std::string before = toText(w.doc());
    constexpr std::size_t large = 64U << 10;
    const auto stays = [&](const char* what) {
        INFO(what << ": " << w.window.helpLine().toStdString());
        EXPECT((w.window.helpLine().contains("not enough memory")), "the help line says why");
        EXPECT((toText(w.doc()) == before && w.window.isWindowModified()), "the pattern is as it was, still unsaved");
    };
    bool done = true;
    {
        const NoMemory none(large);
        done = w.window.openFile(path);
    }
    EXPECT((!done), "the file is not opened");
    stays("opening");
    {
        const NoMemory none(large);
        done = w.window.saveAs(path);
    }
    EXPECT((!done && bytes(path) == saved), "nothing is saved, and the file is as it was");
    stays("saving");
    {
        const NoMemory none(large);
        done = w.window.loadAvatar(QCoreApplication::applicationDirPath() + "/assets/" + session::samples()[5].avatar);
    }
    EXPECT((!done), "the avatar is not put on");
    stays("reading an avatar");

    w.window.tick();
    EXPECT((w.window.openFile(path)), "with memory again, the file opens");
}

// ---- Seams on the table ----

namespace {

// Three plain panels in a row, 30 wide and 40 high: the left one is sewn to the
// middle one, and the middle one to the right one.
struct SewnRow : Window {
    PanelId left, middle, right;
    SeamId first, second;
    SewnRow() {
        Document doc;
        const auto panel = [&](const char* name, double x) { return doc.add(Panel{.name = name, .at = {x, 0}}); };
        left = panel("left", 0), middle = panel("middle", 50), right = panel("right", 100);
        const OpRef<Rect> a = doc.add(left, Rect{.width = 30_cm, .height = 40_cm});
        const OpRef<Rect> b = doc.add(middle, Rect{.width = 30_cm, .height = 40_cm});
        const OpRef<Rect> c = doc.add(right, Rect{.width = 30_cm, .height = 40_cm});
        first = doc.add(Seam::between({left, a.right()}, {middle, b.left()}));
        second = doc.add(Seam::between({middle, b.right()}, {right, c.left()}));
        window.open(std::move(doc), "sewn");
        window.tick();
    }
    TableView* table() const { return window.table(); }
    QPointF at(double x,
               double y) const {
        return table()->toScreen({x, y});
    }
    // On the first seam's left edge and the second one's right edge, away from the ends and their links;
    // a hair inside the panel, as a point exactly on the outline is inside or out by rounding.
    QPointF onFirst() const { return at(29.95, 15); }
    QPointF onSecond() const { return at(100.05, 15); }
    void seamMode() { window.shelf()->action(session::SelectionMode::Seam)->trigger(); }
    bool inSeamMode() const { return window.shelf()->action(session::SelectionMode::Seam)->isChecked(); }
    int amberLines() const {
        int count = 0;
        for (const render::Lines& lines : window.space()->scene()->lines) {
            count += static_cast<int>(lines.lift > 0.0F && lines.colour.red == 1.0F && lines.colour.blue < 0.5F);
        }
        return count;
    }
    // A card just made is shown once the events waiting are handled.
    QWidget* card(SeamId seam) const {
        QApplication::processEvents();
        return window.attributes()->findChild<QWidget*>(QString("seam%1").arg(seam.value));
    }
    // A card starts closed: a click on its top opens it, to type or pull its numbers.
    void unfold(SeamId seam) const { clickOn(card(seam)->findChild<QWidget*>("seamHead")); }
};

void hoverCard(QWidget* card,
               QEvent::Type type) {
    QEvent event(type);
    QApplication::sendEvent(card, &event);
}

}  // namespace

// #80
TEST_CASE("in the seam mode a click on a sewn edge chooses the seam, lit in both views; in the panel mode it takes the panel",
          "[qt]") {
    SewnRow w;
    click(w.table(), w.onFirst());
    EXPECT((w.window.selection().panel == w.left && w.window.selection().seams.empty()), "in the panel mode, the panel");

    w.seamMode();
    EXPECT((!w.window.selection().panel && w.window.helpLine().contains("Seam mode")),
           "the seam mode lets the panel go and says what a click takes");
    moveOver(w.table(), w.onSecond());
    EXPECT(w.table()->pointedSeamEdges().size() == 2, "the seam a click would take is lit");
    moveOver(w.table(), w.at(15, 20));
    EXPECT(w.table()->pointedSeamEdges().empty(), "none away from every seam");

    click(w.table(), w.onFirst());
    w.window.tick();
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first} && !w.window.selection().panel),
           "a click on a sewn edge chooses its seam");
    EXPECT((w.table()->litSeamEdges().size() == 2 && w.amberLines() == 2), "lit on the table and in 3D");
    click(w.table(), w.at(65, 20));
    EXPECT((w.window.selection().seams.empty() && !w.window.selection().panel),
           "a click inside a panel, away from the seams, chooses nothing");
    EXPECT(!canUndo(w), "choosing changes nothing");

    const std::pair<Vec2, Vec2> link = w.table()->seamLinks().front();
    click(w.table(), w.table()->toScreen((link.first + link.second) * 0.5));
    EXPECT(w.window.selection().seams.empty(),
           "its dotted link is not drawn while the seam is not looked at, and a click there chooses nothing");

    w.window.shelf()->action(session::SelectionMode::Panel)->trigger();
    click(w.table(), w.at(65, 20));
    EXPECT((w.window.selection().panel == w.middle && w.window.selection().seams.empty()), "back in the panel mode, a click takes a panel");
}

TEST_CASE("a point put on a sewn edge leaves its seam one: a click on either side of the point chooses it",
          "[qt]") {
    SewnRow w;
    w.window.shelf()->action(Tool::Point)->trigger();
    click(w.table(), w.at(30, 10));
    w.window.tick();
    REQUIRE(w.doc().seams().size() == 2);
    EXPECT((std::abs(w.window.session().editor().shapes()[w.first].lengthA - 40.0) < 1e-6), "the seam of the 40 cm side sews all of it");
    EXPECT((w.doc().get(w.left).at == Vec2{0, 0}), "the panel stays where it was on the table");
    w.seamMode();
    click(w.table(), w.at(30, 5));
    w.window.tick();
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first}), "a click on one side of the point chooses the seam");
    click(w.table(), w.at(30, 35));
    w.window.tick();
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first}), "and a click on the other side the same one");
}

TEST_CASE("Shift- or Ctrl-click and a box choose several seams; the Outliner marks each, and their cards are shown",
          "[qt]") {
    SewnRow w;
    w.seamMode();
    click(w.table(), w.onFirst());
    click(w.table(), w.onSecond(), Qt::ShiftModifier);
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first, w.second}), "Shift-click adds");
    EXPECT(w.table()->litSeamEdges().size() == 4, "both are lit");
    int marked = 0;
    for (int i = 0; i < w.window.outliner()->topLevelItem(4)->childCount(); ++i) {
        marked += static_cast<int>(w.window.outliner()->topLevelItem(4)->child(i)->isSelected());
    }
    EXPECT(marked == 2, "both rows are marked");
    EXPECT((w.window.attributes()->seamsShown() == std::vector<SeamId>{w.first, w.second} && w.card(w.first)->isVisible() &&
            w.card(w.second)->isVisible()),
           "and both have a card");
    click(w.table(), w.onFirst(), Qt::ControlModifier);
    EXPECT(w.window.selection().seams == std::vector<SeamId>{w.second}, "Ctrl-click takes one out");
    click(w.table(), w.at(65, 20), Qt::ShiftModifier);
    EXPECT(w.window.selection().seams == std::vector<SeamId>{w.second}, "Shift-click away from the seams keeps them");

    drag(w.table(), w.at(25, 30), w.at(105, 10));
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first, w.second}), "a box takes the seams whose edges it crosses");
    drag(w.table(), w.at(55, 30), w.at(75, 10));
    EXPECT(w.window.selection().seams.empty(), "a box over none chooses nothing");
    EXPECT((w.doc().get(w.left).at.x == 0.0 && !canUndo(w)), "no panel was moved");

    drag(w.table(), w.at(25, 30), w.at(35, 10));
    EXPECT(w.window.selection().seams == std::vector<SeamId>{w.first}, "a box over one edge");
}

// #79
TEST_CASE("Delete removes the chosen seams, from the table, the 3D view and the Outliner, each time as one undo step",
          "[qt]") {
    SewnRow w;
    w.seamMode();
    const auto both = [&] {
        click(w.table(), w.onFirst());
        click(w.table(), w.onSecond(), Qt::ShiftModifier);
        REQUIRE(w.window.selection().seams.size() == 2);
    };
    const auto goneThenUndone = [&](const std::string& from) {
        w.window.tick();
        EXPECT((w.doc().seams().empty() && w.doc().panels().size() == 3), from + " removes both seams and no panel");
        w.window.shelf()->undo()->trigger();
        EXPECT((w.doc().seams().size() == 2 && !canUndo(w)), "one undo step brings them back");
    };

    both();
    pressKey(w.table(), Qt::Key_Delete);
    goneThenUndone("Delete on the table");

    both();
    emit w.window.space()->keyed(QKeyCombination(Qt::Key_Delete));
    goneThenUndone("Delete in the 3D view");

    both();
    pressKey(w.window.outliner(), Qt::Key_Delete);
    goneThenUndone("Delete in the Outliner");

    pressKey(w.table(), Qt::Key_Delete);
    EXPECT((w.doc().seams().size() == 2 && w.window.helpLine().contains("Nothing is selected")), "with nothing selected it says so");
}

// #78
TEST_CASE("a chosen seam shows its card in the Attribute Editor, where it is twisted",
          "[qt]") {
    SewnRow w;
    w.seamMode();
    click(w.table(), w.onSecond());
    const QWidget* card = w.card(w.second);
    REQUIRE(card != nullptr);
    EXPECT((card->isVisible() && !w.card(w.first)), "the chosen seam's card alone");
    // A long pair of names is cut with "…" on the card's line; the tooltip has both.
    EXPECT((card->toolTip().contains("on middle") && card->toolTip().contains("on right")), "naming both panels");
    EXPECT((!w.window.attributes()->findChild<QWidget*>("layerScroll")->isVisible()), "with no panel there are no layers");

    const Seam was = w.doc().get(w.second);
    card->findChild<QToolButton*>("reversed")->click();
    EXPECT((w.doc().get(w.second).sewsAs(was) == false && w.window.selection().seams == std::vector<SeamId>{w.second}),
           "twisted, and still chosen");

    click(w.table(), w.at(65, 20));
    EXPECT((!w.card(w.second) || !w.card(w.second)->isVisible()), "let go, the card goes");
    w.window.select(w.middle);
    EXPECT((w.window.attributes()->findChild<QWidget*>("layerScroll")->isVisible() && w.card(w.first)->isVisible()),
           "a panel shows its layers and seams again");
}

TEST_CASE(
    "stitch lines show only with View > Every seam in full, then every seam's; the seam under the pointer and the selected seams show none",
    "[qt]") {
    SewnRow w;
    EXPECT(w.table()->stitchLines().empty(), "none to begin with");
    w.seamMode();
    send(w.table(), QEvent::MouseMove, w.onSecond(), Qt::NoButton, Qt::NoButton, {});
    EXPECT((w.table()->stitchLines().empty()), "the seam under the pointer: its links only");
    w.table()->grab();  // painted with its light, and the notches over it
    click(w.table(), w.onSecond());
    send(w.table(), QEvent::MouseMove, w.at(65, 20), Qt::NoButton, Qt::NoButton, {});
    EXPECT((w.table()->stitchLines().empty()), "selected, none either");
    auto* all = w.window.findChild<QAction*>("everySeamInFull");
    REQUIRE(all != nullptr);
    all->trigger();
    EXPECT((w.table()->stitchLines().size() == 38), "every seam's: a stitch line every 2 cm of their 40");
    w.table()->grab();  // painted with them and the notches
    all->trigger();
    EXPECT((w.table()->stitchLines().empty()), "off again, none");
}

// #335
TEST_CASE(
    "with one panel selected the seams of the others are faint; the pointer on one, the seam mode or View > Every seam in full draws it in full; only the seam pointed at shows what meets",
    "[qt]") {
    SewnRow w;
    w.window.select(w.left);
    w.table()->grab();
    EXPECT((w.table()->drawnInFull(w.first) && !w.table()->drawnInFull(w.second)), "the selected panel's seam in full, the other faint");
    EXPECT((!w.table()->drawsLinksOf(w.first) && !w.table()->drawsLinksOf(w.second)),
           "and no lines across the table from one side of a seam to the other");
    send(w.table(), QEvent::MouseMove, w.onSecond(), Qt::NoButton, Qt::NoButton, {});
    EXPECT(w.table()->drawnInFull(w.second), "the pointer on the faint seam draws it in full");
    EXPECT((w.table()->drawsLinksOf(w.second) && !w.table()->drawsLinksOf(w.first)),
           "with its lines from one side to the other, and only its own");
    // Where a line from one side to the other would be, it is not drawn: the pointer there takes no seam.
    const auto [from, to] = w.table()->seamLinks().front();
    send(w.table(), QEvent::MouseMove, w.table()->toScreen((from + to) * 0.5 + Vec2{0, 12}), Qt::NoButton, Qt::NoButton, {});
    send(w.table(), QEvent::MouseMove, w.table()->toScreen((from + to) * 0.5), Qt::NoButton, Qt::NoButton, {});
    EXPECT((!w.table()->drawsLinksOf(w.first) && !w.table()->drawsLinksOf(w.second)), "and draws no line across the table");
    send(w.table(), QEvent::MouseMove, w.at(65, 20), Qt::NoButton, Qt::NoButton, {});
    EXPECT(!w.table()->drawnInFull(w.second), "and faint again once it leaves");
    w.seamMode();
    EXPECT(w.table()->drawnInFull(w.second), "in the seam mode every seam is in full, to be picked");
    w.window.shelf()->action(session::SelectionMode::Panel)->trigger();
    w.window.select(w.left);
    auto* all = w.window.findChild<QAction*>("everySeamInFull");
    REQUIRE(all != nullptr);
    all->trigger();
    EXPECT(w.table()->drawnInFull(w.second), "View > Every seam in full draws all");
    all->trigger();
}

// #335
// #335
TEST_CASE("a panel is filled solid: the grid does not show through it",
          "[qt]") {
    SewnRow w;
    w.window.select(std::nullopt);
    const QImage table = w.table()->grab().toImage();
    const QPoint onGrid = w.table()->toScreen({10, 20}).toPoint();
    const QPoint offGrid = w.table()->toScreen({10, 20}).toPoint() + QPoint(4, 0);
    std::printf("      on a grid line %s, beside it %s\n", table.pixelColor(onGrid).name().toStdString().c_str(),
                table.pixelColor(offGrid).name().toStdString().c_str());
    EXPECT((table.pixelColor(onGrid) == table.pixelColor(offGrid)), "inside the left panel, a grid line's place is the panel's colour");
}

// #335
TEST_CASE("an uneven seam says by its longer side how much longer it is, only while it is drawn in full; an even one says nothing",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const PanelId back = doc.add(Panel{.name = "back", .at = {50, 0}});
    const OpRef<Rect> a = doc.add(front, Rect{.width = 30_cm, .height = 40_cm});
    const OpRef<Rect> b = doc.add(back, Rect{.width = 30_cm, .height = 42_cm});
    const SeamId uneven = doc.add(Seam::between({front, a.right()}, {back, b.left()}));
    const SeamId even = doc.add(Seam::between({front, a.top()}, {back, b.top()}));  // 30 cm to 30 cm
    w.window.open(std::move(doc), "uneven");
    w.window.select(front);
    w.window.table()->grab();
    const auto said = [&](SeamId seam) {
        for (const auto& [which, words] : w.window.table()->longerSides()) {
            if (which == seam) {
                return words;
            }
        }
        return QString();
    };
    std::printf("      the seam of 40 cm to 42 cm says \"%s\"\n", said(uneven).toStdString().c_str());
    EXPECT((said(uneven) == "+2 cm" && said(even).isEmpty()), "the back's side is 2 cm longer than the front's; the tops are even");
    w.window.select(std::nullopt);
    w.window.table()->grab();
    EXPECT((w.window.table()->longerSides().empty()), "with no panel selected they are faint and say nothing");
}

// #9
TEST_CASE("while the pointer is on a seam's card the table lights that seam's two edges",
          "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    QWidget* card = w.card(w.second);
    REQUIRE(card != nullptr);
    EXPECT(w.table()->pointedSeamEdges().empty(), "none to begin with");
    hoverCard(card, QEvent::Enter);
    const std::vector<std::vector<Vec2>> lit = w.table()->pointedSeamEdges();
    REQUIRE(lit.size() == 2);
    EXPECT_NEAR(lit[0].front().x, 80.0, 1e-9);
    EXPECT_NEAR(lit[1].front().x, 100.0, 1e-9);
    EXPECT((w.window.selection().panel == w.middle && w.window.selection().seams.empty() && !canUndo(w)),
           "pointing chooses and changes nothing");
    hoverCard(card, QEvent::Leave);
    EXPECT(w.table()->pointedSeamEdges().empty(), "leaving the card turns them off");

    hoverCard(card, QEvent::Enter);
    w.window.select(w.left);
    EXPECT(w.table()->pointedSeamEdges().empty(), "and so does the card going away");
}

TEST_CASE("the selection modes have keys; Escape and the gizmo tools go back to the panel mode",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    const QWidget* seams = shelf.toolbox()->widgetForAction(shelf.action(session::SelectionMode::Seam));
    EXPECT((seams && seams->isVisible()), "in the toolbox");
    EXPECT((shelf.action(session::SelectionMode::Panel)->shortcut() == QKeySequence("1") &&
            shelf.action(session::SelectionMode::Seam)->shortcut() == QKeySequence("4")),
           "keys 1 and 4");

    w.seamMode();
    EXPECT(w.inSeamMode(), "shown as chosen");
    click(w.table(), w.onFirst());
    pressKey(w.table(), Qt::Key_Escape);
    EXPECT((!w.inSeamMode() && w.window.selection().seams.empty() && w.window.helpLine().contains("Panel mode")),
           "Escape goes back to the panel mode");

    w.seamMode();
    send(w.table(), QEvent::MouseButtonPress, w.at(25, 30), Qt::LeftButton, Qt::LeftButton, {});
    send(w.table(), QEvent::MouseMove, w.at(35, 10), Qt::NoButton, Qt::LeftButton, {});
    pressKey(w.table(), Qt::Key_Escape);
    send(w.table(), QEvent::MouseButtonRelease, w.at(35, 10), Qt::LeftButton, Qt::NoButton, {});
    EXPECT((w.inSeamMode() && w.window.selection().seams.empty()), "Escape during a box drops the box and keeps the mode");

    shelf.action(Tool::Sew)->trigger();
    EXPECT(w.inSeamMode(), "a drawing tool keeps the mode");
    shelf.action(Tool::Select)->trigger();
    EXPECT((w.inSeamMode() && w.window.helpLine().contains("Seam mode")), "and Select says what it takes");
    shelf.action(Tool::Move)->trigger();
    EXPECT((!w.inSeamMode() && shelf.tool() == Tool::Move), "Move works on panels");
    w.seamMode();
    EXPECT(shelf.tool() == Tool::Select, "the seam mode goes with Select");
}

// #254
TEST_CASE("a seam's card has a bin that removes that seam as one undo step",
          "[qt]") {
    SewnRow w;
    const auto bin = [&](SeamId seam) {
        const QWidget* card = w.card(seam);
        REQUIRE(card != nullptr);
        auto* button = card->findChild<QToolButton*>("remove");
        REQUIRE((button && button->isVisible()));
        return button;
    };

    w.window.select(w.middle);
    hoverCard(w.card(w.second), QEvent::Enter);
    QTest::mouseClick(bin(w.second), Qt::LeftButton);
    w.window.tick();
    EXPECT((!w.doc().contains(w.second) && w.doc().contains(w.first)), "that seam is gone, and the other is not");
    EXPECT(
        (w.window.selection().panel == w.middle && (!w.card(w.second) || !w.card(w.second)->isVisible()) && w.card(w.first)->isVisible()),
        "its card goes; the panel stays selected");
    EXPECT(w.table()->pointedSeamEdges().empty(), "nothing of it stays lit");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().contains(w.second) && !canUndo(w)), "one undo step brings it back");

    // Of two selected seams, the bin removes its own.
    w.seamMode();
    click(w.table(), w.onFirst());
    click(w.table(), w.onSecond(), Qt::ShiftModifier);
    QTest::mouseClick(bin(w.first), Qt::LeftButton);
    w.window.tick();
    EXPECT((!w.doc().contains(w.first) && w.window.selection().seams == std::vector<SeamId>{w.second}), "the other stays, and selected");
}

TEST_CASE("how far a seam folds the cloth is typed on its card: the stitches of that seam fold, and past a half turn is refused",
          "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    w.unfold(w.second);
    const auto fold = [&](SeamId seam) {
        const QWidget* card = w.card(seam);
        REQUIRE(card != nullptr);
        auto* field = card->findChild<ValueField*>("seamFold");
        REQUIRE((field && field->isVisible()));
        return field;
    };
    const auto folded = [&](SeamId seam) {
        w.window.tick();
        return std::ranges::count_if(w.window.session().mesh()->stitches,
                                     [&](const sim::Stitch& s) { return s.seam == seam && s.fold == 180.0; });
    };
    // The crease's colour within a few pixels of a place on the table, along the seam there.
    const auto creaseDrawn = [&](QPointF at) {
        const QImage picture = w.table()->grab().toImage();
        const double ratio = picture.devicePixelRatio();
        const int x = static_cast<int>(std::lround(at.x() * ratio));
        const int y = static_cast<int>(std::lround(at.y() * ratio));
        for (int down = y - 40; down <= y + 40; ++down) {
            for (int across = x - 3; across <= x + 3; ++across) {
                if (picture.valid(across, down) && picture.pixelColor(across, down) == theme::crease) {
                    return true;
                }
            }
        }
        return false;
    };
    EXPECT((fold(w.second)->text() == "0" && folded(w.second) == 0), "a seam folds nothing until asked");
    EXPECT((!creaseDrawn(w.onSecond())), "and the table marks no fold on it");
    type(fold(w.second), "180");
    w.window.tick();
    EXPECT((w.doc().get(w.second).fold == 180.0 && w.doc().get(w.first).fold == 0.0),
           "180 typed on a seam's card folds that seam right back");
    EXPECT((folded(w.second) > 0 && folded(w.first) == 0), "its stitches fold the cloth; the other seam's do not");
    EXPECT((fold(w.second)->text() == "180"), "and the card shows it");
    EXPECT((creaseDrawn(w.onSecond()) && !creaseDrawn(w.onFirst())),
           "the table marks the seam that folds as a crease is marked, and no other");
    type(fold(w.second), "270");
    w.window.tick();
    EXPECT((w.doc().get(w.second).fold == 180.0), "270 degrees is refused: the seam folds as it did");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((w.doc().get(w.second).fold == 0.0 && fold(w.second)->text() == "0"), "one undo takes the fold back, on the card too");
}

TEST_CASE(
    "how far a seam's fold opens and how firmly it holds are typed on its card, as a crease's: the seam's stitches fold less and less towards its lower end",
    "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    w.unfold(w.second);
    const auto field = [&](const char* name) {
        const QWidget* card = w.card(w.second);
        REQUIRE(card != nullptr);
        auto* found = card->findChild<ValueField*>(name);
        REQUIRE((found && found->isVisible()));
        return found;
    };
    EXPECT((field("seamOpens")->text() == "0" && field("seamHold")->text() == "100"),
           "a seam's fold opens nothing and holds firmly until asked");
    type(field("seamFold"), "180");
    w.window.tick();
    type(field("seamOpens"), "180");
    w.window.tick();
    type(field("seamHold"), "50");
    w.window.tick();
    const Seam& seam = w.doc().get(w.second);
    EXPECT((seam.fold == 180.0 && seam.opens == 180.0 && seam.hold == 0.5), "each number typed is the seam's, and the others stay");
    EXPECT((field("seamOpens")->text() == "180" && field("seamHold")->text() == "50"), "and the card shows them");
    double most = 0.0;
    double least = 180.0;
    for (const sim::Stitch& stitch : w.window.session().mesh()->stitches) {
        if (stitch.seam == w.second) {
            most = std::max(most, stitch.fold), least = std::min(least, stitch.fold);
        }
    }
    EXPECT((most == 180.0 && least == 0.0), "its stitches fold right back at one end of the seam and nothing at the other");
    type(field("seamHold"), "200");
    w.window.tick();
    EXPECT((w.doc().get(w.second).hold == 0.5), "a hold past 100 % is refused: the seam holds as it did");
}

TEST_CASE("a seam's numbers are pulled sideways as a layer's are, each one undo step, and stop at their limits",
          "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    w.unfold(w.second);
    const auto pulled = [&](const char* name, double by) {
        const QWidget* card = w.card(w.second);
        REQUIRE(card != nullptr);
        auto* field = card->findChild<ValueField*>(name);
        REQUIRE((field && field->isVisible()));
        dragField(*field, by);
        w.window.tick();
        return w.doc().get(w.second);
    };
    EXPECT((std::abs(pulled("seamFold", 100.0).fold - 20.0) < 1e-9), "a pull to the right turns the fold further, 0.2 degrees a pixel");
    EXPECT((pulled("seamFold", 2000.0).fold == 180.0), "past a half turn it stops at it");
    EXPECT((std::abs(pulled("seamOpens", 100.0).opens - 20.0) < 1e-9), "how far it opens is pulled too");
    EXPECT((std::abs(pulled("seamHold", -100.0).hold - 0.9) < 1e-9), "and how firmly it holds, a tenth of a percent a pixel");
    EXPECT((pulled("seamHold", -2000.0).hold == 0.0), "stopping at nothing");
    EXPECT((!w.window.helpLine().contains("Not changed")), "and nothing is said to be wrong");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((std::abs(w.doc().get(w.second).hold - 0.9) < 1e-9 && std::abs(w.doc().get(w.second).opens - 20.0) < 1e-9),
           "one undo takes back one pull");
}

// #253
TEST_CASE("a seam is switched off and on with its card; off, it holds nothing and is drawn faded",
          "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    const auto stitched = [&](SeamId seam) {
        w.window.tick();
        return std::ranges::count_if(w.window.session().mesh()->stitches, [&](const sim::Stitch& s) { return s.seam == seam; });
    };
    // How blue the table is on the second seam's edge of the right panel.
    const auto blue = [&] {
        QApplication::processEvents();
        const QImage picture = w.table()->grab().toImage();
        return qBlue(picture.pixel((w.onSecond() * picture.devicePixelRatio()).toPoint()));
    };
    const auto pressSwitch = [&] {
        const QWidget* card = w.card(w.second);
        REQUIRE(card != nullptr);
        auto* button = card->findChild<QToolButton*>("switch");
        REQUIRE((button && button->isVisible()));
        QTest::mouseClick(button, Qt::LeftButton);
        w.window.tick();
    };
    // Whether the second seam's row shows that it is off.
    const auto rowOff = [&] {
        const QTreeWidgetItem* item = w.window.outliner()->topLevelItem(4)->child(1);
        return !item->icon(0).isNull() && item->toolTip(0).contains("Switched off");
    };
    REQUIRE((stitched(w.second) > 0 && stitched(w.first) > 0));
    const int bright = blue();
    const int height = w.card(w.second)->height();
    REQUIRE(!rowOff());

    pressSwitch();
    EXPECT((!w.doc().get(w.second).on && w.doc().get(w.first).on), "that seam is off");
    EXPECT((stitched(w.second) == 0 && stitched(w.first) > 0), "it holds nothing; the other seam does");
    EXPECT(blue() < bright - 60, "faded on the table");
    EXPECT(rowOff(), "and its row says so");
    const QWidget* card = w.card(w.second);
    EXPECT((card->findChild<QLabel*>("seamState")->text() == "off" && card->height() == height),
           "as does its card, which keeps its height");

    w.window.select(std::nullopt);
    w.seamMode();
    click(w.table(), w.onSecond());
    EXPECT(w.window.selection().seams == std::vector<SeamId>{w.second}, "a seam that is off is chosen as any other");

    pressSwitch();
    EXPECT((w.doc().get(w.second).on && stitched(w.second) > 0 && !rowOff()), "on again");
    w.window.shelf()->undo()->trigger();
    EXPECT(!w.doc().get(w.second).on, "undo switches it off again");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(w.second).on && !canUndo(w)), "each was one undo step");
}

// ---- A box on the table ----

namespace {

// A box held: pressed at one place and moved to others, the button still down.
void press(TableView* table,
           QPointF at,
           Qt::KeyboardModifiers keys = {}) {
    send(table, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, keys);
}
void pull(TableView* table,
          QPointF to,
          Qt::KeyboardModifiers keys = {}) {
    send(table, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, keys);
}
void letGo(TableView* table,
           QPointF at,
           Qt::KeyboardModifiers keys = {}) {
    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, keys);
}

// What the box held would select, if it is of that kind.
template <class Selecting>
std::optional<Selecting> held(TableView* table) {
    const std::optional<session::Gesture> takes = table->boxTakes();
    if (takes) {
        if (const Selecting* these = std::get_if<Selecting>(&*takes)) {
            return *these;
        }
    }
    return std::nullopt;
}

QColor pixelAt(TableView* table,
               QPointF at) {
    QApplication::processEvents();
    const QImage picture = table->grab().toImage();
    return {picture.pixel((at * picture.devicePixelRatio()).toPoint())};
}

// Amber, the selection's colour, and the paler colour of what is lit.
bool amber(QColor c) { return c.red() > 200 && c.green() > 140 && c.blue() < 100; }
bool lit(QColor c) { return c.red() > 150 && c.green() > 130 && c.red() > c.blue() + 25; }

}  // namespace

// #142
TEST_CASE("an instance stands out from the table: outlined in violet, and filled with its cloth's colour as any panel",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId plain = doc.add(Panel{.name = "plain"});
    doc.add(plain, Rect{.width = 30_cm, .height = 30_cm});
    const PanelId copy = doc.add(Panel{.name = "copy", .at = {50, 0}});
    doc.add(copy, Instance{.source = plain});
    w.window.open(std::move(doc), "instance");
    w.window.select(std::nullopt);
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const QColor inside = pixelAt(table, table->toScreen({65, 7}));
    const QColor plainInside = pixelAt(table, table->toScreen({15, 7}));
    EXPECT(inside.green() >= theme::table.green() + 30, "the instance's inside is plainly lighter than the dark table");
    EXPECT(inside == plainInside, "and the colour of the panel it follows, which is cut from the same cloth");
    EXPECT(pixelAt(closeUp(table), table->toScreen({65, 0})) == theme::instance, "its outline is violet");
}

// #278, #279
TEST_CASE("while a box is held the table lights what letting go selects, in every mode",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    TableView* table = w.table();
    const OpRef<Rect> a(w.doc().operations(w.left)[0]);
    const OpRef<Rect> b(w.doc().operations(w.middle)[0]);
    const OpRef<Rect> c(w.doc().operations(w.right)[0]);
    const QPointF start = w.at(-5, 45);

    // Panels.
    EXPECT(!table->boxTakes(), "no box, nothing");
    const QColor plain = pixelAt(table, w.at(65, 20));
    press(table, start);
    pull(table, w.at(55, 35));
    EXPECT((held<session::SelectPanels>(table) && held<session::SelectPanels>(table)->panels == std::vector<PanelId>{w.left, w.middle}),
           "the panels the box touches");
    EXPECT((filled(pixelAt(table, w.at(65, 20)), plain)), "filled on the table");
    EXPECT(!w.window.selection().panel, "and not selected yet");
    pull(table, w.at(105, 35));
    EXPECT(held<session::SelectPanels>(table)->panels.size() == 3, "grown");
    pull(table, w.at(55, 35));
    letGo(table, w.at(55, 35));
    w.window.tick();
    EXPECT((w.window.selection().panels().size() == 2 && !table->boxTakes()), "letting go selects what was lit");

    // With one panel chosen and the box on it alone, its corners.
    w.window.select(w.left);
    w.window.tick();
    press(table, start);
    pull(table, w.at(5, 35));
    EXPECT((held<session::SelectCorners>(table) &&
            held<session::SelectCorners>(table)->corners == std::vector<session::PanelCorner>{{w.left, a.topLeft()}}),
           "the chosen panel's corner");
    letGo(table, w.at(5, 35));
    EXPECT((w.window.selection().corners == std::vector<session::PanelCorner>{{w.left, a.topLeft()}}), "selected");

    // Corners.
    shelf.action(session::SelectionMode::Corner)->trigger();
    click(table, w.at(0, 40));
    w.window.tick();
    EXPECT(amber(pixelAt(table, w.at(0, 40))), "the selected corner is amber");
    const auto takes = [&] { return held<session::SelectCorners>(table)->corners; };
    const session::PanelCorner nearest{w.right, c.topLeft()};
    const session::PanelCorner far{w.middle, b.topRight()};
    const session::PanelCorner farther{w.middle, b.topLeft()};
    press(table, w.at(110, 45));
    pull(table, w.at(95, 35));
    EXPECT((takes() == std::vector<session::PanelCorner>{nearest}), "a corner of the right panel");
    EXPECT(!amber(pixelAt(table, w.at(0, 40))), "a box that replaces the selection draws it as gone");
    pull(table, w.at(75, 35));
    EXPECT((takes() == std::vector<session::PanelCorner>{far, nearest}),
           "grown to the left, it keeps that one and takes the middle panel's too");
    pull(table, w.at(45, 35));
    EXPECT((takes() == std::vector<session::PanelCorner>{far, farther, nearest}), "and all it goes over");
    pull(table, w.at(75, 35), Qt::ShiftModifier);
    EXPECT((takes().size() == 2 && amber(pixelAt(table, w.at(0, 40)))), "shrunk, with Shift: the selected one stays");
    letGo(table, w.at(75, 35), Qt::ShiftModifier);
    w.window.tick();
    EXPECT((w.window.selection().corners == std::vector<session::PanelCorner>{{w.left, a.topLeft()}, far, nearest}),
           "all three selected, of three panels");
    EXPECT((amber(pixelAt(table, w.at(0, 40))) && amber(pixelAt(table, w.at(80, 40))) && amber(pixelAt(table, w.at(100, 40)))),
           "and drawn so");
    const auto height = [&](PanelId panel, const CornerRef& corner) {
        return w.window.session().editor().shapes()[panel].position(corner).y;
    };
    const double was = height(w.left, a.topLeft());
    drag(table, w.at(80, 40), w.at(80, 45));
    w.window.tick();
    EXPECT(
        (height(w.left, a.topLeft()) > was + 4.0 && height(w.middle, b.topRight()) > was + 4.0 && height(w.right, c.topLeft()) > was + 4.0),
        "dragging one moves them all");
    shelf.undo()->trigger();
    EXPECT((!canUndo(w) && height(w.left, a.topLeft()) == was && height(w.right, c.topLeft()) == was), "in one undo step");
    press(table, w.at(45, 45));
    pull(table, w.at(47, 44));
    EXPECT((held<session::SelectCorners>(table) && takes().empty()), "a box with nothing in it lets go of the selection");
    letGo(table, w.at(47, 44));
    EXPECT((!w.window.selection().panel && w.window.selection().corners.empty()), "as it does");

    // Edges.
    shelf.action(session::SelectionMode::Edge)->trigger();
    const PanelEdge leftTop{w.left, EdgeRef(a.top())};
    click(table, w.at(15, 40));
    w.window.tick();
    press(table, w.at(45, 20));
    pull(table, w.at(55, 25));
    const PanelEdge middleLeft{w.middle, EdgeRef(b.left())};
    EXPECT((held<session::SelectEdges>(table) && held<session::SelectEdges>(table)->edges == std::vector<PanelEdge>{middleLeft}),
           "an edge the box only crosses");
    EXPECT(lit(pixelAt(table, w.at(50, 10) - QPointF(3.5, 0))), "lit on the table, beside its seam's blue");
    EXPECT((!amber(pixelAt(table, w.at(15, 40))) && held<session::SelectEdges>(table)->how == session::Pick::Replace),
           "the old one is drawn as gone");
    pressKey(table, Qt::Key_Shift, Qt::ShiftModifier);
    EXPECT((amber(pixelAt(table, w.at(15, 40))) && held<session::SelectEdges>(table)->how == session::Pick::Add),
           "Shift pressed meanwhile keeps it");
    QKeyEvent up(QEvent::KeyRelease, Qt::Key_Shift, Qt::NoModifier);
    QApplication::sendEvent(table, &up);
    EXPECT(held<session::SelectEdges>(table)->how == session::Pick::Replace, "and let go does not");
    pull(table, w.at(55, 25), Qt::ControlModifier);
    letGo(table, w.at(55, 25), Qt::ControlModifier);
    EXPECT((w.window.selection().edges == std::vector<PanelEdge>{leftTop, middleLeft}), "Ctrl adds what was lit");

    // Seams.
    shelf.action(session::SelectionMode::Seam)->trigger();
    EXPECT(table->pointedSeamEdges().empty(), "nothing lit");
    press(table, w.at(25, 45));
    pull(table, w.at(35, 30));
    EXPECT((held<session::SelectSeams>(table) && held<session::SelectSeams>(table)->seams == std::vector<SeamId>{w.first}),
           "the seam whose edge the box crosses");
    EXPECT(table->pointedSeamEdges().size() == 2, "both its edges lit");
    pull(table, w.at(26, 44));
    EXPECT(table->pointedSeamEdges().empty(), "shrunk off it");
    pull(table, w.at(35, 30));
    letGo(table, w.at(35, 30));
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.first}), "selected");
    EXPECT(!canUndo(w), "a box changes nothing in the document");
}

// ---- Edges on the table ----

// #201
TEST_CASE("in the edge mode a click selects an edge, lit under the pointer, and a box takes the edges it touches",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    const PanelEdge top{w.left, EdgeRef(OpRef<Rect>(w.doc().operations(w.left)[0]).top())};
    const PanelEdge other{w.middle, EdgeRef(OpRef<Rect>(w.doc().operations(w.middle)[0]).top())};
    QAction* mode = shelf.action(session::SelectionMode::Edge);
    const QWidget* button = shelf.toolbox()->widgetForAction(mode);
    EXPECT((button && button->isVisible() && mode->shortcut() == QKeySequence("3")), "in the toolbox, with key 3");
    // The colour of the left panel's top edge in its middle: the brightest pixel within two of it up or down,
    // as the line falls between pixels at some scales.
    const auto colour = [&] {
        QApplication::processEvents();
        const QImage picture = w.table()->grab().toImage();
        const QPoint at = (w.at(15, 40) * picture.devicePixelRatio()).toPoint();
        auto brightest = QColor(picture.pixel(at));
        for (int dy = -2; dy <= 2; ++dy) {
            const QColor c = QColor(picture.pixel(at + QPoint(0, dy)));
            if (c.red() + c.green() + c.blue() > brightest.red() + brightest.green() + brightest.blue()) {
                brightest = c;
            }
        }
        return brightest;
    };

    click(w.table(), w.at(15, 20));
    mode->trigger();
    EXPECT((!w.window.selection().panel && w.window.helpLine().contains("Edge mode")),
           "the edge mode lets the panel go and says what a click takes");
    moveOver(w.table(), w.at(15, 40));
    EXPECT(w.table()->pointedEdge() == top, "the edge a click would take is lit");
    moveOver(w.table(), w.at(15, 20));
    EXPECT(!w.table()->pointedEdge(), "none inside a panel");

    const QColor before = colour();
    click(w.table(), w.at(15, 40));
    w.window.tick();
    EXPECT((w.window.selection().edges == std::vector<PanelEdge>{top} && !w.window.selection().panel),
           "a click on an edge selects it, not its panel");
    EXPECT((colour().red() > 200 && colour().blue() < 120 && before.blue() > 150), "drawn in the selection colour");
    click(w.table(), w.at(65, 40), Qt::ShiftModifier);
    EXPECT((w.window.selection().edges == std::vector<PanelEdge>{top, other}), "Shift-click adds one of another panel");
    click(w.table(), w.at(15, 40), Qt::ControlModifier);
    EXPECT(w.window.selection().edges == std::vector<PanelEdge>{other}, "Ctrl-click takes one out");
    click(w.table(), w.at(15, 20), Qt::ShiftModifier);
    EXPECT(w.window.selection().edges == std::vector<PanelEdge>{other}, "Shift-click away from every edge keeps them");
    click(w.table(), w.at(15, 20));
    EXPECT(w.window.selection().edges.empty(), "a click away from every edge lets them go");

    drag(w.table(), w.at(10, 35), w.at(20, 45));
    EXPECT(w.window.selection().edges == std::vector<PanelEdge>{top}, "a box takes an edge it only crosses");
    drag(w.table(), w.at(60, 35), w.at(70, 45), Qt::ShiftModifier);
    EXPECT((w.window.selection().edges == std::vector<PanelEdge>{top, other}), "a box with Shift adds");
    EXPECT((w.doc().get(w.left).at.x == 0.0 && !canUndo(w)), "no panel was moved");

    const std::string pattern = toText(w.doc());
    pressKey(w.table(), Qt::Key_Delete);
    EXPECT((w.window.helpLine().contains("To take out a point") && toText(w.doc()) == pattern),
           "Delete says that it does nothing to an edge");

    pressKey(w.table(), Qt::Key_Escape);
    EXPECT((!mode->isChecked() && w.window.selection().edges.empty()), "Escape goes back to the panel mode");
    mode->trigger();
    click(w.table(), w.at(15, 40));
    w.window.select(std::nullopt);  // as a click on nothing in the 3D view
    EXPECT(w.window.selection().edges.empty(), "which lets the edges go");
    click(w.table(), w.at(15, 40));
    shelf.action(Tool::Move)->trigger();
    EXPECT((!mode->isChecked() && w.window.selection().edges.empty()), "Move works on panels");
}

TEST_CASE("selected edges are sewn with the Sew tool's key; one is curved, given a length or mirrored across at once",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    QAction* mode = shelf.action(session::SelectionMode::Edge);
    const auto layers = [&] { return w.doc().operations(w.left).size(); };
    mode->trigger();

    click(w.table(), w.at(15, 40));
    click(w.table(), w.at(65, 40), Qt::ShiftModifier);
    shelf.action(Tool::Sew)->trigger();
    EXPECT((w.doc().seams().size() == 3 && w.window.selection().edges.empty()), "the two are sewn");
    EXPECT((w.window.helpLine().contains("twist") && mode->isChecked()), "it says how to turn the seam round, in the same mode");
    shelf.undo()->trigger();
    EXPECT((w.doc().seams().size() == 2 && !canUndo(w)), "one undo step");

    shelf.action(Tool::Select)->trigger();
    EXPECT(w.window.helpLine().contains("Edge mode"), "Select says what it takes");
    click(w.table(), w.at(15, 40));
    shelf.action(Tool::Mirror)->trigger();
    EXPECT((layers() == 2 && w.window.helpLine().contains("Mirrored") && shelf.tool() == Tool::Select),
           "M mirrors across the selected edge");
    shelf.undo()->trigger();

    mode->trigger();
    click(w.table(), w.at(15, 0));
    shelf.action(Tool::Length)->trigger();
    REQUIRE(w.table()->lengthEditor() != nullptr);
    EXPECT((w.table()->lengthEditor()->text().contains("30") && w.window.selection().panel == w.left),
           "the length is there to type, by its edge");
    pressKey(w.table()->lengthEditor(), Qt::Key_Escape);
    EXPECT((!w.table()->lengthEditor() && layers() == 1), "Escape leaves it as it was");

    mode->trigger();
    click(w.table(), w.at(15, 0));
    shelf.action(Tool::Curve)->trigger();
    EXPECT((layers() == 2 && w.window.selection().panel == w.left && shelf.tool() == Tool::Select), "V curves the selected edge");
    EXPECT((shelf.action(session::SelectionMode::Panel)->isChecked() && w.window.helpLine().contains("circle")),
           "in the panel mode, where the circle in its middle is dragged");
    shelf.undo()->trigger();

    // With nothing selected the tool waits for its click, and the handles are there afterwards.
    mode->trigger();
    shelf.action(Tool::Curve)->trigger();
    EXPECT((layers() == 1 && w.window.helpLine().contains("Click an edge")), "nothing is done yet");
    click(w.table(), w.at(15, 0));
    EXPECT((layers() == 2 && shelf.action(session::SelectionMode::Panel)->isChecked()), "curved by the click, in the panel mode");
}

// ---- Corners on the table ----

// #271
TEST_CASE("in the corner mode a corner of any panel is clicked and dragged without choosing the panel first",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    const OpRef<Rect> a(w.doc().operations(w.left)[0]);
    const OpRef<Rect> c(w.doc().operations(w.right)[0]);
    const auto placed = [&](PanelId panel, const CornerRef& corner) {
        return w.window.session().editor().shapes()[panel].position(corner) + w.doc().get(panel).at;
    };
    QAction* mode = shelf.action(session::SelectionMode::Corner);
    const QWidget* button = shelf.toolbox()->widgetForAction(mode);
    EXPECT((button && button->isVisible() && mode->shortcut() == QKeySequence("2")), "in the toolbox, with key 2");

    mode->trigger();
    EXPECT(w.window.helpLine().contains("Corner mode"), "it says what a click takes");
    moveOver(w.table(), w.at(130, 40));
    EXPECT((w.table()->ringed() == w.at(130, 40)), "the corner a click would take is ringed, on a panel that is not chosen");
    moveOver(w.table(), w.at(115, 20));
    EXPECT(!w.table()->ringed(), "none inside a panel");

    drag(w.table(), w.at(130, 40), w.at(135, 45));
    w.window.tick();
    const Vec2 moved = placed(w.right, c.topRight());
    EXPECT_NEAR(moved.x, 135.0, 0.11);
    EXPECT_NEAR(moved.y, 45.0, 0.11);
    EXPECT((w.window.selection().panel == w.right &&
            w.window.selection().corners == std::vector<session::PanelCorner>{{w.right, c.topRight()}}),
           "it is selected, with its panel");
    shelf.undo()->trigger();
    EXPECT((!canUndo(w) && placed(w.right, c.topRight()).x == 130.0), "one undo step");

    click(w.table(), w.at(0, 40));
    EXPECT(
        (w.window.selection().panel == w.left && w.window.selection().corners == std::vector<session::PanelCorner>{{w.left, a.topLeft()}}),
        "a click on another panel's corner");
    click(w.table(), w.at(0, 0), Qt::ShiftModifier);
    EXPECT(w.window.selection().corners.size() == 2, "Shift-click adds");
    drag(w.table(), w.at(0, 40), w.at(-5, 40));
    w.window.tick();
    EXPECT_NEAR(placed(w.left, a.topLeft()).x, -5.0, 0.11);
    EXPECT_NEAR(placed(w.left, a.bottomLeft()).x, -5.0, 0.11);
    shelf.undo()->trigger();

    drag(w.table(), w.at(-5, 35), w.at(55, 45));
    EXPECT(w.window.selection().corners.size() == 3, "a box over two panels takes the corners of both");
    click(w.table(), w.at(15, 20));
    EXPECT((!w.window.selection().panel && w.window.selection().corners.empty()), "a click away from every corner lets them go");

    click(w.table(), w.at(0, 40));
    click(w.table(), w.at(0, 40), Qt::ControlModifier);
    EXPECT(!w.window.selection().panel, "the last corner taken out leaves no panel chosen");
    pressKey(w.table(), Qt::Key_Delete);
    EXPECT((w.doc().panels().size() == 3 && w.window.helpLine().contains("Nothing is selected")), "so Delete removes none");

    click(w.table(), w.at(0, 40));
    shelf.action(Tool::Length)->trigger();
    click(w.table(), w.at(15, 0));
    REQUIRE(w.table()->lengthEditor() != nullptr);
    pressKey(w.table()->lengthEditor(), Qt::Key_Escape);
    EXPECT((w.window.selection().panel == w.left && w.window.selection().corners.size() == 1),
           "a length typed and left keeps the corner chosen");

    pressKey(w.table(), Qt::Key_Escape);
    EXPECT((shelf.action(session::SelectionMode::Panel)->isChecked() && w.window.selection().corners.size() == 1),
           "Escape goes back to the panel mode, which keeps the corner");
}

// ---- Measuring the body ----

// #250
TEST_CASE("with the Measure tool a click on the body measures round it; the list under Parameters keeps it",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const Shelf& shelf = *w.window.shelf();
    ParametersPanel& panel = *w.window.parameters();
    const auto spot = [&](Vec3 place) {
        const std::optional<render::PicturePoint> at = render::pictureOf(space.view(), place);
        REQUIRE(at.has_value());
        return onView(space, *at);
    };
    const auto measure = [&](Vec3 place, Qt::KeyboardModifiers keys = {}) {
        space.press(spot(place), Qt::LeftButton, keys);
        space.release(Qt::LeftButton);
        w.window.tick();
    };
    const auto loops = [&] { return space.scene()->lines.size(); };

    QAction* tool = shelf.action(Tool::Measure);
    EXPECT(tool->shortcut() == QKeySequence("T"), "on key T");
    tool->trigger();
    EXPECT(w.window.helpLine().contains("Click the body"), "it says what to do");
    const std::size_t bare = loops();
    measure({0.0, 102.0, 12.0});  // the front of the waist
    REQUIRE(w.doc().measurements().size() == 1);
    const MeasurementId waist = w.doc().measurements().front();
    const Measurement made = w.doc().get(waist);
    EXPECT((made.lie == TapeLie::Level && made.length > 60.0 && made.length < 70.0),
           "the avatar is about 64 cm round the waist, under the shirt");
    EXPECT(w.window.helpLine().contains("measure1: " + panel.lengthLabel(waist)->text() + " round, level"), "said on the help line");
    EXPECT((panel.nameField(waist)->text() == "measure1" && !panel.lengthLabel(waist)->text().isEmpty()), "and listed under Parameters");
    EXPECT((loops() == bare + 1), "its tape lies round the body");
    EXPECT(!w.window.selection().panel, "no panel is selected by that");

    panel.nameField(waist)->setText("waist");
    panel.nameField(waist)->setModified(true);
    emit panel.nameField(waist)->editingFinished();
    w.window.tick();
    EXPECT(w.doc().get(waist).name == "waist", "renamed in the list");
    measure({0.0, 118.0, 12.0}, Qt::ShiftModifier);
    REQUIRE(w.doc().measurements().size() == 2);
    const MeasurementId second = w.doc().measurements().back();
    EXPECT(w.doc().get(second).lie == TapeLie::Across, "Shift-click lays the tape across");
    emit panel.lieChoice(second)->activated(0);
    w.window.tick();
    EXPECT((w.doc().get(second).lie == TapeLie::Level && panel.lieChoice(second)->currentIndex() == 0), "the list lays it the other way");
    panel.removeButton(second)->click();
    w.window.tick();
    EXPECT((w.doc().measurements().size() == 1 && panel.nameField(second) == nullptr), "the bin removes it");

    // Its eye in the Outliner, under Measurements (#332).
    const std::size_t drawn = loops();
    const bool couldUndo = w.window.session().editor().canUndo();
    Outliner& outliner = *w.window.outliner();
    const QTreeWidgetItem* group = outliner.topLevelItem(5);
    REQUIRE((group->text(0) == "Measurements" && group->childCount() == 1 && group->child(0)->text(0) == "waist"));
    emit outliner.measurementShownChanged(waist, false);
    EXPECT((loops() == drawn - 1 && space.scene()->labels.empty()),
           "hidden with its eye, its tape and its length are not drawn, also while Measure is chosen");
    EXPECT((group->child(0)->toolTip(Outliner::eyeColumn).startsWith("Hidden") && w.window.session().editor().canUndo() == couldUndo),
           "the eye says so, and it is no undo step");
    EXPECT((w.window.session().unsaved() && w.window.session().state().hiddenMeasurements == std::vector<MeasurementId>{waist}),
           "and the file will say it is hidden");
    emit panel.measurementPointed(waist);
    EXPECT((loops() == drawn), "it shows while its row is pointed at");
    emit panel.measurementPointed(std::nullopt);
    emit outliner.measurementShownChanged(waist, true);
    EXPECT((loops() == drawn && !group->child(0)->toolTip(Outliner::eyeColumn).startsWith("Hidden")), "and it is shown again");

    // The room to leave: a share or a number of cm, typed beside the length.
    const double measured = w.doc().get(waist).length;
    const auto typeEase = [&](const char* text) {
        panel.easeField(waist)->setText(text);
        panel.easeField(waist)->setModified(true);
        emit panel.easeField(waist)->editingFinished();
        w.window.tick();
    };
    typeEase("-3 %");
    EXPECT((w.doc().get(waist).ease == -3.0 && w.doc().get(waist).easeInPercent &&
            std::abs(w.doc().get(waist).eased() - measured * 0.97) < 1e-9),
           "a share is typed with a percent sign");
    EXPECT((panel.easeField(waist)->text().contains("%") &&
            panel.lengthLabel(waist)->text().contains(QString::fromStdString(formatValue(measured * 0.97, Unit::Length)))),
           "and shown, with what the length comes to");
    typeEase("2 cm");
    EXPECT((w.doc().get(waist).ease == 2.0 && !w.doc().get(waist).easeInPercent), "a length is typed in cm");
    typeEase("a lot");
    EXPECT((w.window.helpLine().contains("2 cm, -3 %") && w.doc().get(waist).ease == 2.0), "something else is refused, with what to type");
    typeEase("");
    EXPECT((w.doc().get(waist).ease == 0.0 && panel.easeField(waist)->text().isEmpty()), "nothing is no ease");

    space.key(QKeyCombination(Qt::Key_Escape));
    w.window.tick();
    EXPECT((shelf.tool() == Tool::Select && loops() == bare + 1), "Escape goes back to Select, and the tapes stay");
    QWidget* row = panel.nameField(waist)->parentWidget();
    w.window.findChild<QAction*>("measurements")->trigger();  // View > Measurements off
    w.window.tick();
    EXPECT(loops() == bare, "turned off in the View menu, they are put away");
    hoverCard(row, QEvent::Enter);
    EXPECT(loops() == bare + 1, "the row under the pointer shows its tape even so");
    hoverCard(row, QEvent::Leave);
    EXPECT(loops() == bare, "until the pointer leaves");
    w.window.findChild<QAction*>("measurements")->trigger();
    w.window.tick();

    // On an avatar of another shape it waits to be placed again.
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-measure-XXXXXX");
    REQUIRE(folder.isValid());
    const double before = w.doc().get(waist).length;
    REQUIRE(w.window.loadAvatar(cubeFile(folder)));
    w.waitForTheBody();
    EXPECT((!w.doc().get(waist).placed() && w.doc().get(waist).length == before), "it keeps its length");
    EXPECT(w.window.helpLine().contains("Place"), "the help line says to place it");
    QApplication::processEvents();  // widgets just shown
    REQUIRE(panel.placeButton(waist)->isVisibleTo(&panel));
    EXPECT(!panel.lieChoice(waist)->isVisibleTo(&panel), "with no tape to lay");
    panel.placeButton(waist)->click();
    w.window.tick();
    EXPECT((shelf.tool() == Tool::Measure && w.window.helpLine().contains("Click the body where waist")), "the next click is for it");
    space.frame();
    measure({0.0, 10.0, 10.0});  // the cube's front, halfway up
    EXPECT((w.doc().measurements().size() == 1 && w.doc().get(waist).placed()), "placed, not a new one");
    EXPECT_NEAR(w.doc().get(waist).length, 80.0, "round a cube of 20 cm");
    shelf.undo()->trigger();
    w.window.tick();
    EXPECT(!w.doc().get(waist).placed(), "one undo step");
}

// #250
TEST_CASE("a formula typed with a measurement's name follows it when the body is measured again",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const ParametersPanel& panel = *w.window.parameters();
    w.window.shelf()->action(Tool::Measure)->trigger();
    const std::optional<render::PicturePoint> at = render::pictureOf(space.view(), {0.0, 102.0, 12.0});
    REQUIRE(at.has_value());
    space.press(onView(space, *at), Qt::LeftButton, {});
    space.release(Qt::LeftButton);
    w.window.tick();
    REQUIRE(w.doc().measurements().size() == 1);
    const MeasurementId waist = w.doc().measurements().front();
    const Param made = w.parameter("chest");

    // The measurement is round the avatar's chest, so the T-shirt keeps a shape that can be sewn: half of it would make
    // its outline cross itself, which is refused.
    type(panel.field(made), "= measure1 + 30");
    EXPECT(panel.field(made)->text() == "= measure1 + 30", "taken, and shown as the formula it is");
    EXPECT_NEAR((w.window.session().editor().shapes()[made]), (w.doc().get(waist).length + 30), "worth the way round, and 30 cm");

    // On a body of another shape the measurement is placed again, and the parameter follows.
    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-measure-XXXXXX");
    REQUIRE(folder.isValid());
    REQUIRE(w.window.loadAvatar(cubeFile(folder)));
    w.waitForTheBody();
    QApplication::processEvents();
    panel.placeButton(waist)->click();
    w.window.tick();
    space.frame();
    const std::optional<render::PicturePoint> onCube = render::pictureOf(space.view(), {0.0, 10.0, 10.0});
    REQUIRE(onCube.has_value());
    space.press(onView(space, *onCube), Qt::LeftButton, {});
    space.release(Qt::LeftButton);
    w.window.tick();
    EXPECT_NEAR(w.doc().get(waist).length, 80.0, "round a cube of 20 cm");
    EXPECT_NEAR((w.window.session().editor().shapes()[made]), (110.0), "the parameter follows");
}

// #212
TEST_CASE("Reset the selected panels takes only their cloth off; the others keep their drape, and undo brings it back",
          "[qt]") {
    Window w;
    const session::Session& session = w.window.session();
    QAction* resetSelected = w.window.shelf()->resetSelected();
    EXPECT(!resetSelected->isEnabled(), "with no panel selected there is nothing to choose");
    w.window.select(w.panel("front"));
    EXPECT(resetSelected->isEnabled(), "a selected panel enables it");

    QAction* simulate = w.window.shelf()->simulate();
    simulate->setChecked(true);
    for (int i = 0; i < 30; ++i) {
        w.window.tick();
    }
    simulate->setChecked(false);
    w.window.tick();
    REQUIRE(session.clothShown());
    const auto indexOf = [&](PanelId panel) {
        return static_cast<std::size_t>(std::ranges::find(session.cloth().state->mesh->panels, panel, &sim::PanelMesh::panel) -
                                        session.cloth().state->mesh->panels.begin());
    };
    const std::size_t front = indexOf(w.panel("front"));
    const std::size_t back = indexOf(w.panel("back"));
    const sim::Placement hung = session.cloth().state->positions;
    const sim::Placement arranged = sim::arranged(session.document(), *session.cloth().state->mesh);

    resetSelected->trigger();
    w.window.tick();
    REQUIRE(session.clothShown());
    EXPECT(w.window.helpLine().contains("keep their drape"), "the help line says the others kept theirs");
    EXPECT((!simulate->isChecked() && w.window.shelf()->undo()->isEnabled()), "the cloth is paused, and there is a step to undo");
    const auto same = [](const std::vector<Vec3>& a, const std::vector<Vec3>& b) {
        return a.size() == b.size() && std::ranges::equal(a, b, [](Vec3 p, Vec3 q) { return length(p - q) == 0.0; });
    };
    EXPECT(same(session.cloth().state->positions[front], arranged[front]), "the selected panel is back where it is arranged");
    EXPECT(same(session.cloth().state->positions[back], hung[back]), "the other keeps its drape");

    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT(same(session.cloth().state->positions[front], hung[front]), "undo brings the drape back");
}

TEST_CASE("View > Body wireframe draws the avatar's triangles over it, and changes nothing that is saved",
          "[qt]") {
    Window w;
    auto* wire = w.window.findChild<QAction*>("bodyWire");
    REQUIRE(wire != nullptr);
    const auto wired = [&] {
        w.window.tick();
        return std::ranges::count_if(w.window.space()->scene()->surfaces,
                                     [](const render::Surface& surface) { return surface.wire.has_value() && !surface.panel; });
    };
    EXPECT((wire->isCheckable() && !wire->isChecked() && wired() == 0), "off at first");
    const bool unsaved = w.window.isWindowModified();
    wire->trigger();
    EXPECT(wired() == 1, "chosen, the body has its wire");
    EXPECT(w.window.isWindowModified() == unsaved, "which is no unsaved work");
    wire->trigger();
    EXPECT(wired() == 0, "and chosen again, it has none");
}

// #251
TEST_CASE("the ground is set under Simulation in the Outliner, and the floor grid is a view setting; the file keeps the ground",
          "[qt][slow]") {
    Window w;
    const session::Session& session = w.window.session();
    AttributeEditor& attributes = *w.window.attributes();
    QCheckBox* ground = attributes.groundBox();
    auto* grid = w.window.findChild<QAction*>("floorGrid");
    REQUIRE(grid != nullptr);
    EXPECT(w.window.findChild<QAction*>("ground") == nullptr, "the View menu has no ground: it shows, it does not change the simulation");
    EXPECT(!ground->isVisibleTo(&attributes), "nothing of the simulation is shown until its row is chosen");
    const std::size_t floorLines = w.window.space()->scene()->lines.size();

    emit w.window.outliner()->settingChosen(Outliner::Simulation{});
    w.window.tick();
    EXPECT((ground->isVisibleTo(&attributes) && ground->isChecked() && session.groundPresent()), "choosing its row shows the ground, on");
    EXPECT(!w.window.selection().panel, "and no panel is selected by that");
    ground->click();
    w.window.tick();
    EXPECT((!session.groundPresent() && !ground->isChecked() && w.window.isWindowModified()),
           "the box switches it off, which is unsaved work");
    EXPECT(w.window.space()->scene()->lines.size() == floorLines, "the grid is still drawn: that is the View menu's");
    grid->trigger();
    w.window.tick();
    EXPECT(w.window.space()->scene()->lines.size() + 2 == floorLines, "and the View menu hides it, with the simulation as it was");
    EXPECT(!session.groundPresent(), "without the ground coming back");
    grid->trigger();

    w.window.select(w.panel("front"));
    EXPECT(!ground->isVisibleTo(&attributes), "choosing a panel shows the panel instead");

    const QTemporaryDir folder(QCoreApplication::applicationDirPath() + "/twintailor-ground-XXXXXX");
    REQUIRE(folder.isValid());
    const QString path = folder.filePath("ground.twintail");
    REQUIRE(w.window.saveAs(path));
    w.window.openSample(6);
    w.window.tick();
    EXPECT(session.groundPresent(), "another pattern has the ground");
    REQUIRE(w.window.openFile(path));
    w.window.tick();
    EXPECT((!session.groundPresent() && !w.window.isWindowModified()), "the file brings it back off, saved");
    emit w.window.outliner()->settingChosen(Outliner::Simulation{});
    w.window.tick();
    EXPECT((ground->isVisibleTo(&attributes) && !ground->isChecked()), "and the box says so");

    w.window.showBody(false);  // with the avatar in the way the cloth would not fall as far
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 600; ++i) {
        w.window.tick();
    }
    double lowest = 1e9;
    for (const auto& panel : session.cloth().state->positions) {
        for (const Vec3& p : panel) {
            lowest = std::min(lowest, p.y);
        }
    }
    EXPECT(lowest < -5.0, "played, the cloth goes below y = 0");
}

// #250
TEST_CASE(
    "with Measure along two clicks on the body measure the way along the skin; Ctrl-click goes through more spots, Escape starts again",
    "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const Shelf& shelf = *w.window.shelf();
    ParametersPanel& panel = *w.window.parameters();
    const auto click = [&](Vec3 place, Qt::KeyboardModifiers keys = {}) {
        const std::optional<render::PicturePoint> at = render::pictureOf(space.view(), place);
        REQUIRE(at.has_value());
        space.press(onView(space, *at), Qt::LeftButton, keys);
        space.release(Qt::LeftButton);
        w.window.tick();
    };
    const Vec3 hip{10.0, 85.0, 8.0};
    const Vec3 knee{9.4, 47.7, 5.0};
    const Vec3 ankle{9.0, 10.0, 1.0};

    QAction* tool = shelf.action(Tool::MeasureAlong);
    EXPECT(tool->shortcut() == QKeySequence("Shift+T"), "on Shift+T");
    tool->trigger();
    EXPECT(w.window.helpLine().contains("Click two spots"), "it says what to do");
    const std::size_t bare = space.scene()->lines.size();

    click(hip);
    EXPECT((w.doc().measurements().empty() && w.window.helpLine().contains("1 spot so far")), "the first click only marks the spot");
    EXPECT((space.scene()->markers.size() == 1 && space.scene()->lines.size() == bare), "with a dot on the body");
    space.key(QKeyCombination(Qt::Key_Escape));
    w.window.tick();
    EXPECT((shelf.tool() == Tool::MeasureAlong && space.scene()->markers.empty()), "Escape gives the spot up and goes on measuring");

    click(hip);
    click(knee);
    REQUIRE(w.doc().measurements().size() == 1);
    const MeasurementId leg = w.doc().measurements().front();
    const Measurement made = w.doc().get(leg);
    EXPECT((made.lie == TapeLie::Along && made.spots.size() == 2 && made.length > 36.0 && made.length < 42.0),
           "the second click makes it: about 38 cm from the hip to the knee");
    EXPECT(w.window.helpLine().contains("along the skin through 2 spots"), "said on the help line");
    EXPECT((panel.nameField(leg)->text() == "measure1" && !panel.lengthLabel(leg)->text().isEmpty()), "listed under Parameters");
    QApplication::processEvents();
    EXPECT(!panel.lieChoice(leg)->isVisibleTo(&panel), "with no other way for it to lie");
    EXPECT((space.scene()->lines.size() == bare + 1 && space.scene()->markers.size() == 2),
           "its path lies on the body, with a dot at each end");

    click(hip);
    click(knee, Qt::ControlModifier);
    click(ankle);
    REQUIRE(w.doc().measurements().size() == 2);
    EXPECT((w.doc().get(w.doc().measurements().back()).spots.size() == 3 &&
            w.doc().get(w.doc().measurements().back()).length > made.length + 30.0),
           "a Ctrl-click goes on through a third spot");

    // It is used in a formula by its name, as any measurement is.
    const Param chest = w.parameter("chest");
    type(w.window.parameters()->field(chest), "= measure1 * 2");
    EXPECT_NEAR((w.window.session().editor().shapes()[chest]), (made.length * 2.0), "worth what it measures");

    panel.removeButton(leg)->click();
    w.window.tick();
    EXPECT(w.doc().measurements().size() == 1, "the bin removes it");
}

// #283
TEST_CASE("the tapes stay drawn on the body, with their lengths, whichever tool is chosen, until the View menu turns them off",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    const Shelf& shelf = *w.window.shelf();
    auto* measurements = w.window.findChild<QAction*>("measurements");
    REQUIRE(measurements != nullptr);
    EXPECT(measurements->isChecked(), "the View menu shows them unless it is told not to");
    const std::size_t bare = space.scene()->lines.size();

    shelf.action(Tool::Measure)->trigger();
    const std::optional<render::PicturePoint> at = render::pictureOf(space.view(), {10.0, 85.0, 8.0});
    REQUIRE(at.has_value());
    space.press(onView(space, *at), Qt::LeftButton, {});
    space.release(Qt::LeftButton);
    w.window.tick();
    REQUIRE(w.doc().measurements().size() == 1);
    EXPECT((space.scene()->lines.size() == bare + 1 && space.scene()->labels.size() == 1), "measured: a tape, and its length");
    EXPECT(space.scene()->labels.front().text.ends_with(" cm"), "in centimetres");

    shelf.action(Tool::Select)->trigger();
    w.window.tick();
    EXPECT((space.scene()->lines.size() == bare + 1 && space.scene()->labels.size() == 1), "with Select chosen it stays");
    shelf.action(Tool::Move)->trigger();
    w.window.tick();
    EXPECT(space.scene()->labels.size() == 1, "and with Move");

    measurements->trigger();
    w.window.tick();
    EXPECT((space.scene()->lines.size() == bare && space.scene()->labels.empty()), "turned off in the View menu, there is none");
    EXPECT((!measurements->isChecked() && w.window.session().hiddenMeasurements().size() == 1),
           "which is the eye of every one of them shut");
    measurements->trigger();
    w.window.tick();
    EXPECT((space.scene()->labels.size() == 1 && measurements->isChecked()), "turned on again, they are back");
}

// #332
TEST_CASE("a measurement's eye in the Outliner hides its tape, and the eye on Measurements hides them all; the selection stays",
          "[qt]") {
    Window w;
    SpaceView& space = *w.window.space();
    Outliner& outliner = *w.window.outliner();
    const auto* menu = w.window.findChild<QAction*>("measurements");
    QTreeWidgetItem* group = outliner.topLevelItem(5);
    REQUIRE((group != nullptr && group->text(0) == "Measurements"));
    EXPECT((group->childCount() == 0 && group->icon(Outliner::eyeColumn).isNull() && !menu->isEnabled()),
           "with nothing measured there is nothing to hide");

    w.window.shelf()->action(Tool::Measure)->trigger();
    for (const Vec3 place : {Vec3{0.0, 102.0, 12.0}, Vec3{0.0, 118.0, 12.0}}) {
        const std::optional<render::PicturePoint> at = render::pictureOf(space.view(), place);
        REQUIRE(at.has_value());
        space.press(onView(space, *at), Qt::LeftButton, {});
        space.release(Qt::LeftButton);
        w.window.tick();
    }
    const std::vector<MeasurementId> made = w.doc().measurements();
    REQUIRE(made.size() == 2);
    w.window.shelf()->action(Tool::Select)->trigger();
    const PanelId front = w.panel("front");
    w.window.select(front);
    w.window.tick();
    EXPECT((group->childCount() == 2 && group->text(1) == "2" && group->child(0)->text(0) == "measure1"),
           "each has a row under Measurements");
    group->setExpanded(true);
    const auto pressEye = [&](QTreeWidgetItem* row) {
        REQUIRE(row != nullptr);
        outliner.scrollToItem(row);
        const QPointF at(outliner.columnViewportPosition(Outliner::eyeColumn) + outliner.columnWidth(Outliner::eyeColumn) / 2.0,
                         outliner.visualItemRect(row).center().y());
        REQUIRE(outliner.viewport()->rect().contains(at.toPoint()));
        send(outliner.viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(outliner.viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        w.window.tick();
    };
    const auto tapes = [&] { return space.scene()->labels.size(); };
    REQUIRE(tapes() == 2);

    pressEye(group->child(0));
    EXPECT((!w.window.session().measurementShown(made[0]) && tapes() == 1), "that measurement's tape is gone");
    EXPECT(w.window.selection().panel == front, "and the selection is as it was");
    EXPECT(menu->isChecked(), "View > Measurements is ticked while any is shown");
    pressEye(group);
    EXPECT((tapes() == 0 && group->isExpanded() && !menu->isChecked()),
           "with any shown, the eye on Measurements hides them all, without folding the list away");
    pressEye(group->child(1));
    EXPECT((tapes() == 1 && menu->isChecked()), "one can be shown by itself");
    pressEye(group);
    pressEye(group);
    EXPECT((tapes() == 2 && w.window.session().hiddenMeasurements().empty()), "with all hidden, it shows them");

    pressEye(group->child(0));
    w.window.select(w.panel("back"));
    w.window.tick();
    EXPECT(group->child(0)->toolTip(Outliner::eyeColumn).startsWith("Hidden"), "its row still says so after the rows are made again");
    emit w.window.parameters()->measurementRemoved(made[0]);
    w.window.tick();
    EXPECT((group->childCount() == 1 && group->child(0)->text(0) == "measure2"), "a measurement that is removed leaves the list");
}

TEST_CASE("Measure with one edge selected names its length; typed on the table or in Parameters it is the parameter that changes",
          "[qt]") {
    SewnRow w;
    const Shelf& shelf = *w.window.shelf();
    const OpRef<Rect> a(w.doc().operations(w.left)[0]);
    const auto lengthOf = [&](const EdgeRef& edge) { return evaluate(w.doc())[w.left].length(edge); };
    shelf.action(session::SelectionMode::Edge)->trigger();
    click(w.table(), w.at(15, 40));
    REQUIRE(w.window.selection().edges.size() == 1);
    shelf.action(Tool::Measure)->trigger();
    REQUIRE(w.doc().parameters().size() == 1);
    const Param named = w.doc().parameters()[0];
    EXPECT((w.doc().get(named).name == "length1" && shelf.tool() == Tool::Select), "the top's length is length1, and the tool is done");
    EXPECT((w.window.helpLine().contains("length1") && asNumber(w.doc().get(a).width) == 30.0),
           "the help line says its name; the rectangle's width, which the bottom shares, stays a number");

    // The name is asked for, by the edge's label: a bad one is said and the bar stays, a good one is the parameter's name.
    REQUIRE(w.table()->nameEditor() != nullptr);
    EXPECT(w.table()->nameEditor()->text() == "length1", "the bar has the name it was given, to type over");
    w.table()->nameEditor()->setText("");
    emit w.table()->nameEditor()->returnPressed();
    REQUIRE(w.table()->nameEditor() != nullptr);
    EXPECT((w.doc().get(named).name == "length1" && w.table()->nameCard()->isOpen() && !w.table()->nameCard()->problem().isEmpty()),
           "a name that cannot be used is said under the field, and the bar stays");
    w.table()->nameEditor()->setText("hem");
    emit w.table()->nameEditor()->returnPressed();
    EXPECT((w.table()->nameEditor() == nullptr && w.doc().get(named).name == "hem"),
           "a name that can be used is the parameter's name, and the bar is closed");
    EXPECT((w.doc().parameters().size() == 1 && asNumber(w.doc().get(a).width) == 30.0), "and nothing else was made");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().parameters().empty() && asNumber(w.doc().get(a).width) == 30.0), "the naming and the name are one undo step");
    w.window.shelf()->redo()->trigger();
    REQUIRE(w.doc().parameters().size() == 1);

    shelf.action(session::SelectionMode::Panel)->trigger();
    w.window.select(w.left);
    send(w.table(), QEvent::MouseButtonDblClick, w.at(15, 40), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    const QLabel* name = w.table()->findChild<QLabel*>("lengthNamed");
    EXPECT((name && !name->isHidden() && name->text() == "hem ="), "the bar says it is hem that is typed");
    EXPECT((w.table()->lengthEditor()->text() == "30" && w.window.helpLine().contains("Type hem")),
           "with hem's number, and the help line says so");
    typeOnTable(w.table(), "36");
    EXPECT(asNumber(w.doc().get(named).value) == 36.0, "length1 is 36 cm");
    EXPECT_NEAR(lengthOf(a.top()), 36.0, "and the top follows");
    EXPECT_NEAR(lengthOf(a.bottom()), 30.0, "only the top is named: the bottom stays");

    ValueField* field = w.window.parameters()->field(named);
    REQUIRE(field != nullptr);
    field->setText("40");
    emit field->typed("40");
    w.window.tick();
    EXPECT_NEAR(lengthOf(a.top()), 40.0, "a number typed in Parameters changes the edge too");

    shelf.action(session::SelectionMode::Edge)->trigger();
    click(w.table(), w.at(20, 0));
    REQUIRE(w.window.selection().edges.size() == 1);
    shelf.action(Tool::Measure)->trigger();
    EXPECT(w.doc().parameters().size() == 2, "the bottom is named on its own, length1 since hem is the top's");
    REQUIRE(w.table()->nameEditor() != nullptr);
    QKeyEvent keep(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(w.table()->nameEditor(), &keep);
    EXPECT(
        (w.table()->nameEditor() == nullptr && w.doc().parameters().size() == 2 && w.doc().get(w.doc().parameters()[1]).name == "length1"),
        "Escape keeps the name it was given");
    click(w.table(), w.at(20, 0));
    shelf.action(Tool::Measure)->trigger();
    EXPECT((w.doc().parameters().size() == 2 && w.table()->nameEditor() == nullptr && w.window.helpLine().contains("length1 already")),
           "named again, it keeps its name, says so, and asks for none");

    // A double-click on a length types it in every mode, and on every panel, chosen or not.
    const auto labelOf = [&](PanelId panel, const EdgeRef& edge) -> std::optional<QPointF> {
        w.table()->grab();
        for (const auto& [box, side] : w.table()->edgeLabels()) {
            if (side == PanelEdge{panel, edge}) {
                return box.center();
            }
        }
        return std::nullopt;
    };
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    const std::optional<QPointF> bottom = labelOf(w.left, a.bottom());
    REQUIRE(bottom);
    send(w.table(), QEvent::MouseButtonDblClick, *bottom, Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    EXPECT(name->text() == "length1 =", "in the edge mode, a double-click on a length types it");
    QApplication::sendEvent(w.table()->lengthEditor(), &escape);

    shelf.action(session::SelectionMode::Panel)->trigger();
    w.window.select(w.middle);
    const std::optional<QPointF> top = labelOf(w.left, a.top());
    REQUIRE(top);
    send(w.table(), QEvent::MouseButtonPress, *top, Qt::LeftButton, Qt::LeftButton, {});
    send(w.table(), QEvent::MouseButtonRelease, *top, Qt::LeftButton, Qt::NoButton, {});
    send(w.table(), QEvent::MouseButtonDblClick, *top, Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    EXPECT((name->text() == "hem =" && w.window.selection().panels() == std::vector<PanelId>{w.left}),
           "in the panel mode, a double-click on another panel's length types it, and chooses that panel");
    QApplication::sendEvent(w.table()->lengthEditor(), &escape);

    w.window.select(w.middle);
    send(w.table(), QEvent::MouseButtonDblClick, w.at(65, 40), Qt::LeftButton, Qt::LeftButton, {});
    REQUIRE(w.table()->lengthEditor() != nullptr);
    EXPECT((name && name->isHidden()), "a length that is no parameter's has no name in its bar");
    QApplication::sendEvent(w.table()->lengthEditor(), &escape);
}

TEST_CASE("every edge shows its length, in every mode; in the edge mode the selected ones are lit and several show their total",
          "[qt]") {
    SewnRow w;
    w.window.shelf()->action(session::SelectionMode::Edge)->trigger();
    w.table()->grab();
    const std::size_t all = w.table()->edgeLabels().size();
    EXPECT(all >= 6, "nothing selected: the edges of the three panels show their lengths");

    click(w.table(), w.at(15, 40));
    w.table()->grab();
    EXPECT(w.table()->edgeLabels().size() == all, "one edge selected: the same labels, the selected one lit, no total");
    click(w.table(), w.at(65, 40), Qt::ShiftModifier);
    w.table()->grab();
    REQUIRE((w.table()->edgeLabels().size() == all && w.table()->edgeTotal()));
    const QRectF total = *w.table()->edgeTotal();
    click(w.table(), total.center());
    EXPECT(w.window.selection().edges.size() == 2, "a click on the total is not a click away from every edge");

    w.window.shelf()->action(session::SelectionMode::Panel)->trigger();
    w.window.shelf()->action(Tool::Select)->trigger();
    w.window.select(w.left);
    w.table()->grab();
    EXPECT(w.table()->edgeLabels().size() >= 4,
           "in the panel mode the chosen panel's own labels are the ones that are typed, the others' are shown too");
    EXPECT(!w.table()->lengthLabels().empty(), "and those of the chosen panel can be double-clicked");

    w.table()->setLengthsShown(false);
    w.table()->grab();
    EXPECT(w.table()->edgeLabels().empty(), "with Lengths on the table off, the other panels show none");
    w.table()->setLengthsShown(true);
}

TEST_CASE(
    "Sew several sews a band to two tops in the order clicked; a chosen edge clicked again turns round, Backspace or Ctrl+Z takes the last back, Enter finishes a side and then sews",
    "[qt]") {
    // A band 40 wide above two tops 20 wide, 5 apart: the band's bottom is sewn to both tops, left to right.
    Window w;
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 20}});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {25, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 10_cm});
    w.window.open(std::move(doc), "band");
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const auto at = [&](double x, double y) { return table->toScreen({x, y}); };
    w.window.shelf()->action(Tool::SewSeveral)->trigger();

    click(table, at(3, 20));  // the band's bottom, near its left end, where it starts
    EXPECT((w.window.helpLine().contains("side 1: 40 cm") && w.window.helpLine().contains("Enter")),
           "it says the side's length and what to do next");
    pressKey(table, Qt::Key_Return);
    click(table, at(2, 10));   // the front's top runs right to left: near its left end, it is walked left to right
    click(table, at(28, 10));  // the back's top, the same
    click(table, at(28, 10));  // clicked again, it turns round
    EXPECT((table->stitchLines().empty() && table->previewLinks().size() == 4),
           "no stitch lines, and a link at the start and the end of each edge: the tops lie apart");
    click(table, at(28, 10));  // and again, back
    EXPECT(w.window.helpLine().contains("side 2: 40 cm"), "both sides' lengths");
    send(table, QEvent::MouseMove, at(10, 30), Qt::NoButton, Qt::NoButton, {});
    const std::vector<std::pair<Vec2, Vec2>> links = table->previewLinks();
    REQUIRE(links.size() == 4);
    bool inOrder = true;
    for (const auto& [onBand, onTop] : links) {
        for (const auto& [otherOnBand, otherOnTop] : links) {
            inOrder &= (onBand.x - otherOnBand.x) * (onTop.x - otherOnTop.x) >= 0.0;
        }
    }
    EXPECT(inOrder, "both sides walked left to right: the links do not cross");
    table->grab();  // painted with the numbers of the two stretches

    click(table, at(40, 0));  // the back's bottom, by mistake
    pressKey(table, Qt::Key_Backspace);
    EXPECT((w.doc().seams().empty()), "Backspace takes it back; nothing is sewn yet");
    click(table, at(40, 0));  // by mistake again
    REQUIRE((w.window.helpLine().contains("side 2: 60 cm") && w.window.shelf()->undo()->isEnabled()));
    w.window.shelf()->undo()->trigger();
    EXPECT((w.window.helpLine().contains("side 2: 40 cm") && w.doc().seams().empty()),
           "and so does Ctrl+Z, with nothing of the pattern undone");
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    const Seam sewn = w.doc().get(w.doc().seams().front());
    EXPECT((sewn == Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                         .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}}),
           "Enter sews the band to the front, then the back, each the way it was clicked");
    EXPECT((table->stitchLines().empty()), "the seam is made and not selected: no stitch lines are left");

    click(table, at(3, 20));
    pressKey(table, Qt::Key_Escape);
    pressKey(table, Qt::Key_Return);
    EXPECT((w.doc().seams().size() == 1), "Esc drops what was chosen");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().seams().empty()), "the seam was one undo step");
}

TEST_CASE(
    "Sew several sews three edges of one panel that meet to one edge straight, in whatever order they are clicked; the pieces sewn to each other are told apart, and a chosen edge under the pointer shows as it is",
    "[qt]") {
    // A body 10 wide and 20 high, and right of it a strip whose left edge, 40 long, runs down from (20, 30) to
    // (20, -10). The body's bottom, right and top, 40 together, are sewn to it.
    Window w;
    Document doc;
    const PanelId body = doc.add(Panel{.name = "body"});
    const OpRef<Rect> bodyRect = doc.add(body, Rect{.width = 10_cm, .height = 20_cm});
    const PanelId strip = doc.add(Panel{.name = "strip", .at = {20, -10}});
    const OpRef<Rect> stripRect = doc.add(strip, Rect{.width = 4_cm, .height = 40_cm});
    w.window.open(std::move(doc), "three to one");
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const auto at = [&](double x, double y) { return table->toScreen({x, y}); };
    const SeamStretch bottom = SeamStretch::whole({body, bodyRect.bottom()});
    const SeamStretch right = SeamStretch::whole({body, bodyRect.right()});
    const SeamStretch top = SeamStretch::whole({body, bodyRect.top()});
    const SeamStretch stripLeft = SeamStretch::whole({strip, stripRect.left()}, false);
    const Seam straight{.a = {bottom, right, top}, .b = {stripLeft}};
    w.window.shelf()->action(Tool::SewSeveral)->trigger();

    // As on the table from the top down, the top first near its right end, where it starts round the outline:
    // the three run up the body the way the top does, so they are sewn bottom, right, top.
    click(table, at(8, 20));
    click(table, at(10, 10));
    click(table, at(5, 0));
    send(table, QEvent::MouseMove, at(30, 40), Qt::NoButton, Qt::NoButton, {});
    EXPECT((table->sewingNow() && table->sewingNow()->a == straight.a),
           "clicked from the top down, they are sewn in the order round the outline");
    pressKey(table, Qt::Key_Backspace);
    EXPECT((table->sewingNow() && table->sewingNow()->a == std::vector{right, top}), "Backspace takes back the last clicked, the bottom");
    click(table, at(5, 0));
    pressKey(table, Qt::Key_Return);
    click(table, at(20, 10));
    EXPECT((table->sewingNow() && table->sewingNow()->b == straight.b), "the strip's edge runs up, the way that sews the two straight");
    click(table, at(20, 10));
    EXPECT((table->sewingNow() && table->sewingNow()->b == std::vector{stripLeft.turned()}),
           "clicked again, it turns round, and shows so with the pointer still on it");
    click(table, at(20, 10));
    EXPECT((table->sewingNow() && table->sewingNow()->b == straight.b), "and back");

    // The strip is cut where the body goes on from one edge to the next, at 10 and 30 of its 40: the middle
    // pieces, the body's right and the strip's from 0 to 20, darker.
    send(table, QEvent::MouseMove, at(30, 40), Qt::NoButton, Qt::NoButton, {});
    const QImage painted = table->grab().toImage();
    const auto colourAt = [&](double x, double y) { return painted.pixel((at(x, y) * painted.devicePixelRatio()).toPoint()); };
    EXPECT((colourAt(20, -7) == theme::seamSecond.rgb() && colourAt(20, 13) == theme::seamSecond.darker(145).rgb() &&
            colourAt(20, 27) == theme::seamSecond.rgb()),
           "on the strip, the piece sewn to the body's right is darker than those sewn to its bottom and top");
    EXPECT((colourAt(3, 0) == theme::seam.rgb() && colourAt(10, 13) == theme::seam.darker(145).rgb()), "and on the body so is its right");
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    EXPECT((w.doc().get(w.doc().seams().front()) == straight), "Enter sews them so");

    // Clicked in another order, the same seam.
    w.window.shelf()->undo()->trigger();
    for (const Vec2 place : {Vec2{3, 0}, Vec2{2, 20}, Vec2{10, 10}}) {
        click(table, at(place.x, place.y));
    }
    pressKey(table, Qt::Key_Return);
    click(table, at(20, 10));
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    EXPECT((w.doc().get(w.doc().seams().front()) == straight),
           "the bottom first, then the top, then the right between them: the same seam");
}

TEST_CASE("a Sew tool's press on an edge dragged along the outline sews only the part dragged over, past a corner, the way it was dragged",
          "[qt]") {
    // A panel 20 wide and 30 high, and a band above it.
    Window w;
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 40}});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    w.window.open(std::move(doc), "free");
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const auto at = [&](double x, double y) { return table->toScreen({x, y}); };
    const auto heldAt = [&](double x, double y) { send(table, QEvent::MouseMove, at(x, y), Qt::NoButton, Qt::LeftButton, {}); };
    w.window.shelf()->action(Tool::Sew)->trigger();

    // From 20 % of the bottom, along it to the corner and up the side to its middle.
    send(table, QEvent::MouseButtonPress, at(4, 0), Qt::LeftButton, Qt::LeftButton, {});
    for (const Vec2 to : {Vec2{8, 0}, Vec2{15, 0}, Vec2{19.8, 0}, Vec2{20, 8}, Vec2{20, 14.8}}) {
        heldAt(to.x, to.y);
    }
    table->grab();  // painted with its length by the pointer
    send(table, QEvent::MouseButtonRelease, at(20, 14.8), Qt::LeftButton, Qt::NoButton, {});
    click(table, at(3, 44));  // the band's top, walked from its left end
    REQUIRE(w.doc().seams().size() == 1);
    const Seam sewn = w.doc().get(w.doc().seams().front());
    REQUIRE((sewn.a.size() == 1 && sewn.b == std::vector<SeamStretch>{SeamStretch::whole({band, bandRect.top()}, false)}));
    const SeamStretch& part = sewn.a.front();
    EXPECT((part.panel == panel && part.from.edge == rect.bottom() && std::abs(part.from.at - 0.2) < 1e-9 && part.forwards),
           "it starts where it was pressed and runs the way it was dragged");
    EXPECT((part.to.edge == rect.right() && std::abs(part.to.at - 0.5) < 1e-9), "and ends at the side's middle, where it snapped");
    EXPECT_NEAR((evaluate(w.doc())[w.doc().seams().front()].lengthA), (31.0), "16 cm of the bottom and 15 of the side");

    // The other way: from the side's middle down to the corner, against the outline.
    w.window.shelf()->undo()->trigger();
    send(table, QEvent::MouseButtonPress, at(20, 15), Qt::LeftButton, Qt::LeftButton, {});
    for (const Vec2 to : {Vec2{20, 10}, Vec2{20, 4}, Vec2{20, 0.2}}) {
        heldAt(to.x, to.y);
    }
    send(table, QEvent::MouseButtonRelease, at(20, 0.2), Qt::LeftButton, Qt::NoButton, {});
    click(table, at(3, 44));
    REQUIRE(w.doc().seams().size() == 1);
    const SeamStretch down = w.doc().get(w.doc().seams().front()).a.front();
    EXPECT((down.from.edge == rect.right() && std::abs(down.from.at - 0.5) < 1e-9 && !down.forwards && down.to.edge == rect.right() &&
            down.to.at == 0.0),
           "dragged down, it runs against the outline to the corner");
}

TEST_CASE(
    "Sew several chosen with a seam selected opens it: a click on a sewn edge turns its stretch round, and Enter puts the changed seam in its place in one undo step",
    "[qt]") {
    SewnRow w;
    w.seamMode();
    click(w.table(), w.onSecond());
    REQUIRE(w.window.selection().seams == std::vector<SeamId>{w.second});
    const Seam was = w.doc().get(w.second);
    w.window.shelf()->action(Tool::SewSeveral)->trigger();
    EXPECT(w.window.helpLine().contains("changed seam"), "it says how to change it");
    EXPECT((w.table()->previewLinks().size() == 2), "the seam is shown as it will be");
    click(w.table(), w.onSecond());  // the right panel's edge: its stretch turns round
    w.table()->grab();
    pressKey(w.table(), Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 2);
    const Seam changed = w.doc().get(w.second);
    EXPECT((changed.a == was.a && changed.b == std::vector<SeamStretch>{was.b.front().turned()}),
           "that stretch turned round, the rest as it was");
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.second}), "and the seam stays selected");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(w.second) == was), "one undo brings it back");

    w.window.shelf()->action(Tool::Select)->trigger();
    w.seamMode();
    click(w.table(), w.onSecond());
    w.window.shelf()->action(Tool::SewSeveral)->trigger();
    click(w.table(), w.onSecond());
    pressKey(w.table(), Qt::Key_Escape);
    EXPECT((w.doc().get(w.second) == was), "Esc leaves it as it was");
}

TEST_CASE("in the seam mode a click on a notch of the selected seam turns that stretch round in one undo step, and the seam stays selected",
          "[qt]") {
    using Handle = TableView::SeamHandle;
    SewnRow w;
    w.seamMode();
    EXPECT(w.table()->seamHandles().empty(), "with no seam selected there are no handles");
    click(w.table(), w.onSecond());
    REQUIRE(w.window.selection().seams == std::vector<SeamId>{w.second});
    const std::vector<Handle> handles = w.table()->seamHandles();
    const auto count = [&](Handle::Kind kind) { return std::ranges::count(handles, kind, &Handle::kind); };
    EXPECT((count(Handle::Kind::Start) == 2 && count(Handle::Kind::End) == 2 && count(Handle::Kind::Notch) == 2),
           "a grip at each stretch's start and end, and a notch on each part");
    EXPECT(w.window.helpLine().contains("notch"), "the help line says what a click on a notch does");

    const auto notch = std::ranges::find_if(handles, [](const Handle& h) { return h.kind == Handle::Kind::Notch && h.sideB; });
    REQUIRE(notch != handles.end());
    moveOver(w.table(), notch->at);
    EXPECT((w.table()->ringed() == std::optional<QPointF>(notch->at)), "the notch under the pointer is ringed");
    const Seam was = w.doc().get(w.second);
    click(w.table(), notch->at);
    const Seam turned = w.doc().get(w.second);
    EXPECT((turned.a == was.a && turned.b == std::vector<SeamStretch>{was.b.front().turned()}),
           "that stretch turned round, the other side as it was");
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.second} && w.inSeamMode()),
           "the click did not fall through: the seam stays selected, in the seam mode");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(w.second) == was), "one undo turns it back");
}

TEST_CASE("in the seam mode the grip at a stretch's end, dragged along the outline, moves that end in one undo step",
          "[qt]") {
    using Handle = TableView::SeamHandle;
    SewnRow w;
    w.seamMode();
    click(w.table(), w.onSecond());
    REQUIRE(w.window.selection().seams == std::vector<SeamId>{w.second});
    const Seam was = w.doc().get(w.second);
    // The middle panel's right edge runs up from (80, 0) to (80, 40): its end is at the top.
    const std::vector<Handle> handles = w.table()->seamHandles();
    const auto end = std::ranges::find_if(handles, [](const Handle& h) { return h.kind == Handle::Kind::End && !h.sideB; });
    REQUIRE(end != handles.end());
    EXPECT((QLineF(end->at, w.at(80, 40)).length() < 1.0), "the first side's end is at the top of the middle panel's right edge");
    EXPECT((std::abs(end->along.x()) < 1e-9 && std::abs(std::abs(end->along.y()) - 1.0) < 1e-9),
           "the grip knows that the edge runs up and down there");
    EXPECT(w.window.helpLine().startsWith("Drag a bar at an end of the seam"), "the help line says first that an end can be dragged");
    moveOver(w.table(), end->at);
    EXPECT((w.table()->cursor().shape() == Qt::OpenHandCursor && w.table()->ringed() == std::optional<QPointF>(end->at)),
           "over it the pointer is an open hand");

    press(w.table(), end->at);
    EXPECT((w.table()->cursor().shape() == Qt::ClosedHandCursor), "and a closed one while it is held");
    for (int i = 1; i <= 5; ++i) {
        pull(w.table(), w.at(80.4, 40.0 - 4.0 * i));
    }
    EXPECT((!w.table()->previewLinks().empty()), "while it is dragged the seam shows as it will be");
    letGo(w.table(), w.at(80.4, 20));
    const Seam moved = w.doc().get(w.second);
    EXPECT((moved.b == was.b && moved.a.front().from == was.a.front().from), "only that end moved");
    EXPECT((moved.a.front().to.edge == was.a.front().to.edge && std::abs(moved.a.front().to.at - 0.5) < 1e-9),
           "to the middle of the edge, where it snaps");
    EXPECT((w.window.selection().seams == std::vector<SeamId>{w.second}), "the seam stays selected");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(w.second) == was), "one undo puts it back");

    // Taken and let go where it was, or dropped with Esc, nothing changes.
    click(w.table(), end->at);
    EXPECT((w.doc().get(w.second) == was && w.window.selection().seams == std::vector<SeamId>{w.second}),
           "a click on a grip changes nothing and keeps the seam");
    press(w.table(), end->at);
    pull(w.table(), w.at(80.4, 25));
    pressKey(w.table(), Qt::Key_Escape);
    letGo(w.table(), w.at(80.4, 25));
    EXPECT((w.doc().get(w.second) == was && w.inSeamMode()), "Esc drops the drag and stays in the seam mode");
}

TEST_CASE(
    "Sew several sews a collar round a T-shirt's neck clicked from the neck or from the band: the first edge runs from the end clicked near, every other the way that sews it straight, a link at each edge's ends, and all make the same seam",
    "[qt]") {
    // As the T-shirt: a back and a front, each a half with a neck curve, mirrored at the middle; a band 32 cm long.
    Window w;
    Document doc;
    const auto half = [&](const char* name, double neckDrop, Vec2 at) {
        const PanelId panel = doc.add(Panel{.name = name, .at = at});
        const OpRef<Rect> body = doc.add(panel, Rect{.width = 26_cm, .height = 66_cm});
        const OpRef<AddPoint> neck = doc.add(panel, AddPoint{.at = {body.top(), Expr(18.0 / 26.0)}});
        doc.add(panel, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -4_cm});
        doc.add(panel, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = Expr(-neckDrop)});
        doc.add(panel, Bezier{.edge = neck.after(body.top()), .startHandle = {0_cm, Expr(-neckDrop * 0.6)}, .endHandle = {4_cm, 0_cm}});
        const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = body.left()});
        return std::pair{PanelEdge{panel, neck.after(body.top())}, PanelEdge{panel, fold.image(neck.after(body.top()))}};
    };
    const auto [backNeck, backImage] = half("back", 2.0, {30, 0});
    const auto [frontNeck, frontImage] = half("front", 8.0, {100, 0});
    const PanelId band = doc.add(Panel{.name = "band", .at = {50, 90}});
    doc.add(band, Rect{.width = 32_cm, .height = 4_cm});
    w.window.open(std::move(doc), "collar");
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    // A place on an edge, on the table, `share` of its length from its start.
    const auto on = [&](const PanelEdge& edge, double share) {
        const Pattern& shape = w.window.session().editor().shapes()[edge.panel];
        const std::vector<Vec2> line = edgePoints(shape, shape.edge(edge.edge));
        const Vec2 at = w.doc().get(edge.panel).at;
        double total = 0.0;
        for (std::size_t i = 1; i < line.size(); ++i) {
            total += length(line[i] - line[i - 1]);
        }
        double left = total * share;
        for (std::size_t i = 1; i < line.size(); ++i) {
            const double span = length(line[i] - line[i - 1]);
            if (span >= left && span > 0.0) {
                return at + line[i - 1] + (line[i] - line[i - 1]) * (left / span);
            }
            left -= span;
        }
        return at + line.back();
    };
    // The end of a neck edge at the middle of the neck (on the fold), or the one at the shoulder.
    const auto endAt = [&](const PanelEdge& edge, bool middle) {
        const double fold = w.doc().get(edge.panel).at.x;
        const bool startOnFold = std::abs(on(edge, 0.0).x - fold) < std::abs(on(edge, 1.0).x - fold);
        return startOnFold == middle ? 0.0 : 1.0;
    };
    // Round the neck from the middle of the back: the back's drawn half out to its shoulder, which is sewn to the
    // front's mirrored half; that one in to the middle, the front's drawn half out, the back's mirrored half in.
    const std::array<std::pair<PanelEdge, bool>, 4> ring{{{backNeck, true}, {frontImage, false}, {frontNeck, true}, {backImage, false}}};
    const auto clickTheNeck = [&] {
        for (const auto& [edge, middle] : ring) {
            click(table, table->toScreen(on(edge, endAt(edge, middle) == 0.0 ? 0.1 : 0.9)));
        }
    };
    const QPointF bandLeft = table->toScreen(w.doc().get(band).at + Vec2{2, 0});
    w.window.shelf()->action(Tool::SewSeveral)->trigger();

    clickTheNeck();
    pressKey(table, Qt::Key_Return);
    click(table, bandLeft);
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    const Seam fromTheNeck = w.doc().get(w.doc().seams().front());
    REQUIRE((fromTheNeck.a.size() == 4 && fromTheNeck.b.size() == 1));
    const std::vector<session::TableSeam> placed = session::tableSeams(w.doc(), w.window.session().editor().shapes());
    REQUIRE((placed.size() == 1 && placed[0].parts.size() == 5));
    bool fromWhereClicked = true;
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto& [edge, middle] = ring[k];
        fromWhereClicked &= length(placed[0].parts[k].along.front() - on(edge, endAt(edge, middle))) < 1e-6;
    }
    EXPECT(fromWhereClicked, "each neck edge runs from the end clicked near: round the neck");
    EXPECT((length(placed[0].parts[4].along.front() - w.doc().get(band).at) < 1e-6), "and the band from its left end");
    EXPECT((placed[0].links.size() == 7),
           "a link at both ends of each neck edge: one where the front's halves meet in its middle, two at each shoulder");

    w.window.shelf()->undo()->trigger();
    REQUIRE(w.doc().seams().empty());
    click(table, bandLeft);
    pressKey(table, Qt::Key_Return);
    clickTheNeck();
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    EXPECT((w.doc().get(w.doc().seams().front()).sewsAs(fromTheNeck)), "from the band first, the same seam");

    // Only the first edge's click chooses the way: every other edge clicked near its other end, and the band near its
    // right end, still sews the collar straight.
    w.window.shelf()->undo()->trigger();
    REQUIRE(w.doc().seams().empty());
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto& [edge, middle] = ring[k];
        const bool fromStart = endAt(edge, middle) == 0.0;
        click(table, table->toScreen(on(edge, (k == 0 ? fromStart : !fromStart) ? 0.1 : 0.9)));
    }
    pressKey(table, Qt::Key_Return);
    click(table, table->toScreen(w.doc().get(band).at + Vec2{30, 0}));
    pressKey(table, Qt::Key_Return);
    REQUIRE(w.doc().seams().size() == 1);
    EXPECT((w.doc().get(w.doc().seams().front()).sewsAs(fromTheNeck)), "clicked near the other ends, the same seam: straight");
}

TEST_CASE(
    "the Pleats tool pleats the edge clicked; its card on the table sets them, Enter keeps them in one undo step, Esc takes them back",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
    w.window.open(std::move(doc), "pleats");
    w.window.tick();
    TableView* table = w.window.table();
    PleatsCard& card = *table->pleatsCard();
    const auto top = [&] { return w.window.session().editor().shapes()[front].length(rect.top()); };
    const auto pleats = [&] {
        std::size_t n = 0;
        for (const OpId op : w.doc().operations(front)) {
            n += std::holds_alternative<Pleats>(w.doc().get(op));
        }
        return n;
    };
    const auto pleatTop = [&] {
        w.window.shelf()->action(Tool::Pleats)->trigger();
        click(table, table->toScreen({16.5, 45}));
        settle(w);
    };
    const auto key = [&](Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(card.countField(), &pressed);
    };

    pleatTop();
    REQUIRE(card.what().has_value());
    EXPECT((pleats() == 1 && card.isVisible() && w.window.shelf()->tool() == Tool::Select),
           "a click on the top pleats it, and the card opens");
    EXPECT((card.countField()->text() == "8" && card.depthField()->text() == "2" && card.kindButton(Pleats::Kind::TowardsEnd)->isChecked()),
           "with a guess: 8 knife pleats 2 cm deep");
    EXPECT((card.kindButton(Pleats::Kind::TowardsEnd)->text() == "←" && card.kindButton(Pleats::Kind::TowardsStart)->text() == "→"),
           "the top runs from right to left on the screen, and the arrows say so");
    for (QWidget* part : card.findChildren<QLabel*>()) {
        if (part->isHidden()) {
            continue;
        }
        const QPointF inside = part->rect().center();
        send(part, QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton, {});
        send(part, QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton, {});
    }
    EXPECT((card.isVisible() && w.window.selection().panels() == std::vector<PanelId>{front}),
           "a click on the card's words leaves it open, and the panel chosen");
    table->grab();  // the folds are drawn

    // The skirt's front: 12 knife pleats each hiding 2 x 3 cm on 33 cm.
    card.countField()->setText("12");
    card.depthField()->setText("3 cm");
    EXPECT_NEAR(top(), 105.0, "the pleats change as they are typed: 33 cm with 12 pleats hiding 6 cm each is 105 cm of cloth");
    EXPECT((card.hipDownField()->text() == "15" && card.hipWidthField()->text() == "41.5"),
           "a hip line a third down the 45 cm panel, 1.25 times as wide as the edge");
    // Fitted to hips 18 cm down, 45 cm wide there: each pleat hides (105 - 45) / 12 = 5 cm there, 2.5 cm deep.
    card.hipDownField()->setText("18 cm");
    card.hipWidthField()->setText("45 cm");
    const Pleats& fitted = w.doc().get(OpRef<Pleats>(card.what()->layer));
    EXPECT((asNumber(fitted.hipDown) == 18.0 && asNumber(fitted.hipWidth) == 45.0 && card.problem().isEmpty()),
           "the hip line and the width there are typed on the card too");
    card.hipWidthField()->setText("120 cm");
    EXPECT(!card.problem().isEmpty(), "wider at the hips than the cloth is: it is said");
    card.hipWidthField()->setText("45 cm");
    table->grab();  // the folds are drawn through the hip line
    key(Qt::Key_Return);
    EXPECT((!card.isVisible() && pleats() == 1), "Enter keeps them, and the card closes");
    w.window.shelf()->undo()->trigger();
    EXPECT((pleats() == 0 && std::abs(top() - 33.0) < 1e-9), "one undo takes the pleats and their numbers back");

    pleatTop();
    REQUIRE(card.isVisible());
    card.kindButton(Pleats::Kind::TowardsStart)->click();
    EXPECT((w.doc().get(OpRef<Pleats>(card.what()->layer)).kind == Pleats::Kind::TowardsStart), "the other arrow turns them the other way");
    card.depthField()->setText("1.5 cm");
    card.kindButton(Pleats::Kind::Box)->click();
    EXPECT((w.doc().get(OpRef<Pleats>(card.what()->layer)).kind == Pleats::Kind::Box && card.problem().isEmpty()),
           "boxes 3 cm wide fit in the room each has, more than 1 cm apart");
    card.depthField()->setText("1 cm");
    card.kindButton(Pleats::Kind::InvertedBox)->click();
    EXPECT((w.doc().get(OpRef<Pleats>(card.what()->layer)).kind == Pleats::Kind::InvertedBox && card.problem().isEmpty()),
           "the last button lays the two folds of each box towards each other");
    EXPECT((card.stitchedDownField()->text() == "0" && asNumber(w.doc().get(OpRef<Pleats>(card.what()->layer)).stitchedDown) == 0.0),
           "pleats are not stitched until asked");
    card.stitchedDownField()->setText("6 cm");
    EXPECT((asNumber(w.doc().get(OpRef<Pleats>(card.what()->layer)).stitchedDown) == 6.0 && card.problem().isEmpty()),
           "a length typed on the card stitches them that far down");
    // The thread's colour on the table: no seam is there to have it.
    const auto threadDrawn = [&] {
        const QImage picture = table->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                drawn += picture.pixelColor(x, y) == theme::seam ? 1 : 0;
            }
        }
        return drawn;
    };
    card.stitchedDownField()->setText("20 cm");
    const int long20 = threadDrawn();
    card.stitchedDownField()->setText("6 cm");
    const int short6 = threadDrawn();
    EXPECT((short6 > 0 && long20 > short6),
           "the table draws a thread along each fold as far as it is stitched: longer for 20 cm than for 6");
    card.stitchedDownField()->setText("0 cm");
    EXPECT((asNumber(w.doc().get(OpRef<Pleats>(card.what()->layer)).stitchedDown) == 0.0), "and 0 cm leaves them free");
    EXPECT((threadDrawn() == 0), "with no thread on the table");
    card.kindButton(Pleats::Kind::Box)->click();
    card.depthField()->setText("1.5 cm");
    card.depthField()->setText("3 cm");
    EXPECT((!card.problem().isEmpty() && asNumber(w.doc().get(OpRef<Pleats>(card.what()->layer)).depth) == 1.5),
           "boxes 6 cm wide do not: it is said, and the pleats stay as they were");
    key(Qt::Key_Return);
    EXPECT(card.isVisible(), "Enter waits while a problem shows");
    key(Qt::Key_Escape);
    EXPECT((!card.isVisible() && pleats() == 0 && !w.window.shelf()->redo()->isEnabled()),
           "Esc takes the pleats back, with nothing left to redo");

    pleatTop();
    REQUIRE(card.isVisible());
    card.depthField()->setText("1.5 cm");  // shallow enough for boxes, later
    click(table, table->toScreen({90, 90}));
    EXPECT((!card.isVisible() && pleats() == 1), "a click elsewhere on the table keeps the pleats");

    AttributeEditor& editor = *w.window.attributes();
    w.window.select(front);
    editor.openLayer(w.doc().operations(front).back());
    auto* kind = editor.findChild<QComboBox*>("pleatKind");
    REQUIRE(kind != nullptr);
    emit kind->activated(2);
    EXPECT((w.doc().get(OpRef<Pleats>(w.doc().operations(front).back())).kind == Pleats::Kind::Box),
           "the Attribute Editor makes them box pleats too");
}

// #100
TEST_CASE("a number pulled on a card stops at its limits, and a count of pleats moves in whole numbers",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
    w.window.open(std::move(doc), "limits");
    w.window.tick();
    TableView* table = w.window.table();
    const PleatsCard& card = *table->pleatsCard();
    w.window.shelf()->action(Tool::Pleats)->trigger();
    click(table, table->toScreen({16.5, 45}));
    settle(w);
    REQUIRE(card.what().has_value());

    dragField(*card.angleField(), 300.0);  // 60 degrees past folded flat
    settle(w);
    EXPECT((card.angleField()->text() == fieldText(180.0, Unit::Angle) && card.problem().isEmpty()),
           "the fold's angle stops at 180 degrees, with no problem");
    dragField(*card.holdField(), -2000.0);
    settle(w);
    EXPECT((card.holdField()->text() == fieldText(0.0, Unit::Fraction)), "and its hold at nothing");
    const std::array<double, 2> pastAndBack{-2000.0, 40.0};
    pullField(*card.holdField(), pastAndBack);
    settle(w);
    EXPECT((card.holdField()->text() != fieldText(0.0, Unit::Fraction)),
           "pulled far past nothing and back a little, the hold comes up at once: the way past the limit does not count");

    const QString before = card.countField()->text();
    dragField(*card.countField(), 30.0);  // a pleat and a half, at a twentieth of a pleat a pixel
    settle(w);
    const QString after = card.countField()->text();
    EXPECT((after != before && !after.contains('.') && card.problem().isEmpty()),
           "the count is a whole number of pleats while it is pulled");
}

TEST_CASE("a card's apply button looks as its other buttons do, and turns amber under the pointer",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
    w.window.open(std::move(doc), "apply");
    w.window.tick();
    TableView* table = w.window.table();
    w.window.shelf()->action(Tool::Pleats)->trigger();
    click(table, table->toScreen({16.5, 45}));
    settle(w);
    auto* apply = table->pleatsCard()->findChild<QToolButton*>("pleatsApply");
    REQUIRE(apply != nullptr);
    const auto fill = [&] {
        const QImage picture = apply->grab().toImage();
        return QColor(picture.pixel(QPoint(apply->width() / 2, 4) * picture.devicePixelRatio()));
    };
    EXPECT((fill() == theme::panel), "away from the pointer it has the card's colour, as the others");
    apply->setAttribute(Qt::WA_UnderMouse, true);
    QHoverEvent over(QEvent::HoverEnter, QPointF(5, 5), apply->mapToGlobal(QPointF(5, 5)), QPointF(-1, -1));
    QApplication::sendEvent(apply, &over);
    EXPECT((fill() == theme::chosenFill), "under the pointer it is amber");
    apply->setAttribute(Qt::WA_UnderMouse, false);
}

TEST_CASE(
    "the Pleats card sets how every fold is pressed; the Crease tool on one fold of a pleat gives that fold a crease of its own, drawn with its angle",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
    w.window.open(std::move(doc), "folds");
    w.window.tick();
    TableView* table = w.window.table();
    const PleatsCard& card = *table->pleatsCard();
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[front]; };
    const auto creases = [&] {
        std::size_t n = 0;
        for (const OpId op : w.doc().operations(front)) {
            n += std::holds_alternative<Crease>(w.doc().get(op));
        }
        return n;
    };
    const auto angleText = [](double degrees) { return fieldText(degrees, Unit::Angle); };

    w.window.shelf()->action(Tool::Pleats)->trigger();
    click(table, table->toScreen({16.5, 45}));
    settle(w);
    REQUIRE(card.what().has_value());
    const OpRef<Pleats> pleats = card.what()->layer;
    EXPECT((card.angleField()->text() == angleText(180.0) && card.holdField()->text() == fieldText(1.0, Unit::Fraction) &&
            card.opensField()->text() == angleText(0.0)),
           "the card's Folds row says how every fold is pressed: folded flat, held, not opening");
    card.opensField()->setText(angleText(60.0));
    card.angleField()->setText(angleText(170.0));
    card.holdField()->setText(QString::fromStdString(formatValue(0.9, Unit::Fraction)));
    EXPECT((asNumber(w.doc().get(pleats).opens) == 60.0 && asNumber(w.doc().get(pleats).angle) == 170.0 &&
            asNumber(w.doc().get(pleats).hold) == 0.9 && card.problem().isEmpty()),
           "an angle, a hold and an opening typed there are the layer's");
    EXPECT((std::ranges::all_of(shape().pleats,
                                [](const Pleat& pleat) {
                                    return pleat.pressed[0] == Fold{-170.0, 0.9, 60.0} && pleat.pressed[1] == Fold{170.0, 0.9, 60.0};
                                })),
           "and press every fold");
    card.angleField()->setText(angleText(200.0));
    EXPECT(!card.problem().isEmpty(), "an angle past flat is said on the card");
    card.angleField()->setText(angleText(180.0));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(card.countField(), &enter);
    REQUIRE(!card.isVisible());

    // The second pleat's fold, half way down.
    REQUIRE(shape().pleats.size() >= 2);
    const PleatLines lines = linesOf(shape().pleats[1]);
    const QPointF onFold = table->toScreen(w.doc().get(front).at + (lines.fold[0] + lines.fold[2]) * 0.5);
    const QImage before = table->grab().toImage();
    w.window.shelf()->action(Tool::Crease)->trigger();
    click(table, onFold);
    settle(w);
    REQUIRE(creases() == 1);
    const auto& own = std::get<Crease>(w.doc().get(w.doc().operations(front).back()));
    EXPECT((own.line == pleats.fold(2) && asNumber(own.angle) == 180.0 && asNumber(own.opens) == 60.0),
           "a click on a pleat's fold with the Crease tool gives that fold a Crease layer, with the numbers it had");
    EXPECT((shape().pleats[1].creased[0] && !shape().pleats[1].creased[1] && !shape().pleats[0].creased[0]), "that fold alone");
    EXPECT((table->grab().toImage() != before), "and the table draws it apart from the others");
    click(table, onFold);
    settle(w);
    EXPECT((creases() == 1), "a second click adds nothing: the fold's numbers are in its layer");
    w.window.shelf()->undo()->trigger();
    EXPECT((creases() == 0 && !shape().pleats[1].creased[0]), "undo takes the crease away, and the fold is the Pleats layer's again");
}

// #322
TEST_CASE("a card opened again has only its first number selected, and a count that is pulled is whole",
          "[qt]") {
    const Window w;
    PleatsCard& card = *w.window.table()->pleatsCard();
    PleatsCard::Shown shown;
    shown.count = "8";
    shown.depth = "2";
    card.open({}, shown);
    card.depthField()->selectAll();
    card.dismiss();
    card.open({}, shown);
    EXPECT((card.countField()->hasSelectedText() && !card.depthField()->hasSelectedText()),
           "what is typed goes into the number that is selected");
    emit card.countField()->dragged(2.6, session::DragPhase::Continue);
    EXPECT((card.countField()->text() == "3"), "there is no part of a pleat");
}

TEST_CASE("the Pleats tool pleats the inner edge of a ring clicked: the pleats fan out, and the card's hip line cannot be typed",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<RingSector> ring = doc.add(front, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 30_cm});
    w.window.open(std::move(doc), "fanned pleats");
    w.window.tick();
    TableView* table = w.window.table();
    const PleatsCard& card = *table->pleatsCard();
    const auto shape = [&]() -> const Pattern& { return w.window.session().editor().shapes()[front]; };
    const auto pleatsOn = [&] {
        std::size_t n = 0;
        for (const OpId op : w.doc().operations(front)) {
            n += std::holds_alternative<Pleats>(w.doc().get(op));
        }
        return n;
    };
    const auto clickOn = [&](const EdgeRef& edge) {
        w.window.shelf()->action(Tool::Pleats)->trigger();
        click(table, table->toScreen(w.doc().get(front).at + midpoint(shape(), shape().edge(edge))));
        settle(w);
    };

    clickOn(ring.outer());
    EXPECT((pleatsOn() == 0 && !card.isVisible()), "the hem curves out of its panel: a click on it pleats nothing");

    clickOn(ring.inner());
    REQUIRE(card.what().has_value());
    EXPECT((pleatsOn() == 1 && card.isVisible() && card.problem().isEmpty()), "a click on the inner edge pleats it, and the card opens");
    EXPECT((!shape().pleats.empty() && std::ranges::all_of(shape().pleats, [](const Pleat& pleat) { return pleat.centre.has_value(); })),
           "the pleats fan out from the ring's centre");
    EXPECT((shape().length(ring.inner()) > 70.0 + 1e-9), "the inner edge is longer by the cloth they take");
    EXPECT((card.countField()->isEnabled() && card.depthField()->isEnabled() && card.stitchedDownField()->isEnabled()),
           "how many, how deep and how far stitched are typed on the card");
    EXPECT((!card.hipDownField()->isEnabled() && !card.hipWidthField()->isEnabled()),
           "pleats that fan out have no hip line: its two fields cannot be typed");
    table->grab();  // the folds are drawn along the radii
    card.countField()->setText("400");
    EXPECT(!card.problem().isEmpty(), "more pleats than go round the ring: it is said");
    card.countField()->setText("6");
    EXPECT((card.problem().isEmpty() && shape().pleats.size() == 6), "and fewer are made again");
}

// #240
TEST_CASE("a rectangle drawn opens its card: 30, Tab, 20, Enter gives a rectangle 30 by 20 cm in one undo step, and Esc leaves nothing",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const ShapeCard& card = *table->shapeCard();
    const std::size_t before = w.doc().panels().size();
    const auto typeIn = [&](ValueField& field, const QString& keys) {
        for (QChar key : keys) {
            press(field, static_cast<Qt::Key>(key.unicode()), QString(key));
        }
    };
    const auto draw = [&] {
        choose(w, Tool::Rectangle);
        drag(table, table->toScreen({300, 300}), table->toScreen({312, 307}));
        settle(w);
    };

    draw();
    REQUIRE(w.doc().panels().size() == before + 1);
    const PanelId drawn = w.doc().panels().back();
    REQUIRE(card.isVisible());
    EXPECT((card.numbers() == 2 && card.numberField(0)->text() == "12" && card.numberField(1)->text() == "7" &&
            card.numberField(0)->hasFocus()),
           "the card shows the width and height as drawn, the width ready to type");
    EXPECT((!card.diameterButton()->isVisible()), "a rectangle has no diameter to choose");
    const QRectF shape(table->toScreen({300, 307}), table->toScreen({312, 300}));
    EXPECT((!QRectF(card.geometry()).intersects(shape) && table->rect().contains(card.geometry())),
           "the card covers none of the shape, and is all in the view");
    const QPoint opened = card.pos();
    typeIn(*card.numberField(0), "30");
    EXPECT_NEAR(w.width(drawn), 30.0, "the shape follows what is typed");
    press(*card.numberField(0), Qt::Key_Tab);
    REQUIRE(card.numberField(1)->hasFocus());
    typeIn(*card.numberField(1), "20");
    table->grab();
    EXPECT((card.pos() == opened), "the card stays where it opened while the shape grows");
    press(*card.numberField(1), Qt::Key_Return);
    const Rect& rect = std::get<Rect>(w.doc().get(w.doc().operations(drawn).front()));
    EXPECT((!card.isVisible() && asNumber(rect.width) == 30.0 && asNumber(rect.height) == 20.0), "Enter keeps a rectangle 30 by 20 cm");
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((w.doc().panels().size() == before), "one undo takes the rectangle and its numbers back");

    draw();
    REQUIRE(card.isVisible());
    typeIn(*card.numberField(0), "30");
    press(*card.numberField(0), Qt::Key_Escape);
    settle(w);
    EXPECT((!card.isVisible() && w.doc().panels().size() == before && !w.window.shelf()->redo()->isEnabled()),
           "Esc leaves nothing, and nothing to redo");

    draw();
    REQUIRE(card.isVisible());
    card.numberField(1)->setText("-3");
    EXPECT((!card.problem().isEmpty() &&
            asNumber(std::get<Rect>(w.doc().get(w.doc().operations(w.doc().panels().back()).front())).height) == 7.0),
           "a height below 0 is refused and said on the card");
    click(table, table->toScreen({200, 200}));
    settle(w);
    EXPECT((!card.isVisible() && w.doc().panels().size() == before + 1), "a click elsewhere keeps the rectangle as it was last taken");
}

TEST_CASE(
    "a circle's card takes its radius, diameter or circumference, and its sweep; a ring dragged out takes its inner length, sweep and depth",
    "[qt]") {
    Table w;
    TableView* table = w.table();
    const ShapeCard& card = *table->shapeCard();
    choose(w, Tool::Circle);
    drag(table, table->toScreen({400, 300}), table->toScreen({410, 300}));
    settle(w);
    REQUIRE(card.isVisible());
    const PanelId circle = w.doc().panels().back();
    const auto radius = [&] { return asNumber(std::get<Circle>(w.doc().get(w.doc().operations(circle).front())).radius); };
    EXPECT((card.numbers() == 2 && card.radiusButton()->isChecked() && card.numberField(0)->text() == "10" &&
            card.numberField(1)->text() == "360"),
           "its radius as drawn and its sweep, the radius chosen");
    EXPECT((card.circumferenceButton()->isVisible()), "the circumference can be chosen too");
    clickOn(card.diameterButton());
    EXPECT((card.roundSize() == session::RoundSize::Diameter && card.numberField(0)->text() == "20" && radius() == 10.0),
           "Diameter shows twice the radius, and changes nothing");
    table->grab();  // the diameter is marked across the circle
    card.numberField(0)->setText("30");
    EXPECT((radius() == 15.0), "a diameter of 30 cm is a radius of 15 cm");
    clickOn(card.circumferenceButton());
    EXPECT((card.roundSize() == session::RoundSize::Circumference && card.numberField(0)->text().toDouble() > 94.2 &&
            card.numberField(0)->text().toDouble() < 94.3),
           "Circumference shows the length once round, 2π times the radius");
    table->grab();  // the circle itself is marked
    card.numberField(0)->setText("100");
    EXPECT((std::abs(*radius() - 100.0 / (2.0 * pi)) < 1e-9), "a circumference of 100 cm is a radius of 15.92 cm");
    clickOn(card.radiusButton());
    card.numberField(0)->setText("15");
    clickOn(card.radiusButton());
    EXPECT((card.numberField(0)->text() == "15" && radius() == 15.0), "and Radius shows it as the radius again");
    card.numberField(1)->setText("180");
    EXPECT((asNumber(std::get<Circle>(w.doc().get(w.doc().operations(circle).front())).sweep) == 180.0),
           "the sweep makes it a half circle");
    press(*card.numberField(1), Qt::Key_Return);
    EXPECT((!card.isVisible()), "Enter keeps it");

    // A ring is dragged from its centre to its outer edge, and hangs down: in the upper part of the view, so that
    // there is room over it.
    choose(w, Tool::Ring);
    const QPointF centre(table->width() / 2.0, table->height() / 3.0);
    click(table, centre);
    settle(w);
    EXPECT((card.isHidden()), "a click with the Ring tool, with no drag, makes nothing");
    drag(table, centre, by(centre, table, 20, 0));
    settle(w);
    REQUIRE(card.isVisible());
    const PanelId ring = w.doc().panels().back();
    const std::optional<Bounds> box = bounds(w.window.session().editor().shapes()[ring]);
    const Vec2 at = w.doc().get(ring).at;
    const QRectF drawn(table->toScreen(Vec2{box->min.x, box->max.y} + at), table->toScreen(Vec2{box->max.x, box->min.y} + at));
    INFO("card " << card.x() << "," << card.y() << " " << card.width() << "x" << card.height() << ", ring from " << drawn.top() << " to "
                 << drawn.bottom());
    EXPECT((card.geometry().bottom() <= drawn.top() + 1), "the card of a ring, which hangs down, is over it");
    EXPECT((card.numbers() == 3 && !card.diameterButton()->isVisible()), "a ring has three numbers and no diameter");
    EXPECT((std::abs(box->max.x - box->min.x - 40.0) < 0.2), "it is as wide as twice the drag: the drag went to its outer edge");
    card.numberField(0)->setText("68");
    card.numberField(1)->setText("270");
    card.numberField(2)->setText("55");
    const auto& made = std::get<RingSector>(w.doc().get(w.doc().operations(ring).front()));
    EXPECT((asNumber(made.innerLength) == 68.0 && asNumber(made.sweep) == 270.0 && asNumber(made.depth) == 55.0),
           "they set its inner length, sweep and depth");
}

TEST_CASE(
    "a double-click inside a rectangle drawn before opens its card again: what is typed is one undo step, and Esc leaves it as it was",
    "[qt]") {
    Table w;
    TableView* table = w.table();
    const ShapeCard& card = *table->shapeCard();
    choose(w, Tool::Rectangle);
    drag(table, table->toScreen({300, 300}), table->toScreen({312, 307}));
    settle(w);
    REQUIRE(card.isVisible());
    const PanelId drawn = w.doc().panels().back();
    press(*card.numberField(0), Qt::Key_Return);
    settle(w);
    REQUIRE(card.isHidden());
    const auto doubleClick = [&](QPointF at) {
        click(table, at);
        send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
        send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        settle(w);
    };

    doubleClick(table->toScreen({306, 303.5}));
    REQUIRE(card.isVisible());
    EXPECT((card.what()->panel == drawn && card.numberField(0)->text() == "12" && card.numberField(1)->text() == "7"),
           "the card shows its width and height");
    card.numberField(0)->setText("25");
    EXPECT_NEAR(w.width(drawn), 25.0, "the shape follows what is typed");
    press(*card.numberField(0), Qt::Key_Escape);
    settle(w);
    EXPECT((card.isHidden() && w.width(drawn) == 12.0 && w.doc().contains(drawn)), "Esc leaves the rectangle as it was, and there");

    doubleClick(table->toScreen({306, 303.5}));
    REQUIRE(card.isVisible());
    card.numberField(1)->setText("9");
    press(*card.numberField(1), Qt::Key_Return);
    settle(w);
    const auto height = [&] { return asNumber(std::get<Rect>(w.doc().get(w.doc().operations(drawn).front())).height); };
    EXPECT((card.isHidden() && height() == 9.0), "Enter keeps the new height");
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((height() == 7.0 && w.doc().contains(drawn)), "one undo takes the height back, and leaves the rectangle");
}

TEST_CASE(
    "the Dart tool puts a dart where an edge is clicked, sewn shut, and its card sets how wide and deep it is and its kind of legs; its numbers are drawn on the table; a drag of its tip moves it",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    w.window.open(std::move(doc), "skirt");
    w.window.tick();
    TableView* table = w.window.table();
    DartCard& card = *table->dartCard();
    const auto darts = [&] {
        std::size_t n = 0;
        for (const OpId op : w.doc().operations(back)) {
            n += std::holds_alternative<Dart>(w.doc().get(op));
        }
        return n;
    };
    const auto dart = [&] { return OpRef<Dart>(w.doc().operations(back).back()); };
    const auto at = [&](const CornerRef& corner) { return w.window.session().editor().shapes()[back].position(corner); };
    const auto dartOnTop = [&](double x) {
        w.window.shelf()->action(Tool::Dart)->trigger();
        click(table, table->toScreen({x, 30.0}));
        settle(w);
    };
    const auto key = [&](Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(card.widthField(), &pressed);
    };
    // How much of the table is drawn in the colour of the numbers that are set on it.
    const auto written = [&] {
        const QImage picture = table->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                drawn += picture.pixelColor(x, y) == theme::formula ? 1 : 0;
            }
        }
        return drawn;
    };

    w.window.select(back);
    EXPECT((written() == 0), "a panel with no dart has no dart's numbers on it");
    // The top runs from the right corner to the left: x = 31 is 9 cm along it.
    dartOnTop(31.0);
    REQUIRE(card.what().has_value());
    EXPECT((darts() == 1 && card.isVisible() && w.window.shelf()->tool() == Tool::Select),
           "a click on the waist puts a dart there, and its card opens");
    EXPECT((w.doc().get(dart()).measured == AddPoint::Measured::FromStart && asNumber(w.doc().get(dart()).at.along) == 9.0),
           "9 cm from the corner it is nearer to");
    EXPECT((card.widthField()->text() == "2" && card.heightField()->text() == "10" && card.depthField()->text() == "0" &&
            card.legsButton(Dart::Legs::Straight)->isChecked() && !card.bowField()->isEnabled()),
           "2 cm wide and 10 cm high, its tip no further, with straight legs, which have no bow to set");
    EXPECT((!card.tailField()->isVisible() && !card.fromEdgeField()->isVisible() && card.depthField()->isVisible()),
           "a dart into an edge has its tip's own depth, and no tail and no distance from the edge to set");
    EXPECT((w.doc().seams().size() == 1), "its legs are sewn to each other");
    EXPECT((written() > 0), "how wide and how deep it is are written on the table");
    for (QWidget* part : card.findChildren<QLabel*>()) {
        if (part->isHidden()) {
            continue;
        }
        const QPointF inside = part->rect().center();
        send(part, QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton, {});
        send(part, QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton, {});
    }
    EXPECT((card.isVisible() && w.window.selection().panels() == std::vector<PanelId>{back}),
           "a click on the card's words leaves it open, and the panel chosen");

    // A skirt's back waist dart: 2.5 cm wide and 12 cm long.
    table->grab();
    const QPoint opened = card.pos();
    card.widthField()->setText("2.5 cm");
    card.heightField()->setText("12 cm");
    EXPECT_NEAR(at(dart().tip()).y, 18.0, "the dart changes as it is typed: its tip is 12 cm under the waist");
    EXPECT_NEAR(length(at(dart().end()) - at(dart().start())), 2.5, "and it is 2.5 cm wide");
    table->grab();
    EXPECT((card.pos() == opened), "the card stays where it opened while the dart changes under it");
    clickOn(card.legsButton(Dart::Legs::Convex));
    EXPECT((w.doc().get(dart()).legs == Dart::Legs::Convex && card.legsButton(Dart::Legs::Convex)->isChecked() &&
            card.bowField()->isEnabled()),
           "Convex makes its legs convex, and their bow can be set");
    card.bowField()->setText("0.5 cm");
    EXPECT((asNumber(w.doc().get(dart()).bow) == 0.5 && w.window.session().editor().shapes().ok()), "0.5 cm");
    clickOn(card.legsButton(Dart::Legs::Concave));
    EXPECT((w.doc().get(dart()).legs == Dart::Legs::Concave && w.window.session().editor().shapes().ok()), "and Concave concave");
    EXPECT((card.bowField()->text() == "0.31" && card.problem().isEmpty()),
           "whose bow is made 0.31 cm, the most they can bow without crossing, and shown");

    card.heightField()->setText("40 cm");
    EXPECT((card.problem().contains("less deep") && asNumber(w.doc().get(dart()).height) == 12.0),
           "40 cm high in a panel 30 cm tall is refused, and the card says to make it less deep");
    key(Qt::Key_Return);
    EXPECT((card.isVisible()), "Enter waits while that is said");
    card.heightField()->setText("12 cm");
    key(Qt::Key_Return);
    EXPECT((!card.isVisible() && darts() == 1), "Enter keeps the dart");
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((darts() == 0 && w.doc().seams().empty()), "one undo takes the dart, its numbers and its seam back");

    dartOnTop(20.0);
    REQUIRE(card.isVisible());
    key(Qt::Key_Escape);
    EXPECT((!card.isVisible() && darts() == 0 && w.doc().seams().empty() && !w.window.session().editor().canRedo()),
           "Esc takes a dart just added back, with nothing left to redo");

    dartOnTop(31.0);
    click(table, table->toScreen({90, 90}));
    EXPECT((!card.isVisible() && darts() == 1), "a click elsewhere on the table keeps the dart");
    w.window.select(back);
    settle(w);

    // Its tip dragged 3 cm left and 2 cm down: the dart goes along the waist and gets deeper.
    drag(table, table->toScreen(at(dart().tip())), table->toScreen(at(dart().tip()) + Vec2{-3.0, -2.0}));
    settle(w);
    EXPECT((darts() == 1 && w.doc().operations(back).size() == 2), "a drag of the tip adds no layer");
    EXPECT((asNumber(w.doc().get(dart()).height) == 10.0 && asNumber(w.doc().get(dart()).depth) == 2.0),
           "the dart is 2 cm deeper: its height stays, and its tip has 2 cm of its own");
    EXPECT_NEAR(*asNumber(w.doc().get(dart()).at.along), 12.0, "and 3 cm further along the waist");

    const QPointF tip = table->toScreen(at(dart().tip()));
    click(table, tip);
    send(table, QEvent::MouseButtonDblClick, tip, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, tip, Qt::LeftButton, Qt::NoButton, {});
    settle(w);
    EXPECT((card.isVisible() && card.heightField()->text() == "10" && card.depthField()->text() == "2"),
           "a double-click on its tip opens the card again, with its numbers");
    card.widthField()->setText("3 cm");
    key(Qt::Key_Escape);
    EXPECT((!card.isVisible() && asNumber(w.doc().get(dart()).width) == 2.0 && darts() == 1),
           "Esc takes what was typed back, and the dart stays");

    AttributeEditor& editor = *w.window.attributes();
    w.window.select(back);
    editor.openLayer(w.doc().operations(back).back());
    auto* legs = editor.findChild<QComboBox*>("dartLegs");
    REQUIRE(legs != nullptr);
    emit legs->activated(0);
    REQUIRE(editor.field(dart().id, FieldId{3}) != nullptr);
    EXPECT((!editor.field(dart().id, FieldId{3})->isEnabled() && editor.field(dart().id, FieldId{2})->isEnabled()),
           "the bow of a dart with straight legs is greyed in the Attribute Editor, its depth is not");
    emit editor.findChild<QComboBox*>("dartLegs")->activated(2);
    EXPECT((w.doc().get(dart()).legs == Dart::Legs::Convex), "the Attribute Editor makes its legs convex too");
    EXPECT((editor.field(dart().id, FieldId{3})->isEnabled()), "and then their bow can be set there");
}

TEST_CASE(
    "the Dart tool draws a dart inside a panel from where it is pressed to where it is let go, with the dart shown on the way; the panel need not be selected",
    "[qt]") {
    Window w;
    Document doc;
    doc.set(FabricId{}, Fabric{.front = {32, 42, 78}});  // on a dark cloth lines have their own colours
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    const auto written = [&] {
        const QImage picture = table->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                drawn += picture.pixelColor(x, y) == theme::formula ? 1 : 0;
            }
        }
        return drawn;
    };
    w.window.shelf()->action(Tool::Dart)->trigger();
    settle(w);
    const QPointF from = table->toScreen({10.0, 14.0});
    const QPointF to = table->toScreen({10.0, 26.0});
    const int plain = written();
    press(table, from);
    send(table, QEvent::MouseMove, (from + to) / 2.0, Qt::NoButton, Qt::LeftButton, {});
    send(table, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, {});
    EXPECT((w.doc().operations(back).size() == 1 && written() > plain),
           "while it is dragged nothing is put yet, and the dart is drawn as it would be");
    send(table, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, {});
    settle(w);
    REQUIRE((w.doc().operations(back).size() == 2 && std::holds_alternative<Dart>(w.doc().get(w.doc().operations(back).back()))));
    const OpRef<Dart> dart(w.doc().operations(back).back());
    EXPECT((asNumber(w.doc().get(dart).fromEdge) == 20.0 && asNumber(w.doc().get(dart).height) == 12.0 &&
            asNumber(w.doc().get(dart).depth) == 0.0 && asNumber(w.doc().get(dart).tail) == 0.0),
           "let go 12 cm higher, the dart has its tips at the two places: 20 cm in, 12 cm high, half each way");
    EXPECT((table->dartCard()->isVisible() && table->dartCard()->heightField()->text() == "12"),
           "and its card opens with its numbers, to correct them");

    press(table, table->toScreen({30.0, 20.0}));
    send(table, QEvent::MouseMove, table->toScreen({30.0, 30.0}), Qt::NoButton, Qt::LeftButton, {});
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table, &escape);
    send(table, QEvent::MouseButtonRelease, table->toScreen({30.0, 30.0}), Qt::LeftButton, Qt::NoButton, {});
    settle(w);
    EXPECT((w.doc().operations(back).size() == 2), "Esc while drawing drops the dart that was being drawn");

    w.window.shelf()->action(Tool::Dart)->trigger();
    drag(table, table->toScreen({25.0, 10.0}), table->toScreen({33.0, 22.0}));
    settle(w);
    REQUIRE((w.doc().operations(back).size() == 3 && table->dartCard()->isVisible()));
    const OpRef<Dart> leaning(w.doc().operations(back).back());
    EXPECT((asNumber(w.doc().get(leaning).lean) == 33.7 && w.window.session().editor().shapes().ok()),
           "drawn 8 cm across and 12 cm up, the dart leans 33.7 degrees from square to the hem");
    EXPECT((table->dartCard()->leanField()->isVisible() && table->dartCard()->leanField()->text() == "33.7"),
           "and its card has its lean, to correct it");
    table->dartCard()->leanField()->setText("20°");
    EXPECT((asNumber(w.doc().get(leaning).lean) == 20.0), "what is typed there is taken at once");

    QApplication::sendEvent(table, &escape);
    settle(w);
    w.window.shelf()->action(Tool::Dart)->trigger();
    const std::size_t layersBefore = w.doc().operations(back).size();
    drag(table, table->toScreen({8.0, 30.0}), table->toScreen({11.0, 42.0}), Qt::ControlModifier);
    settle(w);
    REQUIRE((w.doc().operations(back).size() == layersBefore + 1));
    EXPECT((asNumber(w.doc().get(OpRef<Dart>(w.doc().operations(back).back())).lean) == 0.0),
           "drawn with Ctrl, 14 degrees off, the dart is square to the hem");
}

TEST_CASE(
    "a click in another number of a dart's card selects the number for typing, without its unit, and so does a double-click; the card's Delete takes the dart out with its seam",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    const DartCard& card = *table->dartCard();
    const auto put = [&] {
        w.window.shelf()->action(Tool::Dart)->trigger();
        click(table, table->toScreen({10.0, 0.0}));
        settle(w);
    };
    put();
    REQUIRE((card.isVisible() && w.doc().operations(back).size() == 2 && w.doc().seams().size() == 1));
    clickOn(card.heightField());
    EXPECT((card.heightField()->hasFocus() && card.heightField()->selectedText() == "10"),
           "a click in the height, from the width, selects its number: what is typed next takes its place, and the unit stays");
    {
        QKeyEvent eight(QEvent::KeyPress, Qt::Key_8, Qt::NoModifier, "8");
        QApplication::sendEvent(card.heightField(), &eight);
        EXPECT((card.heightField()->text() == "8" && asNumber(w.doc().get(OpRef<Dart>(w.doc().operations(back).back())).height) == 8.0),
               "8 typed there makes it 8 cm high: the cm is still there");
        card.heightField()->setText("10 cm");
        clickOn(card.widthField());
    }
    clickOn(card.heightField());
    clickOn(card.heightField());
    EXPECT((card.heightField()->hasFocus() && card.heightField()->selectedText().isEmpty()), "a second click there puts the cursor");
    send(card.widthField(), QEvent::MouseButtonDblClick, card.widthField()->rect().center(), Qt::LeftButton, Qt::LeftButton, {});
    EXPECT((card.widthField()->selectedText() == "2"), "a double-click selects the number, not one word of it");

    clickOn(card.removeButton());
    settle(w);
    EXPECT((!card.isVisible() && w.doc().operations(back).size() == 1 && w.doc().seams().empty()),
           "Delete on the card of a dart just put takes it out, with its seam");

    put();
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(card.widthField(), &enter);
    settle(w);
    REQUIRE((!card.isVisible() && w.doc().operations(back).size() == 2));
    const OpRef<Dart> dart(w.doc().operations(back).back());
    const QPointF tip = table->toScreen(w.window.session().editor().shapes()[back].position(dart.tip()));
    click(table, tip);
    send(table, QEvent::MouseButtonDblClick, tip, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, tip, Qt::LeftButton, Qt::NoButton, {});
    settle(w);
    REQUIRE(card.isVisible());
    clickOn(card.removeButton());
    settle(w);
    EXPECT(
        (!card.isVisible() && w.doc().operations(back).size() == 1 && w.doc().seams().empty() && w.window.session().editor().shapes().ok()),
        "and of a dart that was kept, opened again by a double-click on its tip");
}

TEST_CASE(
    "a number on a card is pulled by a press and a move, with no text cursor; a click without a move is for typing; a pull stops where the card would have a problem",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    const DartCard& card = *table->dartCard();
    w.window.shelf()->action(Tool::Dart)->trigger();
    click(table, table->toScreen({10.0, 0.0}));
    settle(w);
    REQUIRE(card.isVisible());
    ValueField& depth = *card.depthField();
    const auto dart = [&] { return w.doc().get(OpRef<Dart>(w.doc().operations(back).back())); };
    clickOn(card.widthField());
    REQUIRE(!depth.hasFocus());

    const double before = *asNumber(dart().depth);
    dragField(depth, 30.0);
    settle(w);
    EXPECT((*asNumber(dart().depth) > before), "a press and a move sideways pulls the number");
    EXPECT((!depth.hasFocus() && depth.selectedText().isEmpty()), "and does not start typing in it: no text cursor, nothing selected");

    clickOn(&depth);
    EXPECT((depth.hasFocus() && !depth.selectedText().isEmpty()), "a click without a move is for typing: it selects the number");
    clickOn(card.widthField());

    // 40 cm wide, the dart cannot be 200 cm deep: the pull stops where the panel still takes it.
    dragField(depth, 3000.0);
    settle(w);
    const double stopped = *asNumber(dart().depth);
    EXPECT((stopped < 50.0 && card.problem().isEmpty() && depth.text() == fieldText(stopped, Unit::Length)),
           "pulled far beyond what the panel takes, the number stops at the last value taken, with no problem left");
    const std::array<double, 2> pastAndBack{3000.0, -20.0};
    pullField(depth, pastAndBack);
    settle(w);
    EXPECT((*asNumber(dart().depth) < stopped), "pulled past it and back a little, it comes down at once");
}

TEST_CASE(
    "a card on the table never covers what it sets: a dart into each edge of a panel, one inside near each, a point on each, a crease on a line near each, and each corner, in wide and narrower windows",
    "[qt][slow]") {
    for (const QSize window : {QSize(2400, 1300), QSize(1900, 1000), QSize(1700, 900)}) {
        for (const int edge : {0, 1, 2, 3}) {
            for (const int kind : {0, 1, 2, 3, 4}) {
                Window w;
                w.window.resize(window);
                Document doc;
                const PanelId back = doc.add(Panel{.name = "back"});
                const OpRef<Rect> rect = doc.add(back, Rect{.width = 60_cm, .height = 60_cm});
                // The middle of each edge, and 12 cm in from it; and a line through that place along the edge, from side to side.
                const std::array<Vec2, 4> on{Vec2{30.0, 0.0}, Vec2{60.0, 30.0}, Vec2{30.0, 60.0}, Vec2{0.0, 30.0}};
                const std::array<Vec2, 4> within{Vec2{30.0, 12.0}, Vec2{48.0, 30.0}, Vec2{30.0, 48.0}, Vec2{12.0, 30.0}};
                const std::array<std::pair<Vec2, Vec2>, 4> along{
                    std::pair{Vec2{0.0, 12.0}, Vec2{60.0, 12.0}}, std::pair{Vec2{48.0, 0.0}, Vec2{48.0, 60.0}},
                    std::pair{Vec2{0.0, 48.0}, Vec2{60.0, 48.0}}, std::pair{Vec2{12.0, 0.0}, Vec2{12.0, 60.0}}};
                if (kind == 3) {
                    doc.add(back, LineBetween{.from = rect.bottomLeft(),
                                              .fromOffset = {Expr(along[edge].first.x), Expr(along[edge].first.y)},
                                              .to = rect.bottomLeft(),
                                              .toOffset = {Expr(along[edge].second.x), Expr(along[edge].second.y)}});
                }
                w.window.open(std::move(doc), "shirt");
                w.window.tick();
                TableView* table = w.window.table();
                const std::array<Vec2, 4> shapeCorners{Vec2{0.0, 0.0}, Vec2{60.0, 0.0}, Vec2{60.0, 60.0}, Vec2{0.0, 60.0}};
                if (kind == 4) {
                    // A corner of the shape is placed on its card: it opens on a double-click.
                    const QPointF at = table->toScreen(shapeCorners[edge]);
                    w.window.select(back);
                    click(table, at);
                    send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
                    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
                    settle(w);
                    const QWidget* card = table->cornerCard();
                    INFO("corner " << edge << ", the window " << window.width() << " wide");
                    REQUIRE(card->isVisible());
                    EXPECT((!QRectF(card->geometry()).intersects(QRectF(at - QPointF(9, 9), at + QPointF(9, 9)))),
                           "the card covers no part of what it sets");
                    EXPECT((table->rect().contains(card->geometry())), "and is all in the view");
                    continue;
                }
                w.window.shelf()->action(kind == 2 ? Tool::Point : kind == 3 ? Tool::Crease : Tool::Dart)->trigger();
                click(table, table->toScreen(kind == 1 || kind == 3 ? within[edge] : on[edge]));
                settle(w);
                REQUIRE(w.doc().operations(back).size() == (kind == 3 ? 3U : 2U));
                const OpId made = w.doc().operations(back).back();
                const Pattern& shape = w.window.session().editor().shapes()[back];
                QPolygonF corners;
                const QWidget* card = table->dartCard();
                if (kind == 3) {
                    card = table->creaseCard();
                    // The line is as thick as it is drawn, so that its box is not empty.
                    for (const Vec2 end : {along[edge].first, along[edge].second}) {
                        corners << table->toScreen(end) - QPointF(4, 4) << table->toScreen(end) + QPointF(4, 4);
                    }
                } else if (kind == 2) {
                    // A point has no card until it is double-clicked.
                    const QPointF at = table->toScreen(shape.position(OpRef<AddPoint>(made).corner()));
                    w.window.shelf()->action(Tool::Select)->trigger();
                    click(table, at);
                    send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
                    send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
                    settle(w);
                    card = table->pointCard();
                    corners << at - QPointF(9, 9) << at + QPointF(9, 9);
                } else {
                    const OpRef<Dart> dart(made);
                    for (const CornerRef& corner : {dart.start(), dart.tip(), dart.end()}) {
                        corners << table->toScreen(shape.position(corner));
                    }
                    if (kind == 1) {
                        corners << table->toScreen(shape.position(dart.tail()));
                    }
                }
                INFO((kind == 0   ? "a dart into"
                      : kind == 1 ? "a dart inside near"
                      : kind == 2 ? "a point on"
                                  : "a crease on a line near")
                     << " edge " << edge << ", the window " << window.width() << " wide");
                REQUIRE(card->isVisible());
                EXPECT((!QRectF(card->geometry()).intersects(corners.boundingRect())), "the card covers no part of what it sets");
                INFO("view " << table->width() << "x" << table->height() << " card " << card->x() << "," << card->y() << " "
                             << card->width() << "x" << card->height());
                EXPECT((table->rect().contains(card->geometry())), "and is all in the view");
            }
        }
    }
}

namespace {

// A skirt's front, 33 by 45 cm with four pleats 2 cm deep along its top, and a lining 20 cm square right of it with a
// line across its middle, in a window.
struct PleatedFront {
    Window w;
    PanelId front;
    OpRef<Pleats> pleats;
    PanelId lining;
    OpRef<LineBetween> across;
    TableView* table = nullptr;
    PleatedFront() {
        Document doc;
        front = doc.add(Panel{.name = "front"});
        const OpRef<Rect> rect = doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
        pleats = doc.add(front, Pleats{.edge = rect.top(), .count = 4, .depth = 2_cm});
        lining = doc.add(Panel{.name = "lining", .at = {60, 0}});
        const OpRef<Rect> square = doc.add(lining, Rect{.width = 20_cm, .height = 20_cm});
        across = doc.add(
            lining,
            LineBetween{.from = square.bottomLeft(), .fromOffset = {0_cm, 10_cm}, .to = square.bottomLeft(), .toOffset = {20_cm, 10_cm}});
        w.window.open(std::move(doc), "skirt");
        w.window.tick();
        table = w.window.table();
    }
    // The second pleat as the panel has it now.
    Pleat second() const {
        for (const Pleat& pleat : w.window.session().editor().shapes()[front].pleats) {
            if (pleat.folds[0] == pleats.fold(2)) {
                return pleat;
            }
        }
        throw std::runtime_error("the second pleat is there");
    }
    // The middle of the second pleat's visible fold, on the screen.
    QPointF onFold() const {
        const PleatLines lines = linesOf(second());
        return table->toScreen((lines.fold[0] + lines.fold[2]) * 0.5);
    }
    std::size_t creases(PanelId panel) const {
        std::size_t n = 0;
        for (const OpId op : w.doc().operations(panel)) {
            n += static_cast<std::size_t>(std::holds_alternative<Crease>(w.doc().get(op)));
        }
        return n;
    }
    QColor colourAt(QPointF at) const {
        QApplication::processEvents();
        const QImage picture = table->grab().toImage();
        return {picture.pixel((at * picture.devicePixelRatio()).toPoint())};
    }
    void doubleClick(QPointF at) {
        click(table, at);
        send(table, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton, {});
        send(table, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        settle(w);
    }
    void key(QWidget* field,
             Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(field, &pressed);
        settle(w);
    }
};

}  // namespace

TEST_CASE(
    "with the Crease tool a pleat's fold under the pointer is lit, and a click on it opens the card of its crease: what is typed there presses that fold alone, in one undo step; Esc leaves it to its Pleats layer",
    "[qt]") {
    PleatedFront skirt;
    const CreaseCard& card = *skirt.table->creaseCard();
    const QColor plain = skirt.colourAt(skirt.onFold());
    skirt.w.window.shelf()->action(Tool::Crease)->trigger();
    settle(skirt.w);
    moveOver(skirt.table, skirt.onFold());
    const QColor lit = skirt.colourAt(skirt.onFold());
    EXPECT((lit == theme::offered && plain != theme::offered), "the fold under the pointer is lit, as a line is");

    click(skirt.table, skirt.onFold());
    settle(skirt.w);
    REQUIRE(card.what().has_value());
    EXPECT((card.isVisible() && skirt.creases(skirt.front) == 1 && card.angleField()->text() == "180"),
           "a click gives the fold a crease of its own, and its card opens with the numbers it had");
    card.angleField()->setText("90°");
    EXPECT((std::abs(skirt.second().pressed[0].angle) == 90.0 && skirt.second().creased[0] && !skirt.second().creased[1]),
           "90 degrees typed presses that fold alone at a right angle, at once");
    skirt.key(card.angleField(), Qt::Key_Return);
    EXPECT((!card.isVisible() && skirt.creases(skirt.front) == 1), "Enter keeps it");
    skirt.w.window.shelf()->undo()->trigger();
    settle(skirt.w);
    EXPECT((skirt.creases(skirt.front) == 0), "one undo takes the crease and its numbers back");

    skirt.w.window.shelf()->action(Tool::Crease)->trigger();
    click(skirt.table, skirt.onFold());
    settle(skirt.w);
    REQUIRE(card.isVisible());
    skirt.key(card.angleField(), Qt::Key_Escape);
    EXPECT((!card.isVisible() && skirt.creases(skirt.front) == 0 && !skirt.w.window.session().editor().canRedo()),
           "Esc leaves the fold to its Pleats layer, with nothing to redo");
}

TEST_CASE(
    "in the edge mode a line and a pleat's fold are lit under the pointer and selected by a click or a box, as an edge is; a double-click on the fold opens the card of its crease, whose Delete leaves the fold to its Pleats layer",
    "[qt]") {
    PleatedFront skirt;
    const CreaseCard& card = *skirt.table->creaseCard();
    const MainWindow& window = skirt.w.window;
    const PanelLine fold{skirt.front, skirt.pleats.fold(2)};
    const PanelLine line{skirt.lining, skirt.across.line()};
    const QPointF onLine = skirt.table->toScreen({70.0, 10.0});
    const QPointF inside = skirt.table->toScreen({70.0, 4.0});
    window.shelf()->action(session::SelectionMode::Edge)->trigger();
    settle(skirt.w);

    const QColor plain = skirt.colourAt(skirt.onFold());
    moveOver(skirt.table, skirt.onFold());
    EXPECT((skirt.table->pointedLine() == fold && !skirt.table->pointedEdge()), "the fold a click would take is lit");
    EXPECT((skirt.colourAt(skirt.onFold()) != plain), "and drawn so");
    moveOver(skirt.table, inside);
    EXPECT((!skirt.table->pointedLine() && !skirt.table->pointedEdge()), "none inside a panel, away from its lines");

    click(skirt.table, skirt.onFold());
    settle(skirt.w);
    EXPECT((window.selection().lines == std::vector<PanelLine>{fold} && window.selection().edges.empty() && !window.selection().panel),
           "a click selects the fold, not its panel");
    const QColor chosen = skirt.colourAt(skirt.onFold());
    EXPECT((chosen.red() > 200 && chosen.blue() < 120), "drawn in the selection colour");
    click(skirt.table, onLine, Qt::ShiftModifier);
    EXPECT((window.selection().lines == std::vector<PanelLine>{fold, line}), "Shift-click adds a line a layer drew, on another panel");
    click(skirt.table, inside);
    EXPECT(window.selection().lines.empty(), "a click away from every edge and line lets them go");
    drag(skirt.table, skirt.table->toScreen({66.0, 8.0}), skirt.table->toScreen({72.0, 12.0}));
    EXPECT((window.selection().lines == std::vector<PanelLine>{line} && window.selection().edges.empty()),
           "a box takes the line it crosses");
    const std::string pattern = toText(skirt.w.doc());
    pressKey(skirt.table, Qt::Key_Delete);
    EXPECT((window.helpLine().contains("Delete does not remove a line") && toText(skirt.w.doc()) == pattern),
           "Delete says that it does nothing to a line");

    skirt.doubleClick(skirt.onFold());
    REQUIRE(card.what().has_value());
    EXPECT((card.isVisible() && card.what()->ofPleat && skirt.creases(skirt.front) == 1),
           "a double-click on the fold opens the card of a crease of its own");
    EXPECT((window.shelf()->action(session::SelectionMode::Edge)->isChecked()), "and the edge mode stays");
    clickOn(card.removeButton());
    settle(skirt.w);
    EXPECT((!card.isVisible() && skirt.creases(skirt.front) == 0 && !skirt.second().creased[0]),
           "Delete on the card leaves the fold to its Pleats layer");

    skirt.doubleClick(onLine);
    EXPECT(
        (!card.isVisible() && skirt.creases(skirt.lining) == 0 && window.helpLine().contains("line length")),
        "a double-click on a line with no crease does what the Length tool does: this one, whose ends are not corners, says why its length cannot be set");
}

TEST_CASE("the card of a dart inside a mirrored panel covers neither the dart nor its image",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 20_cm, .height = 50_cm});
    doc.add(back, Mirror{.across = rect.left()});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    const DartCard& card = *table->dartCard();
    w.window.shelf()->action(Tool::Dart)->trigger();
    click(table, table->toScreen({6.0, 20.0}));
    settle(w);
    REQUIRE(card.isVisible());
    const OpRef<Dart> dart(w.doc().operations(back).back());
    EXPECT((w.doc().operations(back).size() == 3 && asNumber(w.doc().get(dart).height) == 18.0),
           "a click inside a panel that is not selected puts a dart of the usual size there");
    const auto at = [&](const CornerRef& corner) { return w.window.session().editor().shapes()[back].position(corner); };
    const auto boxOf = [&](double side) {
        QPolygonF corners;
        for (const CornerRef& corner : {dart.start(), dart.tip(), dart.end(), dart.tail()}) {
            corners << table->toScreen({side * at(corner).x, at(corner).y});
        }
        return corners.boundingRect();
    };
    EXPECT((boxOf(1).intersects(table->rect()) && boxOf(-1).intersects(table->rect())),
           "the dart and its image, across the fold at the left, are both in sight");
    EXPECT((!QRectF(card.geometry()).intersects(boxOf(1))), "the card covers no part of the dart");
    EXPECT((!QRectF(card.geometry()).intersects(boxOf(-1))), "nor of its image");
}

TEST_CASE(
    "the Dart tool puts a diamond where the inside of the selected panel is clicked, sewn shut; its card sets its tail and how far in it is too; its numbers are drawn on the table; a drag of its tail makes the tail longer",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    const PanelId facing = doc.add(Panel{.name = "facing", .at = {0, -10}});
    const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
    doc.add(Seam::between({back, rect.bottom()}, {facing, strip.top()}));
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    DartCard& card = *table->dartCard();
    const auto dart = [&] { return OpRef<Dart>(w.doc().operations(back).back()); };
    const auto at = [&](const CornerRef& corner) { return w.window.session().editor().shapes()[back].position(corner); };
    const auto key = [&](Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(card.widthField(), &pressed);
    };
    const auto written = [&] {
        const QImage picture = table->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                drawn += picture.pixelColor(x, y) == theme::formula ? 1 : 0;
            }
        }
        return drawn;
    };

    w.window.select(back);
    settle(w);
    const int plain = written();
    w.window.shelf()->action(Tool::Dart)->trigger();
    click(table, table->toScreen({10.0, 20.0}));
    settle(w);
    REQUIRE((w.doc().operations(back).size() == 2 && std::holds_alternative<Dart>(w.doc().get(w.doc().operations(back).back()))));
    EXPECT((asNumber(w.doc().get(dart()).fromEdge) == 20.0 && asNumber(w.doc().get(dart()).at.along) == 10.0),
           "a click inside the panel, 20 cm over its hem, puts a dart there: 20 cm in from the hem, 10 cm along it");
    EXPECT((w.doc().seams().size() == 2 && w.window.session().editor().shapes().ok()),
           "its legs are sewn, and the hem's seam is still one");
    REQUIRE(card.isVisible());
    EXPECT((card.tailField()->isVisible() && card.tailField()->text() == "-1" && card.fromEdgeField()->text() == "20"),
           "its card has its tail's own and how far in from the edge it is");
    EXPECT((card.widthField()->text() == "2" && card.heightField()->text() == "18" && card.depthField()->text() == "1"),
           "with its width, its height and its tip's own: the tip 10 cm from the widest place, the tail 8 cm");
    for (const QLineEdit* field : {static_cast<QLineEdit*>(card.widthField()), static_cast<QLineEdit*>(card.heightField()),
                                   static_cast<QLineEdit*>(card.tailField())}) {
        const QLabel* word = field->parentWidget()->findChild<QLabel*>();
        REQUIRE(word != nullptr);
        EXPECT((word->geometry().right() <= field->geometry().left()),
               "each of the card's words comes before its number: wide 2 cm, high 18 cm");
    }
    {
        const QRectF dartBox = QRectF(table->toScreen(at(dart().start())), table->toScreen(at(dart().end())))
                                   .normalized()
                                   .united(QRectF(table->toScreen(at(dart().tip())), table->toScreen(at(dart().tail()))).normalized());
        EXPECT((!QRectF(card.geometry()).intersects(dartBox)), "the card covers no part of the dart");
    }
    card.tailField()->setText("3 cm");
    card.fromEdgeField()->setText("22 cm");
    EXPECT((asNumber(w.doc().get(dart()).tail) == 3.0 && asNumber(w.doc().get(dart()).fromEdge) == 22.0),
           "what is typed is taken at once: the tail 12 cm from the widest place");
    card.tailField()->setText("21 cm");
    EXPECT((card.problem().contains("would reach the edge") && asNumber(w.doc().get(dart()).tail) == 3.0),
           "a tail 30 cm from the widest place, 22 cm in, is refused, and the card says how long it may be");
    card.tailField()->setText("3 cm");
    key(Qt::Key_Return);
    EXPECT((!card.isVisible() && w.doc().operations(back).size() == 2), "Enter keeps the dart");
    w.window.select(back);
    settle(w);
    EXPECT((written() > plain + 60), "on the selected panel its width, its height and how far in it is are written by it");
    {
        // Between the tail and the widest place there is no number: what is drawn there in teal is the height's line.
        const QPointF tail = table->toScreen(at(dart().tail()));
        const QPointF widest = table->toScreen((at(dart().start()) + at(dart().end())) * 0.5);
        const QImage picture = table->grab().toImage();
        const double ratio = picture.devicePixelRatio();
        int line = 0;
        for (double t = 0.1; t < 0.4; t += 0.02) {
            const QPointF on = tail + (widest - tail) * t;
            for (int dx = -2; dx <= 2; ++dx) {
                const QColor colour = picture.pixelColor(((on + QPointF(dx, 0.0)) * ratio).toPoint());
                line += std::abs(colour.red() - theme::formula.red()) + std::abs(colour.green() - theme::formula.green()) +
                                    std::abs(colour.blue() - theme::formula.blue()) <
                                90
                            ? 1
                            : 0;
            }
        }
        INFO("teal beside the height's line: " << line);
        EXPECT((line >= 10), "its height is drawn as a measured line from the tail to the tip");
    }

    drag(table, table->toScreen(at(dart().tail())), table->toScreen(at(dart().tail()) + Vec2{0.0, -3.0}));
    settle(w);
    EXPECT_NEAR(*asNumber(w.doc().get(dart()).tail), 6.0,
                "its tail dragged 3 cm towards the hem is 3 cm longer: its own, the height stays");
    EXPECT((asNumber(w.doc().get(dart()).height) == 18.0), "(18 cm)");
    EXPECT((w.doc().operations(back).size() == 2), "with no layer added");

    const QPointF tip = table->toScreen(at(dart().tip()));
    click(table, tip);
    send(table, QEvent::MouseButtonDblClick, tip, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseButtonRelease, tip, Qt::LeftButton, Qt::NoButton, {});
    settle(w);
    EXPECT((card.isVisible() && card.tailField()->text() == "6"), "a double-click on its tip opens the card again, with its numbers");
    key(Qt::Key_Escape);
    w.window.shelf()->undo()->trigger();
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((w.doc().operations(back).size() == 1 && w.doc().seams().size() == 1),
           "undo takes the drag and then the dart back, with its seam");

    // A dart into the edge has no tail: its card leaves those fields out.
    w.window.shelf()->action(Tool::Dart)->trigger();
    click(table, table->toScreen({20.0, 50.0}));
    settle(w);
    EXPECT((card.isVisible() && !card.tailField()->isVisible() && !card.fromEdgeField()->isVisible()),
           "the card of a dart into an edge has neither field");
    key(Qt::Key_Escape);
}

TEST_CASE("a choice from a list in a layer leaves the layers and the dock scrolled where they were, and the list with the focus",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    doc.add(back, Dart{.at = {body.top(), Expr(20.0)}});
    doc.add(back, Dart{.at = {body.bottom(), Expr(20.0)}});
    doc.add(back, Dart{.at = {body.left(), Expr(15.0)}});
    const OpRef<Dart> newest = doc.add(back, Dart{.at = {body.right(), Expr(15.0)}});
    w.window.open(std::move(doc), "darts");
    w.window.select(back);
    w.window.resize(1000, 420);  // so low that the dock scrolls too
    settle(w);
    AttributeEditor& editor = *w.window.attributes();
    QScrollBar* bar = editor.findChild<QScrollArea*>("layerScroll")->verticalScrollBar();
    QScrollBar* dock = editor.verticalScrollBar();
    REQUIRE(dock->maximum() > 0);
    dock->setValue(0);
    const int dockScrolled = dock->value();
    const QString row = QString("layer%1").arg(OpId(newest).value);
    const auto list = [&] { return editor.findChild<QWidget*>(row)->findChild<QComboBox*>("dartLegs"); };
    REQUIRE((list() != nullptr && bar->maximum() > 40));
    // The newest dart is the layer on top: the layers are scrolled to their start.
    bar->setValue(0);
    const int scrolled = bar->value();
    list()->setFocus(Qt::MouseFocusReason);
    REQUIRE(list()->hasFocus());
    REQUIRE((bar->value() == scrolled && dock->value() == dockScrolled));
    emit list()->activated(2);
    settle(w);
    EXPECT((w.doc().get(newest).legs == Dart::Legs::Convex), "the dart's legs are convex");
    EXPECT((bar->value() == scrolled && dock->value() == dockScrolled), "the layers are scrolled where they were, and the dock");
    EXPECT((list()->hasFocus()), "and the list of the same layer has the focus");
}

// #204
TEST_CASE(
    "a double-click on a corner opens a card with where it is on the table; x typed moves it across only; Enter keeps it as one undo step; Escape takes it back; a corner a formula places says why",
    "[qt]") {
    Window w;
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front", .at = {10, 5}});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId driven = doc.add(Panel{.name = "driven", .at = {60, 5}});
    const OpRef<Rect> drivenRect = doc.add(driven, Rect{.width = width, .height = 10_cm});
    doc.add(driven, AdjustPoint{.corner = drivenRect.topRight(), .dx = width / 10, .dy = 0_cm});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    const CornerCard& card = *table->cornerCard();
    const auto onTable = [&] { return w.window.session().editor().shapes()[front].position(rect.topRight()) + Vec2{10, 5}; };
    const auto doubleClick = [&](Vec2 at) {
        const QPointF on = table->toScreen(at);
        click(table, on);
        send(table, QEvent::MouseButtonDblClick, on, Qt::LeftButton, Qt::LeftButton, {});
        send(table, QEvent::MouseButtonRelease, on, Qt::LeftButton, Qt::NoButton, {});
        settle(w);
    };
    const auto key = [&](QWidget* field, Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(field, &pressed);
        settle(w);
    };

    w.window.select(front);
    doubleClick({30.0, 15.0});
    REQUIRE(card.what().has_value());
    EXPECT((card.isVisible() && card.xField()->text() == "30" && card.yField()->text() == "15" && card.xField()->hasFocus()),
           "a double-click on the corner opens its card with where it is on the table, x ready to type");
    const std::size_t layers = w.doc().operations(front).size();
    card.xField()->setText("32.5");
    settle(w);
    EXPECT((std::abs(onTable().x - 32.5) < 1e-9 && std::abs(onTable().y - 15.0) < 1e-9),
           "x typed moves the corner across only, as it is typed");
    card.xField()->setText("34");
    settle(w);
    EXPECT((std::abs(onTable().x - 34.0) < 1e-9 && w.doc().operations(front).size() == layers + 1),
           "typed again, it is where the new number says, by one layer");
    card.yField()->setText("abc");
    settle(w);
    EXPECT((!card.problem().isEmpty() && std::abs(onTable().x - 34.0) < 1e-9), "a word that is no length is said, and the corner stays");
    key(card.yField(), Qt::Key_Return);
    EXPECT((card.isVisible()), "and Enter waits until it is put right");
    card.yField()->setText("width");
    settle(w);
    EXPECT((card.problem().isEmpty() && std::abs(onTable().y - 20.0) < 1e-9),
           "a formula of the parameters puts it where the formula comes to now");
    key(card.yField(), Qt::Key_Return);
    EXPECT((!card.isVisible()), "Enter keeps it");
    w.window.shelf()->undo()->trigger();
    settle(w);
    EXPECT((std::abs(onTable().x - 30.0) < 1e-9 && std::abs(onTable().y - 15.0) < 1e-9 && w.doc().operations(front).size() == layers),
           "one undo puts it back");

    doubleClick({30.0, 15.0});
    REQUIRE(card.isVisible());
    card.xField()->setText("40");
    settle(w);
    key(card.xField(), Qt::Key_Escape);
    EXPECT((!card.isVisible() && std::abs(onTable().x - 30.0) < 1e-9 && w.doc().operations(front).size() == layers),
           "Escape takes it back");

    w.window.select(driven);
    doubleClick({82.0, 15.0});
    EXPECT((!card.isVisible() && w.window.helpLine().contains("width")),
           "a corner a formula places opens no card, and the help line names the formula");
}

// #134
TEST_CASE(
    "the Point tool adds one Point layer with no card; a double-click on the point opens its card, which sets its place in cm from either corner or as a share; a drag changes its offset",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 21_cm, .height = 44.8_cm});
    w.window.open(std::move(doc), "shirt");
    w.window.tick();
    TableView* table = w.window.table();
    PointCard& card = *table->pointCard();
    const auto layers = [&] { return w.doc().operations(front).size(); };
    const auto point = [&] { return OpRef<AddPoint>(w.doc().operations(front).back()); };
    const auto where = [&] { return w.window.session().editor().shapes()[front].position(point().corner()); };
    const auto pointOnTop = [&](double x) {
        w.window.shelf()->action(Tool::Point)->trigger();
        click(table, table->toScreen({x, 44.8}));
        settle(w);
    };
    // The corners' own colour, in a small square about a place on the table.
    const auto cornerDrawnAt = [&](Vec2 at) {
        const QImage picture = table->grab().toImage();
        const QPoint on = (table->toScreen(at) * picture.devicePixelRatio()).toPoint();
        for (int y = on.y() - 8; y <= on.y() + 8; ++y) {
            for (int x = on.x() - 8; x <= on.x() + 8; ++x) {
                if (picture.valid(x, y) && picture.pixelColor(x, y) == theme::text) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto doubleClick = [&](Vec2 at) {
        const QPointF on = table->toScreen(at);
        click(table, on);
        send(table, QEvent::MouseButtonDblClick, on, Qt::LeftButton, Qt::LeftButton, {});
        send(table, QEvent::MouseButtonRelease, on, Qt::LeftButton, Qt::NoButton, {});
        settle(w);
    };
    const auto key = [&](Qt::Key which) {
        QKeyEvent pressed(QEvent::KeyPress, which, Qt::NoModifier);
        QApplication::sendEvent(card.placeField(), &pressed);
    };
    using Measured = AddPoint::Measured;

    w.window.select(front);
    EXPECT(cornerDrawnAt({21.0, 0.0}), "the selected panel's corners are drawn");
    w.window.shelf()->action(Tool::Point)->trigger();
    EXPECT(cornerDrawnAt({21.0, 0.0}), "with the Point tool they stay drawn");
    // The top runs from the right corner to the left one, the centre front: 6 cm from the left is nearer its end.
    pointOnTop(6.0);
    EXPECT((layers() == 2 && !card.isVisible() && w.window.shelf()->tool() == Tool::Select),
           "a click on the top adds a point, and no card opens");
    EXPECT((w.doc().get(point()).measured == Measured::FromEnd && asNumber(w.doc().get(point()).at.along) == 6.0),
           "measured in cm from the corner it is nearer to: 6 cm");

    doubleClick({6.0, 44.8});
    REQUIRE(card.what().has_value());
    EXPECT((card.isVisible() && card.measureButton(Measured::FromEnd)->isChecked() && card.placeField()->text() == "6"),
           "a double-click on the point opens its card, with its place");
    {
        // Read from left to right: what the number is, the number, its unit.
        const QWidget* frame = card.moveXField()->parentWidget();
        const QLabel* word = frame->findChild<QLabel*>();
        REQUIRE(word != nullptr);
        EXPECT((word->text() == "x" && word->geometry().right() <= card.moveXField()->geometry().left()),
               "the word comes before its number: x 0 cm");
    }
    EXPECT(
        (card.measureButton(Measured::FromEnd)->text() == "cm →" && card.measureButton(Measured::FromStart)->text() == "← cm"),
        "each arrow says which way its distance runs on the screen, on the side it points to: from the left corner to the right, and from the right one to the left");
    // The table marks the point and draws its distance, in the colour of formulas, inside the panel.
    const auto marked = [&] {
        const QImage picture = table->grab().toImage();
        int drawn = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                drawn += picture.pixelColor(x, y) == theme::formula ? 1 : 0;
            }
        }
        return drawn;
    };
    EXPECT((marked() > 0), "the point is ringed and its distance from the corner drawn on the table");
    {
        // The arrow runs inside the panel under the top, from the left corner to the point; its number is under it.
        const QPointF left = table->toScreen({0.0, 44.8});
        const QPointF place = table->toScreen({6.0, 44.8});
        const QPointF middle = (left + place) / 2.0;
        const QImage picture = table->grab().toImage();
        const double ratio = picture.devicePixelRatio();
        const double half = std::min(60.0, (place.x() - left.x()) / 2.0 - 4.0);
        double first = 1e9;
        double last = -1e9;
        for (double y = middle.y() + 19.0; y < middle.y() + 50.0; y += 1.0) {
            for (double x = middle.x() - half; x < middle.x() + half; x += 1.0) {
                const QColor colour = picture.pixelColor((QPointF(x, y) * ratio).toPoint());
                if (std::abs(colour.red() - theme::formula.red()) + std::abs(colour.green() - theme::formula.green()) +
                        std::abs(colour.blue() - theme::formula.blue()) <
                    90) {
                    first = std::min(first, x);
                    last = std::max(last, x);
                }
            }
        }
        INFO("the number's teal runs " << (last - first) << " px; 6 alone is " << table->fontMetrics().horizontalAdvance("6"));
        EXPECT((last - first > table->fontMetrics().horizontalAdvance("6 c")), "the number on the table has its unit with it: 6 cm");
    }
    for (QWidget* part : card.findChildren<QLabel*>()) {
        if (part->isHidden()) {
            continue;
        }
        const QPointF inside = part->rect().center();
        send(part, QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton, {});
        send(part, QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton, {});
    }
    EXPECT((card.isVisible() && w.window.selection().panels() == std::vector<PanelId>{front}),
           "a click on the card's words leaves it open, and the panel chosen");
    // The field's padding is 8 px before the text and 2 after it. Which corner it is from is on the button that is lit.
    INFO("the field is " << card.placeField()->width() << " px wide, the text "
                         << card.placeField()->fontMetrics().horizontalAdvance("128.5 cm") << ", the card " << card.width());
    EXPECT((card.placeField()->fontMetrics().horizontalAdvance("128.5 cm") + 12 <= card.placeField()->width()),
           "the place's field shows a number as long as 128.5 cm whole");

    table->grab();
    const QPoint opened = card.pos();
    card.placeField()->setText("8.3");
    EXPECT_NEAR(where().x, 8.3, "the point moves as its place is typed: 8.3 cm from the centre front");
    const auto otherMeasure = [&] { return card.placeField()->note(); };
    EXPECT((otherMeasure() == QString::fromStdString("(" + formatValue(8.3 / 21.0, Unit::Fraction) + ")")),
           "after the cm, in brackets, the share of the edge they come to");
    {
        // Written in the field after "8.3 cm", where nothing can be typed: grey past the number and its unit.
        ValueField& field = *card.placeField();
        const QImage picture = field.grab().toImage();
        const double ratio = picture.devicePixelRatio();
        const int from = static_cast<int>((field.fontMetrics().horizontalAdvance("8.3 cm ") + 12) * ratio);
        int drawn = 0;
        for (int y = 4; y < picture.height() - 4; ++y) {
            for (int x = from; x < picture.width() - 4; ++x) {
                const QColor colour = picture.pixelColor(x, y);
                drawn += std::abs(colour.red() - theme::quiet.red()) + std::abs(colour.green() - theme::quiet.green()) +
                                     std::abs(colour.blue() - theme::quiet.blue()) <
                                 60
                             ? 1
                             : 0;
            }
        }
        EXPECT((drawn > 0 && card.findChild<QLabel*>("pointOtherMeasure") == nullptr),
               "the share is written in the place's field after its unit, not a line under it: 8.3 cm (39.5 %)");
        field.selectAll();
        EXPECT((field.selectedText() == "8.3"), "and cannot be typed over: the text is the number alone");
    }
    card.moveYField()->setText("-3 cm");
    card.moveXField()->setText("4 cm");
    table->grab();
    EXPECT((card.pos() == opened), "the card stays where it opened while the point moves");
    card.moveYField()->setText("0 cm");
    card.moveXField()->setText("0 cm");
    card.measureButton(Measured::Share)->click();
    EXPECT((w.doc().get(point()).measured == Measured::Share && std::abs(where().x - 8.3) < 1e-9),
           "as a share, the point stays where it is");
    INFO("beside the share: " << otherMeasure().toStdString());
    EXPECT((otherMeasure().startsWith("(12.7") && otherMeasure().endsWith("cm)")),
           "and after the share, the cm it comes to from the edge's start, as the share shown rounds it");
    EXPECT((card.placeField()->unit() == Unit::Fraction && card.measureButton(Measured::Share)->isChecked()),
           "and the card shows its share");
    // 12.7 of 21 cm from the start is 60.5 %; a pull of 40 px is 4 % more, 0.84 cm further from the start.
    dragField(*card.placeField(), 40.0);
    EXPECT((card.placeField()->text() == "64.5" && std::abs(where().x - (8.3 - 0.84)) < 0.02),
           "a pull on the share changes it by a tenth of a percent a pixel");
    dragField(*card.placeField(), -40.0);
    EXPECT((card.placeField()->text() == "60.5"), "and back");
    card.placeField()->setText(QString::number(12.7 / 21.0 * 100.0, 'g', 17) + " %");  // where it was, to the last digit
    card.measureButton(Measured::FromStart)->click();
    EXPECT(
        (w.doc().get(point()).measured == Measured::FromStart && std::abs(where().x - 8.3) < 1e-9 && card.placeField()->text() == "12.7"),
        "from the other corner it is 12.7 cm, in the same place");
    card.placeField()->setText("30 cm");
    EXPECT((card.problem().isEmpty() && std::abs(where().x - 0.1) < 1e-9),
           "further than the edge is long: the point stops a millimetre before the other corner, with no problem");
    card.placeField()->setText("-4 cm");
    EXPECT((card.problem().isEmpty() && std::abs(where().x - 20.9) < 1e-9),
           "less than nothing: it stops a millimetre from the corner it is measured from");
    dragField(*card.placeField(), -4000.0);
    EXPECT((card.placeField()->text() == "0.1" && std::abs(where().x - 20.9) < 1e-9),
           "pulled far below nothing, the number stops at 0.1 cm too");
    card.placeField()->setText("twelve");
    EXPECT((!card.problem().isEmpty()), "what is no number is said");
    key(Qt::Key_Return);
    EXPECT(card.isVisible(), "Enter waits while a problem shows");
    card.placeField()->setText("12.7 cm");
    key(Qt::Key_Return);
    EXPECT((!card.isVisible() && layers() == 2 && std::abs(where().x - 8.3) < 1e-9), "Enter keeps what was set, and the card closes");
    EXPECT((marked() == 0), "and the table marks the point no more");

    drag(table, table->toScreen({8.3, 44.8}), table->toScreen({8.3, 43.8}));
    settle(w);
    EXPECT((layers() == 2), "dragged down 1 cm, the panel still has the rectangle and the one Point layer");
    EXPECT((std::abs(*asNumber(w.doc().get(point()).offset.y) + 1.0) < 1e-6 && std::abs(where().y - 43.8) < 1e-6),
           "whose offset is 1 cm down");

    // With its card open the point is dragged under it: the card stays, and shows where the point is.
    doubleClick({8.3, 43.8});
    REQUIRE(card.isVisible());
    card.moveXField()->setText("1 cm");
    drag(table, table->toScreen({9.3, 43.8}), table->toScreen({9.3, 41.8}));
    settle(w);
    EXPECT((card.isVisible() && layers() == 2), "a drag of the point leaves its card open, and adds no layer");
    EXPECT((card.moveYField()->text() == "-3" && card.moveXField()->text() == "1" && std::abs(where().y - 41.8) < 1e-6),
           "the card shows the offset the drag gave it");
    card.moveYField()->setText("-1 cm");
    card.moveXField()->setText("0 cm");
    key(Qt::Key_Return);
    for (int step = 0; step < 3; ++step) {
        w.window.shelf()->undo()->trigger();
    }
    EXPECT((std::abs(where().x - 8.3) < 1e-9 && std::abs(where().y - 43.8) < 1e-9 && !card.isVisible()),
           "what was typed before the drag, the drag, and what was typed after it are three undo steps");

    doubleClick({8.3, 43.8});
    REQUIRE(card.isVisible());
    EXPECT((card.placeField()->text() == "12.7" && card.moveYField()->text() == "-1"), "its card shows its place and its offset");
    card.moveXField()->setText("2 cm");
    EXPECT_NEAR(where().x, 10.3, "what is typed there moves the point");
    key(Qt::Key_Escape);
    EXPECT((!card.isVisible() && layers() == 2 && std::abs(where().x - 8.3) < 1e-9), "Esc takes back what was typed, and the point stays");
    doubleClick({8.3, 43.8});
    REQUIRE(card.isVisible());
    card.moveXField()->setText("2 cm");
    click(table, table->toScreen({90, 90}));
    EXPECT((!card.isVisible() && std::abs(where().x - 10.3) < 1e-9), "a click elsewhere on the table keeps what was typed");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::abs(where().x - 8.3) < 1e-9 && std::abs(where().y - 43.8) < 1e-9), "one undo takes back what was set on the card");
    w.window.shelf()->undo()->trigger();
    EXPECT((layers() == 2 && std::abs(where().y - 44.8) < 1e-9), "one more the drag");
    w.window.shelf()->undo()->trigger();
    EXPECT((std::abs(where().x - 6.0) < 1e-9), "one more what was set on the card before it");
    w.window.shelf()->undo()->trigger();
    EXPECT((layers() == 1), "and one more the point");

    pointOnTop(6.0);
    pointOnTop(15.0);
    EXPECT((layers() == 3 && w.doc().get(point()).measured == Measured::FromStart && asNumber(w.doc().get(point()).at.along) == 6.0),
           "a second point, nearer the other corner: 6 cm from that one");
    w.window.shelf()->undo()->trigger();
    EXPECT((layers() == 2), "each point is an undo step of its own");
    doubleClick({0.0, 44.8});
    EXPECT((!card.isVisible()), "a double-click on the rectangle's own corner opens no card");

    AttributeEditor& editor = *w.window.attributes();
    w.window.select(front);
    editor.openLayer(w.doc().operations(front).back());
    auto* measured = editor.findChild<QComboBox*>("pointMeasured");
    REQUIRE(measured != nullptr);
    const double before = where().x;
    emit measured->activated(0);
    EXPECT((w.doc().get(point()).measured == Measured::Share && std::abs(where().x - before) < 1e-9),
           "the Attribute Editor changes how it is measured too, and the point stays");
}

TEST_CASE("a pleated panel split along a plain line down a pleat's inner fold: each piece shows only its own side of the pleats",
          "[qt]") {
    Window w;
    Document doc;
    const Vec2 at{10, 5};  // where the panel lies on the table: its lines go with it
    const PanelId front = doc.add(Panel{.name = "front", .at = at});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 24_cm, .height = 40_cm});
    doc.add(front, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm, .hipDown = 15_cm, .hipWidth = 30_cm});
    // Down the second pleat's inner fold, 1.5 / 4 along the top.
    const OpRef<AddPoint> top = doc.add(front, AddPoint{.at = {rect.top(), 1.5 / 4.0}});
    doc.add(front, Line{.from = top.corner(), .angle = 270_deg});
    w.window.open(std::move(doc), "pleated");
    w.window.tick();
    TableView* table = w.window.table();
    table->setGridShown(false);  // the bare table, one colour
    const auto shape = [&](PanelId panel) -> const Pattern& { return w.window.session().editor().shapes()[panel]; };
    const auto onScreen = [&](Vec2 own) { return table->toScreen(own + at); };  // on the whole panel

    // The pleated panel, darker where a pleat's cloth is hidden: the third pleat's, below the hip line.
    const PleatLines third = linesOf(shape(front).pleats[2]);
    const Vec2 hidden = (third.fold[1] + third.laidOn[1] + third.fold[2] + third.laidOn[2]) * 0.25;
    EXPECT((pixelAt(table, onScreen(hidden)).rgb() != theme::table.rgb()), "the whole panel is drawn over the third pleat's cloth");

    w.window.shelf()->action(Tool::Split)->trigger();
    const InternalLine along = shape(front).lines.back();
    const QPointF below = onScreen(along.start + (along.end - along.start) * 0.75);
    moveOver(table, below);
    click(table, below);
    settle(w);
    REQUIRE(w.doc().panels().size() == 2);
    const PanelId part = w.doc().panels()[1];
    // The piece without the third pleat's cloth stays, the other goes aside.
    const PanelId kept = encloses(shape(front), hidden) ? part : front;
    const PanelId aside = kept == front ? part : front;
    REQUIRE(!encloses(shape(kept), hidden));
    emit table->gestured(session::MovePanel{aside, {80.0, 5.0}, session::DragPhase::Begin});
    emit table->gestured(session::MovePanel{aside, {80.0, 5.0}, session::DragPhase::End});
    settle(w);
    REQUIRE(w.doc().get(aside).at.x == 80.0);
    QApplication::processEvents();  // the view follows the pieces before a place is read off it
    table->grab();
    EXPECT((pixelAt(table, table->toScreen(hidden + w.doc().get(kept).at)).rgb() == theme::table.rgb()),
           "the piece without the third pleat's cloth leaves the table bare where that cloth was");
}

TEST_CASE("a pleat kind that is refused leaves the Kind list on the kind the pleats have, and the help line says which depths fit",
          "[qt]") {
    Window w;
    std::optional<std::size_t> sample;
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        if (std::string_view(session::samples()[i].name).ends_with("Pleated skirt")) {
            sample = i;
        }
    }
    REQUIRE(sample.has_value());
    w.window.openSample(*sample);
    std::optional<PanelId> front;
    for (const PanelId panel : w.doc().panels()) {
        if (w.doc().get(panel).name == "skirt front") {
            front = panel;
        }
    }
    REQUIRE(front.has_value());
    OpId pleats{};
    for (const OpId op : w.doc().operations(*front)) {
        if (std::holds_alternative<Pleats>(w.doc().get(op))) {
            pleats = op;
        }
    }
    w.window.select(front);
    settle(w);
    const auto kindList = [&] {
        auto* list = w.window.attributes()->findChild<QComboBox*>("pleatKind");
        REQUIRE(list != nullptr);
        return list;
    };
    QComboBox* list = kindList();
    REQUIRE(list->currentIndex() == static_cast<int>(Pleats::Kind::TowardsEnd));
    list->setCurrentIndex(static_cast<int>(Pleats::Kind::Box));  // as a click on "box" does
    emit list->activated(static_cast<int>(Pleats::Kind::Box));
    settle(w);
    EXPECT((std::get<Pleats>(w.doc().get(pleats)).kind == Pleats::Kind::TowardsEnd),
           "12 box pleats 3 cm deep do not fit the sample's 36 cm: refused");
    EXPECT((kindList()->currentIndex() == static_cast<int>(Pleats::Kind::TowardsEnd)),
           "and the Kind list shows the knife pleats the skirt still has");
    EXPECT((w.window.helpLine().contains("make them 0.9 to 1 cm deep")), "the help line says which depths fit box pleats");

    const auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(pleats.value));
    REQUIRE(card != nullptr);
    auto* name = card->findChild<QPushButton*>("layerName");
    REQUIRE(name != nullptr);
    const QImage shown = name->icon().pixmap(16, 16).toImage();
    EXPECT((shown == w.window.shelf()->action(Tool::Pleats)->icon().pixmap(16, 16).toImage()),
           "the Pleats layer has the Pleats tool's icon");
}
// #307
TEST_CASE("a fabric's thickness is typed once its row is chosen in the Outliner, drawn in 3D, refused past its limits, and undone",
          "[qt]") {
    Window w;
    AttributeEditor& attributes = *w.window.attributes();
    ValueField* thickness = attributes.fabricField(&Fabric::thickness);
    EXPECT(!thickness->isVisibleTo(&attributes), "nothing of the fabric is shown until its row is chosen");
    for (const FabricNumber& number : fabricNumbers) {
        const ValueField* field = attributes.fabricField(number.number);
        QString tip;
        for (const QGridLayout* grid : field->parentWidget()->findChildren<QGridLayout*>()) {
            int row = 0;
            int column = 0;
            int rows = 0;
            int columns = 0;
            if (const int at = grid->indexOf(field); at >= 0) {
                grid->getItemPosition(at, &row, &column, &rows, &columns);
            } else {
                continue;
            }
            if (const QLayoutItem* name = grid->itemAtPosition(row, 0); name && name->widget()) {
                tip = name->widget()->toolTip();
            }
        }
        const QString unit = QString::fromUtf8(number.unit.data(), static_cast<qsizetype>(number.unit.size()));
        EXPECT((!tip.isEmpty() && tip.contains(unit)), "each fabric number's tooltip gives its examples in the unit its field is typed in");
    }
    emit w.window.outliner()->settingChosen(Outliner::Simulation{});
    w.window.tick();
    EXPECT((!thickness->isVisibleTo(&attributes) && attributes.groundBox()->isVisibleTo(&attributes)),
           "the simulation's row shows the ground, not the fabric");

    emit w.window.outliner()->settingChosen(FabricId{});
    w.window.tick();
    EXPECT((thickness->isVisibleTo(&attributes) && !attributes.groundBox()->isVisibleTo(&attributes) &&
            thickness->text() == fieldText(Fabric{}.thickness, Unit::Length)),
           "choosing the fabric's row shows the thickness a new document has, and not the ground");
    // How far apart the two sides of the first panel's cloth are drawn.
    const auto drawnThick = [&] {
        const render::Surface& cloth =
            *std::ranges::find_if(w.window.space()->scene()->surfaces, [](const render::Surface& s) { return s.panel.has_value(); });
        const std::size_t particles = cloth.points.size() / cloth.sides;
        const render::Point front = cloth.points[0];
        const render::Point back = cloth.points[particles];
        return std::hypot(front.x - back.x, front.y - back.y, front.z - back.z);
    };
    EXPECT(std::abs(drawnThick() - 0.1) < 1e-4, "the 3D view draws the cloth 1 mm thick");
    type(thickness, "0.4");
    w.window.tick();
    EXPECT((w.doc().get(FabricId{}).thickness == 0.4 && w.window.isWindowModified()),
           "typing 0.4 makes the fabric 4 mm thick, which is unsaved work");
    for (int i = 0; i < 5; ++i) {
        w.window.tick();  // the mesh follows a few frames late
    }
    EXPECT(std::abs(drawnThick() - 0.4) < 1e-4, "and the 3D view draws it 4 mm thick");
    type(thickness, "3");
    EXPECT((w.doc().get(FabricId{}).thickness == 0.4 && thickness->refused()),
           "a thickness past the limits is refused, with the field marked");
    w.window.shelf()->undo()->trigger();
    w.window.tick();
    EXPECT((w.doc().get(FabricId{}) == Fabric{} && thickness->text() == fieldText(Fabric{}.thickness, Unit::Length)),
           "undo gives the default back, and the field shows it");

    for (const auto& [number, text, value] : {std::tuple{&Fabric::weight, "350", 350.0}, std::tuple{&Fabric::stiffnessWarp, "27.5", 27.5},
                                              std::tuple{&Fabric::friction, "0.4", 0.4}}) {
        ValueField* field = attributes.fabricField(number);
        type(field, text);
        w.window.tick();
        EXPECT((w.doc().get(FabricId{}).*number == value && !field->refused()), "its weight, stiffness and friction are typed beside it");
    }
}

TEST_CASE(
    "fabrics are added from the ready ones with the plus, chosen for the selected panels, coloured, renamed and deleted, and the table shows their colours",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left", .at = {0, 10}});
    const PanelId right = doc.add(Panel{.name = "right", .at = {50, 10}});
    for (const PanelId panel : {left, right}) {
        doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    }
    const PanelId follows = doc.add(Panel{.name = "follows", .at = {100, 10}});
    doc.add(follows, Instance{.source = right});
    w.window.open(std::move(doc), "two");
    w.window.tick();
    Outliner* outliner = w.window.outliner();
    AttributeEditor& attributes = *w.window.attributes();

    const QTreeWidgetItem* fabrics = outliner->findItems("Fabrics", Qt::MatchExactly).value(0);
    REQUIRE(fabrics != nullptr);
    const QRect row = outliner->visualItemRect(fabrics);
    const QPoint plus(outliner->columnViewportPosition(Outliner::eyeColumn) + outliner->columnWidth(Outliner::eyeColumn) / 2,
                      row.center().y());
    QTest::mouseClick(outliner->viewport(), Qt::LeftButton, Qt::NoModifier, plus);
    auto* ready = outliner->findChild<QMenu*>("readyFabrics");
    REQUIRE(ready != nullptr);
    QStringList names;
    for (const QAction* action : ready->actions()) {
        names += action->text();
    }
    EXPECT((names == QStringList{"Cotton Poplin", "Wool Suiting", "Silk Satin", "Classic Cotton Denim", "Cotton Single Jersey"}),
           "the plus offers the ready fabrics by name");
    ready->actions().at(1)->trigger();
    ready->close();
    w.window.tick();
    REQUIRE(w.doc().fabrics().size() == 2);
    const FabricId wool = w.doc().fabrics().back();
    EXPECT((w.doc().get(wool).name == "Wool Suiting" && outliner->fabricsShown() == w.doc().fabrics()),
           "the chosen one is in the pattern and has a row");
    EXPECT((attributes.frontColour()->isVisibleTo(&attributes) && attributes.fabricField(&Fabric::thickness)->isVisibleTo(&attributes) &&
            !attributes.panelFabric()->isVisibleTo(&attributes)),
           "and its look and physics are shown");

    // A colour is picked in the dialog the button opens.
    const auto pick = [&](QPushButton* button, const QColor& colour) {
        button->click();
        auto* dialog = attributes.findChild<QColorDialog*>();
        REQUIRE(dialog != nullptr);
        dialog->setCurrentColor(colour);
        dialog->accept();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    pick(attributes.frontColour(), QColor(160, 20, 30));
    EXPECT((w.doc().get(wool).front == FabricColour{160, 20, 30} && !w.doc().get(wool).back),
           "the front takes the picked colour, and the back follows it");
    pick(attributes.backColour(), QColor(10, 20, 30));
    EXPECT((w.doc().get(wool).back == FabricColour{10, 20, 30} && w.doc().get(wool).front == FabricColour{160, 20, 30}),
           "until it has its own");
    auto* asFront = attributes.findChild<QToolButton*>("fabricBackAsFront");
    const QRect place = attributes.backColour()->geometry();
    EXPECT(asFront->isEnabled(), "which can be taken back");
    asFront->click();
    QCoreApplication::processEvents();
    EXPECT((!w.doc().get(wool).back && !asFront->isEnabled() && asFront->isVisibleTo(&attributes)),
           "once: then there is nothing to take back");
    EXPECT(attributes.backColour()->geometry() == place, "and no button has moved");

    outliner->choose(left);
    emit outliner->panelsPicked({right}, session::Pick::Toggle);
    QComboBox* list = attributes.panelFabric();
    EXPECT((list->isVisibleTo(&attributes) && list->currentIndex() == 0 && list->itemText(0) == "Cotton Poplin, the first fabric"),
           "a panel with no choice says it has the first fabric");
    emit list->activated(2);
    w.window.tick();
    EXPECT((w.doc().fabricOf(left) == wool && w.doc().fabricOf(right) == wool && w.doc().fabricOf(follows) == wool),
           "both selected panels are cut from the wool, and the instance follows its source");
    outliner->choose(follows);
    EXPECT(list->itemText(0) == "Wool Suiting, as right", "which its list says");

    w.window.chooseSetting(wool);  // no panel is selected
    TableView* table = w.window.table();
    const QImage picture = table->grab().toImage();
    const QColor drawn = picture.pixelColor((table->toScreen({7.0, 17.0}) * picture.devicePixelRatio()).toPoint());
    EXPECT(drawn == QColor(160, 20, 30), "the table fills the panel with the fabric's colour");

    outliner->rename(wool, "Red wool");
    EXPECT(w.doc().get(wool).name == "Red wool", "typed in its row, the name is the fabric's");
    outliner->rename(wool, "  ");
    EXPECT((w.doc().get(wool).name == "Red wool" && outliner->rowName(wool) == "Red wool"),
           "an empty name is refused, and the row shows the old one");
    emit outliner->fabricDeleteRequested(wool);
    w.window.tick();
    EXPECT((w.doc().fabrics().size() == 1 && w.doc().fabricOf(left) == FabricId{}), "deleted, its panels are cut from the first fabric");
    emit outliner->fabricDeleteRequested(FabricId{});
    EXPECT((w.doc().fabrics().size() == 1 && w.window.helpLine().contains("needs a fabric")),
           "the only fabric is kept, and the window says why");
    w.window.shelf()->undo()->trigger();
    EXPECT(w.doc().fabricOf(left) == wool, "undo brings the wool back to its panels");
}

TEST_CASE(
    "a fabric's colour changes on the table and in 3D while it is moved in the dialog, with no simulation; Cancel brings the old one back, and OK is one undo step",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 150, 0}});
    w.window.open(std::move(doc), "sheet");
    w.window.tick();
    w.window.shelf()->simulate()->setChecked(true);
    for (int i = 0; i < 5; ++i) {
        w.window.tick();
    }
    w.window.shelf()->simulate()->setChecked(false);
    w.window.tick();
    REQUIRE(w.window.session().clothShown());
    w.window.chooseSetting(FabricId{});
    const FabricColour before = w.doc().get(FabricId{}).front;
    const auto inSpace = [&] {
        w.window.tick();
        const std::shared_ptr<const render::Scene> scene = w.window.space()->scene();
        return std::ranges::find(scene->surfaces, std::optional(panel), &render::Surface::panel)->colour;
    };
    const auto openPicker = [&] {
        w.window.attributes()->frontColour()->click();
        return w.window.attributes()->findChild<QColorDialog*>();
    };

    QColorDialog* dialog = openPicker();
    REQUIRE(dialog != nullptr);
    dialog->setCurrentColor(QColor(255, 0, 0));
    EXPECT((inSpace().red == 1.0F && inSpace().green == 0.0F), "the 3D view has the colour the pointer is on");
    dialog->setCurrentColor(QColor(0, 0, 255));
    EXPECT((inSpace().blue == 1.0F && inSpace().red == 0.0F), "and the next one");
    TableView* table = w.window.table();
    const QImage picture = table->grab().toImage();
    const QColor drawn = picture.pixelColor((table->toScreen({7.0, 7.0}) * picture.devicePixelRatio()).toPoint());
    EXPECT((drawn == QColor(0, 0, 255)), "on the table too");
    dialog->reject();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT((w.doc().get(FabricId{}).front == before && inSpace().red < 0.9F && inSpace().green > 0.5F),
           "Cancel brings the old colour back everywhere");

    dialog = openPicker();
    REQUIRE(dialog != nullptr);
    dialog->setCurrentColor(QColor(255, 0, 0));
    dialog->setCurrentColor(QColor(0, 255, 0));
    dialog->accept();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT((w.doc().get(FabricId{}).front == FabricColour{0, 255, 0}), "OK keeps the last one");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().get(FabricId{}).front == before && inSpace().green < 0.9F), "and one undo takes it back");
}

TEST_CASE(
    "View > Grain on the table draws an arrow on every panel; an end of a selected panel's arrow is dragged to turn the grain, as one undo step",
    "[qt]") {
    Window w;
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const PanelId right = doc.add(Panel{.name = "right", .at = {50, 0}, .angle = 90.0});
    doc.add(left, Rect{.width = 30_cm, .height = 40_cm});
    doc.add(right, Instance{.source = left, .mirrored = true});
    w.window.open(std::move(doc), "grain");
    w.window.select(left);
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    EXPECT((!table->grainShown() && !table->grainArrow(left)), "no arrow until it is asked for");
    ValueField* field = w.window.attributes()->grain();
    EXPECT((field->isVisibleTo(w.window.attributes()) && w.doc().grainOf(left) == 0.0), "the panel's grain is among its numbers");
    w.window.findChild<QAction*>("tableGrain")->trigger();
    REQUIRE((table->grainArrow(left) && table->grainArrow(right)));
    const auto [head, tail] = *table->grainArrow(left);
    EXPECT((std::abs(head.x() - tail.x()) < 1e-6 && head.y() < tail.y()), "then it points straight up");
    const auto [head2, tail2] = *table->grainArrow(right);
    EXPECT((std::abs(head2.y() - tail2.y()) < 1e-6 && head2.x() < tail2.x()), "and turns with its panel");
    EXPECT(tail2.x() - head2.x() <= 40.0 * table->scale(), "and is no longer than its panel, wherever on the table that lies");

    // Held to every 15 degrees by Ctrl: 43 degrees to the left is 45.
    const QPointF middle = (head + tail) / 2.0;
    const double half = (tail.y() - head.y()) / 2.0;
    const double turned = 43.0 * std::numbers::pi / 180.0;
    const QPointF to = middle + QPointF(-std::sin(turned), -std::cos(turned)) * half;
    drag(table, head, to, Qt::ControlModifier);
    w.window.tick();
    EXPECT((w.doc().grainOf(left) == 45.0 && w.doc().grainOf(right) == -45.0),
           "dragged, the warp runs on the bias, and on the mirrored panel the other way");
    EXPECT((w.window.selection().panel == left && w.doc().get(left).at.x == 0.0), "the panel is selected still, and has not moved");
    table->grab();  // painted with it
    click(table, (*table->grainArrow(left))[1]);
    EXPECT((w.doc().grainOf(left) == 45.0 && w.window.selection().panel == left), "a click on an end changes nothing");
    w.window.shelf()->undo()->trigger();
    EXPECT(w.doc().grainOf(left) == 0.0, "one undo takes the whole drag back");

    send(table, QEvent::MouseButtonPress, tail, Qt::LeftButton, Qt::LeftButton, {});
    send(table, QEvent::MouseMove, middle + QPointF(half, 0.0), Qt::NoButton, Qt::LeftButton, {});
    EXPECT(w.doc().grainOf(left) == 90.0, "the other end turns it too");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(table, &escape);
    send(table, QEvent::MouseButtonRelease, middle + QPointF(half, 0.0), Qt::LeftButton, Qt::NoButton, {});
    EXPECT(w.doc().grainOf(left) == 0.0, "and Escape drops it");

    emit field->typed("30");
    w.window.tick();
    EXPECT((w.doc().grainOf(left) == 30.0), "typed in the Attribute Editor");
    emit field->typed("200");
    w.window.tick();
    EXPECT((w.doc().grainOf(left) == 30.0), "but not past half a turn");
}

TEST_CASE("a white cloth is white on the table, a line drawn on it is dark enough to be seen, and a crease has its own colour",
          "[qt]") {
    Window w;
    Document doc;
    doc.set(FabricId{}, Fabric{.front = {255, 255, 255}});
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.add(panel, LineBetween{.from = rect.bottomLeft(), .to = rect.topRight()});
    const OpRef<LineBetween> folded = doc.add(panel, LineBetween{.from = rect.topLeft(), .to = rect.bottomRight()});
    doc.add(panel, Crease{.line = folded.line()});
    w.window.open(std::move(doc), "white");
    w.window.select(std::nullopt);
    w.window.tick();
    TableView* table = w.window.table();
    table->fit();
    const QImage picture = closeUp(table);
    const auto at = [&](QPointF place) { return picture.pixelColor((place * picture.devicePixelRatio()).toPoint()); };
    EXPECT((at(table->toScreen({20.0, 10.0})) == QColor(255, 255, 255)), "the cloth is as white as it is in 3D");
    // The darkest pixel across each line, over a stretch of it longer than a dash and its gap.
    const auto darkest = [&](Vec2 from, Vec2 to) {
        int least = 255;
        for (double t = 0.1; t < 0.2; t += 0.002) {
            for (int dx = -2; dx <= 2; ++dx) {
                least = std::min(least, qGray(at(table->toScreen(from + (to - from) * t) + QPointF(dx, 0.0)).rgb()));
            }
        }
        return least;
    };
    EXPECT(darkest({0.0, 0.0}, {40.0, 40.0}) < 160, "a plain line is seen");
    bool crease = false;
    for (double t = 0.1; t < 0.2; t += 0.002) {
        for (int dx = -2; dx <= 2; ++dx) {
            crease |= at(table->toScreen({40.0 * t, 40.0 - 40.0 * t}) + QPointF(dx, 0.0)) == theme::crease;
        }
    }
    EXPECT(crease, "a crease is the colour it is on any cloth");
}

TEST_CASE(
    "the table draws a pleat's two folds: the one that shows, and the inner fold in the middle of the cloth the pleat hides, which is darkest where it goes back",
    "[qt]") {
    Window w;
    Document doc;
    const Vec2 at{10, 5};
    const PanelId front = doc.add(Panel{.name = "front", .at = at});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 24_cm, .height = 40_cm});
    doc.add(front, Pleats{.edge = rect.top(), .count = 2, .depth = 4_cm});
    w.window.open(std::move(doc), "pleated");
    w.window.tick();
    TableView* table = w.window.table();
    table->setGridShown(false);
    const PleatLines lines = linesOf(w.window.session().editor().shapes()[front].pleats[0]);
    // Down a line of the pleat, how many of 60 places are drawn otherwise than the cloth a little beside them,
    // a quarter of the way to the next line: the places a dash or a dot covers.
    const auto marked = [&](const std::array<Vec2, 3>& line, const std::array<Vec2, 3>& towards) {
        int count = 0;
        for (int k = 3; k < 57; ++k) {
            const Vec2 on = line[0] + (line[2] - line[0]) * (k / 60.0);
            const Vec2 beside = on + (towards[0] - line[0]) * 0.25;
            if (pixelAt(table, table->toScreen(on + at)).rgb() != pixelAt(table, table->toScreen(beside + at)).rgb()) {
                ++count;
            }
        }
        return count;
    };
    const int fold = marked(lines.fold, lines.inner);
    const int inner = marked(lines.inner, lines.laidOn);
    EXPECT((fold > 15), "the fold that shows is drawn down the pleat");
    EXPECT((inner > 15), "and so is the inner fold, in the middle of the cloth the pleat hides");
    // A third of the way down, clear of the words written halfway, in the middle of each half of the hidden
    // cloth and on the face beside the fold.
    const auto lightAt = [&](Vec2 own) { return qGray(pixelAt(table, table->toScreen(own + at)).rgb()); };
    const Vec2 down = (lines.fold[2] - lines.fold[0]) * 0.3;
    const int goesBack = lightAt((lines.fold[0] + lines.inner[0]) * 0.5 + down);
    const int comesForward = lightAt((lines.inner[0] + lines.laidOn[0]) * 0.5 + down);
    const int face = lightAt(lines.fold[0] + (lines.fold[0] - lines.inner[0]) * 0.5 + down);
    EXPECT((goesBack < comesForward && comesForward < face),
           "the cloth that goes back under the face is darkest, the cloth that comes forward again less dark, the face lightest");
}

TEST_CASE("while Shift holds a corner to an axis, the readout beside the pointer names it (#202)",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const QPointF from = w.table()->toScreen(w.corner(plain, 1, 1));
    const auto readWhileDragging = [&](double xCm, double yCm, Qt::KeyboardModifiers keys) {
        const QPointF to = by(from, w.table(), xCm, yCm);
        send(w.table(), QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, keys);
        send(w.table(), QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, keys);
        const QString read = w.table()->readout();
        send(w.table(), QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, keys);
        w.window.shelf()->undo()->trigger();
        return read;
    };
    const QString along = readWhileDragging(6, 2.5, Qt::ShiftModifier);
    const QString up = readWhileDragging(1.5, 5, Qt::ShiftModifier);
    const QString freely = readWhileDragging(6, 2.5, {});
    EXPECT((along.endsWith("x only")), "held to x, the readout says so");
    EXPECT((up.endsWith("y only")), "held to y, the readout says so");
    EXPECT((freely.endsWith("cm")), "with no Shift it says how far and no more");
    EXPECT((w.table()->readout().isEmpty()), "and nothing when nothing is dragged");
}

TEST_CASE("every kind of button is lit under the pointer (#135)",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    // A second layer, open: it has a button to remove it and one that names its corner.
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), 5, 0));
    AttributeEditor& editor = *w.window.attributes();
    editor.openLayer(w.doc().operations(plain).back());
    QApplication::processEvents();
    const auto* layer = editor.findChild<QFrame*>(QString("layer%1").arg(w.doc().operations(plain).back().value));
    REQUIRE(layer != nullptr);

    // As with the pointer on a button and off it: a push button asks for the pointer to have moved over it.
    const auto lit = [](QWidget* button) {
        REQUIRE(button != nullptr);
        REQUIRE(button->isEnabled());
        const QImage away = button->grab().toImage();
        button->setAttribute(Qt::WA_UnderMouse, true);
        send(button, QEvent::MouseMove, button->rect().center(), Qt::NoButton, Qt::NoButton, {});
        const QImage under = button->grab().toImage();
        button->setAttribute(Qt::WA_UnderMouse, false);
        return away != under;
    };
    QPushButton* reference = nullptr;
    for (QPushButton* button : layer->findChildren<QPushButton*>()) {
        if (button->objectName() != "layerName") {
            reference = button;
        }
    }
    EXPECT((lit(w.window.shelf()->toolbox()->widgetForAction(w.window.shelf()->action(Tool::Move)))), "a tool's button");
    EXPECT((lit(editor.findChild<QPushButton*>("sectionHeader"))), "a section's header");
    EXPECT((lit(reference)), "the name of a layer's corner");
    EXPECT((lit(layer->findChild<QToolButton*>("remove"))), "a layer's small button");

    const Vec2 left = w.corner(plain, -1, -1);
    const Vec2 right = w.corner(plain, 1, -1);
    send(w.table(), QEvent::MouseButtonDblClick, w.table()->toScreen({(left.x + right.x) / 2, (left.y + right.y) / 2}), Qt::LeftButton,
         Qt::LeftButton, {});
    REQUIRE(w.table()->lengthCard() != nullptr);
    QToolButton* onACard = nullptr;
    for (QToolButton* button : w.table()->lengthCard()->findChildren<QToolButton*>()) {
        if (button->isVisible() && button->isEnabled()) {
            onACard = button;
        }
    }
    EXPECT((lit(onACard)), "a button of a card on the table");

    // And whatever other button the window shows, so that a new one is not forgotten. A chosen one stays as it is,
    // and a dock draws its own.
    std::size_t others = 0;
    for (QAbstractButton* button : w.window.findChildren<QAbstractButton*>()) {
        if (!button->isVisible() || !button->isEnabled() || button->isChecked() || button->width() < 4) {
            continue;
        }
        if (qobject_cast<QCheckBox*>(button) || button->inherits("QDockWidgetTitleButton")) {
            continue;
        }
        if (button->objectName() == "layerName" || button->objectName() == "seamName") {
            continue;  // lit with its whole bar: tests of their own
        }
        ++others;
        INFO(button->metaObject()->className() << " " << button->objectName().toStdString() << " " << button->text().toStdString() << " "
                                               << button->toolTip().toStdString());
        EXPECT((lit(button)), "lit under the pointer");
    }
    EXPECT((others > 30), "the whole window was looked at");

    // What is clicked and is no button: the menu bar, a tab, a row of the Outliner.
    const auto pointedAt = [](QWidget* widget, QPoint at) {
        const QImage away = widget->grab().toImage();
        widget->setAttribute(Qt::WA_UnderMouse, true);
        QHoverEvent over(QEvent::HoverMove, at, widget->mapToGlobal(at), QPointF(-1, -1));
        QApplication::sendEvent(widget, &over);
        send(widget, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, {});
        const QImage under = widget->grab().toImage();
        QHoverEvent gone(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), at);
        QApplication::sendEvent(widget, &gone);
        widget->setAttribute(Qt::WA_UnderMouse, false);
        return away != under;
    };
    QMenuBar* menu = w.window.menuBar();
    EXPECT((pointedAt(menu, menu->actionGeometry(menu->actions().value(1)).center())), "a menu's name");
    auto* tabs = w.window.shelf()->findChild<QTabBar*>();
    REQUIRE((tabs != nullptr && tabs->currentIndex() == 0));
    EXPECT((pointedAt(tabs, tabs->tabRect(1).center())), "a tab of the shelf");
    const Outliner* outliner = w.window.outliner();
    EXPECT((pointedAt(outliner->viewport(), outliner->visualItemRect(outliner->topLevelItem(0)).center())), "a row of the Outliner");
}

TEST_CASE("a layer's bar shows the number that says what it is, a size, and none for a point, a dart or a free curve",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = {rect.top(), 0.5}});
    const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.bottom(), 0.5}});
    const OpRef<Bezier> curve = doc.add(panel, Bezier{.edge = rect.left(), .startHandle = {-3_cm, 5_cm}, .endHandle = {-3_cm, -5_cm}});
    w.window.open(std::move(doc), "bars");
    w.window.select(panel);
    settle(w);
    const auto summary = [&](OpId layer) {
        const auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(layer.value));
        REQUIRE(card != nullptr);
        const auto* label = card->findChild<QLabel*>("layerSummary");
        REQUIRE(label != nullptr);
        return label->text();
    };
    EXPECT((summary(rect) == QString::fromStdString("30 × " + formatValue(40.0, Unit::Length))), "a rectangle shows its size");
    EXPECT((summary(point).isEmpty() && summary(dart).isEmpty() && summary(curve).isEmpty()),
           "a point, a dart and a free curve show no number");
}

TEST_CASE("the View menu ticks the cloth mesh as it ticks its other choices, and leaves showing the body to the Outliner",
          "[qt]") {
    const Window w;
    const QMenu* view = nullptr;
    for (const QAction* top : w.window.menuBar()->actions()) {
        if (top->text() == "View") {
            view = top->menu();
        }
    }
    REQUIRE(view != nullptr);
    const QAction* mesh = w.window.shelf()->mesh();
    EXPECT((view->actions().contains(mesh) && mesh->isCheckable() && !mesh->isIconVisibleInMenu()),
           "the cloth mesh has a tick in the menu, not its icon");
    EXPECT((std::ranges::none_of(view->actions(), [](const QAction* a) { return a->text() == "Body"; })),
           "the body is shown or hidden on its row in the Outliner");
}

TEST_CASE("a layer's whole bar lights and takes a click, as its name does (#135)",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), 5, 0));
    AttributeEditor& editor = *w.window.attributes();
    const OpId moved = w.doc().operations(plain).back();
    const OpId base = w.doc().operations(plain).front();
    const auto layer = [&](OpId op) { return editor.findChild<QFrame*>(QString("layer%1").arg(op.value)); };
    const auto bar = [&](OpId op) { return layer(op)->findChild<QFrame*>("layerHead"); };
    const auto isOpen = [&](OpId op) { return editor.field(op, FieldId{0}) != nullptr; };
    const auto clickOnBar = [&](OpId op, QPoint at) {
        QWidget* on = bar(op);
        send(on, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, {});
        send(on, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, {});
        QApplication::processEvents();
    };
    QApplication::processEvents();
    REQUIRE((layer(moved) != nullptr && layer(base) != nullptr));

    // At its left margin, where there is no name.
    const QPoint margin(3, bar(moved)->height() / 2);
    const auto colourThere = [&] { return bar(moved)->grab().toImage().pixelColor(margin * bar(moved)->devicePixelRatio()); };
    const QColor away = colourThere();
    bar(moved)->setAttribute(Qt::WA_UnderMouse, true);
    EXPECT((colourThere() != away && colourThere() == theme::hoveredBand), "the bar is lit from end to end");
    bar(moved)->setAttribute(Qt::WA_UnderMouse, false);

    for (const OpId op : {moved, base}) {
        const bool was = isOpen(op);
        clickOnBar(op, {3, bar(op)->height() / 2});
        EXPECT((isOpen(op) != was), "a click on the bar opens or shuts the layer, the base shape too");
        clickOnBar(op, {3, bar(op)->height() / 2});
        EXPECT((isOpen(op) == was), "and a second one takes it back");
    }
}

TEST_CASE("a name too long for its place in a layer is cut with an ellipsis and whole in its tooltip (#35)",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), 5, 0));
    AttributeEditor& editor = *w.window.attributes();
    editor.openLayer(w.doc().operations(plain).back());
    QApplication::processEvents();
    const auto* layer = editor.findChild<QFrame*>(QString("layer%1").arg(w.doc().operations(plain).back().value));
    REQUIRE(layer != nullptr);

    const QString ellipsis{QChar(0x2026)};
    for (QPushButton* button : layer->findChildren<QPushButton*>()) {
        const QString whole = button->toolTip().section('\n', 0, 0);
        button->resize(90, button->height());
        const QString shown = button->text();
        INFO(whole.toStdString() << " is shown as " << shown.toStdString());
        EXPECT((shown.endsWith(ellipsis) && whole.startsWith(shown.chopped(1))), "cut, it shows its start and an ellipsis");
        EXPECT((button->toolTip().startsWith(whole)), "and the tooltip has all of it");
        button->resize(600, button->height());
        EXPECT((button->text() == whole), "with room again it is whole again");
    }
}

TEST_CASE("the Set length layer has an icon of its own, not the Length tool's (#196)",
          "[qt]") {
    Table w;
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    const QPointF corner = w.table()->toScreen(w.corner(plain, 1, 1));
    drag(w.table(), corner, by(corner, w.table(), -5, 0));
    const Vec2 left = w.corner(plain, -1, 1);
    const Vec2 right = w.corner(plain, 1, 1);
    send(w.table(), QEvent::MouseButtonDblClick, w.table()->toScreen({(left.x + right.x) / 2, (left.y + right.y) / 2}), Qt::LeftButton,
         Qt::LeftButton, {});
    REQUIRE(std::holds_alternative<SetLength>(w.doc().get(w.doc().operations(plain).back())));
    QApplication::processEvents();

    const QFrame* layer = w.window.attributes()->findChild<QFrame*>(QString("layer%1").arg(w.doc().operations(plain).back().value));
    REQUIRE(layer != nullptr);
    // The shape alone: the colour of a picture says other things.
    const auto shapeOf = [](const QIcon& which) { return which.pixmap(32, 32).toImage().convertToFormat(QImage::Format_Alpha8); };
    EXPECT((shapeOf(layer->findChild<QPushButton*>("layerName")->icon()) != shapeOf(w.window.shelf()->action(Tool::Length)->icon())),
           "two pictures for two things");
}

TEST_CASE("New, Open and Save are buttons beside Undo and Redo, the File menu's own actions",
          "[qt]") {
    const Window w;
    const Shelf& shelf = *w.window.shelf();
    const QList<QAction*> row = shelf.actionRow()->actions();
    REQUIRE(row.size() > 5);
    EXPECT((row[0] == shelf.fileNew() && row[1] == shelf.fileOpen() && row[2] == shelf.fileSave() && row[3]->isSeparator() &&
            row[4] == shelf.undo()),
           "at the start of the action row, as in Maya");
    for (const QAction* action : {shelf.fileNew(), shelf.fileOpen(), shelf.fileSave()}) {
        EXPECT((w.window.findChild<QAction*>(action->objectName()) == action), "one action for the button and the menu");
        EXPECT((!action->shortcut().isEmpty() && action->toolTip().contains("Ctrl+")), "its tooltip says the key");
    }
    auto* made = qobject_cast<QToolButton*>(shelf.actionRow()->widgetForAction(shelf.fileNew()));
    REQUIRE(made != nullptr);
    REQUIRE(!w.doc().panels().empty());
    made->click();  // nothing is unsaved in a sample just opened, so nothing is asked
    EXPECT((w.doc().panels().empty()), "New starts a new pattern");
}

TEST_CASE("a switched-off button looks switched off",
          "[qt]") {
    const Window w;
    // How much of a picture is drawn: the sum of how solid its pixels are.
    const auto ink = [](const QIcon& which, QIcon::Mode mode) {
        const QImage picture = which.pixmap(QSize(32, 32), mode).toImage().convertToFormat(QImage::Format_ARGB32);
        double sum = 0.0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                sum += qAlpha(picture.pixel(x, y));
            }
        }
        return sum;
    };
    std::size_t looked = 0;
    for (const QToolBar* bar : w.window.findChildren<QToolBar*>()) {
        for (const QAction* action : bar->actions()) {
            if (action->isSeparator() || action->icon().isNull()) {
                continue;
            }
            ++looked;
            INFO(action->text().toStdString());
            EXPECT((ink(action->icon(), QIcon::Disabled) < 0.5 * ink(action->icon(), QIcon::Normal)), "faint when it cannot be clicked");
        }
    }
    EXPECT((looked > 20), "every button of the bars was looked at");
}

TEST_CASE("every card on the table is wide enough for its words, and no wider: no button or label is squeezed, no number stretched",
          "[qt]") {
    const Window w;
    // The words a widget shows that do not fit in it: a label cut short, or a button whose word is elided.
    const auto squeezed = [](QWidget& card) {
        card.show();
        card.adjustSize();
        QCoreApplication::processEvents();
        std::vector<std::string> cut;
        for (QWidget* part : card.findChildren<QWidget*>()) {
            if (!part->isVisibleTo(&card) || (!qobject_cast<QLabel*>(part) && !qobject_cast<QAbstractButton*>(part))) {
                continue;
            }
            if (const auto* label = qobject_cast<QLabel*>(part); label && label->wordWrap()) {
                continue;
            }
            if (part->width() < part->sizeHint().width()) {
                cut.push_back(part->objectName().toStdString() + " " + part->property("text").toString().toStdString());
            }
        }
        // And no number takes more room than a number needs.
        for (const ValueField* field : card.findChildren<ValueField*>()) {
            if (field->isVisibleTo(&card) && field->width() > field->sizeHint().width() * 3 / 2) {
                cut.push_back(field->objectName().toStdString() + " is too wide");
            }
        }
        card.hide();
        return cut;
    };
    PleatsCard pleats(w.window.table());
    DartCard dart(w.window.table());
    CreaseCard crease(w.window.table());
    LengthCard length(w.window.table());
    PointCard point(w.window.table());
    NameCard name(w.window.table());
    // A circle's card, which has the most on it: its radius with the choice of diameter or circumference, and its sweep.
    ShapeCard shape(w.window.table());
    shape.open({}, {.caption = "Circle",
                    .numbers = {{.field = FieldId{0}, .word = "radius", .text = "12.5", .unit = Unit::Length},
                                {.field = FieldId{1}, .word = "sweep", .text = "360", .unit = Unit::Angle}},
                    .round = true});
    for (QWidget* card : std::initializer_list<QWidget*>{&pleats, &dart, &crease, &length, &point, &name, &shape}) {
        std::string said = card->objectName().toStdString() + ":";
        for (const std::string& part : squeezed(*card)) {
            said += " [" + part + "]";
        }
        INFO(said);
        EXPECT((!said.contains('[')), "nothing on the card is squeezed");
    }
}

TEST_CASE("Formulas to numbers is drawn as f(x) turned into a number, not as the lock of a base shape",
          "[qt]") {
    Table w;
    w.window.select(w.panel("plain"));
    settle(w);
    // Where a picture is drawn, whatever its colour.
    const auto shape = [](const QIcon& which) {
        QImage picture = which.pixmap(QSize(32, 32)).toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                picture.setPixel(x, y, qAlpha(picture.pixel(x, y)) > 96 ? 0xffffffff : 0);
            }
        }
        return picture;
    };
    const QToolButton* lock = nullptr;
    for (const QToolButton* button : w.window.findChildren<QToolButton*>()) {
        if (button->toolTip() == "The base shape") {
            lock = button;
        }
    }
    REQUIRE(lock != nullptr);
    EXPECT((shape(w.window.shelf()->bake()->icon()) != shape(lock->icon())),
           "the shelf's Formulas to numbers is not drawn as the base shape's lock");
}

TEST_CASE("the buttons of every card on the table look alike",
          "[qt]") {
    const Table w;
    std::size_t looked = 0;
    for (const QToolButton* button : w.table()->findChildren<QToolButton*>()) {
        button->ensurePolished();
        ++looked;
        INFO(button->parentWidget()->objectName().toStdString() << " " << button->text().toStdString());
        EXPECT((button->font().pixelSize() == 15), "words and signs of one size");
    }
    EXPECT((looked > 10), "the cards are there with their buttons, shown or not");
}

TEST_CASE("the arrow of a button that opens a menu sits level with its words",
          "[qt]") {
    Table w;
    w.window.select(w.panel("plain"));
    QApplication::processEvents();
    auto* add = w.window.attributes()->findChild<QToolButton*>("addOperation");
    const QImage drawn = add->grab().toImage();
    const int ground = qGray(drawn.pixel(drawn.width() - 2, 1));
    int top = drawn.height();
    int bottom = -1;
    for (int y = 1; y < drawn.height() - 1; ++y) {
        for (int x = drawn.width() - 16; x < drawn.width() - 2; ++x) {
            if (std::abs(qGray(drawn.pixel(x, y)) - ground) > 30) {
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    CAPTURE(top, bottom, drawn.width(), drawn.height());
    EXPECT(bottom >= 0, "the arrow is at the right end");
    EXPECT(std::abs((top + bottom) - (drawn.height() - 1)) <= 4, "the arrow is at the middle of the height");
}

TEST_CASE(
    "a seam's card starts closed, one line as high as a layer's bar, and a click on it, which lights it whole, opens it to change its numbers",
    "[qt]") {
    SewnRow w;
    w.window.select(w.middle);
    settle(w);
    const auto part = [&](SeamId seam, const char* name) {
        const QWidget* card = w.card(seam);
        REQUIRE(card != nullptr);
        auto* found = card->findChild<QWidget*>(name);
        REQUIRE(found != nullptr);
        return found;
    };
    const auto numbers = [&](SeamId seam) {
        return part(seam, "seamFold")->isVisible() + part(seam, "seamOpens")->isVisible() + part(seam, "seamHold")->isVisible();
    };
    EXPECT((numbers(w.second) == 0 && numbers(w.first) == 0), "closed to begin with");
    EXPECT((part(w.second, "seamLengths")->isVisible() && part(w.second, "switch")->isVisible()), "saying what it sews, with its buttons");
    QWidget* top = part(w.second, "seamHead");
    const QWidget* bar = w.window.attributes()->findChild<QWidget*>("layerHead");
    REQUIRE(bar != nullptr);
    CAPTURE(top->height(), bar->height(), w.card(w.second)->height());
    EXPECT((top->height() == bar->height() && w.card(w.second)->height() <= bar->height() + 2), "one line, as a layer's bar is");
    EXPECT(w.card(w.second)->toolTip().contains("Fold 0°, opens 0°, hold 100 %."), "the tooltip says its numbers");

    const QPoint margin(3, top->height() / 2);
    const auto colourThere = [&] { return top->grab().toImage().pixelColor(margin * top->devicePixelRatio()); };
    top->setAttribute(Qt::WA_UnderMouse, true);
    EXPECT((colourThere() == theme::hoveredBand), "the line is lit from end to end under the pointer");
    top->setAttribute(Qt::WA_UnderMouse, false);

    clickOn(part(w.second, "seamHead"));
    EXPECT((numbers(w.second) == 3), "open, the numbers are fields");
    EXPECT((numbers(w.first) == 0), "the other card stays closed");

    static_cast<QToolButton*>(part(w.second, "switch"))->click();
    w.window.tick();
    EXPECT((!w.doc().get(w.second).on && numbers(w.second) == 3), "made again as it is switched off, it is still open");
    type(static_cast<QLineEdit*>(part(w.second, "seamFold")), "90");
    w.window.tick();
    EXPECT(w.card(w.second)->toolTip().contains("Fold 90°"), "the tooltip says what was typed");

    static_cast<QPushButton*>(part(w.second, "seamName"))->click();  // the name is the line too
    EXPECT((numbers(w.second) == 0), "and a second click closes it");
    clickOn(part(w.second, "seamLengths"));  // and so is a word on it
    EXPECT((numbers(w.second) == 3), "and a third opens it");
}

TEST_CASE("the edge chosen for a Set length from the list keeps its length",
          "[qt]") {
    Table w;
    TableView* table = w.table();
    const PanelId plain = w.panel("plain");
    w.window.select(plain);
    w.window.attributes()->addOperation(session::Offer::SetLength);
    click(table, table->toScreen(between(w.corner(plain, -1, 1), w.corner(plain, 1, 1), 0.5)));
    const OpId added = w.doc().operations(plain).back();
    REQUIRE(std::holds_alternative<SetLength>(w.doc().get(added)));
    EXPECT((asNumber(std::get<SetLength>(w.doc().get(added)).length) == 30.0 && w.width(plain) == 30.0),
           "it starts at the edge's own length");
}

TEST_CASE("a whole ring shows no slit and no corner at its ends; a half ring keeps both sides and four corners",
          "[qt]") {
    Window w;
    Document doc;
    const PanelId whole = doc.add(Panel{.name = "whole"});
    doc.add(whole, RingSector{.innerLength = 70_cm, .sweep = 360_deg, .depth = 20_cm});
    const PanelId half = doc.add(Panel{.name = "half", .at = {100, 0}});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 20_cm});
    w.window.open(std::move(doc), "rings");
    w.window.tick();
    TableView* table = w.window.table();

    // Whether the selected panel's outline colour is painted across the middle of this side.
    const auto lined = [&](PanelId panel, const char* side) {
        w.window.select(panel);
        const Pattern& shape = w.window.session().editor().shapes()[panel];
        const OpRef<RingSector> ring(w.doc().operations(panel).front());
        const Edge& edge = shape.edge(std::string_view(side) == "start" ? ring.startSide() : ring.endSide());
        const QPointF at = table->toScreen(midpoint(shape, edge) + w.doc().get(panel).at);
        const QPointF runs = table->toScreen(shape.vertices[edge.end].position + w.doc().get(panel).at) -
                             table->toScreen(shape.vertices[edge.start].position + w.doc().get(panel).at);
        const QPointF across = QPointF(-runs.y(), runs.x()) / std::hypot(runs.x(), runs.y());
        const QImage picture = table->grab().toImage();
        for (int off = -3; off <= 3; ++off) {
            if (pixelAt(picture, at + across * off) == theme::selected) {
                return true;
            }
        }
        return false;
    };
    EXPECT((!lined(whole, "start") && !lined(whole, "end")), "a whole ring shows no line across it");
    EXPECT((lined(half, "start") && lined(half, "end")), "a half ring keeps both sides");

    w.window.shelf()->action(session::SelectionMode::Corner)->trigger();
    const auto clickCorners = [&](PanelId panel) {
        std::size_t taken = 0;
        for (const Vertex& vertex : w.window.session().editor().shapes()[panel].vertices) {
            w.window.select(panel);
            click(table, table->toScreen(vertex.position + w.doc().get(panel).at));
            taken += w.window.selection().corners.size();
        }
        return taken;
    };
    EXPECT((clickCorners(whole) == 0), "no corner there");
    EXPECT((clickCorners(half) == 4), "four corners");
}

// #340
TEST_CASE(
    "the pencil on a layer's bar renames it in the name's place, in one undo step; its kind stays beside the name, and a layer that uses it says the name",
    "[qt]") {
    Window w;
    const PanelId front = w.panel("front");
    w.window.select(front);
    settle(w);
    const OpId rect = first<Rect>(w.doc(), front);
    const OpId armhole = first<Curve>(w.doc(), front);
    emit w.window.attributes()->layerRenamed(rect, "");
    settle(w);
    const auto part = [&]<class Part>(const char* called, Part*) {
        auto* found = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(rect.value))->findChild<Part*>(called);
        REQUIRE(found != nullptr);
        return found;
    };
    const auto name = [&] { return part("layerName", static_cast<QPushButton*>(nullptr)); };
    const auto box = [&] { return part("layerOwnName", static_cast<QLineEdit*>(nullptr)); };
    const auto pencil = [&] { return part("rename", static_cast<QToolButton*>(nullptr)); };
    const auto typeName = [&](const char* words, Qt::Key last) {
        w.window.activateWindow();
        QApplication::processEvents();
        const int height = name()->parentWidget()->height();
        clickOn(pencil());
        settle(w);
        EXPECT((box()->parentWidget()->height() == height), "the bar keeps its height, so no layer below it moves");
        EXPECT((box()->isVisible() && box()->hasFocus() && !name()->isVisible() && !pencil()->isVisible()),
               "the box is in the name's place, ready to type in");
        QTest::keyClicks(box(), words);
        QTest::keyClick(box(), last);
        settle(w);
        EXPECT((!box()->isVisible() && name()->isVisible() && pencil()->isVisible()), "and the name is back after it");
    };
    EXPECT((!box()->isVisible() && name()->accessibleDescription().isEmpty()),
           "no box until the pencil is clicked, and a layer with no name says its kind once");

    typeName("Front block", Qt::Key_Escape);
    EXPECT((w.doc().name(rect).empty()), "Escape leaves the name as it was");
    typeName("Front block", Qt::Key_Return);
    EXPECT((w.doc().name(rect) == "Front block"), "Enter takes the name");
    EXPECT((name()->accessibleDescription() == "Rectangle" && name()->toolTip().startsWith("Front block (Rectangle)")),
           "its kind stands beside the name and in the tooltip");
    auto* user = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(armhole.value));
    REQUIRE(user != nullptr);
    EXPECT((std::ranges::any_of(user->findChildren<QPushButton*>(),
                                [](const QPushButton* button) { return button->toolTip().contains("of 1. Front block"); })),
           "a layer that uses it says the name");
    w.window.shelf()->undo()->trigger();
    EXPECT((w.doc().name(rect).empty()), "one undo takes the name away");
    settle(w);

    // The mirror is used by no other layer: its card changes for its name alone.
    const OpId mirror = first<Mirror>(w.doc(), front);
    emit w.window.attributes()->layerRenamed(mirror, "Centre front");
    settle(w);
    auto* card = w.window.attributes()->findChild<QWidget*>(QString("layer%1").arg(mirror.value));
    REQUIRE(card != nullptr);
    EXPECT((card->findChild<QPushButton*>("layerName")->toolTip().startsWith("Centre front (")),
           "a name nothing else uses is shown on its card");

    // Not every change comes from a click: the rows are made again under the box.
    clickOn(pencil());
    QTest::keyClicks(box(), "Block");
    emit w.window.attributes()->layerSwitched(armhole, false);
    settle(w);
    EXPECT((!w.doc().enabled(armhole) && w.doc().name(rect) == "Block"), "a name being typed is taken when the rows are made again");
    EXPECT((!box()->isVisible() && name()->toolTip().startsWith("Block (Rectangle)")), "and shown on the new row");
}
