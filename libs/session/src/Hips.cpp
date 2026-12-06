#include "twintailor/session/Hips.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

#include "twintailor/core/Text.h"
#include "twintailor/sim/Measure.h"

namespace twintailor::session {

namespace {

struct Tape {
    double girth = 0.0;
    double height = 0.0;
};

// Lies level round the body, in one place.
std::vector<Tape> levelTapes(const Document& doc) {
    std::vector<Tape> tapes;
    if (!doc.avatar()) return tapes;
    for (const MeasurementId id : doc.measurements()) {
        const Measurement& measurement = doc.get(id);
        if (measurement.lie != TapeLie::Level || measurement.spots.size() != 1) continue;
        if (const std::optional<Vec3> at = sim::placeOf(doc.avatar()->surface, measurement.spots.front()))
            tapes.push_back({measurement.eased(), at->y});
    }
    return tapes;
}

} // namespace

std::optional<Hips> hipsMeasured(const Document& doc) {
    const std::vector<Tape> tapes = levelTapes(doc);
    if (tapes.empty()) return std::nullopt;
    const Tape& widest = *std::ranges::max_element(tapes, {}, &Tape::girth);
    Hips hips{.girth = widest.girth};
    constexpr double nearest = 8.0, furthest = 40.0;  // cm above the hips
    const Tape* waist = nullptr;
    for (const Tape& tape : tapes) {
        const double above = tape.height - widest.height;
        if (above >= nearest && above <= furthest && (!waist || tape.girth < waist->girth)) waist = &tape;
    }
    if (waist) {
        hips.below = std::round((waist->height - widest.height) * 2.0) / 2.0;  // to the half centimetre a person would say
        hips.waist = waist->girth;
    }
    return hips;
}

std::string inWords(const std::optional<Hips>& hips) {
    if (!hips) return "No hips are measured on the avatar, so this is a guess from the panel's size. Lay a tape round the hips and one round the waist to fit it to the avatar.";
    const std::string round = formatValue(hips->girth, Unit::Length);
    if (!hips->below) return std::format("Hips: {} round. No waist is measured above them, so they are shared over two panels and the hip line is a guess.", round);
    return std::format("Hips: {} round, {} below the waist.", round, formatValue(*hips->below, Unit::Length));
}

} // namespace twintailor::session
