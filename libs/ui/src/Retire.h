#pragma once
// Private to the library: lets go of a row of a dock whose rows are made again.
// The row may be in the middle of its own signal (a list reporting a pick goes
// on to use itself once the slot has returned, and the slot is what made the
// rows again), so it is hidden now and deleted when the signal is over. A field
// being typed in says what was typed as it is hidden.
//
//   while (QLayoutItem* item = rows->takeAt(0)) {
//       retire(item->widget());
//       delete item;
//   }

#include <QWidget>

namespace twintailor::ui {

inline void retire(QWidget* row) {
    if (!row) return;
    row->hide();
    row->setParent(nullptr);
    row->deleteLater();
}

} // namespace twintailor::ui
