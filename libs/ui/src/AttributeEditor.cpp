// The editor put together, with the panel's numbers: its place, and how fine its
// cloth is. Its seams, its layers and the dragging of a layer have a file each.

#include "twintailor/ui/AttributeEditor.h"

#include <QApplication>
#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>
#include <array>

#include "twintailor/ui/ValueField.h"
#include "Icons.h"
#include "Section.h"

namespace twintailor::ui {

namespace {

// A name before what it names, quieter than it.
QLabel* quietLabel(const QString& words, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setStyleSheet(theme::textColour(theme::quiet));
    return label;
}

} // namespace

AttributeEditor::AttributeEditor(QWidget* parent) : QScrollArea(parent) {
    setObjectName("attributeEditor");
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    page_ = new QWidget(this);
    auto* column = new QVBoxLayout(page_);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);

    // A number of the panel's place, and where it stands among its section's rows.
    struct Number {
        std::variant<session::TableField, session::SpaceField> field;
        const char* tip = nullptr;
        Unit unit{};
        int row = 0, place = 0;
    };
    // As in Maya: one row per attribute, its name on the left and its numbers side by side, without
    // saying which axis each is (the tooltip does). A pull sideways changes half a centimetre or a
    // degree a pixel.
    const auto placeSection = [&](const char* title, std::initializer_list<const char*> names, std::initializer_list<Number> numbers,
                                  std::vector<ValueField*>& made) {
        auto* section = new Section(title, page_);
        auto* grid = new QGridLayout(section->content());
        grid->setContentsMargins(8, 6, 8, 6);
        grid->setSpacing(4);
        int row = 0;
        for (const char* name : names) grid->addWidget(quietLabel(name, section->content()), row++, 0);
        for (int place = 1; place <= 3; ++place) grid->setColumnStretch(place, 1);
        for (const Number& number : numbers) {
            auto* field = new ValueField(number.unit, section->content());
            field->setToolTip(number.tip);
            grid->addWidget(field, number.row, 1 + number.place);
            made.push_back(field);
            field->setDragStep(number.unit == Unit::Length ? 0.5 : 1.0);
            connect(field, &ValueField::typed, this, [this, which = number.field](const QString& text) {
                if (panel_) emit placeTyped({*panel_, which}, text);
            });
            connect(field, &ValueField::dragged, this, [this, which = number.field](double value, session::DragPhase phase) {
                if (panel_) emit placeDragged({*panel_, which}, value, phase);
            });
        }
        section->setOpen(false);
        column->addWidget(section);
        return section;
    };
    // Lengths in cm, turns in degrees. Each section's numbers are in the order of its fields.
    using session::SpaceField;
    spaceSection_ = placeSection("In space", {"Position", "Rotation", "Wrap"},
                                 {{SpaceField::X, "x", Unit::Length, 0, 0}, {SpaceField::Y, "y", Unit::Length, 0, 1}, {SpaceField::Z, "z", Unit::Length, 0, 2},
                                  {SpaceField::Turn, "Turn (about y)", Unit::Angle, 1, 0}, {SpaceField::Tilt, "Tilt", Unit::Angle, 1, 1},
                                  {SpaceField::Roll, "Roll", Unit::Angle, 1, 2}, {SpaceField::Wrap, "Wrap", Unit::Angle, 2, 0}},
                                 space_);
    using session::TableField;
    tableSection_ = placeSection("On the table", {"Position", "Rotation"},
                                 {{TableField::X, "x", Unit::Length, 0, 0}, {TableField::Y, "y", Unit::Length, 0, 1}, {TableField::Angle, "Angle", Unit::Angle, 1, 0}},
                                 table_);

    // How fine this panel's cloth is. What the mesh came to is shown beneath.
    particlesSection_ = new Section("Particles", page_);
    auto* particles = new QGridLayout(particlesSection_->content());
    particles->setContentsMargins(8, 6, 8, 6);
    particles->setSpacing(4);
    particles->addWidget(quietLabel("Distance", particlesSection_->content()), 0, 0);
    distance_ = new ValueField(Unit::Length, particlesSection_->content());
    distance_->setObjectName("particleDistance");
    distance_->setToolTip("Roughly how far apart this panel's cloth particles are. Smaller is finer and slower. Where a seam joins panels of different distances, the finer one is used.");
    distance_->setDragStep(0.05);
    particles->addWidget(distance_, 0, 1);
    particles->setColumnStretch(1, 1);
    connect(distance_, &ValueField::typed, this, [this](const QString& text) {
        if (panel_) emit particleDistanceTyped(*panel_, text);
    });
    connect(distance_, &ValueField::dragged, this, [this](double value, session::DragPhase phase) {
        if (panel_) emit particleDistanceDragged(*panel_, value, phase);
    });
    meshCounts_ = quietLabel({}, particlesSection_->content());
    meshCounts_->setObjectName("meshCounts");
    // Cut off at the dock's edge: long counts do not widen the editor, which would move what is in it.
    meshCounts_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    particles->addWidget(meshCounts_, 1, 0, 1, 2);
    particlesSection_->setOpen(false);
    column->addWidget(particlesSection_);

    // The simulation's own settings, shown when its row is chosen in the Outliner.
    simulationSection_ = new Section("Simulation", page_);
    auto* simulation = new QGridLayout(simulationSection_->content());
    simulation->setContentsMargins(8, 6, 8, 6);
    simulation->setSpacing(4);
    simulation->addWidget(quietLabel("Ground", simulationSection_->content()), 0, 0);
    ground_ = new QCheckBox(simulationSection_->content());
    ground_->setObjectName("groundOn");
    ground_->setToolTip("The cloth rests on the floor, y = 0. Off, it goes through it, as a sock goes under a foot, and still stops far below.");
    simulation->addWidget(ground_, 0, 1);
    simulation->setColumnStretch(1, 1);
    connect(ground_, &QCheckBox::clicked, this, &AttributeEditor::groundChosen);
    simulationSection_->setVisible(false);
    column->addWidget(simulationSection_);

    // The fabric's, shown when its row is chosen in the Outliner.
    fabricSection_ = new Section("Fabric", page_);
    auto* fabric = new QGridLayout(fabricSection_->content());
    fabric->setContentsMargins(8, 6, 8, 6);
    fabric->setSpacing(4);
    fabric->addWidget(quietLabel("Thickness", fabricSection_->content()), 0, 0);
    thickness_ = new ValueField(Unit::Length, fabricSection_->content());
    thickness_->setObjectName("fabricThickness");
    thickness_->setToolTip("How thick the fabric is: 1 mm is a cotton shirting, 3 mm a wool coating. The 3D view draws the cloth this thick; "
                           "layers of cloth that touch, and the layers of pressed pleats, lie this far apart.");
    thickness_->setDragStep(0.01);
    fabric->addWidget(thickness_, 0, 1);
    fabric->setColumnStretch(1, 1);
    connect(thickness_, &ValueField::typed, this, &AttributeEditor::thicknessTyped);
    connect(thickness_, &ValueField::dragged, this, &AttributeEditor::thicknessDragged);
    fabricSection_->setVisible(false);
    column->addWidget(fabricSection_);

    seamsSection_ = new Section("Seams", page_);
    seamRows_ = new QVBoxLayout(seamsSection_->content());
    seamRows_->setContentsMargins(8, 6, 8, 6);
    seamRows_->setSpacing(6);
    column->addWidget(seamsSection_);

    // The layers come last: they are what grows as the panel is worked on.
    layersSection_ = new Section("Layers", page_);
    auto* layersColumn = new QVBoxLayout(layersSection_->content());
    layersColumn->setContentsMargins(0, 0, 0, 0);
    layersColumn->setSpacing(0);
    // Operations that have no tool, or that are easier to add from a list: a
    // shape for an empty panel, then changes to it.
    auto* add = new QToolButton(layersSection_->content());
    add->setObjectName("addOperation");
    add->setText("Add operation");
    add->setIcon(icon(Icon::Plus));
    add->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    add->setAutoRaise(true);
    add->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(add);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        for (const session::Offered& offer : offers_) {
            const QAction* action = menu->addAction(QString(offer.name) + "   —   " + offer.hint);
            const session::Offer which = offer.offer;
            connect(action, &QAction::triggered, this, [this, which] { addOperation(which); });
        }
    });
    add->setMenu(menu);
    layersColumn->addWidget(add, 0, Qt::AlignLeft);
    // The layers scroll on their own, so that a long list does not push the rest away.
    layerScroll_ = new QScrollArea(layersSection_->content());
    layerScroll_->setObjectName("layerScroll");
    layerScroll_->setWidgetResizable(true);
    layerScroll_->setFrameShape(QFrame::NoFrame);
    layerScroll_->setMinimumHeight(240);
    layerPage_ = new QWidget(layerScroll_);
    auto* pageColumn = new QVBoxLayout(layerPage_);
    pageColumn->setContentsMargins(4, 6, 4, 6);
    pageColumn->setSpacing(0);
    layerRows_ = new QVBoxLayout();
    layerRows_->setContentsMargins(0, 0, 0, 0);
    layerRows_->setSpacing(8);
    pageColumn->addLayout(layerRows_);
    pageColumn->addStretch(1);
    layerScroll_->setWidget(layerPage_);
    layersColumn->addWidget(layerScroll_, 1);
    column->addWidget(layersSection_, 1);
    column->addStretch();  // takes what is left while the layers are closed
    setWidget(page_);
}

void AttributeEditor::show(const Document& doc, const Result& shapes, std::optional<PanelId> panel, std::optional<OpId> viewed,
                           const std::vector<SeamId>& seams, const std::optional<Settings>& settings) {
    if (panel && !doc.contains(*panel)) panel.reset();
    if (panel != panel_) {
        // What is being typed is for the panel shown so far, or one of its layers: taken before another is shown.
        if (QWidget* typing = QApplication::focusWidget(); typing && page_->isAncestorOf(typing)) typing->clearFocus();
        closed_.clear();
    }
    panel_ = panel;
    viewed_ = viewed;
    offers_ = panel ? session::offersFor(doc, *panel) : std::vector<session::Offered>{};
    const bool seamsAlone = !panel && !seams.empty();
    const bool settingsAlone = !panel && !seamsAlone && settings.has_value();
    page_->setVisible(panel || seamsAlone || settingsAlone);
    for (Section* section : {spaceSection_, tableSection_, layersSection_}) section->setVisible(panel.has_value());
    const SimulationNow* simulation = settingsAlone ? std::get_if<SimulationNow>(&*settings) : nullptr;
    const Fabric* fabric = settingsAlone ? std::get_if<Fabric>(&*settings) : nullptr;
    simulationSection_->setVisible(simulation != nullptr);
    fabricSection_->setVisible(fabric != nullptr);
    if (simulation) {
        const QSignalBlocker quiet(ground_);
        ground_->setChecked(simulation->ground);
    }
    if (fabric) thickness_->show(Expr(fabric->thickness), doc, shapes);
    if (!panel) {
        particlesSection_->setVisible(false);
        if (seamsAlone) rebuildSeams(doc, shapes, std::nullopt, seams);
        else {
            seamsSection_->setVisible(false);
            hover(std::nullopt);
        }
        return;
    }
    const twintailor::Panel& p = doc.get(*panel);  // QFrame has a Panel of its own
    rebuildLayers(doc, shapes);

    const Arrangement& in = p.arrangement;
    const std::array space{in.at.x, in.at.y, in.at.z, in.turn, in.tilt, in.roll, in.wrap};
    for (std::size_t i = 0; i < space_.size(); ++i) space_[i]->show(Expr(space[i]), doc, shapes);
    const std::array table{p.at.x, p.at.y, p.angle};
    for (std::size_t i = 0; i < table_.size(); ++i) table_[i]->show(Expr(table[i]), doc, shapes);
    // A base for instances is not cut from cloth: it has no particles.
    particlesSection_->setVisible(!p.construction);
    distance_->show(Expr(p.particleDistance.value_or(defaultParticleDistance)), doc, shapes);

    rebuildSeams(doc, shapes, *panel);
}

void AttributeEditor::showMesh(std::optional<MeshCounts> counts) {
    meshCounts_->setText(counts ? QString("%1 particles · %2 triangles · %3 stitches").arg(counts->particles).arg(counts->triangles).arg(counts->stitches) : QString());
}

QString AttributeEditor::meshShown() const { return meshCounts_->text(); }

std::vector<session::Offer> AttributeEditor::offered() const {
    std::vector<session::Offer> offers;
    offers.reserve(offers_.size());
    for (const session::Offered& offer : offers_) offers.push_back(offer.offer);
    return offers;
}

void AttributeEditor::addOperation(session::Offer offer) {
    if (panel_) emit operationOffered(*panel_, offer);
}

void AttributeEditor::viewStep(OpId layer) { emit stepViewed(viewed_ && *viewed_ == layer ? std::nullopt : std::optional<OpId>(layer)); }

void AttributeEditor::showAllSteps() { emit stepViewed(std::nullopt); }

ValueField* AttributeEditor::field(OpId layer, FieldId id) const {
    for (const OpenField& open : openFields_)
        if (open.layer == layer && open.id == id) return open.value;
    return nullptr;
}

ValueField* AttributeEditor::spaceField(session::SpaceField field) const { return space_[static_cast<std::size_t>(field)]; }

ValueField* AttributeEditor::tableField(session::TableField field) const { return table_[static_cast<std::size_t>(field)]; }

} // namespace twintailor::ui
