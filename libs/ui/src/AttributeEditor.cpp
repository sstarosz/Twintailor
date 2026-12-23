// The editor put together, with the panel's numbers: its place, and how fine its
// cloth is. Its layers, its seams and the dragging of a layer follow.

#include "twintailor/ui/AttributeEditor.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QEasingCurve>
#include <QFrame>
#include <QGraphicsEffect>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollBar>
#include <QString>
#include <QStringList>
#include <QStyleHints>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "twintailor/ui/ValueLine.h"
#include "Icons.h"
#include "Lists.h"
#include "NameField.h"
#include "Retire.h"
#include "Section.h"

namespace twintailor::ui {

namespace {

// A layer's card: lighter when open, and outlined brighter while the panel is shown as of that step.
QString cardStyle(const QString& selector, bool open, bool lookedBackTo) {
    return QString("%1 { background: %2; border: 1px solid %3; border-radius: 6px; }")
        .arg(selector, open ? theme::header.name() : theme::panel.name(), (lookedBackTo ? theme::cardEdgeViewed : open ? theme::cardEdgeOpen : theme::cardEdge).name());
}

// The band a card's icon and name sit on, a little darker than the card: all of it lights under the pointer,
// not the name in a box of its own.
QString bandStyle(const QString& band, const QString& name, bool open) {
    return QString("%1 { background: %2; border-radius: 5px; } %1:hover { background: %3; } %4:hover { background: transparent; border: 1px solid transparent; }")
        .arg(band, (open ? theme::cardBandOpen : theme::cardBand).name(), theme::hoveredBand.name(), name);
}

// A seam's card, open with its numbers to change or closed to its one line.
void openSeamCard(QFrame& card, QFrame& head, QWidget& folding, bool open) {
    card.setStyleSheet(cardStyle("QFrame#" + card.objectName(), open, false));
    card.layout()->setContentsMargins(0, 0, 0, open ? 8 : 0);
    head.setStyleSheet(bandStyle("#seamHead", "#seamName", open));
    folding.setVisible(open);
}

// A button whose words are cut with "…" where its place is too narrow for them. A note, if any, stands
// small and quiet at its right end, in the room the words leave.
class ElidedButton : public QPushButton {
public:
    ElidedButton(const QString& words, QWidget* parent, const QString& note = {}) : QPushButton(words, parent), words_(words), note_(note) {
        setAccessibleDescription(note);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QPushButton::resizeEvent(event);
        setText(fontMetrics().elidedText(words_, Qt::ElideRight, width() - besideTheWords()));
    }
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        if (note_.isEmpty()) return;
        QFont small = font();
        small.setPixelSize(fontInfo().pixelSize() * 5 / 6);
        const QFontMetrics metrics(small);
        const int gap = 8, room = width() - besideTheWords() - fontMetrics().horizontalAdvance(words_) - gap;
        if (room < metrics.horizontalAdvance("Mmm…")) return;  // too little to read: the tooltip has it
        QPainter painter(this);
        painter.setFont(small);
        painter.setPen(theme::quiet);
        painter.drawText(rect().adjusted(0, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, metrics.elidedText(note_, Qt::ElideRight, room));
    }

private:
    int besideTheWords() const { return (icon().isNull() ? 0 : iconSize().width() + 4) + 8; }  // the picture and the margins

    QString words_, note_;
};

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

    panelFabricSection_ = new Section("Fabric", page_);
    auto* ofPanel = new QGridLayout(panelFabricSection_->content());
    ofPanel->setContentsMargins(8, 6, 8, 6);
    ofPanel->setSpacing(4);
    panelFabric_ = new QComboBox(panelFabricSection_->content());
    panelFabric_->setObjectName("panelFabric");
    panelFabric_->setToolTip("The fabric of this panel. Several panels selected take it together. Add fabrics in the Outliner.");
    takeWheelOnlyWithFocus(*panelFabric_);
    fitItsPlace(*panelFabric_);
    ofPanel->addWidget(panelFabric_, 0, 0, 1, 2);
    connect(panelFabric_, &QComboBox::activated, this, [this](int chosen) {
        if (panel_) emit panelFabricChosen(*panel_, chosen > 0 ? std::optional(fabrics_[static_cast<std::size_t>(chosen) - 1]) : std::nullopt);
    });
    QLabel* grainName = quietLabel("Grain", panelFabricSection_->content());
    grainName->setToolTip("Which way the fabric's warp runs in this panel: 0° is straight up in the panel, 90° across it, 45° on the bias. "
                          "View > Grain on the table shows it as an arrow. Several panels selected take it together.");
    ofPanel->addWidget(grainName, 1, 0);
    grain_ = new ValueField(Unit::Angle, panelFabricSection_->content());
    grain_->setObjectName("panelGrain");
    grain_->setDragStep(1.0);
    grain_->setLimits(Limits::between(-180.0, 180.0));
    ofPanel->addWidget(grain_, 1, 1);
    grainLine_ = new ValueLine(*grain_, panelFabricSection_->content());
    ofPanel->addWidget(grainLine_, 2, 1);
    ofPanel->setColumnStretch(1, 1);
    connect(grain_, &ValueField::typed, this, [this](const QString& text) {
        if (panel_) emit grainTyped(*panel_, text);
    });
    connect(grain_, &ValueField::dragged, this, [this](double value, session::DragPhase phase) {
        if (panel_) emit grainDragged(*panel_, value, phase);
    });
    column->addWidget(panelFabricSection_);

    // Which cloth this panel is worn over: a jacket's panels over a shirt's.
    wornSection_ = new Section("Worn", page_);
    auto* worn = new QGridLayout(wornSection_->content());
    worn->setContentsMargins(8, 6, 8, 6);
    worn->setSpacing(4);
    worn->addWidget(quietLabel("Order", wornSection_->content()), 0, 0);
    wearOrder_ = new ValueField(Unit::None, wornSection_->content());
    wearOrder_->setObjectName("wearOrder");
    wearOrder_->setToolTip("0 is worn next to the body, 1 over it: give a jacket's panels 1 over a shirt's 0. "
                           "A panel starts outside the cloth of every lower order. Several panels selected take it together.");
    wearOrder_->setDragStep(0.05);
    wearOrder_->setLimits(Limits::wholeBetween(0.0, static_cast<double>(outermostWearOrder)));
    worn->addWidget(wearOrder_, 0, 1);
    wearOrderLine_ = new ValueLine(*wearOrder_, wornSection_->content());
    worn->addWidget(wearOrderLine_, 1, 1);
    worn->setColumnStretch(1, 1);
    connect(wearOrder_, &ValueField::typed, this, [this](const QString& text) {
        if (panel_) emit wearOrderTyped(*panel_, text);
    });
    connect(wearOrder_, &ValueField::dragged, this, [this](double value, session::DragPhase phase) {
        if (panel_) emit wearOrderDragged(*panel_, value, phase);
    });
    wornSection_->setOpen(false);
    column->addWidget(wornSection_);

    // How fine this panel's cloth is. What the mesh came to is shown beneath.
    particlesSection_ = new Section("Particles", page_);
    auto* particles = new QGridLayout(particlesSection_->content());
    particles->setContentsMargins(8, 6, 8, 6);
    particles->setSpacing(4);
    particles->addWidget(quietLabel("Distance", particlesSection_->content()), 0, 0);
    distance_ = new ValueField(Unit::Length, particlesSection_->content());
    distance_->setObjectName("particleDistance");
    distance_->setToolTip("Roughly how far apart this panel's cloth particles are, and those of every other selected panel. Smaller is finer and slower. Where a seam joins panels of different distances, the finer one is used.");
    distance_->setDragStep(0.05);
    distance_->setLimits(Limits::between(finestParticleDistance, coarsestParticleDistance));
    particles->addWidget(distance_, 0, 1);
    distanceLine_ = new ValueLine(*distance_, particlesSection_->content());
    particles->addWidget(distanceLine_, 1, 1);
    particles->setColumnStretch(1, 1);
    connect(distance_, &ValueField::typed, this, [this](const QString& text) {
        if (panel_) emit particleDistanceTyped(*panel_, text);
    });
    connect(distance_, &ValueField::dragged, this, [this](double value, session::DragPhase phase) {
        if (panel_) emit particleDistanceDragged(*panel_, value, phase);
    });
    meshCounts_ = quietLabel({}, particlesSection_->content());
    meshCounts_->setObjectName("meshCounts");
    meshCounts_->setToolTip("The cloth of the selected panels. Select several (Ctrl-click, or a box round them) and the distance is given to them all, in one undo step.");
    // Cut off at the dock's edge: long counts do not widen the editor, which would move what is in it.
    meshCounts_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    particles->addWidget(meshCounts_, 2, 0, 1, 2);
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

    // A fabric's, shown when its row is chosen in the Outliner.
    lookSection_ = new Section("Look", page_);
    auto* look = new QGridLayout(lookSection_->content());
    look->setContentsMargins(8, 6, 8, 6);
    look->setSpacing(4);
    look->addWidget(quietLabel("Front", lookSection_->content()), 0, 0);
    front_ = new QPushButton(lookSection_->content());
    front_->setObjectName("fabricFront");
    front_->setToolTip("The colour of the fabric's front, in 3D and on the table. Click to pick another.");
    front_->setFixedSize(64, 36);
    front_->setAccessibleName("Front colour");
    look->addWidget(front_, 0, 1);
    look->addWidget(quietLabel("Back", lookSection_->content()), 1, 0);
    back_ = new QPushButton(lookSection_->content());
    back_->setObjectName("fabricBack");
    back_->setToolTip("The colour of the fabric's back. Until one is picked, it is a darker shade of the front.");
    back_->setFixedSize(64, 36);
    back_->setAccessibleName("Back colour");
    look->addWidget(back_, 1, 1);
    backAsFront_ = smallButton(Icon::Reset, theme::text, "Make the back a darker shade of the front again", lookSection_->content());
    backAsFront_->setObjectName("fabricBackAsFront");
    look->addWidget(backAsFront_, 1, 2);
    look->setColumnStretch(3, 1);
    connect(front_, &QPushButton::clicked, this, [this] { pickColour(false); });
    connect(back_, &QPushButton::clicked, this, [this] { pickColour(true); });
    connect(backAsFront_, &QToolButton::clicked, this, [this] { emit coloursChosen(look_.front, std::nullopt); });
    lookSection_->setVisible(false);
    column->addWidget(lookSection_);

    physicsSection_ = new Section("Physics", page_);
    auto* fabric = new QGridLayout(physicsSection_->content());
    fabric->setContentsMargins(8, 6, 8, 6);
    fabric->setSpacing(4);
    struct Said {
        const char* name;
        const char* tip;
        double dragStep;
    };
    static constexpr std::array<Said, fabricNumbers.size()> said{{
        {"Thickness", "How thick the fabric is: 0.02 cm is a silk, 0.1 cm a denim, 0.3 cm a wool coating. The 3D view draws the cloth this thick; "
                      "layers of cloth that touch lie this far apart.", 0.01},
        {"Weight", "What a square metre weighs: 70 g/m² is a silk, 200 a shirt, 350 a denim.", 2.0},
        {"Stiffness, warp", "How hard it is to bend so that its warp curves, the threads that run with the grain: 1 µN·m is a silk or a jersey, "
                            "5 a shirt, 11 a wool suiting, 36 a denim.", 0.1},
        {"Stiffness, weft", "The same for its weft, the threads across the grain: mostly less, 18 µN·m for a denim.", 0.1},
        {"Friction", "How firmly it holds on the body, the floor and other cloth: 0 slides freely, 0.2 is a silk, 0.4 a denim.", 0.005},
        {"Stretch, warp", "How much longer it gets pulled along its warp, the threads that run with the grain, by 100 gf for each cm of its width "
                          "(E100 of the FAST test): 1 % is a shirt, 15 % a jersey, 0 does not stretch.", 0.1},
        {"Stretch, weft", "The same along its weft, the threads across the grain: 2 % is a shirt, 30 % a jersey.", 0.1},
        {"Stretch, bias", "How much longer it gets pulled between the two, lightly: 5 gf for each cm (EB5 of the FAST test). "
                          "0.6 % is a denim, 1 % a shirt, 5 % a silk or a jersey. The more, the softer it falls where it is cut on the bias.", 0.05},
        {"Damping", "How fast it stops swinging by itself, by the friction of its threads (its loss factor at one swing a second): "
                    "20 % suits a wool, 40 % a denim, 50 % a jersey; at 0 only the air stops it. Cloth at rest hangs the same.", 1.0},
    }};
    for (std::size_t i = 0; i < fabricNumbers.size(); ++i) {
        const FabricNumber& which = fabricNumbers[i];
        QLabel* name = quietLabel(said[i].name, physicsSection_->content());
        name->setToolTip(QString::fromUtf8(said[i].tip));  // a field's own tooltip is its formula
        fabric->addWidget(name, static_cast<int>(i), 0);
        const bool length = which.unit == unitSymbol(Unit::Length);
        auto* field = fabricFields_[i] = new ValueField(length ? Unit::Length : Unit::None, physicsSection_->content());
        field->setObjectName(QString("fabric") + said[i].name);
        if (!length) field->setNote(QString::fromUtf8(which.unit.data(), static_cast<qsizetype>(which.unit.size())));
        field->setDragStep(said[i].dragStep);
        field->setLimits(Limits::between(which.least, which.most));
        fabric->addWidget(field, static_cast<int>(i), 1);
        connect(field, &ValueField::typed, this, [this, number = which.number](const QString& text) { emit fabricTyped(number, text); });
        connect(field, &ValueField::dragged, this, [this, number = which.number](double value, session::DragPhase phase) { emit fabricDragged(number, value, phase); });
    }
    fabric->setColumnStretch(1, 1);
    physicsSection_->setVisible(false);
    column->addWidget(physicsSection_);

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

// Here, where the open seams it keeps are whole types.
AttributeEditor::~AttributeEditor() = default;

void AttributeEditor::show(const Document& doc, const Result& shapes, std::optional<PanelId> panel, std::optional<OpId> viewed,
                           const std::vector<SeamId>& seams, const std::optional<Settings>& settings, const std::vector<PanelId>& others) {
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
    for (Section* section : {panelFabricSection_, spaceSection_, tableSection_, layersSection_}) section->setVisible(panel.has_value());
    const SimulationNow* simulation = settingsAlone ? std::get_if<SimulationNow>(&*settings) : nullptr;
    const Fabric* fabric = settingsAlone ? std::get_if<Fabric>(&*settings) : nullptr;
    simulationSection_->setVisible(simulation != nullptr);
    lookSection_->setVisible(fabric != nullptr);
    physicsSection_->setVisible(fabric != nullptr);
    if (simulation) {
        const QSignalBlocker quiet(ground_);
        ground_->setChecked(simulation->ground);
    }
    if (fabric) {
        for (std::size_t i = 0; i < fabricNumbers.size(); ++i) fabricFields_[i]->show(fabric->*fabricNumbers[i].number);
        showLook(*fabric);
    }
    if (!panel) {
        wornSection_->setVisible(false);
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
    showPanelFabric(doc, *panel);
    const auto each = [&](auto&& valueOf) {
        std::vector<ValueLine::Value> values;
        const auto add = [&](PanelId of) { values.push_back({.value = valueOf(of), .of = QString::fromStdString(doc.get(of).name)}); };
        add(*panel);
        for (const PanelId other : others)
            if (doc.contains(other)) add(other);
        return values;
    };
    grainLine_->showValues(each([&](PanelId of) { return doc.grainOf(of); }));

    const Arrangement& in = p.arrangement;
    const std::array space{in.at.x, in.at.y, in.at.z, in.turn, in.tilt, in.roll, in.wrap};
    for (std::size_t i = 0; i < space_.size(); ++i) space_[i]->show(space[i]);
    const std::array table{p.at.x, p.at.y, p.angle};
    for (std::size_t i = 0; i < table_.size(); ++i) table_[i]->show(table[i]);
    // A base for instances is not cut from cloth: it has no particles.
    wornSection_->setVisible(!p.construction);
    wearOrderLine_->showValues(each([&](PanelId of) { return static_cast<double>(doc.get(of).wearOrder); }));
    particlesSection_->setVisible(!p.construction);
    distanceLine_->showValues(each([&](PanelId of) { return doc.get(of).particleDistance.value_or(defaultParticleDistance); }));

    rebuildSeams(doc, shapes, *panel);
}

void AttributeEditor::showLook(const Fabric& fabric) {
    look_ = fabric;
    const auto fill = [](QPushButton* button, const FabricColour& colour) {
        const QString style = QString("QPushButton { background: %1; border: 1px solid %2; border-radius: 4px; } QPushButton:hover, QPushButton:focus { border: 2px solid %3; }")
                                  .arg(QColor(colour.red, colour.green, colour.blue).name(), theme::quiet.name(), theme::offered.name());
        if (button->styleSheet() != style) button->setStyleSheet(style);
    };
    fill(front_, fabric.front);
    fill(back_, render::backOf(fabric));
    backAsFront_->setEnabled(fabric.back.has_value());  // not hidden: the row would move
}

void AttributeEditor::pickColour(bool ofBack) {
    const FabricColour from = ofBack ? render::backOf(look_) : look_.front;
    auto* dialog = new QColorDialog(QColor(from.red, from.green, from.blue), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QString::fromStdString(look_.name) + (ofBack ? ": back" : ": front"));
    // Shown on the cloth as it is moved. One picked at once, with no move before it, has none to keep.
    connect(dialog, &QColorDialog::currentColorChanged, this, [this, ofBack](const QColor& moved) {
        const FabricColour colour{static_cast<std::uint8_t>(moved.red()), static_cast<std::uint8_t>(moved.green()), static_cast<std::uint8_t>(moved.blue())};
        if (ofBack) emit coloursMoved(look_.front, colour);
        else emit coloursMoved(colour, look_.back);
    });
    connect(dialog, &QColorDialog::finished, this, [this](int result) { emit colourPicked(result == QDialog::Accepted); });
    dialog->open();  // the window waits for it, so it is still this fabric that is shown
}

void AttributeEditor::showPanelFabric(const Document& doc, PanelId panel) {
    fabrics_ = doc.fabrics();
    // What it is cut from while nothing is chosen for it, and why.
    const std::optional<PanelId> from = doc.cutAs(panel);
    const FabricId without = from ? doc.fabricOf(*from) : fabrics_.front();
    const auto entryOf = [&](FabricId fabric) { return std::pair{QString::fromStdString(doc.get(fabric).name), doc.get(fabric).front}; };
    std::vector entries{entryOf(without)};
    entries.front().first += from ? ", as " + QString::fromStdString(doc.get(*from).name) : QString(", the first fabric");
    int chosen = 0;
    for (const FabricId fabric : fabrics_) {
        if (doc.get(panel).fabric == fabric) chosen = static_cast<int>(entries.size());
        entries.push_back(entryOf(fabric));
    }
    const QSignalBlocker quiet(panelFabric_);
    // Shown again at every step of a drag: the entries and their pictures are made only when they change.
    if (entries != fabricEntries_) {
        panelFabric_->clear();
        for (const auto& [name, front] : entries) panelFabric_->addItem(swatch({front.red, front.green, front.blue}), name);
        fabricEntries_ = std::move(entries);
    }
    panelFabric_->setCurrentIndex(chosen);
}

void AttributeEditor::showMesh(std::optional<MeshCounts> counts) {
    if (!counts) {
        meshCounts_->clear();
        return;
    }
    QString said;
    if (counts->panels > 1) said = QString("%1 panels · ").arg(counts->panels);
    meshCounts_->setText(said + QString("%1 particles · %2 triangles · %3 stitches").arg(counts->particles).arg(counts->triangles).arg(counts->stitches));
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

ValueField* AttributeEditor::fabricField(FabricNumber::Of number) const {
    return fabricFields_[static_cast<std::size_t>(std::ranges::find(fabricNumbers, number, &FabricNumber::number) - fabricNumbers.begin())];
}

ValueField* AttributeEditor::tableField(session::TableField field) const { return table_[static_cast<std::size_t>(field)]; }

//----------------------------------------------------------------------------
// The panel's layers, newest on top: their rows, and the fields and choices of
// the open ones.

namespace {

Icon iconOf(const OpData& op) {
    return std::visit([](const auto& typed) {
        using T = std::decay_t<decltype(typed)>;
        if constexpr (std::is_same_v<T, Rect>) return Icon::Rectangle;
        else if constexpr (std::is_same_v<T, Circle>) return Icon::Circle;
        else if constexpr (std::is_same_v<T, RingSector>) return Icon::Ring;
        else if constexpr (std::is_same_v<T, Instance>) return Icon::Instance;
        else if constexpr (std::is_same_v<T, Offcut>) return Icon::Split;
        else if constexpr (std::is_same_v<T, Curve> || std::is_same_v<T, Bezier>) return Icon::Curve;
        else if constexpr (std::is_same_v<T, Line> || std::is_same_v<T, LineBetween>) return Icon::Line;
        else if constexpr (std::is_same_v<T, Cut>) return Icon::Cut;
        else if constexpr (std::is_same_v<T, Mirror>) return Icon::Mirror;
        else if constexpr (std::is_same_v<T, AddPoint>) return Icon::Point;
        else if constexpr (std::is_same_v<T, Scale>) return Icon::Scale;
        else if constexpr (std::is_same_v<T, SetLength> || std::is_same_v<T, SetLineLength>) return Icon::SetLength;
        else if constexpr (std::is_same_v<T, Pleats>) return Icon::Pleats;
        else if constexpr (std::is_same_v<T, Crease>) return Icon::Crease;
        else if constexpr (std::is_same_v<T, Dart>) return Icon::Dart;
        else {
            // Every layer names its icon: a new kind of layer stops the build here until it has one.
            static_assert(std::is_same_v<T, AdjustPoint>, "give this kind of layer an icon");
            return Icon::Select;  // a corner moved
        }
    }, op);
}

bool appliedLast(const OpData& op) {
    const Mirror* mirror = std::get_if<Mirror>(&op);
    return mirror && mirror->appliedLast;
}

// Whether a layer's first number says what the layer is: a shape's size, a length set, how many pleats, how far
// a crease folds. The first number of a point, a dart, a curve or a line is where or how it starts, which says
// little without the others.
bool sizedByItsFirstNumber(const OpData& op) {
    return std::holds_alternative<Rect>(op) || std::holds_alternative<Circle>(op) || std::holds_alternative<RingSector>(op) ||
           std::holds_alternative<SetLength>(op) || std::holds_alternative<SetLineLength>(op) || std::holds_alternative<Scale>(op) ||
           std::holds_alternative<Pleats>(op) || std::holds_alternative<Crease>(op);
}

// A layer's value at a glance: its first field with its unit, and a rectangle's two; nothing where that
// number would say little.
QString summaryOf(const OpData& op, const Result& shapes) {
    if (appliedLast(op)) return "on top";
    const std::vector<Field> all = fields(op);
    if (all.empty() || !sizedByItsFirstNumber(op)) return {};
    const std::optional<double> value = valueOf(all[0].value, shapes);
    if (!value) return "?";
    if (std::holds_alternative<Rect>(op))
        if (const std::optional<double> second = valueOf(all[1].value, shapes))
            return QString::fromStdString(formatValue(*value, Unit::None) + " × " + formatValue(*second, Unit::Length));
    return QString::fromStdString(formatValue(*value, all[0].unit));
}

// The colour of a layer's summary: a value set by a formula is in the formula colour.
QString summaryStyleOf(const OpData& op) {
    const std::vector<Field> all = fields(op);
    return theme::textColour(!all.empty() && !asNumber(all[0].value) ? theme::formula : theme::quiet);
}

// What a layer uses and chooses, in words: when it changes (undo, a choice),
// the rows are made again so that they show it.
std::string choicesOf(const OpData& op, const Document& doc) {
    std::string words;
    for (const ReferenceField& reference : references(op)) {
        words += "|" + nameOf(reference.value, doc);
        // A panel is chosen from a list of them: with another list, the row is another.
        if (std::holds_alternative<PanelId>(reference.value))
            for (const PanelId panel : doc.panels()) words += "," + std::to_string(panel.value) + doc.get(panel).name;
    }
    if (const Cut* cut = std::get_if<Cut>(&op)) words += cut->keep == Cut::Side::Left ? "|L" : "|R";
    if (const SetLength* set = std::get_if<SetLength>(&op)) words += "|keeps" + std::to_string(static_cast<int>(set->keeping));
    if (const SetLineLength* set = std::get_if<SetLineLength>(&op)) words += "|keeps" + std::to_string(static_cast<int>(set->keeping));
    if (const Mirror* mirror = std::get_if<Mirror>(&op)) words += mirror->appliedLast ? "|last" : "|inplace";
    if (const Instance* instance = std::get_if<Instance>(&op)) words += instance->mirrored ? "|mirrored" : "|plain";
    if (const Pleats* pleats = std::get_if<Pleats>(&op)) words += "|kind" + std::to_string(static_cast<int>(pleats->kind));
    if (const AddPoint* point = std::get_if<AddPoint>(&op)) words += "|measured" + std::to_string(static_cast<int>(point->measured));
    return words;
}

} // namespace

void AttributeEditor::rebuildLayers(const Document& doc, const Result& shapes) {
    // Newest on top; a mirror applied last is on top of everything.
    std::vector<OpId> order = doc.operations(*panel_);
    std::ranges::reverse(order);
    std::ranges::stable_partition(order, [&](OpId op) { return appliedLast(doc.get(op)); });
    const std::vector<OpId> made = doc.operations(*panel_);  // oldest first: the order they are applied in
    // What each layer's problem is now, if it has one.
    std::vector<std::pair<OpId, QString>> problems;
    for (const Error& error : shapes.errors)
        if (const OpId* where = std::get_if<OpId>(&error.where); where && doc.contains(*where) && doc.panelOf(*where) == *panel_)
            problems.emplace_back(*where, QString::fromStdString(error.message));
    const auto problemOf = [&](OpId op) {
        for (const auto& [which, words] : problems)
            if (which == op) return words;
        return QString();
    };
    // A number does not say which operation it is: numbers start again in another pattern, and after an undo.
    // So each row's kind is part of what it was made from, or its fields would be read from another operation.
    std::string signature = std::to_string(panel_->value) + "@" + (viewed_ ? std::to_string(viewed_->value) : "-");
    for (const OpId op : order)
        signature += "," + std::to_string(op.value) + ":" + std::to_string(doc.get(op).index()) + (doc.enabled(op) ? "+" : "-") + (isOpen(op) ? "o" : "c") +
                     problemOf(op).toStdString() + "|" + doc.name(op) + choicesOf(doc.get(op), doc);
    if (signature != shownLayers_) {
        // Everything is made, laid out and then painted at once, so that the rows never show blank.
        page_->setUpdatesEnabled(false);
        shownLayers_ = signature;
        rows_.clear();
        if (hoveredLayer_ && !std::ranges::contains(order, *hoveredLayer_)) hoverLayer(std::nullopt);  // its card goes
        made_ = made;
        onTop_.clear();
        for (const OpId op : order)
            if (appliedLast(doc.get(op))) onTop_.push_back(op);
        problems_ = problems;
        for (const QPointer<QPropertyAnimation>& slide : slides_)
            if (slide) slide->stop();  // its row is about to go
        slides_.clear();
        // A row that has the focus would pass it on when it goes, and the dock would scroll to whatever took it:
        // so the focus is put down first, and given to the same field of the same layer when the rows are made.
        QString focusedRow, focusedField;
        if (QWidget* focused = QApplication::focusWidget(); focused && layerPage_->isAncestorOf(focused)) {
            focusedField = focused->objectName();
            for (const QWidget* row = focused; row && row != layerPage_; row = row->parentWidget())
                if (row->parentWidget() == layerPage_) focusedRow = row->objectName();
            focused->clearFocus();
        }
        const int scrolledLayers = layerScroll_->verticalScrollBar()->value(), scrolledDock = verticalScrollBar()->value();
        while (const QLayoutItem* item = layerRows_->takeAt(0)) {
            retire(item->widget());
            delete item;
        }
        openFields_.clear();
        const OpId base = made.empty() ? OpId{} : made.front();
        const auto indexOf = [&](OpId op) { return static_cast<int>(std::ranges::find(made, op) - made.begin()); };
        const int viewedIndex = viewed_ ? indexOf(*viewed_) : static_cast<int>(made.size());
        if (viewed_) {
            // Looking back: say so, and how to come back.
            auto* words = new QLabel("Showing an earlier step  ·  Esc shows all", layerPage_);
            words->setContentsMargins(6, 2, 2, 4);
            words->setStyleSheet(theme::textColour(theme::formula));
            layerRows_->addWidget(words);
        }
        for (const OpId op : order) {
            const OpData& operation = doc.get(op);
            const bool on = doc.enabled(op);
            const bool showsFields = isOpen(op);
            const int index = indexOf(op);
            const bool afterViewed = index > viewedIndex;  // left out of what the table shows now
            const QString problem = problemOf(op);
            // Every layer is a card: a little lighter when it shows its fields.
            auto* box = new QFrame(layerPage_);
            box->setObjectName(QString("layer%1").arg(op.value));
            box->installEventFilter(this);  // pointed at, the table lights what the layer does
            box->setStyleSheet(cardStyle("#" + box->objectName(), showsFields, viewed_ && *viewed_ == op));
            auto* boxColumn = new QVBoxLayout(box);
            boxColumn->setContentsMargins(0, 0, 0, showsFields ? 8 : 0);
            boxColumn->setSpacing(4);
            // The icon and the name sit on a band a little darker than the card.
            auto* head = new QFrame(box);
            head->setObjectName("layerHead");
            head->setStyleSheet(bandStyle("#layerHead", "#layerName", showsFields));
            auto* row = new QHBoxLayout(head);
            row->setContentsMargins(8, 2, 4, 2);
            row->setSpacing(4);
            boxColumn->addWidget(head);
            QToolButton* eye = op == base ? smallButton(Icon::Lock, theme::quiet, "The base shape", box)
                                          : smallButton(on ? Icon::Eye : Icon::EyeShut, on ? theme::text : theme::quiet, on ? "Switch off" : "Switch on", box);
            eye->setObjectName("eye");
            eye->setEnabled(op != base);
            connect(eye, &QToolButton::clicked, this, [this, op, on] { emit layerSwitched(op, !on); });
            const QColor colour = !problem.isEmpty() ? theme::error : appliedLast(operation) ? theme::symmetry : on && !afterViewed ? theme::text : theme::quiet;
            // Its own name if it has one, with its kind small beside it; or its kind alone.
            const QString kindName = QString::fromUtf8(label(operation));
            const QString ownName = QString::fromStdString(doc.name(op));
            auto* name = new ElidedButton(ownName.isEmpty() ? kindName : ownName, box, ownName.isEmpty() ? QString() : kindName);
            name->setIcon(icon(iconOf(operation), colour));
            name->setObjectName("layerName");
            name->setFlat(true);
            name->setStyleSheet(QString("text-align: left; color: %1; %2").arg(colour.name(), on ? "" : "text-decoration: line-through;"));
            const QString how = "Click: close or open.  Alt+click: show the panel as it was at this step.  Drag: move the layer.";
            // What is wrong first; then the whole name, which the button may be too narrow for.
            const QString said = (ownName.isEmpty() ? kindName : ownName + " (" + kindName + ")") + "\n" + how;
            name->setToolTip(problem.isEmpty() ? said : problem + "\n" + said);
            // The name gives way before the buttons beside it, so a narrow dock needs no scroll bar.
            name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            // Taken by its name and moved; the base shape and a mirror applied last stay where they are.
            if (op != base && !appliedLast(operation)) {
                name->setCursor(Qt::OpenHandCursor);
                head->setCursor(Qt::OpenHandCursor);
                name->installEventFilter(this);
            }
            // Beside the name the bar does what the name does.
            head->setToolTip(name->toolTip());
            head->installEventFilter(this);
            connect(name, &QPushButton::clicked, this, [this, op] {
                if (QGuiApplication::keyboardModifiers() & Qt::AltModifier) viewStep(op);
                else toggleLayer(op);
            });
            // A layer with a problem has a warning sign where its value is, and says what is wrong in its
            // tooltip: its card keeps its height, so that no layer below it moves.
            auto* summary = new QLabel(box);
            summary->setObjectName("layerSummary");
            if (problem.isEmpty()) {
                summary->setText(summaryOf(operation, shapes));
                summary->setStyleSheet(summaryStyleOf(operation));
            } else {
                summary->setPixmap(icon(Icon::Problem, theme::error).pixmap(16, 16));
            }
            box->setToolTip(problem);
            rows_.push_back({op, box, name, summary, head});
            // The base shape stays first and stays.
            QToolButton* bin = smallButton(Icon::Delete, theme::quiet, "Remove this layer", box);
            bin->setObjectName("remove");
            bin->setEnabled(op != base);
            connect(bin, &QToolButton::clicked, this, [this, op] { removeLayer(op); });
            // The pencil puts a box in the name's place on the bar; Enter or a click elsewhere takes what was
            // typed, Escape leaves the name as it was.
            QToolButton* pencil = smallButton(Icon::Rename, theme::quiet, "Rename this layer. With an empty name it is called " + kindName + ".", box);
            pencil->setObjectName("rename");
            auto* naming = new NameField(box);
            naming->setObjectName("layerOwnName");
            naming->setPlaceholderText(kindName);
            naming->showName(ownName);
            naming->hide();
            const auto editName = [name, summary, pencil, naming](bool editing) {
                for (QWidget* shown : {static_cast<QWidget*>(name), static_cast<QWidget*>(summary), static_cast<QWidget*>(pencil)}) shown->setVisible(!editing);
                naming->setVisible(editing);
            };
            connect(pencil, &QToolButton::clicked, this, [editName, naming, head] {
                head->setFixedHeight(head->height());  // the box is a little lower than the name: no layer below moves
                editName(true);
                naming->setFocus();
                naming->selectAll();
            });
            connect(naming, &QLineEdit::editingFinished, this, [this, op, editName, naming, ownName] {
                const bool typed = naming->isModified();
                const QString wanted = naming->text();
                naming->setText(ownName);  // not modified any more: hiding the box reports nothing again
                editName(false);
                if (typed) emit layerRenamed(op, wanted);
            });
            row->addWidget(name, 1);
            row->addWidget(naming, 1);
            row->addWidget(summary);
            row->addWidget(pencil);
            row->addWidget(bin);
            row->addWidget(eye);  // top right, where the eye of a layer is expected
            // A click on one that is switched off is not a click on the bar.
            for (QToolButton* button : {pencil, bin, eye}) button->setAttribute(Qt::WA_NoMousePropagation);
            if (showsFields) {
                auto* grid = new QGridLayout();
                grid->setContentsMargins(26, 2, 4, 0);  // as a seam card's; wider, a card would not fit a dock that scrolls
                grid->setSpacing(4);
                grid->setColumnStretch(1, 1);  // what is chosen or typed has the room the names leave
                int line = 0;
                for (const ReferenceField& reference : references(operation)) {
                    grid->addWidget(new QLabel(QString::fromUtf8(reference.label), box), line, 0);
                    const QString used = QString::fromStdString(nameOf(reference.value, doc));
                    if (std::holds_alternative<PanelId>(reference.value)) {
                        // Any other panel can be chosen; one that would follow itself is refused when chosen.
                        auto* list = new QComboBox(box);
                        list->setObjectName("panelReference");
                        const PanelId own = *panel_;
                        int current = -1;
                        for (PanelId other : doc.panels()) {
                            if (other == own) continue;
                            if (Reference(other) == reference.value) current = list->count();
                            list->addItem(QString::fromStdString(doc.get(other).name), QVariant::fromValue(other.value));
                        }
                        if (current < 0) list->insertItem(0, used), current = 0;  // nothing chosen, or a panel removed
                        list->setCurrentIndex(current);
                        takeWheelOnlyWithFocus(*list);
                        fitItsPlace(*list);
                        const ReferenceId id = reference.id;
                        connect(list, &QComboBox::activated, this, [this, op, id, list](int chosen) {
                            const QVariant value = list->itemData(chosen);
                            if (!value.isValid()) return;
                            chooseFromDocument();
                            emit panelReferenceChosen(op, id, PanelId{value.toUInt()});
                        });
                        grid->addWidget(list, line++, 1);
                        continue;
                    }
                    // An edge, corner or line: clicking it chooses another on the table.
                    auto* what = new ElidedButton(used, box);
                    what->setFlat(true);
                    what->setCursor(Qt::PointingHandCursor);
                    what->setToolTip(used + "\nClick, then click another on the table");
                    // A long name is cut with "…" at the dock's edge (the tooltip has it all), not scrolled to.
                    what->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                    what->setStyleSheet(QString("text-align: left; color: %1; text-decoration: underline;").arg(theme::seam.name()));
                    const ReferenceId id = reference.id;
                    connect(what, &QPushButton::clicked, this, [this, op, id] { emit referenceClicked(op, id); });
                    grid->addWidget(what, line++, 1);
                }
                // Settings that are one of a few choices.
                if (const Cut* cut = std::get_if<Cut>(&operation)) {
                    grid->addWidget(new QLabel("Keep", box), line, 0);
                    auto* keep = new QComboBox(box);
                    keep->setObjectName("keep");
                    keep->addItems({"left of the line", "right of the line"});
                    keep->setCurrentIndex(cut->keep == Cut::Side::Left ? 0 : 1);
                    takeWheelOnlyWithFocus(*keep);
                    fitItsPlace(*keep);
                    connect(keep, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit cutSideChosen(op, chosen == 0 ? Cut::Side::Left : Cut::Side::Right); });
                    grid->addWidget(keep, line++, 1);
                }
                if (const SetLength* set = std::get_if<SetLength>(&operation)) {
                    // The ends of the edge are named by their corners, where the outline still has the edge: in
                    // few words in the list, which layer they come from in an entry's tooltip.
                    QString start = "start", end = "end", startInFull = "the start corner", endInFull = "the end corner";
                    const PanelId panel = doc.panelOf(op);
                    if (doc.contains(panel) && shapes[panel].contains(set->edge)) {
                        const Pattern& shape = shapes[panel];
                        const Edge& edge = shape.edge(set->edge);
                        const CornerRef& first = shape.vertices[edge.start].name;
                        const CornerRef& last = shape.vertices[edge.end].name;
                        startInFull = "the " + QString::fromStdString(nameOf(Reference(first), doc));
                        endInFull = "the " + QString::fromStdString(nameOf(Reference(last), doc));
                        start = QString::fromStdString(shortName(first, doc));
                        end = QString::fromStdString(shortName(last, doc));
                        // Two that are alike in few words, as two added points are, are told apart by their layers.
                        if (start == end) start = startInFull, end = endInFull;
                    }
                    grid->addWidget(new QLabel("Keeps", box), line, 0);
                    auto* keeps = new QComboBox(box);
                    keeps->setObjectName("keeps");
                    keeps->addItems({"both ends move evenly", start + " stays", end + " stays"});
                    keeps->setItemData(1, startInFull + " stays", Qt::ToolTipRole);
                    keeps->setItemData(2, endInFull + " stays", Qt::ToolTipRole);
                    keeps->setCurrentIndex(static_cast<int>(set->keeping));
                    takeWheelOnlyWithFocus(*keeps);
                    fitItsPlace(*keeps);
                    keeps->setToolTip("Which corner of the edge stays where it is while the edge gets its length. "
                                      "On a half panel mirrored across an edge, keep the corner on the mirror.");
                    connect(keeps, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit lengthKeepingChosen(op, static_cast<SetLength::Keeping>(chosen)); });
                    grid->addWidget(keeps, line++, 1);
                }
                if (const SetLineLength* set = std::get_if<SetLineLength>(&operation)) {
                    grid->addWidget(new QLabel("Keeps", box), line, 0);
                    auto* keeps = new QComboBox(box);
                    keeps->setObjectName("keeps");
                    keeps->addItems({"both ends move evenly", "the start of the line stays", "the end of the line stays"});
                    keeps->setCurrentIndex(static_cast<int>(set->keeping));
                    takeWheelOnlyWithFocus(*keeps);
                    fitItsPlace(*keeps);
                    keeps->setToolTip("Which end of the line stays where it is while the distance between its ends is set.");
                    connect(keeps, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit lengthKeepingChosen(op, static_cast<SetLength::Keeping>(chosen)); });
                    grid->addWidget(keeps, line++, 1);
                }
                if (const AddPoint* point = std::get_if<AddPoint>(&operation)) {
                    grid->addWidget(new QLabel("Measured", box), line, 0);
                    auto* measured = new QComboBox(box);
                    measured->setObjectName("pointMeasured");
                    measured->addItems({"as a share of the edge", "in cm from the edge's start", "in cm from the edge's end"});
                    measured->setCurrentIndex(static_cast<int>(point->measured));
                    takeWheelOnlyWithFocus(*measured);
                    fitItsPlace(*measured);
                    measured->setToolTip("How the point's place on its edge is kept when the edge changes: its share of the edge,\n"
                                         "or so many cm from one of the edge's corners. Choosing another keeps the point where it is.");
                    connect(measured, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit pointMeasureChosen(op, static_cast<AddPoint::Measured>(chosen)); });
                    grid->addWidget(measured, line++, 1);
                }
                if (const Pleats* pleats = std::get_if<Pleats>(&operation)) {
                    grid->addWidget(new QLabel("Kind", box), line, 0);
                    auto* kind = new QComboBox(box);
                    kind->setObjectName("pleatKind");
                    kind->addItems({"knife, towards the end", "knife, towards the start", "box", "inverted box"});
                    kind->setCurrentIndex(static_cast<int>(pleats->kind));
                    takeWheelOnlyWithFocus(*kind);
                    fitItsPlace(*kind);
                    kind->setToolTip("Knife pleats are all laid one way along the edge: towards its end or its start.\n"
                                     "A box pleat is two knife pleats laid away from each other, with a box between them.\n"
                                     "An inverted box pleat is two laid towards each other: the box lies behind, the wide cloth in front.");
                    connect(kind, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit pleatKindChosen(op, static_cast<Pleats::Kind>(chosen)); });
                    grid->addWidget(kind, line++, 1);
                }
                if (const Dart* dart = std::get_if<Dart>(&operation)) {
                    grid->addWidget(new QLabel("Shape", box), line, 0);
                    auto* legs = new QComboBox(box);
                    legs->setObjectName("dartLegs");
                    legs->addItems({"straight", "concave", "convex"});
                    legs->setCurrentIndex(static_cast<int>(dart->legs));
                    takeWheelOnlyWithFocus(*legs);
                    fitItsPlace(*legs);
                    legs->setToolTip("Concave legs bow into the dart, and take less cloth between the edge and the tip.\n"
                                     "Convex legs bow out of it, and take more. Bow says how far.");
                    connect(legs, &QComboBox::activated, this, [this, op](int chosen) { chooseFromDocument(); emit dartLegsChosen(op, static_cast<Dart::Legs>(chosen)); });
                    grid->addWidget(legs, line++, 1);
                }
                if (const Mirror* mirror = std::get_if<Mirror>(&operation)) {
                    auto* last = new QCheckBox("Applied last", box);
                    last->setObjectName("appliedLast");
                    last->setChecked(mirror->appliedLast);
                    last->setToolTip("Ticked: the mirror waits for every other step, so later edits stay symmetric.\n"
                                     "Unticked: it runs in its place, and later steps work on the whole panel.");
                    connect(last, &QCheckBox::clicked, this, [this, op](bool ticked) { chooseFromDocument(); emit mirrorLastChanged(op, ticked); });
                    grid->addWidget(last, line++, 0, 1, 2);
                }
                if (const Instance* instance = std::get_if<Instance>(&operation)) {
                    auto* mirrored = new QCheckBox("Mirrored", box);
                    mirrored->setObjectName("mirrored");
                    mirrored->setChecked(instance->mirrored);
                    mirrored->setToolTip("Follows the source flipped left to right, as the other sleeve does.");
                    const bool exactNow = instance->exact, mirroredNow = instance->mirrored;
                    connect(mirrored, &QCheckBox::clicked, this, [this, op, exactNow](bool ticked) { chooseFromDocument(); emit instanceChanged(op, ticked, exactNow); });
                    grid->addWidget(mirrored, line++, 0, 1, 2);
                    auto* exact = new QCheckBox("Exact copy", box);
                    exact->setObjectName("exactCopy");
                    exact->setChecked(instance->exact);
                    exact->setToolTip("Stays as its source is: its shape is changed only in the source. Unticked: it can be drafted further.");
                    connect(exact, &QCheckBox::clicked, this, [this, op, mirroredNow](bool ticked) { chooseFromDocument(); emit instanceChanged(op, mirroredNow, ticked); });
                    grid->addWidget(exact, line++, 0, 1, 2);
                }
                for (const Field& f : fields(operation)) {
                    grid->addWidget(new QLabel(QString::fromUtf8(f.label), box), line, 0);
                    auto* value = new ValueField(f.unit, box);
                    value->setLimits(f.limits);
                    value->show(f.value, doc, shapes);
                    const FieldId id = f.id;
                    connect(value, &ValueField::typed, this, [this, op, id](const QString& text) { emit fieldTyped(op, id, text); });
                    connect(value, &ValueField::dragged, this,
                            [this, op, id](double number, session::DragPhase phase) { emit fieldDragged(op, id, number, phase); });
                    // The bow of a dart with straight legs changes nothing: its field is there, greyed. It is the
                    // dart's fourth field, after its place, its width and its depth.
                    if (const Dart* dart = std::get_if<Dart>(&operation); dart && dart->legs == Dart::Legs::Straight && id == FieldId{3}) value->setEnabled(false);
                    grid->addWidget(value, line++, 1);
                    openFields_.push_back({op, id, value});
                }
                boxColumn->addLayout(grid);
            }
            layerRows_->addWidget(box);
        }
        layerPage_->layout()->activate();
        page_->layout()->activate();
        layerScroll_->verticalScrollBar()->setValue(scrolledLayers);
        verticalScrollBar()->setValue(scrolledDock);
        if (!focusedRow.isEmpty() && !focusedField.isEmpty())
            if (const QWidget* row = layerPage_->findChild<QWidget*>(focusedRow, Qt::FindDirectChildrenOnly))
                if (auto* field = row->findChild<QWidget*>(focusedField); field && !field->isHidden()) field->setFocus();
        page_->setUpdatesEnabled(true);
    } else {
        // Same rows: only the values change, and the open fields keep what is being typed.
        for (const OpenField& open : openFields_)
            if (doc.contains(open.layer)) open.value->show(fields(doc.get(open.layer))[open.id.index].value, doc, shapes);
        for (const LayerRow& row : rows_) {
            if (!doc.contains(row.layer) || !problemOf(row.layer).isEmpty()) continue;
            const QString words = summaryOf(doc.get(row.layer), shapes), style = summaryStyleOf(doc.get(row.layer));
            if (row.summary->text() != words) row.summary->setText(words);
            if (row.summary->styleSheet() != style) row.summary->setStyleSheet(style);
        }
    }
}

std::vector<OpId> AttributeEditor::layersShown() const {
    std::vector<OpId> shown;
    shown.reserve(rows_.size());
    for (const LayerRow& row : rows_) shown.push_back(row.layer);
    return shown;
}

// A list or a tick shows what was chosen at once, but a choice that would break the pattern is refused
// and the document stays as it was: then nothing that the rows are made from changes, and without this
// the list would go on showing the choice refused (Box, while the pleats stay knife pleats).
void AttributeEditor::chooseFromDocument() { shownLayers_.clear(); }

bool AttributeEditor::isOpen(OpId layer) const { return !std::ranges::contains(closed_, layer); }

void AttributeEditor::openLayer(OpId layer) {
    layersSection_->setOpen(true);
    if (!isOpen(layer)) toggleLayer(layer);  // the rows are made anew
    if (const LayerRow* row = findBy(rows_, layer, &LayerRow::layer)) {
        layerScroll_->ensureWidgetVisible(row->card);
        ensureWidgetVisible(row->card);
    }
}

void AttributeEditor::toggleLayer(OpId layer) {
    if (isOpen(layer)) closed_.push_back(layer);
    else std::erase(closed_, layer);
    shownLayers_.clear();
    emit layerOpened();
}

void AttributeEditor::switchLayer(OpId layer, bool on) { emit layerSwitched(layer, on); }

void AttributeEditor::moveLayer(OpId layer, std::size_t to) { emit layerMoved(layer, to); }

void AttributeEditor::removeLayer(OpId layer) { emit layerRemoved(layer); }

QString AttributeEditor::problemShown(OpId layer) const {
    for (const auto& [which, words] : problems_)
        if (which == layer) return words;
    return {};
}

//----------------------------------------------------------------------------
// The seams of the panel, or the selected seams, one card each.

void AttributeEditor::showOpenSeams(const std::vector<sim::OpenSeam>& open) {
    if (open == openSeams_) return;
    openSeams_ = open;
    sayOpenSeams();
}

void AttributeEditor::sayOpenSeams() {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i) {
        SeamCard& card = seamCards_[i];
        QString state = card.gathered;
        card.open.clear();
        // A broken seam sews nothing, nor does one that is off, so the cloth has nothing to say of them.
        for (const sim::OpenSeam& open : openSeams_)
            if (open.seam == seams_[i] && !card.broken && !card.off) {
                const double rounded = std::round(open.widest * 10.0) / 10.0;  // a tenth of a cm: it settles quietly
                const std::string apart = formatValue(rounded, Unit::Length);
                state = QString::fromStdString(apart + " open");
                card.open = QString::fromStdString("Left open: " + apart + " apart. Move the panels closer, then Reset.");
            }
        if (card.state->text() != state) card.state->setText(state);
        const QString colour = theme::textColour(!card.open.isEmpty() ? theme::error : card.uneven && !card.off ? theme::uneven : theme::quiet);
        if (card.state->styleSheet() != colour) card.state->setStyleSheet(colour);
        const QString tip = card.open.isEmpty() ? card.about : card.open + "\n" + card.about;
        if (card.card->toolTip() != tip) card.card->setToolTip(tip);
    }
}

QString AttributeEditor::openShown(SeamId seam) const {
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i)
        if (seams_[i] == seam) return seamCards_[i].open;
    return {};
}

// The seams that touch the panel, or the selected ones, one small card each:
// the panels it is sewn to (both sides' panels where none is shown), both
// lengths and what is gathered or that it is off, a button that turns its
// second side round, a bin that removes it and a switch. Which edges are sewn,
// and why a seam is broken or left open, is in the card's tooltip, so that
// every card has the same height and the layers below stay where they are.
void AttributeEditor::rebuildSeams(const Document& doc, const Result& shapes, std::optional<PanelId> own, const std::vector<SeamId>& selected) {
    std::vector<SeamId> mine;
    for (const SeamId id : doc.seams())
        if (own ? doc.get(id).sews(*own) : std::ranges::contains(selected, id)) mine.push_back(id);
    const auto sewnOf = [&](SeamId id) -> const SeamResult* {
        for (const SeamResult& r : shapes.seams)
            if (r.seam == id) return &r;
        return nullptr;
    };
    const auto panelName = [&](PanelId panel) {
        return doc.contains(panel) ? QString::fromStdString(doc.get(panel).name) : QString("A removed panel");
    };
    // A side's stretches in words: each its edge or edges and panel, with where a part of an edge starts and ends.
    const auto sideName = [&](const std::vector<SeamStretch>& side) {
        QStringList names;
        for (const SeamStretch& stretch : side) {
            const std::string panel = doc.contains(stretch.panel) ? doc.get(stretch.panel).name : std::string("a removed panel");
            const auto place = [&](const OnEdge& end) { return nameOf(Reference(end.edge), doc) + " at " + formatValue(end.at, Unit::Fraction); };
            const bool whole = stretch.from.edge == stretch.to.edge && std::abs(std::abs(stretch.to.at - stretch.from.at) - 1.0) < 1e-9;
            names << QString::fromStdString((whole ? nameOf(Reference(stretch.from.edge), doc) : "from " + place(stretch.from) + " to " + place(stretch.to)) + " on " + panel);
        }
        return names.join(",\n");
    };
    // The panels of a side, each once, in order.
    const auto panelsOf = [&](const std::vector<SeamStretch>& side) {
        QStringList names;
        for (const SeamStretch& stretch : side)
            if (!names.contains(panelName(stretch.panel))) names << panelName(stretch.panel);
        return names.join(", ");
    };
    // The words each card shows; the cards are made again only when they change.
    struct Shown {
        SeamId id;
        QString partner, lengths{}, gathered{}, about;
        double fold, opens, hold;
        bool broken, reversed, on;
        bool waits = false;   // its edges are those of a layer that is switched off: it sews again with the layer
        bool uneven = false;  // the edges differ in length: one side is gathered
    };
    std::vector<Shown> rows;
    std::string signature = own ? std::to_string(own->value) : "-";
    for (const SeamId id : mine) {
        const Seam& seam = doc.get(id);
        const auto onOwn = [&](const SeamStretch& stretch) { return own && stretch.panel == *own; };
        const bool swap = own && !std::ranges::any_of(seam.a, onOwn);  // this panel's side first
        const std::vector<SeamStretch>& here = swap ? seam.b : seam.a;
        const std::vector<SeamStretch>& there = swap ? seam.a : seam.b;
        const SeamResult* sewn = sewnOf(id);
        Shown row{.id = id,
                  .partner = !own                                ? panelsOf(here) + "  ↔  " + panelsOf(there)
                             : std::ranges::all_of(there, onOwn) ? QString("Itself")
                                                                 : panelsOf(there),
                  .about = sideName(here) + "\nsewn to " + sideName(there),
                  .fold = seam.fold,
                  .opens = seam.opens,
                  .hold = seam.hold,
                  .broken = sewn && !sewn->sewn(),
                  .reversed = seam.a.front().forwards == seam.b.front().forwards,
                  .on = seam.on};
        const auto ofALayerOff = [&](const SeamStretch& stretch) { return doc.contains(stretch.from.edge.op) && !doc.enabled(stretch.from.edge.op); };
        row.waits = row.broken && std::ranges::all_of(seam.a, ofALayerOff) && std::ranges::all_of(seam.b, ofALayerOff);
        if (row.waits) {
            row.lengths = "Off";
            row.gathered = "with its layer";
            row.about = "Its layer is switched off: it sews again when the layer is switched on.\n" + row.about;
        } else if (row.broken) {
            row.lengths = "Broken";
            row.about = QString::fromStdString("Broken: " + sewn->problem + ".\nIt comes back if the edge does.\n") + row.about;
        } else if (sewn) {
            const double mineLong = swap ? sewn->lengthB : sewn->lengthA, otherLong = swap ? sewn->lengthA : sewn->lengthB;
            if (!sewn->uneven()) {
                row.lengths = QString::fromStdString(formatValue(mineLong, Unit::Length));
                row.gathered = "even";
            } else {
                row.lengths = QString::fromStdString(formatValue(mineLong, Unit::Length) + "  →  " + formatValue(otherLong, Unit::Length));
                // The two lengths say it on the card's line, in orange.
                row.about += QString::fromStdString("\n" + formatValue(std::abs(mineLong - otherLong), Unit::Length) + " gathered.");
                row.uneven = true;
            }
        }
        if (!row.on) {
            if (!row.broken) row.gathered = "off";
            row.about = "Switched off: it sews nothing until its switch is clicked.\n" + row.about;
        }
        row.about += QString::fromStdString("\nFold " + formatValue(seam.fold, Unit::Angle) + ", opens " + formatValue(seam.opens, Unit::Angle) + ", hold " + formatValue(seam.hold, Unit::Fraction)
                                            + ". Click the card to open or close it.");
        // The numbers and the tooltip are not in it: a card whose only change is in them is set in place.
        signature += "," + std::to_string(id.value) + row.partner.toStdString() + (row.reversed ? "r" : "") + (row.broken ? "b" : "") + (row.uneven ? "u" : "") + (row.on ? "" : "o") + (row.waits ? "w" : "");
        rows.push_back(row);
    }
    seamsSection_->setVisible(!rows.empty());
    if (signature == shownSeams_) {
        for (std::size_t i = 0; i < rows.size() && i < seamCards_.size(); ++i) {
            if (seamCards_[i].lengths->text() != rows[i].lengths) seamCards_[i].lengths->setText(rows[i].lengths);
            seamCards_[i].fold->show(rows[i].fold);
            seamCards_[i].opens->show(rows[i].opens);
            seamCards_[i].hold->show(rows[i].hold);
            seamCards_[i].gathered = rows[i].gathered;
            seamCards_[i].about = rows[i].about;
        }
        sayOpenSeams();
        return;
    }
    hover(std::nullopt);  // the card pointed at goes with the others
    shownSeams_ = signature;
    seams_ = mine;
    seamCards_.clear();
    while (const QLayoutItem* item = seamRows_->takeAt(0)) {
        retire(item->widget());
        delete item;
    }
    for (const Shown& row : rows) {
        auto* card = new QFrame(seamsSection_->content());
        const QString name = QString("seam%1").arg(row.id.value);
        card->setObjectName(name);
        auto* column = new QVBoxLayout(card);
        column->setSpacing(4);
        // The card's line is a band as a layer's bar is: who it sews to and by how much, and its buttons.
        auto* head = new QFrame(card);
        head->setObjectName("seamHead");
        column->addWidget(head);
        auto* line = new QHBoxLayout(head);
        line->setContentsMargins(8, 2, 4, 2);
        line->setSpacing(4);
        // One that waits for its layer is grey as one switched off, not red as one that is broken.
        const QColor named = row.waits ? theme::quiet : row.broken ? theme::error : row.on ? theme::seam : theme::quiet;
        auto* partner = new ElidedButton(row.partner, head);
        partner->setObjectName("seamName");
        partner->setIcon(icon(Icon::Sew, named));
        partner->setFlat(true);
        partner->setStyleSheet(QString("text-align: left; color: %1;").arg(named.name()));
        // The name gives way before what is beside it.
        partner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        const SeamId id = row.id;
        connect(partner, &QPushButton::clicked, this, [this, id] { toggleSeam(id); });
        // Uneven lengths in orange, so a gathered seam stands out from an even one.
        const QColor said = row.waits ? theme::quiet : row.broken ? theme::error : !row.on ? theme::quiet : row.uneven ? theme::uneven : theme::text;
        auto* lengths = new QLabel(row.lengths, head);
        lengths->setObjectName("seamLengths");
        lengths->setStyleSheet(theme::textColour(said));
        auto* state = new QLabel(head);
        state->setObjectName("seamState");
        // Cut off at the dock's edge rather than wrapped or widening it.
        lengths->setMinimumWidth(1);
        state->setMinimumWidth(1);
        // Checked: both sides run the way their outlines do, start to start, which twists two pieces lying side by side.
        QToolButton* reversed = smallButton(Icon::Twist, row.reversed ? theme::seam : theme::quiet,
                                            "Turn the second side round: swap which of its ends meets which.\n"
                                            "The dotted links on the table show which do.", head);
        reversed->setObjectName("reversed");
        reversed->setCheckable(true);
        reversed->setChecked(row.reversed);
        connect(reversed, &QToolButton::clicked, this, [this, id] { turnSeam(id); });
        QToolButton* bin = smallButton(Icon::Delete, theme::quiet, "Remove this seam", head);
        bin->setObjectName("remove");
        connect(bin, &QToolButton::clicked, this, [this, id] { removeSeam(id); });
        QToolButton* power = smallButton(row.on ? Icon::Active : Icon::Inactive, row.on ? theme::text : theme::quiet,
                                         row.on ? "Switch off: it sews nothing" : "Switch on", head);
        power->setObjectName("switch");
        connect(power, &QToolButton::clicked, this, [this, id, on = row.on] { switchSeam(id, !on); });
        line->addWidget(partner, 1);
        line->addWidget(lengths);
        line->addWidget(state);
        line->addWidget(reversed);
        line->addWidget(bin);
        line->addWidget(power);  // at the right, where a layer's eye is
        auto* folding = new QWidget(card);
        column->addWidget(folding);
        auto* pressing = new QGridLayout(folding);
        pressing->setContentsMargins(26, 2, 4, 0);  // as a layer's fields
        pressing->setSpacing(4);
        pressing->setColumnStretch(1, 1);
        int next = 0;
        const auto number = [&](const char* what, const char* objectName, Unit unit, double value,
                                std::optional<double> session::FoldSeam::* which,
                                void (AttributeEditor::*typed)(SeamId, const QString&), const char* tip) {
            pressing->addWidget(new QLabel(what, card), next, 0);
            auto* field = new ValueField(unit, card);
            field->setObjectName(objectName);
            field->show(value);
            field->setToolTip(tip);
            connect(field, &ValueField::typed, this, [this, id, typed](const QString& text) { emit (this->*typed)(id, text); });
            connect(field, &ValueField::dragged, this, [this, id, which](double pulled, session::DragPhase phase) {
                session::FoldSeam fold{.seam = id, .pulled = true};
                fold.*which = pulled;
                emit seamDragged(fold, phase);
            });
            pressing->addWidget(field, next++, 1);
            return field;
        };
        ValueField* fold = number("Fold", "seamFold", Unit::Angle, row.fold, &session::FoldSeam::degrees, &AttributeEditor::seamFoldTyped,
                                  "Fold: how far the cloth is turned at this seam, as a crease turns it at its line.\n"
                                  "180: one side folded flat onto the other, towards the front; -180: towards the back; 0: no fold.\n"
                                  "For a seam that runs down a pleat's fold.");
        ValueField* opens = number("Opens", "seamOpens", Unit::Angle, row.opens, &session::FoldSeam::opens, &AttributeEditor::seamOpensTyped,
                                   "Opens: how many degrees less the cloth is turned at the seam's lower end than at its upper end.\n"
                                   "A fold of 180 that opens 180 is folded right back at the top and not at all at the hem, as a pleat that opens.");
        ValueField* hold = number("Hold", "seamHold", Unit::Fraction, row.hold, &session::FoldSeam::hold, &AttributeEditor::seamHoldTyped,
                                  "Hold: how firmly the seam keeps its fold. 100 %: firmly; 0 %: not at all, the cloth bends as it pleases.");
        openSeamCard(*card, *head, *folding, std::ranges::contains(unfolded_, id));
        head->installEventFilter(this);
        card->installEventFilter(this);
        seamRows_->addWidget(card);
        seamCards_.push_back({.card = card, .head = head, .folding = folding, .lengths = lengths, .state = state, .fold = fold, .opens = opens, .hold = hold, .gathered = row.gathered, .about = row.about, .open = {},
                              .broken = row.broken, .uneven = row.uneven, .off = !row.on});
    }
    sayOpenSeams();
}

void AttributeEditor::toggleSeam(SeamId seam) {
    const auto at = std::ranges::find(seams_, seam) - seams_.begin();
    if (at >= std::ssize(seamCards_)) return;
    const bool opens = !std::ranges::contains(unfolded_, seam);
    if (opens) unfolded_.push_back(seam);
    else std::erase(unfolded_, seam);
    const SeamCard& card = seamCards_[static_cast<std::size_t>(at)];
    openSeamCard(*card.card, *card.head, *card.folding, opens);
}

void AttributeEditor::turnSeam(SeamId seam) { emit seamTurned(seam); }

void AttributeEditor::removeSeam(SeamId seam) { emit seamRemoved(seam); }

void AttributeEditor::switchSeam(SeamId seam, bool on) { emit seamSwitched(seam, on); }

void AttributeEditor::hoverLayer(std::optional<OpId> layer) {
    if (layer == hoveredLayer_) return;
    hoveredLayer_ = layer;
    emit layerHovered(layer);
}

void AttributeEditor::hover(std::optional<SeamId> seam) {
    if (seam == hovered_) return;
    hovered_ = seam;
    emit seamHovered(seam);
}

//----------------------------------------------------------------------------
// A layer dragged by its name to another place.

QRect AttributeEditor::placeOf(OpId layer) const {
    const LayerRow* row = findBy(rows_, layer, &LayerRow::layer);
    return row ? layerRows_->itemAt(layerRows_->indexOf(row->card))->geometry() : QRect();
}

// Where a dragged layer lands is read off the rows as the layout places them (not
// as they slide): the free rows whose middle is above `y` are newer than it, the
// rest older. A mirror applied last never moves, and nothing goes below the base.
std::optional<AttributeEditor::Drop> AttributeEditor::dropAt(OpId layer, int y) const {
    std::vector<OpId> passed;  // the other layers that can be passed, newest first
    for (const LayerRow& row : rows_)
        if (!(row.layer == layer) && !std::ranges::contains(onTop_, row.layer)) passed.push_back(row.layer);
    if (passed.empty()) return std::nullopt;
    std::size_t newer = 0;
    while (newer + 1 < passed.size() && placeOf(passed[newer]).center().y() < y) ++newer;
    std::vector<OpId> others = made_;  // without the dragged one: where it goes is counted among these
    std::erase(others, layer);
    // Right after the newest layer that stays older.
    return Drop{static_cast<std::size_t>(std::ranges::find(others, passed[newer]) - others.begin()) + 1, passed[newer]};
}

// The dragged row moves to just above `above` in the layout and every row that
// has to move slides to its new place, so that the gap follows the mouse.
void AttributeEditor::makeRoom(QWidget* row, OpId above) {
    const LayerRow* found = findBy(rows_, above, &LayerRow::layer);
    if (!found || layerRows_->indexOf(row) == layerRows_->indexOf(found->card) - 1) return;
    const QWidget* target = found->card;
    std::vector<std::pair<QWidget*, QPoint>> before;
    for (int i = 0; i < layerRows_->count(); ++i)
        if (QWidget* other = layerRows_->itemAt(i)->widget()) before.emplace_back(other, other->pos());
    layerRows_->removeWidget(row);
    layerRows_->insertWidget(layerRows_->indexOf(target), row);
    layerPage_->layout()->activate();
    for (const auto& [other, from] : before) {
        const QPoint to = other->pos();
        if (from == to) continue;
        for (const QPointer<QPropertyAnimation>& old : slides_)
            if (old && old->targetObject() == other) old->stop();
        std::erase_if(slides_, [](const QPointer<QPropertyAnimation>& slide) { return slide.isNull(); });
        other->move(from);
        auto* slide = new QPropertyAnimation(other, "pos", this);
        slide->setDuration(140);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setStartValue(from);
        slide->setEndValue(to);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
        slides_.emplace_back(slide);
    }
}

void AttributeEditor::endDrag(bool drop) {
    if (!dragging_) return;
    const Dragging was = std::move(*dragging_);
    dragging_.reset();
    if (was.picture) was.picture->deleteLater();
    if (!was.started) return;
    QGuiApplication::restoreOverrideCursor();
    if (was.row) was.row->setGraphicsEffect(nullptr);  // the gap is full again, where it will land
    const auto now = static_cast<std::size_t>(std::ranges::find(made_, was.layer) - made_.begin());
    // Reported after this event: the rows are made again, and this button goes with them.
    const auto later = [this](auto what) { QMetaObject::invokeMethod(this, what, Qt::QueuedConnection); };
    if (drop && was.drop && was.drop->to != now) later([this, layer = was.layer, to = was.drop->to] { moveLayer(layer, to); });
    else later([this] { shownLayers_.clear(); emit layerOpened(); });  // put back as it was
}

bool AttributeEditor::eventFilter(QObject* watched, QEvent* event) {
    if (const LayerRow* row = findBy(rows_, watched, &LayerRow::card)) {
        if (event->type() == QEvent::Enter) hoverLayer(row->layer);
        if (event->type() == QEvent::Leave && hoveredLayer_ == row->layer) hoverLayer(std::nullopt);
        return false;
    }
    for (std::size_t i = 0; i < seamCards_.size() && i < seams_.size(); ++i) {
        const SeamCard& seam = seamCards_[i];
        if (seam.card == watched) {
            if (event->type() == QEvent::Enter) hover(seams_[i]);
            if (event->type() == QEvent::Leave) hover(std::nullopt);
            return false;
        }
        if (seam.head != watched) continue;
        // A click on the top of the card opens it, and closes it again.
        const QEvent::Type type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick && type != QEvent::MouseButtonRelease) return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        if (type == QEvent::MouseButtonRelease && seam.head->rect().contains(mouse->position().toPoint())) toggleSeam(seams_[i]);
        return true;  // the top keeps the press, so that the release comes to it
    }
    // A layer is taken by its name, or anywhere else on its bar.
    const LayerRow* taken = findBy(rows_, watched, &LayerRow::name);
    const bool byBar = !taken;
    if (byBar) taken = findBy(rows_, watched, &LayerRow::bar);
    if (!taken) return QScrollArea::eventFilter(watched, event);
    const OpId layer = taken->layer;
    // The base shape and a mirror applied last stay where they are.
    const bool moves = layer != made_.front() && !std::ranges::contains(onTop_, layer);
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease) return false;
    const auto* mouse = static_cast<QMouseEvent*>(event);
    const QPoint where = mouse->globalPosition().toPoint();
    if (type == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
        if (moves) dragging_ = Dragging{.layer = layer, .from = where};
        return byBar;  // the bar keeps its press; the name is a button, which needs it
    }
    if (type == QEvent::MouseMove && dragging_ && (mouse->buttons() & Qt::LeftButton)) {
        if (!dragging_->started && (where - dragging_->from).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
            QWidget* row = taken->card;
            dragging_->started = true;
            dragging_->row = row;
            dragging_->grabbed = layerPage_->mapFromGlobal(dragging_->from).y() - row->y();
            // A picture of the row follows the mouse; the row stays behind as a dim gap.
            auto* picture = new QLabel(layerPage_);
            picture->setPixmap(row->grab());
            picture->setAttribute(Qt::WA_TransparentForMouseEvents);
            picture->setStyleSheet(QString("border: 1px solid %1; border-radius: 6px; background: %2;").arg(theme::cardEdgeViewed.name(), theme::header.name()));
            picture->setGeometry(row->geometry());
            auto* fade = new QGraphicsOpacityEffect(picture);
            fade->setOpacity(0.9);
            picture->setGraphicsEffect(fade);
            picture->show();
            picture->raise();
            dragging_->picture = picture;
            auto* dim = new QGraphicsOpacityEffect(row);
            dim->setOpacity(0.25);
            row->setGraphicsEffect(dim);
            QGuiApplication::setOverrideCursor(Qt::ClosedHandCursor);
        }
        if (dragging_->started) {
            if (!dragging_->row || !dragging_->picture) return true;  // the rows were made again meanwhile
            // Near the top or bottom edge of the list, it scrolls on.
            const int inView = layerScroll_->viewport()->mapFromGlobal(where).y();
            QScrollBar* bar = layerScroll_->verticalScrollBar();
            if (inView < 28) bar->setValue(bar->value() - 14);
            else if (inView > layerScroll_->viewport()->height() - 28) bar->setValue(bar->value() + 14);
            const int top = layerPage_->mapFromGlobal(where).y() - dragging_->grabbed;
            const QRect room = layerRows_->geometry();
            const int height = dragging_->picture->height();
            dragging_->picture->move(dragging_->picture->x(), std::clamp(top, room.top(), std::max(room.top(), room.bottom() - height)));
            if (const std::optional<Drop> at = dropAt(layer, dragging_->picture->geometry().center().y())) {
                dragging_->drop = at;
                makeRoom(dragging_->row, at->above);
            }
            return true;
        }
    } else if (type == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
        const bool dragged = dragging_ && dragging_->started;
        if (dragging_) endDrag(true);
        if (dragged) return true;  // a drag is not a click
        // The name clicks itself; let go on the bar, its name is clicked for it.
        if (byBar && static_cast<QWidget*>(watched)->rect().contains(mouse->position().toPoint())) {
            taken->name->click();
            return true;
        }
    }
    return false;
}

} // namespace twintailor::ui
