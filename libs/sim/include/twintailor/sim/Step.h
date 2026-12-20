#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {

// How the cloth behaves beyond what the document says of each panel's fabric (Fabric, PanelMesh).
struct Behaviour {
    double stretch = 1e-7;     // how easily cloth stretches that is being sewn, or whose fabric does not: 0 not at all
    double bend = 5e-3;        // how easily a new document's fabric folds: smaller is stiffer, like card; a stiffer fabric folds less easily
    double fromBody = 0.3_cm;  // how far its particles stay from the body and the floor; half the cloth's thickness if that is more
    double airDrag = 1.5;      // how quickly motion dies away, per second
    bool collidesWithItself = true;  // whether cloth is kept from passing through cloth
};

// A seam the cloth gave up on and that is open still.
struct OpenSeam {
    SeamId seam;
    double widest = 0.0;  // its longest stitch: how far apart it stayed, in cm
    friend bool operator==(const OpenSeam&, const OpenSeam&) = default;
};

// The parts a step is worked out in, for finding what is slow (Cloth::lastStep).
enum class StepPart : std::uint8_t {
    Start,       // the body's distance to each particle, what was put inside it brought out, each length's share
    Boxes,       // how far the cloth moved since the search for cloth near cloth, and if that is too far, new boxes round its parts
    Search,      // which boxes meet, and how far apart the cloth in them is: the pairs of cloth near cloth
    Order,       // those pairs put in their order
    Room,        // how far each particle may go before it could meet other cloth
    Untangle,    // cloth that went through cloth is moved back out of it
    Move,        // the particles move freely, and the hand leads the one it holds
    Bends,       // flat cloth resists bending
    Edges,       // the lengths of the triangles' sides
    Folds,       // sharp folds, creases and seams' folds
    Stitches,    // the seams' threads, and layers sewn through each other kept in their order
    ClothApart,  // cloth is kept off cloth
    Body,        // cloth is kept out of the body and off the floor, and held back by friction
    Speed,       // the speed each particle is left with
    Seams,       // which seams have closed, and the positions handed out
};
inline constexpr std::size_t stepParts = 15;
// Together the search for cloth near cloth, one after the other in StepPart.
inline constexpr std::array searchParts{StepPart::Boxes, StepPart::Search, StepPart::Order, StepPart::Room};
std::string_view nameOf(StepPart part);  // in words, for a person

// What a step can tell of each particle, to see where on the cloth its work is (Cloth::watched).
enum class Watched : std::uint8_t {
    Nothing,
    PairsLookedAt,    // how many pairs of cloth near cloth the latest search put it in: where the search is slow
    PushedOffCloth,   // cm: how far cloth pushed it off cloth, over the step's sub-steps
    PushedOutOfBody,  // cm: how far the body and the floor pushed it out, over the step's sub-steps
    Stretch,          // how much longer than cut its most stretched side of a triangle is: 0.1 is 10 %
    Tangled,          // 1 where its cloth goes through other cloth, else 0
};
inline constexpr std::size_t watchedKinds = 6;
std::string_view nameOf(Watched what);  // in words, for a person
// What the hottest colour on the cloth stands for: the most any particle has, with the stretch from 0 to
// 10 % and tangled from 0 to 1, so that their colours mean the same from step to step.
double topOf(Watched what, const std::vector<std::vector<float>>& values);

// How long the latest step took, part by part, and how much it had to look at.
struct StepTimes {
    std::array<double, stepParts> milliseconds{};  // by StepPart
    std::size_t particles = 0;
    int substeps = 0;
    std::size_t pairsLookedAt = 0;  // the pairs of cloth near cloth the latest search found: a particle and a triangle, or two sides
    std::size_t tangled = 0;        // particles in cloth that goes through cloth
    double of(StepPart part) const { return milliseconds[static_cast<std::size_t>(part)]; }
    double search() const;  // all of searchParts
    double whole() const;
};

} // namespace twintailor::sim
