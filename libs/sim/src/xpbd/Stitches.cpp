#include "Stitches.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "../Locator.h"
#include "SubSteps.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double closedWithin = 0.2;  // cm: a stitch this short is closed

// Two layers are put in order this way. They are left alone from `apartAtLeast` apart, or half of what the stitch holds
// them apart. A pair `nearly` out of order, in cm and of a side, is looked at every time. One in its order is looked at
// through the step only if it could get out of it: it is within `sure` of that, or as much nearer as the two come
// towards each other in two steps at the speed they have. The others, most of them in cloth at rest, cost one look.
constexpr double apartAtLeast = 0.05, nearly = 0.3, sure = 0.03, twoSteps = 2.0 * stepSeconds;
constexpr double partBack = 0.75;  // of the way back into order at a time: all of it at once, the cloth does not rest

double apartOf(const Thread& thread) { return std::min(std::abs(thread.under) / 2.0, apartAtLeast); }

void move(Vec3& particle, Vec3 by) { particle = particle + by; }

// The place on the cloth the thread's second particle is sewn to.
Vec3 sewnTo(const Thread& thread, std::span<const Vec3> at) {
    if (thread.share[0] == 1.0) return at[thread.a];
    return at[thread.on[0]] * thread.share[0] + at[thread.on[1]] * thread.share[1] + at[thread.on[2]] * thread.share[2];
}

// How much further the two it sews are apart than the layers between.
double gapOf(const Thread& thread, std::span<const Vec3> at) { return std::max(0.0, length(at[thread.b] - sewnTo(thread, at)) - thread.apart); }

} // namespace

Stitches::Stitches(const ClothMesh& mesh, const FlatCloth& cut, double thickness, double apart, std::span<const char> onACrease, std::span<const Vec3> at) {
    addThreads(mesh, cut, thickness, apart);
    addLayers(mesh, cut, onACrease);
    findFronts(at);
    for (Thread& thread : threads_) thread.left = gapOf(thread, at);
}

void Stitches::addThreads(const ClothMesh& mesh, const FlatCloth& cut, double thickness, double apart) {
    for (const Stitch& stitch : mesh.stitches) {
        if (!cut.has(stitch.panelA) || !cut.has(stitch.panelB)) continue;
        const uint32_t a = cut.firstOf[stitch.panelA] + stitch.pointA, b = cut.firstOf[stitch.panelB] + stitch.pointB;
        Thread thread{a, b, 0.0, stitch.seam};
        thread.on = {a, a, a};
        if (stitch.under != 0.0) {
            thread.under = stitch.under;
            // The layers between lie as far apart as cloth keeps from cloth : held nearer,
            // the stitch and the cloth between would push each other to and fro for good.
            thread.apart = thickness > 0.0 ? std::abs(stitch.under) / thickness * apart : 0.0;
            const PanelMesh& flat = mesh.panels[stitch.panelA];
            thread.firstFace = static_cast<uint32_t>(faces_.size());
            Vec2 in{};
            for (const std::array<uint32_t, 3>& t : flat.triangles)
                if (std::ranges::contains(t, stitch.pointA)) {
                    faces_.push_back({cut.firstOf[stitch.panelA] + t[0], cut.firstOf[stitch.panelA] + t[1], cut.firstOf[stitch.panelA] + t[2]});
                    in = in + (flat.points[t[0]] + flat.points[t[1]] + flat.points[t[2]]) * (1.0 / 3.0) - flat.points[stitch.pointA];
                }
            thread.faces = static_cast<uint32_t>(faces_.size()) - thread.firstFace;
            // Sewn in from the edge: to the place `lap` in from a, in the triangle that holds it.
            if (stitch.lap > 0.0 && length(in) > 1e-9)
                if (const Locator::Found place = Locator(flat).find(flat.points[stitch.pointA] + in * (stitch.lap / length(in))); place.inside) {
                    for (std::size_t k = 0; k < 3; ++k) thread.on[k] = cut.firstOf[stitch.panelA] + place.corners[k];
                    thread.share = place.weight;
                }
        }
        threads_.push_back(thread);
    }
}

// What keepLayersInOrder looks at: the particles beside the second particle of each stitch through layers with the
// triangles round its first, two triangles from it, and the sides at the one with the sides at the other.
void Stitches::addLayers(const ClothMesh& mesh, const FlatCloth& cut, std::span<const char> onACrease) {
    std::vector<std::array<uint32_t, 3>> triangles;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cut.has(p))
            for (const std::array<uint32_t, 3>& t : mesh.panels[p].triangles) triangles.push_back({cut.firstOf[p] + t[0], cut.firstOf[p] + t[1], cut.firstOf[p] + t[2]});
    std::vector<std::vector<uint32_t>> facesAt(cut.size());
    for (uint32_t f = 0; f < triangles.size(); ++f)
        for (const uint32_t corner : triangles[f]) facesAt[corner].push_back(f);
    // Not past a crease: the cloth beyond it is turned, and is another layer.
    const auto round = [&](uint32_t particle) {
        std::vector<uint32_t> faces = facesAt[particle];
        for (std::size_t n = 0, first = faces.size(); n < first; ++n)
            for (const uint32_t corner : triangles[faces[n]])
                for (const uint32_t f : facesAt[corner])
                    if (!onACrease[corner] && !std::ranges::contains(faces, f)) faces.push_back(f);
        return faces;
    };
    for (uint32_t n = 0; n < threads_.size(); ++n) {
        const Thread& thread = threads_[n];
        if (thread.under == 0.0) continue;
        std::vector<uint32_t> beside;
        for (const uint32_t f : facesAt[thread.b])
            for (const uint32_t corner : triangles[f])
                if (corner != thread.b && !std::ranges::contains(beside, corner)) beside.push_back(corner);
        const std::vector<uint32_t> over = round(thread.a);
        for (const uint32_t f : over)
            for (const uint32_t particle : beside)
                if (!std::ranges::contains(triangles[f], particle)) layered_.push_back({particle, triangles[f], n});
        // The sides at the second particle, with the sides round the first.
        for (const uint32_t under : facesAt[thread.b])
            for (std::size_t i = 0; i < 3; ++i) {
                const std::array<uint32_t, 2> low{std::min(triangles[under][i], triangles[under][(i + 1) % 3]), std::max(triangles[under][i], triangles[under][(i + 1) % 3])};
                for (const uint32_t f : facesAt[thread.a])
                    for (std::size_t k = 0; k < 3; ++k) {
                        const std::array<uint32_t, 2> high{std::min(triangles[f][k], triangles[f][(k + 1) % 3]), std::max(triangles[f][k], triangles[f][(k + 1) % 3])};
                        if (low[0] != high[0] && low[0] != high[1] && low[1] != high[0] && low[1] != high[1]) layeredSides_.push_back({low, high, n});
                    }
            }
    }
    const auto sameSides = [](const LayeredSides& one) { return std::pair{one.under, one.over}; };
    std::ranges::stable_sort(layeredSides_, {}, sameSides);
    layeredSides_.erase(std::ranges::unique(layeredSides_, {}, sameSides).begin(), layeredSides_.end());
    // One stitch says it for a particle and a triangle: the stitches beside it say the same.
    const auto same = [](const Layered& one) { return std::pair{one.particle, one.face}; };
    std::ranges::stable_sort(layered_, {}, same);
    layered_.erase(std::ranges::unique(layered_, {}, same).begin(), layered_.end());
}

void Stitches::drawIn(double by) {
    for (Thread& thread : threads_)
        if (thread.holds) thread.left = std::max(0.0, thread.left - by);
}

// On a fold the triangles at a particle face opposite ways. The front there is shorter, down to nothing once they face
// as much one way as the other, so that a place that is nearly a fold does not jump between the two.
void Stitches::findFronts(std::span<const Vec3> at) {
    for (Thread& thread : threads_) {
        if (thread.under == 0.0) continue;
        Vec3 sum{};
        double around = 0.0;
        for (uint32_t f = thread.firstFace; f < thread.firstFace + thread.faces; ++f) {
            const std::array<uint32_t, 3>& t = faces_[f];
            const Vec3 face = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
            sum = sum + face, around += length(face);
        }
        const double size = length(sum);
        const double oneWay = around > 1e-12 ? std::clamp((size / around - 0.4) / 0.4, 0.0, 1.0) : 0.0;
        thread.front = oneWay > 0.0 ? sum * (oneWay / size) : Vec3{};
    }
}

void Stitches::pull(std::span<const double> lightness, std::span<Vec3> at) const {
    for (const Thread& thread : threads_) {
        if (!thread.holds) continue;
        const double held = thread.left + thread.apart;
        const double wb = lightness[thread.b];
        if (thread.under == 0.0) {
            const double wa = lightness[thread.a];
            if (wa + wb <= 0.0) continue;
            const Vec3 apart = at[thread.b] - at[thread.a];
            const double gap = length(apart);
            if (gap < 1e-9 || gap <= held) continue;
            const Vec3 along = apart * ((gap - held) / gap / (wa + wb));
            at[thread.a] = at[thread.a] + along * wa;
            at[thread.b] = at[thread.b] - along * wb;
            continue;
        }
        // Through layers, to a place on the cloth: the corners of the triangle it is in are pulled as much
        // as they share it, and b as much the other way, so that the stitch pushes the cloth nowhere as
        // a whole. b is drawn no further than the layers between are thick.
        double whole = wb;
        for (std::size_t k = 0; k < 3; ++k) whole += lightness[thread.on[k]] * thread.share[k] * thread.share[k];
        if (whole <= 0.0) continue;
        const auto pull = [&](Vec3 by) {
            for (std::size_t k = 0; k < 3; ++k) at[thread.on[k]] = at[thread.on[k]] + by * (lightness[thread.on[k]] * thread.share[k] / whole);
            at[thread.b] = at[thread.b] - by * (wb / whole);
        };
        // Sewn in from an edge (Stitch::lap), drawn in, it lies straight across the cloth, as long as the
        // layers between are thick: held only as far, the edge sewn under slips out from under the other
        // and a hole shows at every fold. A stitch-down is not held so: its fold pulled aside against the
        // cloth it lies on turns knife pleats, all laid one way, round the waist.
        const double facing = length(thread.front);
        if ((thread.share[0] != 1.0 || thread.under > 0.0) && thread.left == 0.0 && facing > 1e-9) {
            const Vec3 across = thread.front * (1.0 / facing);
            const double meant = thread.under > 0.0 ? -thread.apart : thread.apart;
            pull((at[thread.b] - sewnTo(thread, at) - across * meant) * facing);  // less on a fold, where the cloth faces no one way
        }
        const Vec3 apart = at[thread.b] - sewnTo(thread, at);
        const double gap = length(apart);
        if (gap < 1e-9 || gap <= held) continue;
        pull(apart * ((gap - held) / gap));
    }
}

// Two layers a millimetre apart, of triangles that do not match, cross at their sides while every particle is on its
// side: so both are kept, a particle on its side of a triangle and a side on its side of a side.
void Stitches::keepLayersInOrder(bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at) {
    if (layered_.empty() && layeredSides_.empty()) return;
    // Which stitches say an order just now: those that are shut, and not on a fold, where the cloth has no side to stay on.
    std::vector<char> says(threads_.size(), 0);
    for (std::size_t n = 0; n < threads_.size(); ++n) {
        const Thread& thread = threads_[n];
        if (thread.under != 0.0 && thread.holds && gapOf(thread, at) <= joinedWithin && length(thread.front) >= 0.9) says[n] = 1;
    }
    const auto keep = [&](const auto& one) { return says[one.thread] != 0 && keepInOrder(one, lookAtAll, lightness, speed, at); };
    if (!lookAtAll) {
        for (const std::uint32_t n : layeredSidesNow_) keep(layeredSides_[n]);
        for (const std::uint32_t n : layeredNow_) keep(layered_[n]);
        return;
    }
    layeredNow_.clear();
    layeredSidesNow_.clear();
    for (std::uint32_t n = 0; n < layeredSides_.size(); ++n)
        if (keep(layeredSides_[n])) layeredSidesNow_.push_back(n);
    for (std::uint32_t n = 0; n < layered_.size(); ++n)
        if (keep(layered_[n])) layeredNow_.push_back(n);
}

bool Stitches::keepInOrder(const LayeredSides& one, bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at) const {
    const Thread& thread = threads_[one.thread];
    // Towards the front of the cloth at the stitch for a layer held under it, towards its back for one held over.
    const Vec3 up = thread.front * ((thread.under > 0.0 ? 1.0 : -1.0) / length(thread.front));
    // Where one side lies over the other, seen along that way: within both, or it does not.
    const auto flat = [&](Vec3 v) { return v - up * dot(v, up); };
    const Vec3 u0 = at[one.under[0]], o0 = at[one.over[0]], wholeU = at[one.under[1]] - u0, wholeO = at[one.over[1]] - o0;
    const Vec3 u = flat(wholeU), o = flat(wholeO), between = flat(u0 - o0);
    const double uu = dot(u, u), oo = dot(o, o), uo = dot(u, o), ub = dot(u, between), ob = dot(o, between), det = uu * oo - uo * uo;
    if (det < 1e-9 * uu * oo) return false;
    const double s = (uo * ob - oo * ub) / det, t = (uu * ob - uo * ub) / det;
    if (s <= -nearly || s >= 1.0 + nearly || t <= -nearly || t >= 1.0 + nearly) return false;
    const double short_ = apartOf(thread) - dot(o0 + wholeO * t - u0 - wholeU * s, up);
    if (short_ > 4.0 * std::abs(thread.under) + 0.5) return false;
    if (lookAtAll && short_ <= -sure) {
        const double nearing = dot(speed[one.under[0]] * (1.0 - s) + speed[one.under[1]] * s - speed[one.over[0]] * (1.0 - t) - speed[one.over[1]] * t, up);
        if (short_ <= -std::min(nearly, sure + twoSteps * std::max(nearing, 0.0))) return false;
    }
    if (short_ <= 0.0 || s <= 0.0 || s >= 1.0 || t <= 0.0 || t >= 1.0) return true;
    const double push = partBack * short_;
    const std::array<double, 4> share{1.0 - s, s, 1.0 - t, t};
    const std::array<uint32_t, 4> who{one.under[0], one.under[1], one.over[0], one.over[1]};
    double all = 0.0;
    for (std::size_t k = 0; k < 4; ++k) all += share[k] * share[k] * lightness[who[k]];
    if (all <= 0.0) return true;
    for (std::size_t k = 0; k < 4; ++k) move(at[who[k]], up * ((k < 2 ? -1.0 : 1.0) * push * share[k] * lightness[who[k]] / all));
    return true;
}

bool Stitches::keepInOrder(const Layered& one, bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at) const {
    const Thread& thread = threads_[one.thread];
    const Vec3 p0 = at[one.face[0]], p1 = at[one.face[1]], p2 = at[one.face[2]];
    const Vec3 front = cross(p1 - p0, p2 - p0);
    const double size = length(front);
    if (size < 1e-12) return false;
    const Vec3 facing = front * (1.0 / size);
    // A triangle turned away from the cloth at the stitch is not the cloth the stitch holds the layer under.
    if (dot(facing, thread.front) < 0.7) return false;
    const Vec3 from = at[one.particle] - p0;
    // Behind the cloth for a stitch that holds its particle under it, in front for one that holds it over.
    const double side = thread.under > 0.0 ? -1.0 : 1.0;
    const double short_ = apartOf(thread) - side * dot(from, facing);
    if (lookAtAll && short_ <= -nearly) return false;
    // Where the particle is over the triangle: outside it, the triangle says nothing of the cloth there.
    const Vec3 on = from - facing * dot(from, facing);
    const double b1 = dot(cross(on, p2 - p0), facing) / size, b2 = dot(cross(p1 - p0, on), facing) / size, b0 = 1.0 - b1 - b2;
    if (b0 < -nearly || b1 < -nearly || b2 < -nearly) return false;
    if (lookAtAll && short_ <= -sure) {
        const double nearing = -side * dot(speed[one.particle] - speed[one.face[0]] * b0 - speed[one.face[1]] * b1 - speed[one.face[2]] * b2, facing);
        if (short_ <= -(sure + twoSteps * std::max(nearing, 0.0))) return false;
    }
    if (short_ <= 0.0 || b0 < 0.0 || b1 < 0.0 || b2 < 0.0) return true;
    const double push = partBack * short_;
    const std::array<double, 3> share{b0, b1, b2};
    double all = lightness[one.particle];
    for (std::size_t k = 0; k < 3; ++k) all += share[k] * share[k] * lightness[one.face[k]];
    if (all <= 0.0) return true;
    move(at[one.particle], facing * (side * push * lightness[one.particle] / all));
    for (std::size_t k = 0; k < 3; ++k) move(at[one.face[k]], facing * (-side * push * share[k] * lightness[one.face[k]] / all));
    return true;
}

bool Stitches::checkSewing(std::span<const Vec3> at, double time) {
    constexpr double givingUpAfter = 3.0;  // seconds after the last thread is drawn in
    if (closed_) return false;
    if (std::ranges::any_of(threads_, [](const Thread& t) { return t.holds && t.left > 0.0; })) return false;
    if (drawnInAt_ < 0.0) drawnInAt_ = time;
    const bool allClosed = std::ranges::all_of(threads_, [&](const Thread& t) { return !t.holds || gapOf(t, at) <= closedWithin; });
    closed_ = allClosed || time - drawnInAt_ >= givingUpAfter;
    if (closed_ && !allClosed) listOpenSeams(at);
    return closed_;
}

void Stitches::sewAgain() {
    closed_ = false;
    drawnInAt_ = -1.0;
    open_.clear();
}

// Sewing ends with stitches a little open where the cloth round them holds them so: drawn in again after every change of
// the pattern, they would sew the whole garment again, and held up as cloth being sewn is, it would spring up the body.
double Stitches::closedAfterAChange(std::span<const Vec3> at) const {
    if (sewing()) return closedWithin;
    double widest = 0.0;
    for (const Thread& thread : threads_)
        if (thread.holds && !std::ranges::contains(open_, thread.seam, &OpenSeam::seam)) widest = std::max(widest, gapOf(thread, at));
    return std::max(joinedWithin, widest + closedWithin);
}

bool Stitches::keepClosed(double within, std::span<const Vec3> at, double time) {
    bool allClosed = true;
    for (Thread& thread : threads_) {
        if (gapOf(thread, at) <= within) thread.left = 0.0;
        else if (thread.holds) allClosed = false;
    }
    if (within <= closedWithin || !allClosed) return checkSewing(at, time);
    closed_ = true;
    return true;
}

void Stitches::countAsSewn(std::span<const Vec3> at) {
    for (Thread& thread : threads_) thread.left = 0.0;
    closed_ = true;
    listOpenSeams(at);
}

void Stitches::drawInAgain(std::span<const Vec3> at) {
    for (Thread& thread : threads_) thread.left = gapOf(thread, at);
    sewAgain();
}

void Stitches::drawInMovedApart(std::span<const Vec3> at) {
    for (Thread& thread : threads_) {
        const double gap = gapOf(thread, at);
        if (!thread.holds || gap <= std::max(thread.left, closedWithin)) continue;
        thread.left = gap;
        sewAgain();
    }
}

void Stitches::leaveOut(std::span<const char> panels, const FlatCloth& cut, std::span<const Vec3> at) {
    bool joined = false;
    for (Thread& thread : threads_) {
        const bool holds = !panels[cut.panelOf[thread.a]] && !panels[cut.panelOf[thread.b]];
        if (holds && !thread.holds) {
            thread.left = gapOf(thread, at);
            joined = true;
        }
        thread.holds = holds;
    }
    if (joined) sewAgain();
    measureOpenSeams(at);  // a seam of a panel left out holds nothing: it is not open any more
}

void Stitches::listOpenSeams(std::span<const Vec3> at) {
    open_.clear();
    for (const Thread& thread : threads_) {
        if (!thread.holds || gapOf(thread, at) <= joinedWithin) continue;
        if (!std::ranges::contains(open_, thread.seam, &OpenSeam::seam)) open_.push_back({thread.seam});
    }
    measureOpenSeams(at);
}

void Stitches::measureOpenSeams(std::span<const Vec3> at) {
    for (OpenSeam& open : open_) {
        open.widest = 0.0;
        for (const Thread& thread : threads_)
            if (thread.holds && thread.seam == open.seam) open.widest = std::max(open.widest, gapOf(thread, at));
    }
    std::erase_if(open_, [](const OpenSeam& open) { return open.widest <= joinedWithin; });
}

} // namespace twintailor::sim::xpbd
