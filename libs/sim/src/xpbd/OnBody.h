#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "ClothContact.h"
#include "FlatCloth.h"
#include "twintailor/core/Math.h"

namespace twintailor::sim {
struct Body;
class DistanceField;
}  // namespace twintailor::sim

namespace twintailor::sim::xpbd {

// Keeps cloth out of the body and off the floor, and holds it back there by friction. A list is of the whole cloth's
// particles; `of` is those to work on, so that panels can be worked on side by side.
class OnBody {
public:
    // `distance`: how far the particles stay from the body and the floor, in cm.
    OnBody(double distance, std::size_t particles) : distance_(distance), clearance_(particles), pushedOut_(particles), pressed_(particles) {}

    double distance() const { return distance_; }

    // Before a step: which particles could meet the body in it, when none goes further than `reach`. Those that were
    // `carried` into the body, by panel, are put outside, and all that are under the floor onto it: before speed is
    // measured, so that they gain none.
    void start(const Body& body, double reach, const FlatCloth& cut, std::span<const char> carried, std::span<const double> lightness, std::span<Vec3> at);

    void startSubStep(Particles of);
    // Puts what is inside the body or under the floor outside, the nearest way out. `from` is where the particles were
    // after start().
    void rest(Particles of, std::span<const double> lightness, std::span<const Vec3> from, std::span<Vec3> at, ClothContact& cloth);
    // Holds what was pushed out in this sub-step back sideways, as far as it was pushed in all, times its `friction`
    // and `times`.
    void holdBack(Particles of, double times, std::span<const double> friction, std::span<const Vec3> before, std::span<Vec3> at) const;

    double pressed(std::size_t particle) const { return pressed_[particle]; }  // cm: how far it was pushed out in this sub-step

private:
    double distance_;
    // Of this step.
    const DistanceField* field_ = nullptr;  // the body's, good until the step ends
    double standing_ = 0.0;                 // how high a particle is that rests on the floor
    double nearing_ = 1.0;                  // how much nearer the body can come, at most, for each cm a particle moves
    std::vector<double> clearance_;         // how far the body was at start(), if within reach
    // Of this sub-step.
    std::vector<Vec3> pushedOut_;
    std::vector<double> pressed_;  // whichever way: pressed from two sides the pushes cancel out
};

} // namespace twintailor::sim::xpbd
