#pragma once
// Commands on the measurements of the body (Commands.h): each is measured as it
// is made or changed, and the length is kept in the document.
//
//   const auto made = session.run(AddMeasurement{.spots = {spot}, .lie = TapeLie::Level});
//   const auto leg = session.run(AddMeasurement{.spots = {hip, knee}, .lie = TapeLie::Along});
//   if (made) say(session.document().get(made->measurement).length);

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// A new measurement of the avatar, named "measure1" and on: round it at a spot, or
// along the skin through two or more.
struct AddMeasurement {
    static constexpr std::string_view logName = "AddMeasurement";

    std::vector<SurfaceSpot> spots;
    TapeLie lie = TapeLie::Level;

    struct Done {
        MeasurementId measurement;
    };
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A measurement measured at another spot or laid the other way: what is placed
// again on a new body. A formula that uses it follows.
struct PlaceMeasurement {
    static constexpr std::string_view logName = "PlaceMeasurement";

    MeasurementId measurement;
    std::vector<SurfaceSpot> spots;
    TapeLie lie = TapeLie::Level;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::Measurements}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A measurement given another name, by the rules of AddParameter (formulas use
// both by name); formulas follow it.
struct RenameMeasurement {
    static constexpr std::string_view logName = "RenameMeasurement";

    MeasurementId measurement;
    std::string name;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A measurement removed. A formula that used it has no value; that is shown, not
// refused, as when a parameter is removed.
struct RemoveMeasurement {
    static constexpr std::string_view logName = "RemoveMeasurement";

    MeasurementId measurement;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow, .touches = Touches::Measurements}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
