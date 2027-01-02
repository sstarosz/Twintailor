#pragma once

#include <memory>
#include <vector>

#include "twintailor/core/Ids.h"

namespace twintailor {

struct ClothSnapshot;

// How the scene was left. Saved in the file beside the pattern, but no part of
// the document: changing it is no undo step.
struct SceneState {
    std::vector<PanelId> hidden;  // panels not drawn in space
    std::vector<SeamId> hiddenSeams;
    std::vector<MeasurementId> hiddenMeasurements{};  // whose tapes are not drawn on the body
    bool bodySeeThrough = false;
    std::shared_ptr<const ClothSnapshot> cloth{};  // null: the panels stand as they are arranged
    friend bool operator==(const SceneState&,
                           const SceneState&) = default;
};

}  // namespace twintailor
