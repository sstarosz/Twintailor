#pragma once
// Private to the library: giving a panel an offered operation (the AddLayer command).
//
//   const Added added = addOffered(doc, panel, Offer::Curve);

#include "twintailor/core/Document.h"
#include "twintailor/session/Offers.h"

namespace twintailor::session {

// Adds the offered operation at the end of the panel's operations.
Added addOffered(Document& doc, PanelId panel, Offer offer);

} // namespace twintailor::session
