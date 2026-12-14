#pragma once
// Private to the library: giving a panel an offered operation (the AddLayer command).
//
//   const Added added = addOffered(doc, panel, Offer::Curve);

#include "twintailor/core/Ids.h"

namespace twintailor {
class Document;
}  // namespace twintailor

namespace twintailor::session {

struct Added;
enum class Offer;

// How long a Set length from the list is until its edge is chosen, in cm.
inline constexpr double unchosenLength = 20.0;

// Adds the offered operation at the end of the panel's operations.
Added addOffered(Document& doc, PanelId panel, Offer offer);

} // namespace twintailor::session
