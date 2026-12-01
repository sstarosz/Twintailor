#include "twintailor/session/MeasureCommands.h"

#include <algorithm>

#include "twintailor/sim/Measure.h"
#include "Names.h"

namespace twintailor::session {

namespace {

constexpr const char* nothingThere = "There is nothing to measure there. Click the body somewhere else.";

// How far round the document's avatar a tape at the spot is.
std::optional<double> measured(const Document& doc, const SurfaceSpot& at, TapeLie lie) {
    if (!doc.avatar()) return std::nullopt;
    const std::optional<sim::Tape> tape = sim::tapeRound(doc.avatar()->surface, at, lie);
    if (!tape) return std::nullopt;
    return tape->length;
}

} // namespace

std::expected<AddMeasurement::Done, std::string> AddMeasurement::apply(Document& doc, const Result&) const {
    const std::optional<double> length = measured(doc, at, lie);
    if (!length) return std::unexpected(nothingThere);
    const std::string name = firstFreeNumbered("measure", 1, [&](const std::string& free) {
        return std::ranges::any_of(doc.measurements(), [&](MeasurementId id) { return doc.get(id).name == free; });
    });
    return Done{doc.add(Measurement{.name = name, .lie = lie, .at = at, .length = *length})};
}

std::expected<Nothing, std::string> PlaceMeasurement::apply(Document& doc, const Result&) const {
    const std::optional<double> length = measured(doc, at, lie);
    if (!length) return std::unexpected(nothingThere);
    Measurement changed = doc.get(measurement);
    changed.lie = lie;
    changed.at = at;
    changed.length = *length;
    doc.set(measurement, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> RenameMeasurement::apply(Document& doc, const Result&) const {
    if (name.empty()) return std::unexpected("A measurement needs a name. Type one.");
    Measurement changed = doc.get(measurement);
    changed.name = name;
    doc.set(measurement, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveMeasurement::apply(Document& doc, const Result&) const {
    doc.remove(measurement);
    return Nothing{};
}

} // namespace twintailor::session
