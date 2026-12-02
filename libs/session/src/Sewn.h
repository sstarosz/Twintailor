#pragma once
// Private to the library: whether something has a seam already.
//
//   if (sewn(doc, PanelEdge{panel, edge})) say("the seam now sews only part of it");

#include "twintailor/core/Document.h"

namespace twintailor::session {

// Whether a seam of the document sews the panel; or this edge of it.
bool sewn(const Document& doc, PanelId panel);
bool sewn(const Document& doc, const PanelEdge& side);

} // namespace twintailor::session
