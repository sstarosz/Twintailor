#include "twintailor/session/TablePanels.h"

#include <vector>

#include "twintailor/core/Drawing.h"
#include "OnTable.h"

namespace twintailor::session {

bool boxTouches(const Pattern& placed,
                Vec2 corner,
                Vec2 opposite) {
    std::vector<Vec2> around = outlinePoints(placed);
    if (around.empty()) {
        return false;
    }
    around.push_back(around.front());
    return reaches(around, corner, opposite) || encloses(placed, corner);
}

}  // namespace twintailor::session
