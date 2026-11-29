// Cloth::step, a sixtieth of a second of the cloth's motion: the particles
// move freely and are then put right, sub-step by sub-step.

#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

#include "ClothShared.h"

namespace twintailor::sim {

namespace {

constexpr double outOfReach = std::numeric_limits<double>::infinity();  // a body too far to be met this step
constexpr int subSteps = 30;
constexpr double gravity = 981.0;     // cm per second squared
constexpr double seamSpeed = 40.0;    // cm per second: how fast a stitch's thread is drawn in
constexpr double leadSpeed = 300.0;    // cm per second: how fast a held particle follows the hand
constexpr double heldWhileSewing = 0.03;  // how much of its weight cloth feels while its seams are closing
constexpr double topSpeed = 600.0;    // cm per second: nothing moves faster than this

} // namespace

// How a correction to a link is shared between its two ends: by their
// lightness, less a little for a compliant link, which gives instead. Worked
// out once per step, so that the many solves in it need no division.
void Cloth::share(std::vector<Link>& links, double compliance, double stepSquared) const {
    for (Link& link : links) {
        const double wa = lightness_[link.a], wb = lightness_[link.b];
        const double whole = wa + wb + compliance / stepSquared;
        link.shareA = wa + wb > 0.0 ? wa / whole : 0.0;
        link.shareB = wa + wb > 0.0 ? wb / whole : 0.0;
    }
}

// Moves the two ends of every link so that it is its rest length again.
void Cloth::solve(const std::vector<Link>& links) {
    Vec3* const at = at_.data();
    for (const Link& link : links) {
        const Link l = link;  // read once: the writes below cannot change it
        const Vec3 a = at[l.a], b = at[l.b];
        const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        const double squared = dx * dx + dy * dy + dz * dz;
        if (squared < 1e-18) continue;
        const double over = 1.0 - l.rest / std::sqrt(squared);  // the part of the link that is too much
        const double toA = over * l.shareA, toB = over * l.shareB;
        at[l.a] = {a.x + dx * toA, a.y + dy * toA, a.z + dz * toA};
        at[l.b] = {b.x - dx * toB, b.y - dy * toB, b.z - dz * toB};
    }
}

void Cloth::step(const Body& body) {
    constexpr double h = stepSeconds / subSteps;
    const double thickness = fabric_.thickness;

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    const double fastestNow = fastest();
    const double reach = thickness + 0.2 + 1.5 * stepSeconds * (fastestNow + gravity * stepSeconds + seamSpeed);
    clearance_.assign(at_.size(), outOfReach);
    stepFrom_ = at_;
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    for (std::size_t i = 0; field && i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        if (const double away = field->contact(at_[i]).distance; away < reach) clearance_[i] = away;
    }
    share(edges_, fabric_.stretch, h * h);
    share(folds_, fabric_.bend, h * h);
    findClosePairs(fastestNow);
    // While stitches are still being drawn closed the cloth is as good as
    // held in place: it barely feels its weight, so the pieces meet where
    // they were arranged instead of falling to the floor first.
    const double weight = gravity * (sewing() ? heldWhileSewing : 1.0);
    // Nor does the body's friction hold it back then: a seam pulling cloth
    // along the body would be held open by it.
    const double friction = sewing() ? 0.0 : fabric_.friction;
    for (int sub = 0; sub < subSteps; ++sub) {
        // Move freely.
        for (std::size_t i = 0; i < at_.size(); ++i) {
            before_[i] = at_[i];
            if (lightness_[i] == 0.0) continue;
            speed_[i].y -= weight * h;
            at_[i] = at_[i] + speed_[i] * h;
        }
        // The hand: the held particle goes towards where it is led.
        if (held_) {
            Vec3& at = at_[held_->particle];
            const Vec3 left = held_->to - at;
            const double far = length(left), most = leadSpeed * h;
            at = far > most ? at + left * (most / far) : held_->to;
        }
        // Then put right what that broke, twice over: lengths, folds and
        // stitches first, then the body and the floor, which always win.
        for (int pass = 0; pass < 2; ++pass) {
            solve(edges_);
            if (pass == 0) solve(folds_);
            for (Thread& thread : threads_) {
                if (!thread.holds) continue;
                // A stitch is a thread being drawn in: it may be no longer than
                // the thread has left, and it carries weight like any thread.
                if (pass == 0) thread.left = std::max(0.0, thread.left - seamSpeed * h);
                const double wa = lightness_[thread.a], wb = lightness_[thread.b];
                if (wa + wb <= 0.0) continue;
                const Vec3 apart = at_[thread.b] - at_[thread.a];
                const double gap = length(apart);
                if (gap < 1e-9 || gap <= thread.left) continue;
                const Vec3 along = apart * ((gap - thread.left) / gap / (wa + wb));
                at_[thread.a] = at_[thread.a] + along * wa;
                at_[thread.b] = at_[thread.b] - along * wb;
            }
            // Cloth keeps clear of cloth. Most listed pairs are not touching: those cost one comparison.
            {
                Vec3* const at = at_.data();
                const double* const light = lightness_.data();
                const double apartSquared = apart_ * apart_;
                for (const Pair& pair : close_) {
                    Vec3& a = at[pair.a];
                    Vec3& b = at[pair.b];
                    const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                    const double squared = dx * dx + dy * dy + dz * dz;
                    if (squared >= apartSquared || squared < 1e-18) continue;
                    const double gap = std::sqrt(squared);
                    const double wa = light[pair.a], wb = light[pair.b];
                    const double push = (apart_ - gap) / gap / (wa + wb);
                    a.x -= dx * push * wa, a.y -= dy * push * wa, a.z -= dz * push * wa;
                    b.x += dx * push * wb, b.y += dy * push * wb, b.z += dz * push * wb;
                }
            }
            // Nothing may be inside the body or under the floor. What is
            // pushed out is also held back sideways, by friction.
            for (std::size_t i = 0; i < at_.size(); ++i) {
                if (lightness_[i] == 0.0) continue;
                const bool bodyInReach = field && clearance_[i] < outOfReach;
                if (!bodyInReach && at_[i].y >= thickness) continue;  // nothing within reach
                const auto pushOut = [&](Vec3 outward, double depth) {
                    at_[i] = at_[i] + outward * depth;
                    const Vec3 moved = at_[i] - before_[i];
                    const Vec3 sideways = moved - outward * dot(moved, outward);
                    const double slid = length(sideways);
                    if (slid > 1e-12) at_[i] = at_[i] - sideways * (std::min(slid, friction * depth) / slid);
                };
                if (bodyInReach) {
                    // Still clear of the body: since the step began it has not
                    // moved far enough to touch it, so nothing asked here could
                    // push it out. Most of a garment is clear most of the time.
                    const Vec3 moved = at_[i] - stepFrom_[i];
                    const double room = clearance_[i] - thickness;
                    const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
                    if (!clear) {
                        const Contact contact = field->contact(at_[i]);
                        if (contact.distance < thickness) pushOut(contact.outward, thickness - contact.distance);
                    }
                }
                if (at_[i].y < thickness) pushOut({0.0, 1.0, 0.0}, thickness - at_[i].y);
            }
        }
        // The speed is whatever movement is left.
        const double keep = std::max(0.0, 1.0 - fabric_.airDrag * h);
        for (std::size_t i = 0; i < at_.size(); ++i) {
            if (lightness_[i] == 0.0) {
                speed_[i] = {};
                continue;
            }
            speed_[i] = (at_[i] - before_[i]) * (keep / h);
            const double fast = length(speed_[i]);
            if (fast > topSpeed) speed_[i] = speed_[i] * (topSpeed / fast);
        }
    }
    time_ += stepSeconds;
    measureOpenSeams();
    checkTheSeams();
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none) std::ranges::copy_n(at_.begin() + firstOf_[p], std::ssize(positions_[p]), positions_[p].begin());
}

} // namespace twintailor::sim
