#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor {

// Where a particle was when near cloth was last searched for, and how many cm further than round slow cloth: for what moves fast.
struct SearchedFrom {
    Vec3 at{};
    double further = 0.0;
    friend bool operator==(const SearchedFrom&, const SearchedFrom&) = default;
};

// The cloth of one panel as it hung: its particles, each where it is in the
// panel's own flat coordinates and where it is in space, and the triangles
// between them. The flat coordinates let a drape be carried over to a mesh
// that is not made quite the same.
struct DrapedPanel {
    PanelId panel;
    Vec2 anchor;                                          // the panel's anchor when the mesh was made
    std::vector<Vec2> flat;                               // per particle
    std::vector<Vec3> at;                               // per particle, as many as flat
    std::vector<std::array<std::uint32_t, 3>> triangles;  // each names three of the particles
    // This cloth has hung: it keeps its weight and friction while the drape's
    // seams are closing. One that has not, as it was deactivated, is sewn when it
    // is activated. Files of version 0.2 say it only while seams were closing.
    bool draped = false;
    std::vector<Vec3> speed{};  // per particle, in cm per second; none: at rest
    std::vector<SearchedFrom> searchedAt{};  // per particle, sim::Going::searchedAt; none: not known
    friend bool operator==(const DrapedPanel&, const DrapedPanel&) = default;
};

struct SavedDrape {
    double time = 0.0;    // seconds of cloth time
    bool sewing = false;  // its seams were still closing
    double eagerness = 1.0;  // how hard cloth that goes through cloth was still pushed out, 0 to 1 (sim::Going)
    double searchedWithin = 0.0;  // sim::Going::searchedWithin
    std::vector<DrapedPanel> panels;
    friend bool operator==(const SavedDrape&, const SavedDrape&) = default;
};

// How the scene was left. Saved in the file beside the pattern, but no part of
// the document: changing it is no undo step.
struct SceneState {
    std::vector<PanelId> inactive;  // panels deactivated: they take no part in the cloth
    std::vector<PanelId> frozen{};  // panels that stand still, with other cloth resting on them; none of them is inactive
    std::vector<PanelId> hidden;  // panels not drawn in space
    std::vector<SeamId> hiddenSeams;
    std::vector<MeasurementId> hiddenMeasurements{};  // whose tapes are not drawn on the body
    bool bodyHidden = false;  // and so out of the simulation
    bool bodySeeThrough = false;
    bool groundOff = false;  // no floor: the cloth may go below y = 0
    std::optional<SavedDrape> drape;  // none: the panels stand as they are arranged
    friend bool operator==(const SceneState&, const SceneState&) = default;
};

} // namespace twintailor
