#pragma once

#include "twintailor/core/Ids.h"

namespace twintailor {
class Document;
}  // namespace twintailor

namespace twintailor::session {

// Whether a seam of the document sews the panel.
bool sewn(const Document& doc,
          PanelId panel);

}  // namespace twintailor::session
