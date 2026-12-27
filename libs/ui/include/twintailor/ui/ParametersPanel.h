#pragma once

#include <cstdint>
#include <QWidget>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Units.h"

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QToolButton;
class QVBoxLayout;

namespace twintailor {
class Document;
struct Result;
enum class TapeLie : uint8_t;
}  // namespace twintailor

namespace twintailor::session {
enum class DragPhase : uint8_t;
}  // namespace twintailor::session

namespace twintailor::ui {

class NameField;
class ValueField;

class ParametersPanel : public QWidget {
    Q_OBJECT
public:
    explicit ParametersPanel(QWidget* parent = nullptr);
    void show(const Document& doc,
              const Result& shapes);
    ValueField* field(Param parameter) const;  // for tests and for refusals
    QLineEdit* nameField(Param parameter) const;
    QString problemShown(Param parameter) const;  // empty if none
    // A measurement's widgets, for tests; null if it is not shown.
    QLineEdit* nameField(MeasurementId measurement) const;
    QLabel* lengthLabel(MeasurementId measurement) const;
    QComboBox* lieChoice(MeasurementId measurement) const;
    QLineEdit* easeField(MeasurementId measurement) const;
    QToolButton* placeButton(MeasurementId measurement) const;
    QToolButton* removeButton(MeasurementId measurement) const;

signals:
    void valueTyped(twintailor::Param parameter,
                    QString text);
    void valueDragged(twintailor::Param parameter,
                      double value,
                      twintailor::session::DragPhase phase);
    void renamed(twintailor::Param parameter,
                 QString name);
    void removeRequested(twintailor::Param parameter);
    void duplicateRequested(twintailor::Param parameter);
    // '+' asks what the new parameter is: a length in cm or a share in %.
    void addRequested(twintailor::Unit unit);
    void measurementRenamed(twintailor::MeasurementId measurement,
                            QString name);
    void lieChosen(twintailor::MeasurementId measurement,
                   twintailor::TapeLie lie);
    // What was typed as the room to leave: "2 cm", "-3 %", or nothing.
    void measurementEased(twintailor::MeasurementId measurement,
                          QString text);
    void placeRequested(twintailor::MeasurementId measurement);
    void measurementRemoved(twintailor::MeasurementId measurement);
    // The measurement whose row the pointer is on; none: on no row.
    void measurementPointed(std::optional<twintailor::MeasurementId> measurement);

private:
    void showMeasurements(const Document& doc);
    QGridLayout* m_grid;
    QVBoxLayout* m_measured;
    QLabel* m_measuredTitle = nullptr;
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
    std::vector<MeasureRow> m_measures;
    struct Row {
        Param parameter;
        NameField* name = nullptr;
        QLabel* uses = nullptr;  // how many fields use it: "2 uses"
        ValueField* field = nullptr;
        QLabel* problem = nullptr;
    };
    std::vector<Row> m_rows;
};

}  // namespace twintailor::ui
