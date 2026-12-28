#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {

// The ground the cloth falls on.
struct Ground {
    bool on = true;
    double height = 0.0_cm;
    double leastClothDistance = 0.3_cm;  // not saved

    static constexpr double lowestHeight = -500.0_cm, highestHeight = 500.0_cm;
    // Where falling cloth stops. With the ground off that is far below, so that it does not fall for ever.
    double stopsAt() const { return on ? height : -1000.0_cm; }
    friend bool operator==(const Ground&,
                           const Ground&) = default;
};

// Where a particle was when near cloth was last searched for, and how many cm further than round slow cloth: for what moves fast.
struct SearchedFrom {
    Vec3 at{};
    double further = 0.0;
    friend bool operator==(const SearchedFrom&,
                           const SearchedFrom&) = default;
};

// A particle that the room it has beside other cloth stopped, and how far it would have gone, in cm.
struct StoppedParticle {
    std::uint32_t particle = 0;
    Vec3 asked{};
    friend bool operator==(const StoppedParticle&,
                           const StoppedParticle&) = default;
};

// What came of pushing cloth that goes through cloth out again. Each first of panels that go through themselves, then of one through
// another.
struct PushedOut {
    static constexpr std::uint32_t notYet = std::numeric_limits<std::uint32_t>::max();
    double between = 1.0;                                 // SavedDrape::eagerness of one panel through another
    std::array<std::uint32_t, 2> fewest{notYet, notYet};  // crossings that were left, at the least
    std::array<std::uint32_t, 2> inVain{};                // times in a row that left no fewer
    std::uint32_t leftSome = 0;                           // times in a row that left any
    friend bool operator==(const PushedOut&,
                           const PushedOut&) = default;
};

// The cloth of one panel as it hung: its particles, each where it is in the
// panel's own flat coordinates and where it is in space, and the triangles
// between them. The flat coordinates let a drape be carried over to a mesh
// that is not made quite the same.
struct DrapedPanel {
    PanelId panel;
    Vec2 anchor;                                          // the panel's anchor when the mesh was made
    std::vector<Vec2> flat;                               // per particle
    std::vector<Vec3> at;                                 // per particle, as many as flat
    std::vector<std::array<std::uint32_t, 3>> triangles;  // each names three of the particles
    // This cloth has hung: it keeps its weight and friction while the drape's
    // seams are closing. One that has not, as it was deactivated, is sewn when it
    // is activated. Files of version 0.2 say it only while seams were closing.
    bool draped = false;
    double eagernessOfParts = 1.0;           // sim::SolverMemory::eagernessOfParts
    std::optional<double> leastOfParts{};    // sim::SolverMemory::leastOfParts; none: infinite
    std::vector<Vec3> speed{};               // per particle, in cm per second; none: at rest
    std::vector<SearchedFrom> searchedAt{};  // per particle, sim::SolverMemory::searchedAt; none: not known
    std::vector<StoppedParticle> stopped{};  // sim::SolverMemory::stopped
    std::optional<PanelId> goesWith{};       // sim::SolverMemory::goesWith
    std::vector<Vec3> skinFoundAt{};         // per particle, sim::SolverMemory::skinFoundAt; none: not known
    friend bool operator==(const DrapedPanel&,
                           const DrapedPanel&) = default;
};

struct SavedDrape {
    double time = 0.0_s;                  // cloth time
    bool sewing = false;                  // its seams were still closing
    double eagerness = 1.0;               // how hard cloth that goes through cloth was still pushed out, 0 to 1 (sim::SolverMemory)
    PushedOut pushedOut{};                // and what came of that
    double searchedWithin = 0.0;          // sim::SolverMemory::searchedWithin
    std::array<int, 3> lookedForParts{};  // sim::SolverMemory::lookedForParts
    std::vector<DrapedPanel> panels;
    friend bool operator==(const SavedDrape&,
                           const SavedDrape&) = default;
};

// How the scene was left. Saved in the file beside the pattern, but no part of
// the document: changing it is no undo step.
struct SceneState {
    std::vector<PanelId> inactive;  // panels deactivated: they take no part in the cloth
    std::vector<PanelId> frozen{};  // panels that stand still, with other cloth resting on them; none of them is inactive
    std::vector<PanelId> hidden;    // panels not drawn in space
    std::vector<SeamId> hiddenSeams;
    std::vector<MeasurementId> hiddenMeasurements{};  // whose tapes are not drawn on the body
    bool bodyHidden = false;                          // and so out of the simulation
    bool bodySeeThrough = false;
    Ground ground;
    std::optional<SavedDrape> drape;  // none: the panels stand as they are arranged
    friend bool operator==(const SceneState&,
                           const SceneState&) = default;
};

}  // namespace twintailor
