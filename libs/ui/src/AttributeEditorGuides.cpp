// The card of the guide chosen on the table: what it is called, what it hangs from, how far, and the
// panels it is on.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <format>

#include "twintailor/core/Find.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/ValueField.h"
#include "Icons.h"
#include "Section.h"

namespace twintailor::ui {

namespace {

QLabel* quiet(const QString& words, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setStyleSheet(theme::textColour(theme::quiet));
    return label;
}

const char* sideWords(GuideDirection direction, PanelSide side) {
    switch (side) {
    case PanelSide::Top: return "the top of the panel";
    case PanelSide::Bottom: return "the bottom of the panel";
    case PanelSide::Left: return "the left of the panel";
    case PanelSide::Right: return "the right of the panel";
    }
    return direction == GuideDirection::Level ? "the top of the panel" : "the left of the panel";
}

} // namespace

void AttributeEditor::buildGuideCard() {
    guideSection_ = new Section("Guide", page_);
    auto* grid = new QGridLayout(guideSection_->content());
    grid->setContentsMargins(8, 6, 8, 6);
    grid->setSpacing(4);
    QWidget* parent = guideSection_->content();
    grid->addWidget(quiet("Name", parent), 0, 0);
    guideName_ = new QLineEdit(parent);
    guideName_->setObjectName("guideName");
    guideName_->setToolTip("What the table writes beside the line.");
    grid->addWidget(guideName_, 0, 1);
    grid->addWidget(quiet("Hangs from", parent), 1, 0);
    guideFrom_ = new QComboBox(parent);
    guideFrom_->setObjectName("guideFrom");
    guideFrom_->setToolTip("A level line is measured from the top or the bottom of each panel as it starts, or from another level line; an upright one from the left or the right, or from another upright line.");
    grid->addWidget(guideFrom_, 1, 1);
    grid->addWidget(quiet("Distance", parent), 2, 0);
    guideDistance_ = new ValueField(Unit::Length, parent);
    guideDistance_->setObjectName("guideDistance");
    guideDistance_->setToolTip("How far it is from what it hangs from, into the panel: a number, or a formula such as = leg / 2 - 5 cm. Drag the line on the table to change it.");
    guideDistance_->setDragStep(0.5);
    grid->addWidget(guideDistance_, 2, 1);
    grid->addWidget(quiet("On panels", parent), 3, 0, Qt::AlignTop);
    auto* panels = new QWidget(parent);
    guidePanels_ = new QVBoxLayout(panels);
    guidePanels_->setContentsMargins(0, 0, 0, 0);
    guidePanels_->setSpacing(2);
    grid->addWidget(panels, 3, 1);
    guideWords_ = new QLabel(parent);
    guideWords_->setObjectName("guideProblem");
    guideWords_->setWordWrap(true);
    guideWords_->setStyleSheet(theme::textColour(theme::error));
    grid->addWidget(guideWords_, 4, 0, 1, 2);
    guideRemove_ = new QPushButton(icon(Icon::Delete, theme::error), "Remove the guide", parent);
    guideRemove_->setObjectName("guideRemove");
    grid->addWidget(guideRemove_, 5, 0, 1, 2);
    grid->setColumnStretch(1, 1);
    guideSection_->setVisible(false);

    connect(guideName_, &QLineEdit::editingFinished, this, [this] {
        if (guide_) emit guideRenamed(*guide_, guideName_->text());
    });
    connect(guideFrom_, &QComboBox::activated, this, [this](int row) {
        if (!guide_ || row < 0 || static_cast<std::size_t>(row) >= fromChoices_.size()) return;
        const auto& choice = fromChoices_[static_cast<std::size_t>(row)];
        if (const PanelSide* side = std::get_if<PanelSide>(&choice)) emit guideHungOnSide(*guide_, *side);
        else emit guideHungOnGuide(*guide_, std::get<GuideId>(choice));
    });
    connect(guideDistance_, &ValueField::typed, this, [this](const QString& text) {
        if (guide_) emit guideDistanceTyped(*guide_, text);
    });
    connect(guideRemove_, &QPushButton::clicked, this, [this] {
        if (guide_) emit guideRemoved(*guide_);
    });
}

QCheckBox* AttributeEditor::guidePanelBox(PanelId panel) const {
    for (const auto& [on, box] : panelBoxes_)
        if (on == panel) return box;
    return nullptr;
}

QString AttributeEditor::guideProblem() const { return guideWords_->text(); }

void AttributeEditor::showGuide(const Document& doc, const Result& shapes, GuideId id) {
    if (!(guide_ && *guide_ == id))
        if (QWidget* typing = QApplication::focusWidget(); typing && page_->isAncestorOf(typing)) typing->clearFocus();
    guide_ = id;
    const Guide& guide = doc.get(id);
    if (!guideName_->hasFocus()) guideName_->setText(QString::fromStdString(guide.name));

    // What it can hang from, and the panels it can be on: made again only when they change.
    std::string signature = std::format("{}", static_cast<int>(guide.direction));
    for (const GuideId other : doc.guides())
        if (!(other == id) && doc.get(other).direction == guide.direction) signature += std::format(",g{}={}", other.value, doc.get(other).name);
    for (const PanelId panel : doc.panels()) signature += std::format(",p{}={}", panel.value, doc.get(panel).name);
    if (signature != shownGuide_) {
        shownGuide_ = signature;
        const QSignalBlocker quietCombo(guideFrom_);
        guideFrom_->clear();
        fromChoices_.clear();
        const bool level = guide.direction == GuideDirection::Level;
        for (const PanelSide side : level ? std::array{PanelSide::Top, PanelSide::Bottom} : std::array{PanelSide::Left, PanelSide::Right}) {
            guideFrom_->addItem(sideWords(guide.direction, side));
            fromChoices_.emplace_back(side);
        }
        for (const GuideId other : doc.guides())
            if (!(other == id) && doc.get(other).direction == guide.direction) {
                guideFrom_->addItem(QString("the line “%1”").arg(QString::fromStdString(doc.get(other).name)));
                fromChoices_.emplace_back(other);
            }
        while (const QLayoutItem* item = guidePanels_->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        panelBoxes_.clear();
        for (const PanelId panel : doc.panels()) {
            auto* box = new QCheckBox(QString::fromStdString(doc.get(panel).name), guideSection_->content());
            box->setObjectName(QString("guidePanel%1").arg(panel.value));
            guidePanels_->addWidget(box);
            box->show();  // made while the card is shown
            panelBoxes_.emplace_back(panel, box);
            connect(box, &QCheckBox::clicked, this, [this, panel](bool on) {
                if (guide_) emit guidePanelSwitched(*guide_, panel, on);
            });
        }
    }
    {
        const QSignalBlocker quietCombo(guideFrom_);
        for (std::size_t i = 0; i < fromChoices_.size(); ++i)
            if (fromChoices_[i] == guide.from) guideFrom_->setCurrentIndex(static_cast<int>(i));
    }
    for (const auto& [panel, box] : panelBoxes_) {
        const QSignalBlocker quietBox(box);
        box->setChecked(std::ranges::contains(guide.panels, panel));
    }
    guideDistance_->show(guide.distance, doc, shapes);
    const std::string* problem = nullptr;
    if (const GuideResult* result = findBy(shapes.guides, id, &GuideResult::guide); result && !result->problem.empty()) problem = &result->problem;
    guideWords_->setText(problem ? QString::fromStdString(*problem) : QString());
    guideWords_->setVisible(problem != nullptr);
}

} // namespace twintailor::ui
