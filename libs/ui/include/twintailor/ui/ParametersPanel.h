#pragma once
// The document's parameters: a name and a value with its unit each, a
// formula in teal, a bin to remove one, and a parameter's problem in red
// under it. Below them the measurements of the body, if any: a name, how far
// round, how the tape lies and a bin each; one that is to be placed again on a
// new body says so and has a button for that. A formula uses a measurement by
// its name, as it uses a parameter. Typing and clicking are only
// reported.
//
//   parameters->show(doc, shapes);
//   connect(parameters, &ParametersPanel::valueTyped, ...);

#include <QWidget>
#include <optional>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Drafting.h"

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QToolButton;
class QVBoxLayout;

namespace twintailor::ui {

class NameField;
class ValueField;

class ParametersPanel : public QWidget {
    Q_OBJECT
public:
    explicit ParametersPanel(QWidget* parent = nullptr);
    void show(const Document& doc, const Result& shapes);
    ValueField* field(Param parameter) const;  // for tests and for refusals
    QLineEdit* nameField(Param parameter) const;
    QString problemShown(Param parameter) const;  // empty if none
    // The button of a parameter that measures edges, which lets it set them instead; null for any other.
    QToolButton* setsEdgeButton(Param parameter) const;
    void remove(Param parameter);  // as a click on its bin
    // A measurement's widgets, for tests; null if it is not shown.
    QLineEdit* nameField(MeasurementId measurement) const;
    QLabel* lengthLabel(MeasurementId measurement) const;
    QComboBox* lieChoice(MeasurementId measurement) const;
    QLineEdit* easeField(MeasurementId measurement) const;
    QToolButton* placeButton(MeasurementId measurement) const;
    QToolButton* removeButton(MeasurementId measurement) const;

signals:
    void valueTyped(twintailor::Param parameter, QString text);
    void valueDragged(twintailor::Param parameter, double value, twintailor::session::DragPhase phase);
    void renamed(twintailor::Param parameter, QString name);
    void removeRequested(twintailor::Param parameter);
    void setsEdgeRequested(twintailor::Param parameter);
    void addRequested();
    void measurementRenamed(twintailor::MeasurementId measurement, QString name);
    void lieChosen(twintailor::MeasurementId measurement, twintailor::TapeLie lie);
    // What was typed as the room to leave: "2 cm", "-3 %", or nothing.
    void measurementEased(twintailor::MeasurementId measurement, QString text);
    void placeRequested(twintailor::MeasurementId measurement);
    void measurementRemoved(twintailor::MeasurementId measurement);
    // The measurement whose row the pointer is on; none: on no row.
    void measurementPointed(std::optional<twintailor::MeasurementId> measurement);

private:
    void showMeasurements(const Document& doc);
    QGridLayout* grid_;
    QVBoxLayout* measured_;
    QLabel* measuredTitle_ = nullptr;
    struct MeasureRow {
        MeasurementId measurement;
        QWidget* row = nullptr;
        NameField* name = nullptr;
        QLabel* length = nullptr;
        NameField* ease = nullptr;
        QComboBox* lie = nullptr;
        QToolButton* place = nullptr;
        QToolButton* bin = nullptr;
    };
    std::vector<MeasureRow> measures_;
    struct Row {
        Param parameter;
        NameField* name = nullptr;
        ValueField* field = nullptr;
        QLabel* problem = nullptr;
        QToolButton* reads = nullptr;  // shown while the parameter measures edges
    };
    std::vector<Row> rows_;
};

} // namespace twintailor::ui
