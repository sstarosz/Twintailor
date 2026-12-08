// Cloth::step, a sixtieth of a second of the cloth's motion: the particles
// move freely and are then put right, sub-step by sub-step.

#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>

#include "Arranging.h"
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
constexpr double restingWithin = 0.05;  // cm: resting cloth comes no further than this inside its distance from the body
constexpr int mostWaysOut = 32;         // tries to bring a particle from deep inside the body out of it
constexpr double mostInOrderPerPass = 0.05;  // cm: how far a layer found out of its order is brought back in one correction
constexpr double foldedRightBack = 2.6;  // radians: a crease turned further than this is folded right back
constexpr double mostTurnPerPass = 0.1;  // radians: how far a crease turns its two sides in one correction, so that a fold closes over a few

// A point put at least `distance` out of the body: straight out, and again where one way out leads only part of
// the way.
void putOutside(const DistanceField& field, Vec3& at, double distance) {
    for (int tries = 0; tries < mostWaysOut; ++tries) {
        const Contact contact = field.contact(at);
        if (contact.distance >= distance - restingWithin) return;
        at = at + contact.outward * (distance - contact.distance);
    }
}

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

// Turns the two triangles on either side of every crease towards the angle it asks for, as a
// hinge: the dihedral angle between them, positive when the front sides come together, is worked
// out from where the four particles are, and the four are moved along its gradient, the lighter
// further, by as much as the hinge's hold lets them give.
void Cloth::solve(const std::vector<Hinge>& hinges) {
    for (const Hinge& hinge : hinges) {
        const Vec3 p1 = at_[hinge.a], p2 = at_[hinge.b], p3 = at_[hinge.left], p4 = at_[hinge.right];
        const Vec3 edge = p2 - p1;
        const double along = length(edge);
        if (along < 1e-9) continue;
        const Vec3 left = cross(edge, p3 - p1), right = cross(p1 - p2, p4 - p2);  // each triangle's normal, as long as twice its area
        const double leftSquared = dot(left, left), rightSquared = dot(right, right);
        if (leftSquared < 1e-12 || rightSquared < 1e-12) continue;
        const Vec3 leftFacing = left * (1.0 / std::sqrt(leftSquared)), rightFacing = right * (1.0 / std::sqrt(rightSquared));
        double turned = std::atan2(dot(cross(rightFacing, leftFacing), edge) / along, dot(rightFacing, leftFacing));
        // Which way round to the target: from flat the short way is the way the crease turns, even for a half turn.
        if (hinge.turn > 0.0 && turned < -std::numbers::pi / 2.0) turned += 2.0 * std::numbers::pi;
        if (hinge.turn < 0.0 && turned > std::numbers::pi / 2.0) turned -= 2.0 * std::numbers::pi;
        const double wrong = std::clamp(turned - hinge.turn, -mostTurnPerPass, mostTurnPerPass);
        // How each particle moves the angle: the far corners by one over their height over the side, along their
        // triangle's normal; the ends of the side by what keeps the sum of forces and of turns nothing.
        const Vec3 g3 = left * (along / leftSquared), g4 = right * (along / rightSquared);
        const double u3 = dot(p3 - p1, edge) / (along * along), u4 = dot(p4 - p1, edge) / (along * along);
        const std::array<Vec3, 4> push{g3 * (u3 - 1.0) + g4 * (u4 - 1.0), g3 * -u3 + g4 * -u4, g3, g4};
        const std::array<uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        // Cloth folded right back cannot turn further: its two sides would go through each other. Past its angle
        // such a fold does not give, however lightly it is pressed.
        const bool through = std::abs(hinge.turn) > foldedRightBack && std::abs(turned) > std::abs(hinge.turn);
        // Nor does a line of a round fold turn the other way, or more than twice as far as it is to: the cloth
        // goes round the fold on its outside, and the layers it joins keep their sides.
        const bool outOfRound = hinge.round && (turned * hinge.turn < 0.0 || std::abs(turned) > 2.0 * std::abs(hinge.turn));
        const double give = through || outOfRound ? 0.0 : hinge.give;
        double whole = give;
        for (std::size_t k = 0; k < 4; ++k) whole += lightness_[who[k]] * dot(push[k], push[k]);
        if (whole <= give || whole < 1e-12) continue;
        // A turn is put right by moving the far corners about the side. Where they cannot move, as at pins, only
        // an end of the side does, by far more than the turn: no particle moves further than the far corners
        // would for the most a pass turns.
        double by = -wrong / whole, furthest = 0.0;
        for (std::size_t k = 0; k < 4; ++k) furthest = std::max(furthest, std::abs(by) * lightness_[who[k]] * length(push[k]));
        const double most = mostTurnPerPass * side_;
        if (furthest > most) by *= most / furthest;
        for (std::size_t k = 0; k < 4; ++k) at_[who[k]] = at_[who[k]] + push[k] * (by * lightness_[who[k]]);
    }
}

// Each tacked particle is put back as far behind the point it is sewn to as it is sewn, along the way it lies
// from there; the correction is shared with the two particles that point lies between, by their lightness and
// by how much of the point each makes.
void Cloth::solve(const std::vector<Tack>& tacks) {
    for (const Tack& tack : tacks) {
        const Vec3 on = at_[tack.on[0]] * (1.0 - tack.share) + at_[tack.on[1]] * tack.share;
        const Vec3 apart = at_[tack.particle] - on;
        const double gap = length(apart);
        if (gap < 1e-9 || gap <= tack.rest) continue;
        const Vec3 along = apart * (1.0 / gap);
        const std::array<uint32_t, 3> who{tack.particle, tack.on[0], tack.on[1]};
        const std::array<double, 3> how{1.0, -(1.0 - tack.share), -tack.share};
        double whole = 0.0;
        for (std::size_t k = 0; k < 3; ++k) whole += how[k] * how[k] * lightness_[who[k]];
        if (whole <= 0.0) continue;
        const double by = (tack.rest - gap) / whole;
        for (std::size_t k = 0; k < 3; ++k) at_[who[k]] = at_[who[k]] + along * (by * how[k] * lightness_[who[k]]);
    }
}

// Each particle of pleated cloth that lies over or under a triangle of another layer is put in their order: as far
// in front of the triangle, along the way its front faces, as the pattern folds them (InOrder::inFront), or as far
// behind. One that is that far or further is left as it
// is, and so is one that does not lie over the triangle. The correction is shared with the triangle's corners, by
// their lightness and by how much of the place each makes.
void Cloth::keepInOrder() {
    for (InOrder& pair : inOrder_) {
        const std::array<uint32_t, 3>& t = faces_[pair.face];
        const Vec3 a = at_[t[0]], ab = at_[t[1]] - a, ac = at_[t[2]] - a;
        Vec3 normal = cross(ab, ac);
        const double twice = length(normal);
        if (twice < 1e-12) continue;
        normal = normal * ((turnedOver_[pair.face] ? -1.0 : 1.0) / twice);
        // Where the particle lies over the triangle, as shares of its corners.
        const Vec3 x = at_[pair.particle] - a;
        const double abab = dot(ab, ab), abac = dot(ab, ac), acac = dot(ac, ac), whole = abab * acac - abac * abac;
        if (whole < 1e-18) continue;
        const double v = (acac * dot(ab, x) - abac * dot(ac, x)) / whole, w = (abab * dot(ac, x) - abac * dot(ab, x)) / whole, u = 1.0 - v - w;
        if (u < 0.0 || v < 0.0 || w < 0.0) {
            // Slid off it: the next time, the triangle of that layer beyond the side it went past, unless that is
            // the edge of the layer, or next to the particle.
            const std::array<double, 3> share{u, v, w};
            const auto most = static_cast<std::size_t>(std::ranges::min_element(share) - share.begin());
            const uint32_t next = besideFace_[pair.face][most];
            if (next != none && !nextTo(pair.particle, next)) pair.face = next;
            continue;
        }
        const double way = pair.inFront > 0.0 ? 1.0 : -1.0;
        const double short_ = std::abs(pair.inFront) - way * dot(x, normal);
        if (short_ <= 0.0) continue;
        const std::array<uint32_t, 4> who{pair.particle, t[0], t[1], t[2]};
        const std::array<double, 4> how{1.0, -u, -v, -w};
        double sum = 0.0;
        for (std::size_t k = 0; k < 4; ++k) sum += how[k] * how[k] * lightness_[who[k]];
        if (sum <= 0.0) continue;
        // Shared by lightness and by how much of the point each corner makes; where only a corner that makes
        // little of it can move, as by pins, no particle moves further than the most a pass corrects.
        double by = way * short_ / sum, furthest = 0.0;
        for (std::size_t k = 0; k < 4; ++k) furthest = std::max(furthest, std::abs(by * how[k]) * lightness_[who[k]]);
        if (furthest > mostInOrderPerPass) by *= mostInOrderPerPass / furthest;
        for (std::size_t k = 0; k < 4; ++k) at_[who[k]] = at_[who[k]] + normal * (by * how[k] * lightness_[who[k]]);
    }
}

// A panel put under the floor goes up, as a whole and at rest, to stand on it.
// Seams it was lifted away from are drawn closed again.
void Cloth::liftPlacedPanels(double floor) {
    bool lifted = false;
    for (std::size_t p = 0; p < firstOf_.size(); ++p) {
        if (put_[p] == Put::No || firstOf_[p] == none || out_[p] != 0) continue;
        const std::size_t first = firstOf_[p], end = first + positions_[p].size();
        double lowest = std::numeric_limits<double>::infinity();
        bool free = true;  // none of it is pinned or held
        for (std::size_t i = first; i < end; ++i) {
            lowest = std::min(lowest, at_[i].y);
            free = free && lightness_[i] > 0.0;
        }
        if (!free || lowest >= floor) continue;
        const double up = floor + fromBody() - lowest;
        for (std::size_t i = first; i < end; ++i) {
            at_[i].y += up;
            speed_[i] = {};
        }
        lifted = true;
    }
    if (!lifted) return;
    for (Thread& thread : threads_) {
        const double gap = gapOf(thread);
        if (!thread.holds || gap <= std::max(thread.left, closedWithin)) continue;
        thread.left = gap;
        sewAgain();
    }
}

void Cloth::step(const Body& body) {
    constexpr double h = stepSeconds / subSteps;
    const double standing = body.floor + fromBody();  // how high a particle is that rests on the floor
    liftPlacedPanels(body.floor);

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    const double fastestNow = fastest();
    const double reach = fromBody() + 0.2 + 1.5 * stepSeconds * (fastestNow + gravity * stepSeconds + seamSpeed);
    clearance_.assign(at_.size(), outOfReach);
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    // What was carried into the body, or is under the floor, was put there. It
    // is put outside now, before speed is measured, so that it gains none.
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        if (field) {
            double away = field->contact(at_[i]).distance;
            if (away < fromBody() - restingWithin && put_[panelOf_[i]] == Put::Carried) {
                putOutside(*field, at_[i], fromBody());
                away = field->contact(at_[i]).distance;
            }
            if (away < reach) clearance_[i] = away;
        }
        if (at_[i].y < standing - restingWithin) at_[i].y = standing;
    }
    for (std::size_t p = 0; p < put_.size(); ++p)
        if (out_[p] == 0) put_[p] = Put::No;  // one left out stays as it was put, until it takes part
    stepFrom_ = at_;
    share(edges_, behaviour_.stretch, h * h);
    share(folds_, bends(), h * h);
    for (Hinge& hinge : hinges_) hinge.give = bends() / (4.0 * h * h) * (1.0 - hinge.hold) / std::max(hinge.hold, 1e-3);
    findClosePairs(fastestNow);
    // While stitches are still being drawn closed the cloth is as good as
    // held in place: it barely feels its weight, so the pieces meet where
    // they were arranged instead of falling to the floor first.
    // Nor does the body's friction hold it back then: a seam pulling cloth
    // along the body would be held open by it. Draped cloth keeps both, so that
    // it stays where it is while a new seam closes. The two of each are picked
    // by Cloth::draped_: not draped, and draped.
    const std::array<double, 2> weight{gravity * (sewing() ? heldWhileSewing : 1.0), gravity};
    const std::array<double, 2> friction{sewing() ? 0.0 : behaviour_.friction, behaviour_.friction};
    for (int sub = 0; sub < subSteps; ++sub) {
        // Move freely.
        for (std::size_t i = 0; i < at_.size(); ++i) {
            before_[i] = at_[i];
            if (lightness_[i] == 0.0) continue;
            speed_[i].y -= weight[draped_[i]] * h;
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
            solve(tacks_);
            if (pass == 0) {
                solve(folds_);
                solve(hinges_);
            }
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
            // The layers of pressed pleats stay in the pattern's order, and cloth keeps clear of cloth. Most listed
            // pairs are not touching: those cost one comparison.
            keepInOrder();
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
                if (!bodyInReach && at_[i].y >= standing) continue;  // nothing within reach
                const auto pushOut = [&](Vec3 outward, double depth) {
                    at_[i] = at_[i] + outward * depth;
                    const Vec3 moved = at_[i] - before_[i];
                    const Vec3 sideways = moved - outward * dot(moved, outward);
                    const double slid = length(sideways);
                    if (slid > 1e-12) at_[i] = at_[i] - sideways * (std::min(slid, friction[draped_[i]] * depth) / slid);
                };
                if (bodyInReach) {
                    // Still clear of the body: since the step began it has not
                    // moved far enough to touch it, so nothing asked here could
                    // push it out. Most of a garment is clear most of the time.
                    const Vec3 moved = at_[i] - stepFrom_[i];
                    const double room = clearance_[i] - fromBody();
                    const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
                    if (!clear) {
                        const Contact contact = field->contact(at_[i]);
                        if (contact.distance < fromBody()) pushOut(contact.outward, fromBody() - contact.distance);
                    }
                }
                if (at_[i].y < standing) pushOut({0.0, 1.0, 0.0}, standing - at_[i].y);
            }
        }
        // The speed is whatever movement is left.
        const double keep = std::max(0.0, 1.0 - behaviour_.airDrag * h);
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
    show();
}

} // namespace twintailor::sim
