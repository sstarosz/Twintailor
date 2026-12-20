#include "OnBody.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "twintailor/sim/Body.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double outOfReach = std::numeric_limits<double>::infinity();
constexpr double restingWithin = 0.05;  // cm: resting cloth comes no further than this inside its distance from the body

// Straight out, and again where one way out leads only part of the way.
void putOutside(const DistanceField& field, Vec3& at, double distance) {
    constexpr int mostWaysOut = 32;
    for (int tries = 0; tries < mostWaysOut; ++tries) {
        const Contact contact = field.contact(at);
        if (contact.distance >= distance - restingWithin) return;
        at = at + contact.outward * (distance - contact.distance);
    }
}

} // namespace

void OnBody::start(const Body& body, double reach, const FlatCloth& cut, std::span<const char> carried, std::span<const double> lightness, std::span<Vec3> at) {
    field_ = body.field.get();
    standing_ = body.floor + distance_;
    nearing_ = field_ ? std::max(1.0, std::numbers::sqrt3 * field_->steepest()) : 1.0;
    std::ranges::fill(clearance_, outOfReach);
    for (std::size_t i = 0; i < at.size(); ++i) {
        if (lightness[i] == 0.0) continue;
        if (field_) {
            double away = field_->contact(at[i]).distance;
            if (away < distance_ - restingWithin && carried[cut.panelOf[i]] != 0) {
                putOutside(*field_, at[i], distance_);
                away = field_->contact(at[i]).distance;
            }
            if (away < reach) clearance_[i] = away;
        }
        if (at[i].y < standing_ - restingWithin) at[i].y = standing_;
    }
}

void OnBody::startSubStep(Particles of) {
    for (std::size_t i = of.first; i < of.last; ++i) pushedOut_[i] = {}, pressed_[i] = 0.0;
}

void OnBody::rest(Particles of, std::span<const double> lightness, std::span<const Vec3> from, std::span<Vec3> at, ClothContact& cloth) {
    for (std::size_t i = of.first; i < of.last; ++i) {
        if (lightness[i] == 0.0) continue;
        const bool bodyInReach = clearance_[i] < outOfReach;
        if (!bodyInReach && at[i].y >= standing_) continue;
        const auto pushOut = [&](Vec3 outward, double depth) {
            at[i] = at[i] + outward * depth;
            // Cloth inside the body is not resting on it: it is not held, so that it can get out.
            if (depth > distance_) return;
            pushedOut_[i] = pushedOut_[i] + outward * depth;
            pressed_[i] += depth;
        };
        if (bodyInReach) {
            // Most of a garment has not moved far enough since the step began to touch the body.
            const Vec3 moved = at[i] - from[i];
            const double room = clearance_[i] - distance_;
            const bool clear = room > 0.0 && nearing_ * nearing_ * dot(moved, moved) < room * room;
            if (!clear) {
                const Contact contact = field_->contact(at[i]);
                if (contact.distance < distance_) {
                    const double depth = distance_ - contact.distance;
                    pushOut(contact.outward, depth);
                    // Its room goes with it: held to where it was, it would be pulled back in pass after pass, and
                    // cloth stretched over the body would be held there, strained, until it jumped free. Not off the
                    // floor, where cloth lies flat: there the room keeps cloth from slipping through cloth.
                    cloth.moveRoom(i, contact.outward * depth);
                }
            }
        }
        if (at[i].y < standing_) pushOut({0.0, 1.0, 0.0}, standing_ - at[i].y);
    }
}

void OnBody::holdBack(Particles of, double times, std::span<const double> friction, std::span<const Vec3> before, std::span<Vec3> at) const {
    for (std::size_t i = of.first; i < of.last; ++i) {
        const double depth = pressed_[i];
        if (depth < 1e-12) continue;
        const Vec3 pushed = pushedOut_[i], moved = at[i] - before[i];
        const double way = length(pushed);
        // Pressed from two sides, between an arm and the body, the pushes cancel out: then all its movement is held back.
        const Vec3 sideways = way > 0.5 * depth ? moved - pushed * (dot(moved, pushed) / (way * way)) : moved;
        const double slid = length(sideways);
        if (slid > 1e-12) at[i] = at[i] - sideways * (std::min(slid, times * friction[i] * depth) / slid);
    }
}

} // namespace twintailor::sim::xpbd
