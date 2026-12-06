#pragma once
// What the tapes laid round the avatar say of its hips, for a pleated skirt's hip line. The hips are the widest
// tape that lies level round the body, and the waist the narrowest level tape 8 to 40 cm above them. No program
// can tell by looking at a body which tape is which, so the card that uses this says what it took.
//
//   if (const std::optional<Hips> hips = hipsMeasured(doc)) hipLine = {.down = hips->below.value_or(18_cm), .wide = hips->girth / 2};
//   say(inWords(hips));  // "Hips: 96 cm round, 18 cm below the waist." or why there are none

#include <optional>
#include <string>

#include "twintailor/core/Document.h"

namespace twintailor::session {

struct Hips {
    double girth = 0.0;              // cm round, with the room left for the garment (Measurement::eased)
    std::optional<double> below{};   // cm below the waist tape, to the half centimetre: none if no tape lies above them
    std::optional<double> waist{};   // cm round at that tape, eased
};

// None: the avatar has no tape level round it, or there is no avatar.
std::optional<Hips> hipsMeasured(const Document& doc);

// "Hips: 96 cm round, 18 cm below the waist." For none: that they are not measured and what to do.
std::string inWords(const std::optional<Hips>& hips);

} // namespace twintailor::session
