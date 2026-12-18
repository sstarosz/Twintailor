#include "twintailor/ui/ParametersPanel.h"

#include <QComboBox>
#include <QEnterEvent>
#include <QGridLayout>
#include <QSizePolicy>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "Icons.h"
#include "NameField.h"
#include "Retire.h"

namespace twintailor::ui {

namespace {

// A measurement's row: it tells when the pointer comes onto it and leaves it.
class PointedRow : public QWidget {
public:
    PointedRow(std::function<void(bool)> pointed, QWidget* parent) : QWidget(parent), pointed_(std::move(pointed)) {}

protected:
    void enterEvent(QEnterEvent* event) override {
        pointed_(true);
        QWidget::enterEvent(event);
    }
    void leaveEvent(QEvent* event) override {
        pointed_(false);
        QWidget::leaveEvent(event);
    }

private:
    std::function<void(bool)> pointed_;
};

} // namespace

ParametersPanel::ParametersPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("parameters");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(6, 4, 6, 6);
    QToolButton* add = smallButton(Icon::Plus, theme::text, "Add a parameter", this);
    auto* kinds = new QMenu(add);
    kinds->setObjectName("parameterKinds");
    connect(kinds->addAction("A length, in cm"), &QAction::triggered, this, [this] { emit addRequested(Unit::Length); });
    connect(kinds->addAction("A share, in %"), &QAction::triggered, this, [this] { emit addRequested(Unit::Fraction); });
    // popup, not exec: the click returns at once, so that a value typed before it is taken first.
    connect(add, &QToolButton::clicked, this, [add, kinds] { kinds->popup(add->mapToGlobal(QPoint(0, add->height()))); });
    auto* top = new QHBoxLayout();
    top->addStretch(1);
    top->addWidget(add);
    column->addLayout(top);
    grid_ = new QGridLayout();
    grid_->setHorizontalSpacing(6);
    grid_->setVerticalSpacing(3);
    grid_->setColumnStretch(0, 1);
    column->addLayout(grid_);
    measuredTitle_ = new QLabel("Measurements", this);
    measuredTitle_->setStyleSheet(theme::textColour(theme::quiet));
    measuredTitle_->hide();
    column->addWidget(measuredTitle_);
    measured_ = new QVBoxLayout();
    measured_->setSpacing(3);
    column->addLayout(measured_);
    column->addStretch(1);
}

void ParametersPanel::showMeasurements(const Document& doc) {
    const std::vector<MeasurementId> measurements = doc.measurements();
    if (!std::ranges::equal(measurements, measures_, {}, {}, &MeasureRow::measurement)) {
        for (const MeasureRow& row : measures_) retire(row.row);
        measures_.clear();
        emit measurementPointed(std::nullopt);  // the row pointed at may be gone
        for (const MeasurementId id : measurements) {
            MeasureRow made{.measurement = id};
            made.row = new PointedRow([this, id](bool on) { emit measurementPointed(on ? std::optional(id) : std::nullopt); }, this);
            auto* across = new QHBoxLayout(made.row);
            across->setContentsMargins(0, 0, 0, 0);
            across->setSpacing(2);
            made.name = new NameField(made.row);
            made.name->setObjectName("measurementName");
            made.name->setMinimumWidth(made.name->fontMetrics().horizontalAdvance("ankle") + 16);  // a short name fits beside all the rest, with the dock as wide as it starts
            made.name->setFrame(false);
            connect(made.name, &QLineEdit::editingFinished, this, [this, id, name = made.name] {
                if (name->isModified()) emit measurementRenamed(id, name->text().trimmed());
                name->setModified(false);
            });
            made.length = new QLabel(made.row);
            made.ease = new NameField(made.row);
            made.ease->setObjectName("measurementEase");
            made.ease->setMaximumWidth(64);
            made.ease->setPlaceholderText("ease");
            made.ease->setToolTip("Room to leave for a garment, added to this length wherever a formula uses it: 2 cm, or -3 % for a stocking that is tighter than the body");
            connect(made.ease, &QLineEdit::editingFinished, this, [this, id, ease = made.ease] {
                if (ease->isModified()) emit measurementEased(id, ease->text().trimmed());
                ease->setModified(false);
            });
            made.lie = new QComboBox(made.row);
            made.lie->addItems({"level", "across"});
            made.lie->setToolTip("How the tape lies: level, as round a waist, or straight across an arm or a leg");
            connect(made.lie, &QComboBox::activated, this, [this, id](int chosen) { emit lieChosen(id, chosen == 0 ? TapeLie::Level : TapeLie::Across); });
            made.place = new QToolButton(made.row);
            made.place->setText("Place");
            made.place->setAutoRaise(true);  // flat until pointed at, as the buttons beside it
            made.place->setToolTip("The avatar has another shape: click, then click the body where this is measured");
            connect(made.place, &QToolButton::clicked, this, [this, id] { emit placeRequested(id); });
            made.eye = smallButton(Icon::Eye, theme::text, {}, made.row);
            connect(made.eye, &QToolButton::clicked, this, [this, id] { emit measurementShownChanged(id, std::ranges::contains(hiddenMeasurements_, id)); });
            made.bin = smallButton(Icon::Delete, theme::quiet, "Remove this measurement", made.row);
            connect(made.bin, &QToolButton::clicked, this, [this, id] { emit measurementRemoved(id); });
            across->addWidget(made.name, 1);
            for (QWidget* widget : std::initializer_list<QWidget*>{made.length, made.ease, made.lie, made.place, made.eye, made.bin}) across->addWidget(widget);
            measured_->addWidget(made.row);
            measures_.push_back(made);
        }
        showEyes();
    }
    measuredTitle_->setVisible(!measures_.empty());
    for (const MeasureRow& row : measures_) {
        const Measurement& measured = doc.get(row.measurement);
        row.name->showName(QString::fromStdString(measured.name));
        row.length->setText(QString::fromStdString(formatValue(measured.length, Unit::Length) + (measured.ease == 0.0 ? "" : "  " + formatValue(measured.eased(), Unit::Length))));
        row.ease->showName(measured.ease == 0.0 ? QString() : QString::fromStdString(measured.easeInPercent ? formatValue(measured.ease / 100.0, Unit::Fraction) : formatValue(measured.ease, Unit::Length)));
        // One to be placed keeps the length it had, shown quietly.
        const bool along = measured.lie == TapeLie::Along;
        const QString how = along ? "How far along the skin" : "How far round";
        row.length->setStyleSheet(theme::textColour(measured.placed() ? theme::text : theme::quiet));
        row.length->setToolTip(measured.placed() ? how : how + " the body before: it is to be placed on this one");
        row.lie->setCurrentIndex(measured.lie == TapeLie::Across ? 1 : 0);
        row.lie->setVisible(measured.placed() && !along);  // a tape along the skin has no other way to lie
        row.place->setVisible(!measured.placed());
    }
}

void ParametersPanel::showEyes() {
    for (const MeasureRow& row : measures_) {
        const bool shown = !std::ranges::contains(hiddenMeasurements_, row.measurement);
        row.eye->setIcon(shown ? icon(Icon::Eye, theme::text) : icon(Icon::EyeShut, theme::switchedOff));
        row.eye->setToolTip(shown ? "Its tape is drawn on the body in 3D. Click to hide it; formulas use its length as before."
                                  : "Hidden in 3D, except while the pointer is on this row. Click to show it.");
    }
}

void ParametersPanel::showMeasurementStates(const std::vector<MeasurementId>& hidden) {
    if (hidden == hiddenMeasurements_) return;
    hiddenMeasurements_ = hidden;
    showEyes();
}

QLineEdit* ParametersPanel::nameField(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->name : nullptr;
}

QLabel* ParametersPanel::lengthLabel(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->length : nullptr;
}

QLineEdit* ParametersPanel::easeField(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->ease : nullptr;
}

QComboBox* ParametersPanel::lieChoice(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->lie : nullptr;
}

QToolButton* ParametersPanel::placeButton(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->place : nullptr;
}

QToolButton* ParametersPanel::eyeButton(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->eye : nullptr;
}

QToolButton* ParametersPanel::removeButton(MeasurementId measurement) const {
    const MeasureRow* row = findBy(measures_, measurement, &MeasureRow::measurement);
    return row ? row->bin : nullptr;
}

void ParametersPanel::show(const Document& doc, const Result& shapes) {
    showMeasurements(doc);
    const std::vector<Param> parameters = doc.parameters();
    // The rows are made again only when the list itself changed.
    bool same = parameters.size() == rows_.size();
    for (std::size_t i = 0; same && i < parameters.size(); ++i)
        same = rows_[i].parameter == parameters[i] && rows_[i].field->unit() == doc.get(parameters[i]).unit;
    if (!same) {
        while (const QLayoutItem* item = grid_->takeAt(0)) {
            retire(item->widget());
            delete item;
        }
        rows_.clear();
        int row = 0;
        for (const Param parameter : parameters) {
            auto* name = new NameField(this);
            name->setObjectName("parameterName");
            name->setFrame(false);
            connect(name, &QLineEdit::editingFinished, this, [this, parameter, name] {
                if (name->isModified()) emit renamed(parameter, name->text().trimmed());
                name->setModified(false);
            });
            auto* field = new ValueField(doc.get(parameter).unit, this);
            // As wide as a number needs, and no wider: the name takes the rest of the row.
            field->setSizePolicy(QSizePolicy::Fixed, field->sizePolicy().verticalPolicy());
            connect(field, &ValueField::typed, this, [this, parameter](const QString& text) { emit valueTyped(parameter, text); });
            connect(field, &ValueField::dragged, this, [this, parameter](double value, session::DragPhase phase) { emit valueDragged(parameter, value, phase); });
            QToolButton* copy = smallButton(Icon::Copy, theme::quiet, "Duplicate this parameter: the same value or formula under its name with \"_copy\".", this);
            copy->setObjectName("duplicateParameter");
            connect(copy, &QToolButton::clicked, this, [this, parameter] { emit duplicateRequested(parameter); });
            QToolButton* bin = smallButton(Icon::Delete, theme::quiet, "Remove this parameter. Formulas that use it show a problem until they are changed.", this);
            bin->setObjectName("removeParameter");
            connect(bin, &QToolButton::clicked, this, [this, parameter] { remove(parameter); });
            auto* uses = new QLabel(this);
            uses->setObjectName("parameterUses");
            uses->setStyleSheet(theme::textColour(theme::quiet));
            auto* problem = new QLabel(this);
            problem->setWordWrap(true);
            problem->setStyleSheet(theme::textColour(theme::error));
            problem->hide();
            grid_->addWidget(name, row, 0);
            grid_->addWidget(uses, row, 1);
            grid_->addWidget(field, row, 2);
            grid_->addWidget(copy, row, 3);
            grid_->addWidget(bin, row, 4);
            grid_->addWidget(problem, row + 1, 0, 1, 5);
            rows_.push_back({parameter, name, uses, field, problem});
            row += 2;
        }
    }
    const std::vector<std::pair<Param, std::size_t>> counted = fieldsUsing(doc);  // in the order of the rows
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const Row& row = rows_[i];
        const QString name = QString::fromStdString(doc.get(row.parameter).name);
        row.name->showName(name);
        row.name->setToolTip(name + "\nThe name formulas use: letters, digits and underscores, starting with a letter.");
        row.field->show(doc.get(row.parameter).value, doc, shapes);
        // How many fields a change of it changes: of layers, and other parameters.
        const std::size_t using_ = counted[i].second;
        const QString uses = using_ == 0 ? QString("unused") : QString("%1 %2").arg(using_).arg(using_ == 1 ? "use" : "uses");
        if (row.uses->text() != uses) {
            row.uses->setText(uses);
            row.uses->setToolTip(using_ == 0 ? QString("No field uses %1.").arg(name)
                                             : QString("%1 %2 use %3: a change of it changes them all.").arg(using_).arg(using_ == 1 ? "field" : "fields").arg(name));
        }
        QString words;
        for (const Error& error : shapes.errors)
            if (const Param* where = std::get_if<Param>(&error.where); where && *where == row.parameter) words = QString::fromStdString(error.message);
        row.problem->setText(words);
        row.problem->setVisible(!words.isEmpty());
    }
}

ValueField* ParametersPanel::field(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->field : nullptr;
}

QLineEdit* ParametersPanel::nameField(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->name : nullptr;
}

QString ParametersPanel::problemShown(Param parameter) const {
    const Row* row = findBy(rows_, parameter, &Row::parameter);
    return row ? row->problem->text() : QString();
}

void ParametersPanel::remove(Param parameter) { emit removeRequested(parameter); }

} // namespace twintailor::ui
