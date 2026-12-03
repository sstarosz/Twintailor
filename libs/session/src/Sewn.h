#pragma once
// Private to the library: whether something has a seam already.
//
//   if (sewn(doc, panel)) grow away from its seams;

#include "twintailor/core/Document.h"

namespace twintailor::session {

// Whether a seam of the document sews the panel.
bool sewn(const Document& doc, PanelId panel);

} // namespace twintailor::session
