#pragma once
// Private to the library: what the files of AttributeEditor share.
//
//   box->setStyleSheet(cardStyle("#" + box->objectName(), open, false));

#include <QString>

#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

// A layer's card: lighter when open, and outlined brighter while the panel is shown as of that step.
inline QString cardStyle(const QString& selector, bool open, bool lookedBackTo) {
    return QString("%1 { background: %2; border: 1px solid %3; border-radius: 6px; }")
        .arg(selector, open ? theme::header.name() : theme::panel.name(), (lookedBackTo ? theme::cardEdgeViewed : open ? theme::cardEdgeOpen : theme::cardEdge).name());
}

} // namespace twintailor::ui
