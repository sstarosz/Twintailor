#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {

struct ClothMesh;

// Where every particle is, in cm: a list for each panel of a ClothMesh.
using Placement = std::vector<std::vector<Vec3>>;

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
    double between = 1.0;                                 // SolverMemory::eagerness of one panel through another
    std::array<std::uint32_t, 2> fewest{notYet, notYet};  // crossings that were left, at the least
    std::array<std::uint32_t, 2> inVain{};                // times in a row that left no fewer
    std::uint32_t leftSome = 0;                           // times in a row that left any
    friend bool operator==(const PushedOut&,
                           const PushedOut&) = default;
};

// What the solver worked out in earlier steps and goes on with. Without it cloth that is put back slips.
struct SolverMemory {
    // How much of its way out cloth that goes through cloth is moved, 1 at first: less and less while it does not come out.
    double eagerness = 1.0;  // of a panel through itself; the rest of what came of it:
    PushedOut pushedOut{};
    // The same, panel by panel, of a part of it that is known to be on the wrong side; none: 1.
    std::vector<double> eagernessOfParts{};
    // Panel by panel, the least of it that was ever found on the wrong side, in square cm; infinite: none was. And how many
    // times such a part was looked for in vain, was passed by since, and is still not looked for by several lines together.
    std::vector<double> leastOfParts{};
    std::array<int, 3> lookedForParts{};
    // Where each particle was when near cloth was last searched for, and how many cm round all of them: how far a particle may go in
    // a sub-step is known from that, and a tight seam goes as far as it may. None: it is searched for anew.
    std::vector<std::vector<SearchedFrom>> searchedAt{};
    double searchedWithin = 0.0;
    // Panel by panel, the particles that their room beside other cloth stopped last: they go on as fast as the cloth beside them.
    std::vector<std::vector<StoppedParticle>> stopped{};
    // Of each panel, the one that names those it goes on with, as they go through each other; none: it goes on alone.
    std::vector<std::optional<uint32_t>> goesWith{};
    // Panel by panel, where each particle was when the skin under the cloth was last looked for. Cloth rests on what was found
    // there: a tight skirt that finds it anew a little further on slips. None: it is looked for where the cloth is.
    std::vector<std::vector<Vec3>> skinFoundAt{};
};

// Its lists run parallel to ClothMesh::panels.
struct ClothSnapshot {
    std::shared_ptr<const ClothMesh> mesh{};  // what the positions are positions of; none: there is no cloth
    Placement positions{};
    // How fast each particle goes, in cm per second, panel by panel; none: at rest. Cloth that hangs still has speeds
    // too: what pulls and what holds it push a particle to and fro between sub-steps.
    std::vector<std::vector<Vec3>> speeds{};
    // How far each side inside a panel is turned from how it was cut, in radians, panel by panel (cloth::PanelMotion::turns);
    // none: it is seen from where the particles are.
    std::vector<std::vector<double>> turns{};
    double time = 0.0_s;
    bool sewing = false;                  // whether seams are still being drawn closed
    std::vector<std::uint32_t> draped{};  // the panels that have hung: they keep their weight and friction while seams close
    std::vector<PanelId> deactivated{};   // as they were in its last step (sim::StepInput)
    std::vector<PanelId> frozen{};
    SolverMemory memory{};
};

// Of no cloth.
inline const std::shared_ptr<const ClothSnapshot> noCloth = std::make_shared<const ClothSnapshot>();

}  // namespace twintailor
