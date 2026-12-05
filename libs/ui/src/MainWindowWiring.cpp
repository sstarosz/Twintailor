// What each part of the window reports, and what that changes.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QElapsedTimer>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <algorithm>
#include <cmath>
#include <new>
#include <variant>

#include "twintailor/core/Text.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/ParametersPanel.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/ValueField.h"
#include "MainWindowShared.h"

namespace twintailor::ui {

void MainWindow::connectParts() {
    // ---- What the user did, and what it changes ----
    connect(shelf_, &Shelf::toolChosen, this, [this](Tool tool) {
        stopPicking();
        // Said first: the table may say more as it takes the tool (Sew several opens a selected seam).
        const bool picking = tool == Tool::Select && drafting_.mode() != session::SelectionMode::Panel;
        say(picking ? QString(hintFor(drafting_.mode())) : QString(nameOf(tool)) + ": " + hintFor(tool));
        useTool(tool);
        // Edges selected: the tool does its work on them at once.
        if (const std::optional<session::Gesture> act = drafting_.onSelectedEdges(session_.editor().shapes())) on(*act);
    });
    connect(shelf_, &Shelf::modeChosen, this, [this](session::SelectionMode mode) { on(session::ChooseMode{mode}); });
    // Undo and redo: what was half done is dropped, and what is shown follows.
    const auto stepped = [this](bool moved) {
        if (!moved) return;
        stopPicking();
        drafting_.forget(session_.document());
        table_->cancel();
        refresh();
    };
    const auto step = [this, stepped](bool (session::Session::*which)(), const QString& what) {
        bool moved = false;
        try {
            moved = (session_.*which)();
        } catch (const std::bad_alloc&) {  // nothing is changed (Editor)
            say("There is not enough memory to " + what + ", so nothing was changed. Close other programs and try again.", true);
        }
        stepped(moved);
    };
    // Edges chosen with a Sew tool are taken back first, one by one.
    connect(shelf_->undo(), &QAction::triggered, this, [this, step] {
        if (!table_->takeBack()) step(&session::Session::undo, "undo");
    });
    connect(shelf_->redo(), &QAction::triggered, this, [step] { step(&session::Session::redo, "redo"); });
    connect(shelf_->simulate(), &QAction::toggled, this, [this](bool on) {
        const bool followed = session_.simulating() == on;  // the button follows the session: the words are not for a hand that paused it
        session_.simulate(on);
        // What a drag on the cloth does changes with Play and Pause.
        if (on && session_.bodyProblem()) say(QString::fromStdString(*session_.bodyProblem()), true);
        else if (on) say(session_.bodyReady() ? playingHint : waitingHint);
        else if (!followed && session_.clothShown()) say("Paused: in 3D, Move (W) moves the selected panel, drape and all; Pull (H) pulls the cloth.");
        else if (helpLine() == playingHint || helpLine() == waitingHint) say({});  // reset, or another garment: no cloth to drag
    });
    connect(shelf_->reset(), &QAction::triggered, this, [this] {
        if (session_.run(session::ResetCloth{})) say("The cloth is reset. Undo (Ctrl+Z) brings it back as it hung.");
        shelf_->simulate()->setChecked(false);
    });
    connect(shelf_->resetSelected(), &QAction::triggered, this, [this] {
        if (session_.run(session::ResetCloth{.panels = selectedPanels()})) {
            say("The cloth of the selected panels is reset; the others keep their drape. Undo (Ctrl+Z) brings it back as it hung.");
            shelf_->simulate()->setChecked(false);
        } else {
            say("The selected panels have no cloth to reset. Simulate first, or select a panel that is draped.", true);
        }
    });
    connect(shelf_, &Shelf::layoutChosen, this, &MainWindow::setViewLayout);
    connect(outliner_, &Outliner::settingChosen, this, &MainWindow::chooseSetting);
    connect(attributes_, &AttributeEditor::groundChosen, this, &MainWindow::setGround);
    connect(attributes_, &AttributeEditor::thicknessTyped, this, [this](const QString& text) {
        onceShown([this, text] {
            ValueField* field = attributes_->thickness();
            if (const std::optional<Expr> value = read(text, Unit::Length, field)) answer(session_.run(session::SetThickness{*value}), field);
        });
    });
    connect(attributes_, &AttributeEditor::thicknessDragged, this, [this](double value, session::DragPhase phase) {
        // A number pulled past a limit stays at it.
        dragField(phase, session::SetThickness{Expr(std::clamp(value, thinnestFabric, thickestFabric))});
    });
    connect(outliner_, &Outliner::panelChosen, this, [this](PanelId panel) { select(panel); });
    connect(outliner_, &Outliner::seamChosen, this, [this](SeamId seam) { selectSeam(seam); });
    connect(table_, &TableView::gestured, this, &MainWindow::on);
    // While an avatar is chosen the 3D view only turns: nothing done in it changes anything.
    connect(space_, &SpaceView::panelClicked, this, [this](std::optional<PanelId> panel) {
        if (!choosing_) select(panel);
    });
    connect(space_, &SpaceView::gestured, this, [this](const session::Gesture& gesture) {
        if (!choosing_) on(gesture);
    });
    connect(space_, &SpaceView::keyed, this, [this](QKeyCombination pressed) {
        if (choosing_) {
            if (pressed == QKeyCombination(Qt::Key_Escape)) stopChoosing();
            return;
        }
        if (pressed == QKeyCombination(Qt::Key_Escape) && session::measuring(drafting_.tool)) {
            if (drafting_.spotsSoFar().empty()) {
                useTool(Tool::Select);
            } else {  // the spots clicked for a tape are given up first
                takeBackTheDrag();
                refresh();
                say(hintFor(drafting_.tool));
            }
            return;
        }
        if (editInSpace(pressed)) return;
        // Keys typed while the 3D view's own window has the focus do not reach
        // the window's shortcuts by themselves.
        const QKeySequence typed(pressed);
        for (QAction* action : findChildren<QAction*>())
            if (action->isEnabled() && action->shortcuts().contains(typed)) {
                action->trigger();
                return;
            }
    });
    connect(space_, &SpaceView::hinted, this, [this](const QString& next) {
        if (!choosing_) say(next);
    });
    connect(space_, &SpaceView::clothPulled, this, [this](PanelId panel, std::uint32_t point, Vec3 to, session::DragPhase phase) {
        // Pulling the cloth by hand changes nothing in the document, only the drape: one undo step.
        if (choosing_ || !session_.document().contains(panel)) return;
        if (phase == session::DragPhase::Begin) pulled_ = session_.begin();
        if (!pulled_) return;
        if (phase == session::DragPhase::End) session_.commit(*pulled_);
        else if (session_.preview(*pulled_, session::PullCloth{panel, point, to}) && phase == session::DragPhase::Begin) refresh();  // there is something to undo
    });
    connect(space_, &SpaceView::clothPressed, this, [this](const render::ClothHit& hit) {
        // The spot keeps its dot through the pull or click that follows; the next frame shows it in both views.
        if (choosing_) return;
        if (const std::optional<Vec2> flat = render::flatOf(session_.shownMesh(), hit)) drafting_.clothSpot = session::ClothSpot{hit.panel, *flat};
    });
    connect(table_, &TableView::told, this, [this](const QString& why) { say(why, true); });
    // Not at once: it may come out of the middle of showing something, whose words it is to follow.
    connect(space_, &SpaceView::told, this, [this](const QString& why) { say(why, true); }, Qt::QueuedConnection);
    connect(table_, &TableView::hinted, this, [this](const QString& next) {
        say(next);
        shelf_->undo()->setEnabled(session_.editor().canUndo() || table_->sewing());  // undo takes chosen edges back
    });
    connect(attributes_, &AttributeEditor::referenceClicked, this, [this](OpId layer, ReferenceId reference) { startPicking(layer, reference); });
    connect(attributes_, &AttributeEditor::operationOffered, this, [this](PanelId panel, session::Offer offer) {
        if (!session_.document().contains(panel)) return;
        // Added as it starts; one that still needs an edge, corner or line shows a problem until it is chosen.
        const auto added = session_.run(session::AddLayer{panel, offer});
        if (!answer(added)) return;
        attributes_->openLayer(added->operation);
        if (added->toChoose) startPicking(added->operation, *added->toChoose);
        if (session_.document().operations(panel).size() == 1) table_->fit();  // a new shape: show it
    });
    connect(table_, &TableView::referencePicked, this, [this](const Reference& reference) {
        const std::optional<Picking> was = picking_;
        stopPicking();
        if (was) answer(session_.run(session::SetReference{was->operation, was->reference, reference}));
    });
    connect(table_, &TableView::choosingDropped, this, [this] {
        stopPicking();
        say({});
    });
    connect(table_, &TableView::pointerAt, this, [this](Vec2 at) {
        pointerAt_->setText(QString::fromStdString("x " + formatValue(at.x, Unit::Length) + "   y " + formatValue(at.y, Unit::Length)));
    });
    connect(table_, &TableView::sewingChanged, this, [this] { showSpace(); });  // the 3D view shows the seam being sewn
    connect(table_, &TableView::painted, this, [this](double milliseconds) {
        frameTimes_.shown(session::FrameTimes::View::Table, static_cast<double>(clock_.nsecsElapsed()) / 1e6);
        frameTimes_.took(session::FrameTimes::Work::TablePainting, milliseconds);
    });
    connect(space_, &SpaceView::drawn, this, [this](double milliseconds) {
        frameTimes_.shown(session::FrameTimes::View::Space, static_cast<double>(clock_.nsecsElapsed()) / 1e6);
        frameTimes_.took(session::FrameTimes::Work::SpaceDrawing, milliseconds);
    });

    connect(parameters_, &ParametersPanel::valueTyped, this, [this](Param parameter, const QString& text) {
        onceShown([this, parameter, text] {
            if (!session_.document().contains(parameter)) return;
            ValueField* field = parameters_->field(parameter);
            if (const std::optional<Expr> value = read(text, session_.document().get(parameter).unit, field))
                answer(session_.run(session::SetField{parameter, *value}), field);
        });
    });
    connect(parameters_, &ParametersPanel::addRequested, this, [this] { answer(session_.run(session::AddParameter{})); });
    connect(parameters_, &ParametersPanel::measurementRenamed, this, [this](MeasurementId measurement, const QString& name) {
        if (session_.document().contains(measurement)) answer(session_.run(session::RenameMeasurement{measurement, name.toStdString()}));
    });
    connect(parameters_, &ParametersPanel::measurementEased, this, [this](MeasurementId measurement, const QString& text) {
        if (!session_.document().contains(measurement)) return;
        // Nothing, a number of cm, or a share.
        double amount = 0.0;
        bool inPercent = false;
        if (!text.isEmpty()) {
            inPercent = text.contains('%');  // a share has its sign; anything else is cm
            const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), inPercent ? Unit::Fraction : Unit::Length, session_.document());
            const std::optional<double> number = std::holds_alternative<Expr>(parsed) ? asNumber(std::get<Expr>(parsed)) : std::nullopt;
            if (!number) {
                say("The ease is a number of cm or a share: 2 cm, -3 %. Type one, or nothing.", true);
                return;
            }
            amount = inPercent ? std::round(*number * 1e8) / 1e6 : *number;  // a share is typed as a fraction of one: -0.03 is -3 %
        }
        answer(session_.run(session::EaseMeasurement{measurement, amount, inPercent}));
    });
    connect(parameters_, &ParametersPanel::lieChosen, this, [this](MeasurementId measurement, TapeLie lie) {
        const Document& doc = session_.document();
        if (!doc.contains(measurement) || !doc.get(measurement).placed() || doc.get(measurement).lie == lie) return;
        answer(session_.run(session::PlaceMeasurement{measurement, doc.get(measurement).spots, lie}));
    });
    connect(parameters_, &ParametersPanel::placeRequested, this, [this](MeasurementId measurement) { on(session::PlaceAgain{measurement}); });
    connect(parameters_, &ParametersPanel::measurementRemoved, this, [this](MeasurementId measurement) {
        if (session_.document().contains(measurement)) answer(session_.run(session::RemoveMeasurement{measurement}));
    });
    connect(parameters_, &ParametersPanel::measurementPointed, this, [this](std::optional<MeasurementId> measurement) {
        litMeasurement_ = measurement;
        showSpace();
    });

    // Dragging a number: the same changes as typing it, one undo step per drag.
    connect(parameters_, &ParametersPanel::valueDragged, this, [this](Param parameter, double value, session::DragPhase phase) {
        if (session_.document().contains(parameter)) dragField(phase, session::SetField{parameter, Expr(value)});
    });
    connect(attributes_, &AttributeEditor::fieldDragged, this, [this](OpId layer, FieldId id, double value, session::DragPhase phase) {
        if (session_.document().contains(layer)) dragField(phase, session::SetField{session::OperationField{layer, id}, Expr(value)});
    });
    connect(attributes_, &AttributeEditor::placeDragged, this, [this](session::PanelField place, double value, session::DragPhase phase) {
        if (session_.document().contains(place.panel)) dragField(phase, session::SetField{place, Expr(value)});
    });
    connect(parameters_, &ParametersPanel::renamed, this, [this](Param parameter, const QString& name) {
        onceShown([this, parameter, wanted = name.toStdString()] {
            if (!session_.document().contains(parameter) || wanted == session_.document().get(parameter).name) return;
            QLineEdit* field = parameters_->nameField(parameter);
            const auto renamed = session_.run(session::RenameParameter{parameter, wanted});
            if (renamed) {
                answer(renamed);
                return;
            }
            say(QString::fromStdString(renamed.error()), true);
            if (field) field->setText(QString::fromStdString(session_.document().get(parameter).name));
        });
    });
    connect(parameters_, &ParametersPanel::removeRequested, this, [this](Param parameter) {
        if (session_.document().contains(parameter)) answer(session_.run(session::RemoveParameter{parameter}));
    });
    connect(outliner_, &Outliner::renamed, this, [this](PanelId panel, const QString& name) {
        if (!session_.document().contains(panel)) return;
        const std::string wanted = name.trimmed().toStdString();
        if (wanted == session_.document().get(panel).name) return;
        const auto renamed = session_.run(session::RenamePanel{panel, wanted});
        if (renamed) {
            answer(renamed);
            return;
        }
        say(QString::fromStdString(renamed.error()), true);
        refresh();  // shows the old name again
    });
    connect(attributes_, &AttributeEditor::layerSwitched, this, [this](OpId layer, bool on) { answer(session_.run(session::SwitchLayer{layer, on})); });
    connect(attributes_, &AttributeEditor::layerOpened, this, [this] { refresh(); });
    // Escape comes back from looking at an earlier step; it is only taken while looking back.
    showAllSteps_ = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    showAllSteps_->setEnabled(false);
    connect(showAllSteps_, &QShortcut::activated, attributes_, &AttributeEditor::showAllSteps);
    connect(attributes_, &AttributeEditor::seamHovered, table_, &TableView::lightSeam);
    // The seam's second side walked from its other end.
    connect(attributes_, &AttributeEditor::seamTurned, this, [this](SeamId seam) {
        if (!session_.document().contains(seam)) return;
        Seam turned = session_.document().get(seam);
        std::ranges::reverse(turned.b);
        for (SeamStretch& stretch : turned.b) stretch = stretch.turned();
        answer(session_.run(session::SetSeam{seam, std::move(turned)}));
    });
    connect(attributes_, &AttributeEditor::seamSwitched, this, [this](SeamId seam, bool on) {
        if (session_.document().contains(seam)) answer(session_.run(session::SwitchSeam{seam, on}));
    });
    connect(attributes_, &AttributeEditor::seamRemoved, this, [this](SeamId seam) {
        if (session_.document().contains(seam)) answer(session_.run(session::RemoveSeam{seam}));
    });
    connect(outliner_, &Outliner::seamDeleteRequested, this, [this](SeamId seam) {
        // One of several selected: they all go, as with Delete on the table.
        if (std::ranges::contains(drafting_.selection.seams, seam)) on(session::DeleteSelection{});
        else if (session_.document().contains(seam)) answer(session_.run(session::RemoveSeam{seam}));
    });
    connect(attributes_, &AttributeEditor::panelReferenceChosen, this, [this](OpId layer, ReferenceId reference, PanelId panel) {
        answer(session_.run(session::SetReference{layer, reference, Reference(panel)}));
    });
    connect(attributes_, &AttributeEditor::cutSideChosen, this, [this](OpId layer, Cut::Side side) {
        answer(session_.run(session::SetCutSide{OpRef<Cut>(layer), side}));
    });
    connect(attributes_, &AttributeEditor::pleatKindChosen, this, [this](OpId layer, Pleats::Kind kind) {
        answer(session_.run(session::SetPleatKind{OpRef<Pleats>(layer), kind}));
    });
    connect(attributes_, &AttributeEditor::lengthKeepingChosen, this, [this](OpId layer, SetLength::Keeping keeping) {
        answer(session_.run(session::SetKeeping{layer, keeping}));
    });
    connect(attributes_, &AttributeEditor::mirrorLastChanged, this, [this](OpId layer, bool last) {
        answer(session_.run(session::SetMirrorLast{OpRef<Mirror>(layer), last}));
    });
    connect(attributes_, &AttributeEditor::instanceMirroredChanged, this, [this](OpId layer, bool mirrored) {
        answer(session_.run(session::SetInstanceMirrored{OpRef<Instance>(layer), mirrored}));
    });
    connect(attributes_, &AttributeEditor::layerMoved, this, [this](OpId layer, std::size_t to) {
        // A layer dragged to where it cannot go is quietly left where it is.
        if (const auto moved = session_.run(session::MoveLayer{layer, to})) answer(moved);
    });
    connect(attributes_, &AttributeEditor::layerRemoved, this, [this](OpId layer) {
        if (viewUntil_ == layer) viewUntil_.reset();
        answer(session_.run(session::RemoveLayer{layer}));
    });
    connect(attributes_, &AttributeEditor::stepViewed, this, [this](std::optional<OpId> layer) {
        // The last step is the panel as it is: that is no looking back.
        if (layer && session_.document().contains(*layer)) {
            const std::vector<OpId> made = session_.document().operations(session_.document().panelOf(*layer));
            if (!made.empty() && made.back() == *layer) layer.reset();
        }
        viewUntil_ = layer;
        table_->cancel();
        say(layer ? "Showing the panel as it was at this step. Nothing is changed on the table until you show all steps again." : QString());
        refresh();
    });
    connect(attributes_, &AttributeEditor::fieldTyped, this, [this](OpId layer, FieldId id, const QString& text) {
        onceShown([this, layer, id, text] { typed(layer, id, text, attributes_->field(layer, id)); });
    });
    connect(table_, &TableView::keepingChosen, this, [this](OpId layer, SetLength::Keeping keeping) {
        if (!session_.document().contains(layer)) return;
        const auto done = session_.run(drafting_.typingIn(session_),
                                       session::SetKeeping{layer, keeping, session::Grows::InPlaceUnlessSewn});
        if (!done) table_->showLengthProblem(QString::fromStdString(done.error()));
        // The anchor shown is the one the document has, whether or not the change was taken.
        const SetLength::Keeping now = std::get<SetLength>(session_.document().get(layer)).keeping;
        table_->showKeeping(now);
        say(endsSaid(now) + ". Enter applies, Esc cancels.", !done);
        refresh();
    });
    connect(table_, &TableView::lengthEdited, this, [this](OpId layer, FieldId id, const QString& text) { previewLength(layer, id, text); });
    connect(table_, &TableView::lengthCommitted, this, [this](OpId layer, FieldId id, const QString& text) {
        previewLength(layer, id, text);  // what is in the field, if it was not shown yet
        drafting_.commitTyping(session_);
        say({});
    });
    connect(table_, &TableView::lengthCancelled, this, [this] { cancelLength(); });
    // A length just named is given the name asked for in the same undo step, or keeps the one it has.
    connect(table_, &TableView::nameChosen, this, [this](Param parameter, const QString& name) {
        if (session_.document().contains(parameter)) {
            const auto done = session_.run(drafting_.typingIn(session_), session::RenameParameter{parameter, name.toStdString()});
            if (!done) {
                table_->showNameProblem(QString::fromStdString(done.error()));
                return;
            }
        }
        table_->closeName();
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(table_, &TableView::nameKept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
    });
    // Pleats just added are set on their card in the same undo step: kept as they are, or taken back whole.
    const PleatsCard* pleats = table_->pleatsCard();
    connect(pleats, &PleatsCard::edited, this, [this](FieldId id, const QString& text) { setPleats(id, text); });
    connect(pleats, &PleatsCard::kindChosen, this, [this](Pleats::Kind kind) { setPleatKind(kind); });
    connect(pleats, &PleatsCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(pleats, &PleatsCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    connect(attributes_, &AttributeEditor::placeTyped, this, [this](session::PanelField place, const QString& text) {
        onceShown([this, place, text] {
            const auto* inSpace = std::get_if<session::SpaceField>(&place.field);
            typed(place, text, inSpace ? attributes_->spaceField(*inSpace) : attributes_->tableField(std::get<session::TableField>(place.field)));
        });
    });
    connect(outliner_, &Outliner::copyRequested, this, [this](PanelId panel) { on(session::AddBeside{panel, session::Follow::Copy}); });
    // Instances and their seams are made for every selected panel; the rest of the shelf acts on the shown one.
    connect(shelf_, &Shelf::instanceRequested, this, [this] { on(session::DuplicateSelection{session::Follow::Instance}); });
    connect(shelf_, &Shelf::mirroredInstanceRequested, this, [this] { on(session::DuplicateSelection{session::Follow::MirroredInstance}); });
    connect(shelf_, &Shelf::sewAsSourceRequested, this, [this] { on(session::SewAsSource{}); });
    connect(shelf_, &Shelf::bakeRequested, this, [this] {
        const std::optional<PanelId> panel = drafting_.selection.panel;
        if (!panel) return;
        const auto baked = session_.run(session::BakePanel{*panel});
        if (!baked) {
            say(QString::fromStdString(baked.error()));
            return;
        }
        say(QString("Baked %1 formula%2 into numbers.").arg(baked->replaced).arg(baked->replaced == 1 ? "" : "s"));
        refresh();
    });
    connect(shelf_, &Shelf::placeFromTableRequested, this, [this] {
        if (const std::optional<PanelId> selected = drafting_.selection.panel) answer(session_.run(session::PlaceFromTable{*selected}));
    });
    connect(outliner_, &Outliner::baseOnlyChanged, this, [this](PanelId panel, bool baseOnly) {
        if (session_.document().contains(panel)) answer(session_.run(session::SetConstruction{panel, baseOnly}));
    });
    connect(outliner_, &Outliner::deleteRequested, this, [this](PanelId panel) {
        on(session::DeletePanel{panel});
    });

    connect(attributes_, &AttributeEditor::particleDistanceTyped, this, [this](PanelId panel, const QString& text) {
        onceShown([this, panel, text] {
            if (!session_.document().contains(panel)) return;
            ValueField* field = selected() == panel ? attributes_->particleDistance() : nullptr;  // by now it may show another panel's
            if (const std::optional<Expr> value = read(text, Unit::Length, field)) answer(session_.run(session::SetParticleDistance{panel, *value}), field);
        });
    });
    connect(attributes_, &AttributeEditor::particleDistanceDragged, this, [this](PanelId panel, double value, session::DragPhase phase) {
        if (!session_.document().contains(panel)) return;
        // A number pulled past a limit stays at it.
        dragField(phase, session::SetParticleDistance{panel, Expr(std::clamp(value, finestParticleDistance, coarsestParticleDistance))});
    });
    connect(outliner_, &Outliner::bodyShownChanged, this, &MainWindow::showBody);
    connect(outliner_, &Outliner::bodySeeThroughChanged, this, &MainWindow::showBodySeeThrough);
    connect(outliner_, &Outliner::panelShownChanged, this, [this](PanelId panel, bool shown) {
        session_.setPanelShown(panel, shown);
        tick();
    });
    connect(outliner_, &Outliner::panelActiveChanged, this, [this](PanelId panel, bool active) {
        session_.setPanelActive(panel, active);
        tick();
    });
    connect(outliner_, &Outliner::seamShownChanged, this, [this](SeamId seam, bool shown) {
        session_.setSeamShown(seam, shown);
        tick();
    });
}

} // namespace twintailor::ui
