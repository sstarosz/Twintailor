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
    PointedRow(std::function<void(bool)> pointed,
               QWidget* parent)
        : QWidget(parent),
          m_pointed(std::move(pointed)) {}

protected:
    void enterEvent(QEnterEvent* event) override {
        m_pointed(true);
        QWidget::enterEvent(event);
    }
    void leaveEvent(QEvent* event) override {
        m_pointed(false);
        QWidget::leaveEvent(event);
    }

private:
    std::function<void(bool)> m_pointed;
};

// A widget of the row that shows `id`; null if none does.
template <class Row,
          class Id,
          class Part>
Part* partOf(const std::vector<Row>& rows,
             Id id,
             Id Row::* key,
             Part* Row::* part) {
    const Row* row = findBy(rows, id, key);
    return row ? row->*part : nullptr;
}

}  // namespace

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
    m_grid = new QGridLayout();
    m_grid->setHorizontalSpacing(6);
    m_grid->setVerticalSpacing(3);
    m_grid->setColumnStretch(0, 1);
    column->addLayout(m_grid);
    m_measuredTitle = new QLabel("Measurements", this);
    m_measuredTitle->setStyleSheet(theme::textColour(theme::quiet));
    m_measuredTitle->hide();
    column->addWidget(m_measuredTitle);
    m_measured = new QVBoxLayout();
    m_measured->setSpacing(3);
    column->addLayout(m_measured);
    column->addStretch(1);
}

void ParametersPanel::showMeasurements(const Document& doc) {
    const std::vector<MeasurementId> measurements = doc.measurements();
    if (!std::ranges::equal(measurements, m_measures, {}, {}, &MeasureRow::measurement)) {
        for (const MeasureRow& row : m_measures) {
            retire(row.row);
        }
        m_measures.clear();
        emit measurementPointed(std::nullopt);  // the row pointed at may be gone
        for (const MeasurementId id : measurements) {
            MeasureRow made{.measurement = id};
            made.row = new PointedRow([this, id](bool on) { emit measurementPointed(on ? std::optional(id) : std::nullopt); }, this);
            auto* across = new QHBoxLayout(made.row);
            across->setContentsMargins(0, 0, 0, 0);
            made.name = new NameField(made.row);
            made.name->setObjectName("measurementName");
            made.name->setFrame(false);
            connect(made.name, &QLineEdit::editingFinished, this, [this, id, name = made.name] {
                if (name->isModified()) {
                    emit measurementRenamed(id, name->text().trimmed());
                }
                name->setModified(false);
            });
            made.length = new QLabel(made.row);
            made.ease = new NameField(made.row);
            made.ease->setObjectName("measurementEase");
            made.ease->setMaximumWidth(64);
            made.ease->setPlaceholderText("ease");
            made.ease->setToolTip(
                "Room to leave for a garment, added to this length wherever a formula uses it: 2 cm, or -3 % for a stocking that is tighter than the body");
            connect(made.ease, &QLineEdit::editingFinished, this, [this, id, ease = made.ease] {
                if (ease->isModified()) {
                    emit measurementEased(id, ease->text().trimmed());
                }
                ease->setModified(false);
            });
            made.lie = new QComboBox(made.row);
            made.lie->addItems({"level", "across"});
            made.lie->setToolTip("How the tape lies: level, as round a waist, or straight across an arm or a leg");
            connect(made.lie, &QComboBox::activated, this,
                    [this, id](int chosen) { emit lieChosen(id, chosen == 0 ? TapeLie::Level : TapeLie::Across); });
            made.place = new QToolButton(made.row);
            made.place->setText("Place");
            made.place->setAutoRaise(true);  // flat until pointed at, as the buttons beside it
            made.place->setToolTip("The avatar has another shape: click, then click the body where this is measured");
            connect(made.place, &QToolButton::clicked, this, [this, id] { emit placeRequested(id); });
            made.bin = smallButton(Icon::Delete, theme::quiet, "Remove this measurement", made.row);
            connect(made.bin, &QToolButton::clicked, this, [this, id] { emit measurementRemoved(id); });
            across->addWidget(made.name, 1);
            for (QWidget* widget : std::initializer_list<QWidget*>{made.length, made.ease, made.lie, made.place, made.bin}) {
                across->addWidget(widget);
            }
            m_measured->addWidget(made.row);
            m_measures.push_back(made);
        }
    }
    m_measuredTitle->setVisible(!m_measures.empty());
    for (const MeasureRow& row : m_measures) {
        const Measurement& measured = doc.get(row.measurement);
        row.name->showName(QString::fromStdString(measured.name));
        row.length->setText(QString::fromStdString(formatValue(measured.length, Unit::Length) +
                                                   (measured.ease == 0.0 ? "" : "  " + formatValue(measured.eased(), Unit::Length))));
        row.ease->showName(measured.ease == 0.0
                               ? QString()
                               : QString::fromStdString(measured.easeInPercent ? formatValue(measured.ease / 100.0, Unit::Fraction)
                                                                               : formatValue(measured.ease, Unit::Length)));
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

QLineEdit* ParametersPanel::nameField(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::name);
}
QLabel* ParametersPanel::lengthLabel(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::length);
}
QLineEdit* ParametersPanel::easeField(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::ease);
}
QComboBox* ParametersPanel::lieChoice(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::lie);
}
QToolButton* ParametersPanel::placeButton(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::place);
}
QToolButton* ParametersPanel::removeButton(MeasurementId measurement) const {
    return partOf(m_measures, measurement, &MeasureRow::measurement, &MeasureRow::bin);
}

void ParametersPanel::show(const Document& doc,
                           const Result& shapes) {
    showMeasurements(doc);
    const std::vector<Param> parameters = doc.parameters();
    // The rows are made again only when the list itself changed.
    bool same = parameters.size() == m_rows.size();
    for (std::size_t i = 0; same && i < parameters.size(); ++i) {
        same = m_rows[i].parameter == parameters[i] && m_rows[i].field->unit() == doc.get(parameters[i]).unit;
    }
    if (!same) {
        while (const QLayoutItem* item = m_grid->takeAt(0)) {
            retire(item->widget());
            delete item;
        }
        m_rows.clear();
        int row = 0;
        for (const Param parameter : parameters) {
            auto* name = new NameField(this);
            name->setObjectName("parameterName");
            name->setFrame(false);
            connect(name, &QLineEdit::editingFinished, this, [this, parameter, name] {
                if (name->isModified()) {
                    emit renamed(parameter, name->text().trimmed());
                }
                name->setModified(false);
            });
            auto* field = new ValueField(doc.get(parameter).unit, this);
            // As wide as a number needs, and no wider: the name takes the rest of the row.
            field->setSizePolicy(QSizePolicy::Fixed, field->sizePolicy().verticalPolicy());
            connect(field, &ValueField::typed, this, [this, parameter](const QString& text) { emit valueTyped(parameter, text); });
            connect(field, &ValueField::dragged, this,
                    [this, parameter](double value, session::DragPhase phase) { emit valueDragged(parameter, value, phase); });
            QToolButton* copy = smallButton(Icon::Copy, theme::quiet,
                                            "Duplicate this parameter: the same value or formula under its name with \"_copy\".", this);
            copy->setObjectName("duplicateParameter");
            connect(copy, &QToolButton::clicked, this, [this, parameter] { emit duplicateRequested(parameter); });
            QToolButton* bin = smallButton(Icon::Delete, theme::quiet,
                                           "Remove this parameter. Formulas that use it show a problem until they are changed.", this);
            bin->setObjectName("removeParameter");
            connect(bin, &QToolButton::clicked, this, [this, parameter] { emit removeRequested(parameter); });
            auto* uses = new QLabel(this);
            uses->setObjectName("parameterUses");
            uses->setStyleSheet(theme::textColour(theme::quiet));
            auto* problem = new QLabel(this);
            problem->setWordWrap(true);
            problem->setStyleSheet(theme::textColour(theme::error));
            problem->hide();
            m_grid->addWidget(name, row, 0);
            m_grid->addWidget(uses, row, 1);
            m_grid->addWidget(field, row, 2);
            m_grid->addWidget(copy, row, 3);
            m_grid->addWidget(bin, row, 4);
            m_grid->addWidget(problem, row + 1, 0, 1, 5);
            m_rows.push_back({parameter, name, uses, field, problem});
            row += 2;
        }
    }
    const std::vector<std::pair<Param, std::size_t>> counted = fieldsUsing(doc);  // in the order of the rows
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        const Row& row = m_rows[i];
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
                                             : QString("%1 %2 use %3: a change of it changes them all.")
                                                   .arg(using_)
                                                   .arg(using_ == 1 ? "field" : "fields")
                                                   .arg(name));
        }
        QString words;
        for (const Error& error : shapes.errors) {
            if (const Param* where = std::get_if<Param>(&error.where); where && *where == row.parameter) {
                words = QString::fromStdString(error.message);
            }
        }
        row.problem->setText(words);
        row.problem->setVisible(!words.isEmpty());
    }
}

ValueField* ParametersPanel::field(Param parameter) const { return partOf(m_rows, parameter, &Row::parameter, &Row::field); }
QLineEdit* ParametersPanel::nameField(Param parameter) const { return partOf(m_rows, parameter, &Row::parameter, &Row::name); }

QString ParametersPanel::problemShown(Param parameter) const {
    const Row* row = findBy(m_rows, parameter, &Row::parameter);
    return row ? row->problem->text() : QString();
}

}  // namespace twintailor::ui
