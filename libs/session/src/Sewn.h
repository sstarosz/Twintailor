#pragma once
// Private to the library: whether something has a seam already.
//
//   if (sewn(shapes, PanelEdge{panel, edge})) say("the seam now sews only part of it");

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::session {

// Whether a seam of the document sews the panel.
bool sewn(const Document& doc, PanelId panel);
// Whether a seam sews a part of this edge, as the shapes have the seams.
bool sewn(const Result& shapes, const PanelEdge& edge);

} // namespace twintailor::session
