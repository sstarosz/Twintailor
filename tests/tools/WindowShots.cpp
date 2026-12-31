// Pictures of the window, made without a screen: each card on the table, as
// it opens and after one of its numbers is pulled far, and the Developer dock
// while seams close and when they are shut, saved as PNG files to
// look at a change of the window by eye. It checks nothing; a run of one scene is a
// test that the program still works.
//
//   twintailor_window_shots <folder> [scene]   the one scene of that name, or all
//
// It runs the real window on Qt's off-screen platform with the system's fonts,
// so nothing shows on the screen, and the mouse is moved only inside the
// program.

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QThread>
#include <QToolButton>
#include <QTreeWidgetItemIterator>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

#include "twintailor/core/Document.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Tools.h"
#include "twintailor/ui/Application.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/CreaseCard.h"
#include "twintailor/ui/DartCard.h"
#include "twintailor/ui/LengthCard.h"
#include "twintailor/ui/MainWindow.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/PleatsCard.h"
#include "twintailor/ui/PointCard.h"
#include "twintailor/ui/ShapeCard.h"
#include "twintailor/ui/Shelf.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

using namespace twintailor;
using namespace twintailor::ui;

namespace {

void send(QWidget* widget,
          QEvent::Type type,
          QPointF at,
          Qt::MouseButton button,
          Qt::MouseButtons held) {
    QMouseEvent event(type, at, widget->mapToGlobal(at), button, held, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
}

void click(QWidget* widget,
           QPointF at) {
    send(widget, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
    send(widget, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
}

void doubleClick(QWidget* widget,
                 QPointF at) {
    click(widget, at);
    send(widget, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
    send(widget, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
}

// The mouse moved sideways in steps while its button is held on a field: the
// pointer goes with it, unless the field hides it and holds it still.
void pull(QWidget& field,
          double pixels) {
    QPoint pointer = field.mapToGlobal(QPoint(10, field.height() / 2));
    QCursor::setPos(field.screen(), pointer);
    const auto at = [&](QEvent::Type type, QPoint global, Qt::MouseButton button, Qt::MouseButtons held) {
        QMouseEvent event(type, field.mapFromGlobal(QPointF(global)), QPointF(global), button, held, Qt::NoModifier);
        QApplication::sendEvent(&field, &event);
    };
    at(QEvent::MouseButtonPress, pointer, Qt::LeftButton, Qt::LeftButton);
    for (int step = 0; step < 20; ++step) {
        const QPoint to = pointer + QPoint(static_cast<int>(std::lround(pixels / 20.0)), 0);
        at(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        pointer = field.cursor().shape() == Qt::BlankCursor ? QCursor::pos() : to;
    }
    at(QEvent::MouseButtonRelease, pointer, Qt::LeftButton, Qt::NoButton);
}

struct Shots {
    MainWindow& window;
    QDir folder;
    std::string only;  // empty: every scene
    int saved = 0;

    void settle() {
        window.tick();
        for (int i = 0; i < 5; ++i) {
            QApplication::processEvents();
        }
    }
    void save(const QString& name) {
        settle();
        const QString file = folder.filePath(name + ".png");
        if (window.grab().save(file)) {
            ++saved;
        }
        std::printf("%s\n", file.toLocal8Bit().constData());
        std::fflush(stdout);
    }
    // A panel of its own, its document opened in the window.
    PanelId open(const std::function<void(Document&, PanelId)>& made) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "front"});
        made(doc, panel);
        window.open(std::move(doc), "shots");
        settle();
        return panel;
    }
    void choose(Tool tool) {
        window.shelf()->action(tool)->trigger();
        settle();
    }
    // One case: what goes wrong in it is said, and the next goes on.
    void scene(const char* name,
               const std::function<void()>& made) const {
        if (!only.empty() && only != name) {
            return;
        }
        try {
            made();
        } catch (const std::exception& error) {
            std::fprintf(stderr, "The %s could not be shown: %s\n", name, error.what());
        }
    }
    // Until the cloth has moved for so many seconds, or rests.
    void play(double seconds) {
        window.shelf()->simulate()->setChecked(true);
        const auto enough = [&] {
            const session::Session& session = window.session();
            return session.cloth() && (session.cloth()->motion.seconds >= seconds ||
                                       (session.status() && session.status()->activity == session::Activity::Resting));
        };
        for (int i = 0; i < 60'000 && !enough(); ++i) {
            window.tick();
            QThread::msleep(1);
        }
        window.shelf()->simulate()->setChecked(false);
        for (int i = 0; i < 60; ++i) {  // the numbers of the Developer dock are read a few times a second
            window.tick();
            QThread::msleep(16);
        }
        settle();
    }
    // The card as it opened, then with its first number pulled far to the right.
    void card(QWidget& card,
              const QString& name) {
        save(name);
        if (auto* first = card.findChild<ValueField*>()) {
            pull(*first, 3000.0);
            save(name + "-pulled-far");
        }
    }
};

}  // namespace

int main(int argc,
         char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Give the folder to save the pictures in: twintailor_window_shots <folder>\n");
        return 2;
    }
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    // The off-screen platform has no fonts of its own: without the system's, every letter is a box.
    if (!qEnvironmentVariableIsSet("QT_QPA_FONTDIR")) {
        qputenv("QT_QPA_FONTDIR", "C:/Windows/Fonts");
    }
    Application app(argc, argv);
    theme::apply(app);
    const QString where = QString::fromLocal8Bit(argv[1]);
    if (!QDir().mkpath(where)) {
        std::fprintf(stderr, "The folder %s cannot be made: give another.\n", argv[1]);
        return 1;
    }
    MainWindow window;
    window.resize(1900, 1000);
    window.show();
    Shots shots{window, QDir(where), argc > 2 ? argv[2] : ""};
    TableView& table = *window.table();

    shots.scene("pleats", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 33_cm, .height = 45_cm}); });
        shots.choose(Tool::Pleats);
        click(&table, table.toScreen({16.5, 45.0}));
        shots.card(*table.pleatsCard(), "pleats");
    });
    shots.scene("dart on an edge", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 40_cm, .height = 50_cm}); });
        shots.choose(Tool::Dart);
        click(&table, table.toScreen({10.0, 0.0}));
        shots.card(*table.dartCard(), "dart-on-an-edge");
    });
    shots.scene("dart inside", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 40_cm, .height = 50_cm}); });
        window.select(window.session().document().panels().front());
        shots.choose(Tool::Dart);
        click(&table, table.toScreen({10.0, 20.0}));  // a click inside the panel puts a dart there, with a tail
        shots.card(*table.dartCard(), "dart-inside");
    });
    shots.scene("circle", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 20_cm, .height = 20_cm}); });
        shots.choose(Tool::Circle);
        const QPointF centre = table.toScreen({10.0, 12.0});  // over the panel, where the view is
        send(&table, QEvent::MouseButtonPress, centre, Qt::LeftButton, Qt::LeftButton);
        send(&table, QEvent::MouseMove, table.toScreen({16.0, 12.0}), Qt::NoButton, Qt::LeftButton);
        send(&table, QEvent::MouseButtonRelease, table.toScreen({16.0, 12.0}), Qt::LeftButton, Qt::NoButton);
        table.shapeCard()->diameterButton()->click();  // the diameter marked across the circle
        shots.card(*table.shapeCard(), "circle");
    });
    shots.scene("ring", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 20_cm, .height = 20_cm}); });
        shots.choose(Tool::Ring);
        send(&table, QEvent::MouseButtonPress, table.toScreen({10.0, 16.0}), Qt::LeftButton, Qt::LeftButton);
        send(&table, QEvent::MouseMove, table.toScreen({18.0, 16.0}), Qt::NoButton, Qt::LeftButton);
        send(&table, QEvent::MouseButtonRelease, table.toScreen({18.0, 16.0}), Qt::LeftButton, Qt::NoButton);
        shots.card(*table.shapeCard(), "ring");
    });
    shots.scene("crease", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 30_cm, .height = 40_cm}); });
        shots.choose(Tool::Line);
        click(&table, table.toScreen({15.0, 0.0}));
        click(&table, table.toScreen({15.0, 40.0}));
        shots.choose(Tool::Crease);
        click(&table, table.toScreen({15.0, 20.0}));
        shots.card(*table.creaseCard(), "crease");
    });
    shots.scene("crease colours", [&] {
        // Five creases from a full turn to the front, which opens, to a full turn to the back, on the panel as it is and
        // selected, where they lie on the amber.
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 60_cm, .height = 40_cm}); });
        constexpr std::array<double, 5> angles{180.0, 90.0, 20.0, -90.0, -180.0};
        for (std::size_t i = 0; i < angles.size(); ++i) {
            const double x = 10.0 * static_cast<double>(i + 1);
            shots.choose(Tool::Line);
            click(&table, table.toScreen({x, 0.0}));
            click(&table, table.toScreen({x, 40.0}));
            shots.choose(Tool::Crease);
            click(&table, table.toScreen({x, 20.0}));
            ValueField& angle = *table.creaseCard()->angleField();
            angle.setText(fieldText(angles.at(i), Unit::Angle));
            if (i == 0) {
                table.creaseCard()->opensField()->setText(
                    fieldText(20.0, Unit::Angle));  // the first opens: 180° − 20° = 160° at its other end
            }
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(&angle, &enter);
            shots.settle();
        }
        shots.choose(Tool::Select);
        window.select(std::nullopt);
        shots.save("crease-colours");
        window.select(window.session().document().panels().front());
        shots.save("crease-colours-selected");
    });
    shots.scene("point", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 30_cm, .height = 40_cm}); });
        shots.choose(Tool::Point);
        click(&table, table.toScreen({30.0, 20.0}));
        shots.choose(Tool::Select);
        doubleClick(&table, table.toScreen({30.0, 20.0}));  // a point opens its card on a double-click
        shots.card(*table.pointCard(), "point");
    });
    shots.scene("line", [&] {
        // One line highest near its start and one an arc, with their numbers; then one selected, its ends to be dragged.
        shots.open([](Document& doc, PanelId panel) {
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 50_cm, .height = 40_cm});
            doc.add(panel,
                    LineBetween{.from = rect.topLeft(), .to = rect.topRight(), .toOffset = {0_cm, -10_cm}, .bulge = 8_cm, .bulgeAt = 0.25});
            doc.add(panel, LineBetween{.from = rect.bottomLeft(),
                                       .fromOffset = {5_cm, 12_cm},
                                       .to = rect.bottomRight(),
                                       .toOffset = {-5_cm, 12_cm},
                                       .bulge = 4_cm});
        });
        shots.choose(Tool::Select);
        window.select(window.session().document().panels().front());
        shots.save("line-curves");
        window.shelf()->action(session::SelectionMode::Edge)->trigger();
        click(&table, table.toScreen({25.0, 8.0}));
        shots.save("line-selected");
        window.shelf()->action(session::SelectionMode::Panel)->trigger();
    });
    shots.scene("length", [&] {
        shots.open([](Document& doc, PanelId panel) { doc.add(panel, Rect{.width = 30_cm, .height = 40_cm}); });
        shots.choose(Tool::Select);
        window.select(window.session().document().panels().front());
        doubleClick(&table, table.toScreen({15.0, 0.0}));
        shots.card(*table.lengthCard(), "length");
    });

    shots.scene("layer names", [&] {
        // The layers of the T-shirt sample, named for what they are for with their kinds beside them, then one renamed.
        for (const session::Sample& sample : session::samples()) {
            if (std::string(sample.name).contains("T-shirt body")) {
                window.open(sample.build(), "shots");
            }
        }
        window.select(window.session().document().panels().front());
        shots.save("layer-names");
        window.attributes()->findChild<QToolButton*>("rename")->click();
        shots.save("layer-being-renamed");
    });

    shots.scene("tapes", [&] {
        // The stockings sample: the leg's measurements, faint where the stocking lies over them; then one hidden with its eye.
        for (QAction* sample : window.findChildren<QAction*>()) {
            if (sample->text().contains("stocking", Qt::CaseInsensitive)) {
                sample->trigger();
                break;
            }
        }
        shots.settle();
        const std::vector<MeasurementId> measurements = window.session().document().measurements();
        if (measurements.empty()) {
            throw std::runtime_error("the sample with the leg's measurements did not open");
        }
        for (int i = 0; i < 400 && window.session().loadingAvatar(); ++i) {
            window.tick();
        }
        window.outliner()->topLevelItem(5)->setExpanded(true);
        shots.save("tapes");
        emit window.outliner()->measurementShownChanged(measurements.back(), false);
        shots.save("tapes-one-hidden");
        // As it was opened, so that the next sample does not ask about unsaved work.
        emit window.outliner()->measurementShownChanged(measurements.back(), true);
    });

    shots.scene("window", [&] {
        // The picture of the README (docs/images/window.png): a sample sewn and draped on its avatar.
        for (QAction* sample : window.findChildren<QAction*>()) {
            if (sample->text().contains("14. Fitted shirt and trousers")) {
                sample->trigger();
                break;
            }
        }
        shots.settle();
        for (int i = 0; i < 400 && window.session().loadingAvatar(); ++i) {
            window.tick();
        }
        shots.play(8.0);
        window.space()->frame();
        // The table on the back, and out until its neighbours show too.
        window.select(window.session().document().panels().at(1));
        shots.settle();
        QKeyEvent f(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
        QApplication::sendEvent(&table, &f);
        window.select(std::nullopt);
        const QPointF middle(table.width() / 2.0, table.height() / 2.0);
        for (int i = 0; i < 4; ++i) {
            QWheelEvent out(middle, table.mapToGlobal(middle), {}, QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&table, &out);
        }
        shots.save("window");
    });

    shots.scene("fabrics", [&] {
        // The pleated skirt sewn and draped, its red pleat's fabric chosen.
        window.openSample(10);  // not from the menu, which asks about the unsaved work of the scene before
        shots.settle();
        for (int i = 0; i < 400 && window.session().loadingAvatar(); ++i) {
            window.tick();
        }
        shots.play(6.0);
        window.space()->frame();
        window.chooseSetting(window.session().document().fabrics().back());
        shots.save("fabrics");
        const Document& doc = window.session().document();
        const std::vector<PanelId> panels = doc.panels();
        window.select(*std::ranges::find(panels, "red pleat", [&](PanelId panel) { return doc.get(panel).name; }));
        shots.save("fabric of a panel");
    });

    shots.scene("grain", [&] {
        // The fitted shirt and trousers: the collar's grain runs along it, and the denim's numbers.
        window.openSample(13);
        shots.settle();
        window.findChild<QAction*>("tableGrain")->trigger();
        const Document& doc = window.session().document();
        const std::vector<PanelId> panels = doc.panels();
        window.select(*std::ranges::find(panels, "collar", [&](PanelId panel) { return doc.get(panel).name; }));
        QKeyEvent closer(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
        QApplication::sendEvent(window.table(), &closer);
        shots.save("grain");
        window.findChild<QAction*>("tableGrain")->trigger();
        window.chooseSetting(doc.fabrics().back());
        shots.save("fabric stretch");
    });

    shots.scene("freeze", [&] {
        // The school uniform a garment at a time: the shirt draped alone and frozen, then the skirt sewn over it. No jacket.
        window.openSample(14);
        shots.settle();
        const Document& doc = window.session().document();
        const auto shown = [&](PanelId panel, bool on) {
            emit window.outliner()->panelActiveChanged(panel, on);
            emit window.outliner()->panelShownChanged(panel, on);
        };
        const auto of = [&](PanelId panel, const char* garment) { return doc.get(panel).name.contains(garment); };
        std::vector<PanelId> shirt;
        std::vector<PanelId> skirt;
        for (const PanelId panel : doc.panels()) {
            if (!of(panel, "jacket")) {
                (of(panel, "skirt") || of(panel, "waistband") ? skirt : shirt).push_back(panel);
            }
            shown(panel, std::ranges::contains(shirt, panel));
        }
        for (int i = 0; i < 400 && window.session().loadingAvatar(); ++i) {
            window.tick();
        }
        const auto playUntil = [&](double time) { shots.play(time); };
        playUntil(4.0);
        window.space()->frame();
        for (const PanelId panel : shirt) {
            emit window.outliner()->panelFrozenChanged(panel, true);
        }
        window.select(shirt.front());
        shots.settle();
        QKeyEvent f(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
        QApplication::sendEvent(&table, &f);
        window.select(std::nullopt);
        shots.save("freeze-1-shirt-frozen");
        window.select(shirt.front());
        shots.save("freeze-selected");
        Outliner& rows = *window.outliner();
        for (QTreeWidgetItemIterator row(&rows); *row; ++row) {
            if ((*row)->text(0) == "skirt front") {
                const QPointF flake(rows.columnViewportPosition(Outliner::freezeColumn) + 10.0, rows.visualItemRect(*row).center().y());
                send(rows.viewport(), QEvent::MouseMove, flake, Qt::NoButton, Qt::NoButton);
            }
        }
        shots.save("freeze-hover");
        window.select(std::nullopt);
        for (const PanelId panel : skirt) {
            shown(panel, true);
        }
        playUntil(8.0);
        shots.save("freeze-2-skirt-over-it");
    });

    shots.scene("particle distance", [&] {
        // Every panel of the T-shirt selected with a box, their cloth mesh drawn, and one distance given to them all.
        window.openSample(8);
        shots.settle();
        for (int i = 0; i < 400 && window.session().loadingAvatar(); ++i) {
            window.tick();
        }
        window.select(std::nullopt);
        window.shelf()->mesh()->setChecked(true);
        send(&table, QEvent::MouseButtonPress, {2, 2}, Qt::LeftButton, Qt::LeftButton);
        const QPointF end(table.width() - 3, table.height() - 3);
        send(&table, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        send(&table, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
        const auto sections = window.attributes()->findChildren<QPushButton*>("sectionHeader");
        const auto turn = [&] {
            for (QPushButton* header : sections) {
                if (header->text().endsWith("Particles") || header->text().endsWith("Seams")) {
                    header->click();
                }
            }
        };
        turn();  // Particles opened, the long list of seams closed
        shots.save("particle-distance-2-cm");
        const std::vector<PanelId> chosen = window.selection().panels();
        const PanelId shown = *window.selection().panel;
        // One panel finer and one between, then all of them selected again: the field shows the range.
        window.select(chosen.front());
        emit window.attributes()->particleDistanceTyped(chosen.front(), "1");
        window.select(chosen[1]);
        emit window.attributes()->particleDistanceTyped(chosen[1], "1.5");
        window.select(std::nullopt);
        send(&table, QEvent::MouseButtonPress, {2, 2}, Qt::LeftButton, Qt::LeftButton);
        send(&table, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
        send(&table, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
        shots.save("particle-distance-differs");
        emit window.attributes()->particleDistanceTyped(shown, "1");
        shots.save("particle-distance-1-cm");
        turn();
        window.shelf()->mesh()->setChecked(false);
    });

    shots.scene("developer", [&] {
        // Four sheets sewn to each other in a row, the first two frozen: View > Developer while the seams close, and when
        // they are shut. The seam between the two frozen ones waits.
        Document doc;
        std::vector<PanelId> sheets;
        std::vector<OpRef<Rect>> rects;
        for (const double x : {-60.0, -29.0, 2.0, 40.0}) {
            sheets.push_back(doc.add(Panel{.name = std::format("sheet {}", sheets.size() + 1)}));
            rects.push_back(doc.add(sheets.back(), Rect{.width = 25_cm, .height = 30_cm}));
            doc.arrange(sheets.back(), Arrangement{.placed = true, .at = {x, 100, 0}});
        }
        for (std::size_t i = 0; i + 1 < sheets.size(); ++i) {
            doc.add(Seam{.a = {SeamStretch::whole({sheets[i], rects[i].right()})},
                         .b = {SeamStretch::whole({sheets[i + 1], rects[i + 1].left()}, false)}});
        }
        doc.setSimulationMode(sheets[0], SimulationMode::Frozen);
        doc.setSimulationMode(sheets[1], SimulationMode::Frozen);
        window.open(std::move(doc), "shots");
        shots.settle();
        window.findChild<QAction*>("showDeveloper")->trigger();
        auto* watch = window.findChild<QComboBox*>("watch");
        watch->setCurrentIndex(static_cast<int>(render::ClothColouring::Seams));
        emit watch->activated(watch->currentIndex());
        shots.play(0.1);
        window.space()->frame();
        shots.save("developer-seams-closing");
        shots.play(3.0);
        shots.save("developer-seams-shut");
        window.findChild<QAction*>("showDeveloper")->trigger();
    });

    std::printf("%d pictures saved.\n", shots.saved);
    return shots.saved > 0 ? 0 : 1;
}
