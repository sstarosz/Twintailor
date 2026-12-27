#include "twintailor/session/MeasureCommands.h"

#include <cmath>

#include "twintailor/core/Avatar.h"
#include "twintailor/sim/Measure.h"
#include "Names.h"

namespace twintailor::session {

namespace {

constexpr const char* nothingThere = "There is nothing to measure there. Click the body somewhere else.";
constexpr const char* notJoined = "The skin does not join those spots. Click two spots on the same part of the body.";

// How far the document's avatar is measured by a tape of that kind through the spots, or why it is not.
std::expected<double, std::string> measured(const Document& doc,
                                            const std::vector<SurfaceSpot>& spots,
                                            TapeLie lie) {
    if (!doc.avatar()) {
        return std::unexpected(nothingThere);
    }
    if (lie == TapeLie::Along && spots.size() > mostSpotsOfAMeasurement) {
        return std::unexpected("That is more spots than a tape goes through. Measure in parts.");
    }
    const std::optional<sim::Tape> tape = sim::tapeThrough(doc.avatar()->surface, spots, lie);
    if (!tape) {
        return std::unexpected(lie == TapeLie::Along ? notJoined : nothingThere);
    }
    return tape->length;
}

}  // namespace

std::expected<AddMeasurement::Done, std::string> AddMeasurement::apply(Document& doc,
                                                                       const Result&) const {
    const std::expected<double, std::string> length = measured(doc, spots, lie);
    if (!length) {
        return std::unexpected(length.error());
    }
    const std::string name =
        firstFreeNumbered("measure", 1, [&](const std::string& free) { return !nameProblem(doc, free, "measurement").empty(); });
    return Done{doc.add(Measurement{.name = name, .lie = lie, .spots = spots, .length = *length})};
}

std::expected<Nothing, std::string> PlaceMeasurement::apply(Document& doc,
                                                            const Result&) const {
    const std::expected<double, std::string> length = measured(doc, spots, lie);
    if (!length) {
        return std::unexpected(length.error());
    }
    Measurement changed = doc.get(measurement);
    changed.lie = lie;
    changed.spots = spots;
    changed.length = *length;
    doc.set(measurement, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> RenameMeasurement::apply(Document& doc,
                                                             const Result&) const {
    if (name.find_first_not_of(" 	") == std::string::npos) {
        return std::unexpected("A measurement needs a name. Type one.");
    }
    if (std::string why = nameProblem(doc, name, "measurement", measurement); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    Measurement changed = doc.get(measurement);
    changed.name = name;
    doc.set(measurement, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> EaseMeasurement::apply(Document& doc,
                                                           const Result&) const {
    if (!std::isfinite(amount)) {
        return std::unexpected("The ease must be a number. Type one, such as 2 cm or -3 %.");
    }
    if (inPercent && amount <= -100.0) {
        return std::unexpected("An ease of -100 % or less takes all of the length. Type a smaller one.");
    }
    Measurement changed = doc.get(measurement);
    changed.ease = amount;
    changed.easeInPercent = inPercent;
    doc.set(measurement, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveMeasurement::apply(Document& doc,
                                                             const Result&) const {
    doc.remove(measurement);
    return Nothing{};
}

}  // namespace twintailor::session
