#include "Bends.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include <emmintrin.h>

#include "twintailor/core/Document.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double gramsBent(double microNewtonMetres) { return microNewtonMetres * 10.0; }  // g cm2/s2

} // namespace

Stiffness::Stiffness(const PanelMesh& panel)
    : middle(gramsBent((panel.stiffnessWarp + panel.stiffnessWeft) / 2.0)), lean(gramsBent((panel.stiffnessWarp - panel.stiffnessWeft) / 2.0)),
      warp{-std::sin(panel.grain * std::numbers::pi / 180.0), std::cos(panel.grain * std::numbers::pi / 180.0)} {}

double Stiffness::along(Vec2 way) const {
    // How much more the stiffness leans to the warp's or the weft's than the way itself does: cloth curved along its
    // warp is bent at sides that run every way, and those halfway would even the two out.
    constexpr double leansMore = 2.3;
    if (lean == 0.0) return middle;
    const double onWarp = dot(way, warp), across = cross(way, warp);
    const double turned = (onWarp * onWarp - across * across) / std::max(dot(way, way), 1e-18);  // 1 along the warp, -1 along the weft
    return std::max(middle + leansMore * lean * turned, (middle - std::abs(lean)) / 4.0);
}

double acrossSeam(const Stiffness& one, const Stiffness& other) {
    return one.middle == other.middle ? one.middle : 2.0 * one.middle * other.middle / (one.middle + other.middle);
}

double foldsBy(double bend, double stiffness) { return bend / (stiffness / gramsBent(Fabric{}.stiffnessWarp)); }

// The curve of each of the four particles is made of the cotangents of the angles at the side's ends (the
// quadratic bending of Bergou et al. 2006). The other triangle's are scaled to the first's length of side:
// two sides a seam eases into each other differ, and flat cloth must still read as flat.
BendAsCut bendOf(const std::array<std::uint32_t, 4>& particles, const std::array<Vec2, 3>& left, const std::array<Vec2, 3>& right, double stiffness) {
    const auto cotangent = [](Vec2 u, Vec2 v) { return dot(u, v) / std::max(std::abs(cross(u, v)), 1e-9); };
    const auto angles = [&](const std::array<Vec2, 3>& of) {
        return std::pair{cotangent(of[1] - of[0], of[2] - of[0]), cotangent(of[0] - of[1], of[2] - of[1])};  // at its start, at its end
    };
    const auto area = [](const std::array<Vec2, 3>& of) { return std::abs(cross(of[1] - of[0], of[2] - of[0])) / 2.0; };
    const double scale = length(left[1] - left[0]) / std::max(length(right[1] - right[0]), 1e-9);
    const auto [c01, c03] = angles(left);
    const auto [rightStart, rightEnd] = angles(right);
    const double c02 = rightStart * scale, c04 = rightEnd * scale;
    return {{particles, {c03 + c04, c01 + c02, -c01 - c03, -c02 - c04}, {}}, {area(left) + area(right) * scale * scale, stiffness}};
}

// A Bend's energy is half of 3 times the stiffness over its area, times the square of the sum: a constraint
// that the sum is nothing, which gives by one over that (XPBD's compliance).
void shareOut(Bend& bend, const BendFabric& fabric, std::span<const double> lightness, double h) {
    // All of a correction at once, and very stiff cloth over a thin bar creeps along it for good: past a gentle bend
    // the shortest way to flat squeezes the triangles.
    constexpr double atATime = 0.6;
    double whole = fabric.area / (3.0 * std::max(fabric.stiffness, 1e-12) * (h * h));
    for (std::size_t k = 0; k < 4; ++k) whole += lightness[bend.particles[k]] * bend.curve[k] * bend.curve[k];
    for (std::size_t k = 0; k < 4; ++k) bend.share[k] = whole > 0.0 ? atATime * lightness[bend.particles[k]] * bend.curve[k] / whole : 0.0;
}

void Bends::add(std::size_t panel, const PanelMesh& mesh, const Stiffness& stiffness, std::uint32_t first, const SharedSide& side) {
    const std::uint32_t left = side.one.far, right = side.other.far, from = side.other.from, to = side.other.to;
    const Vec2 atFrom = mesh.points[from], atTo = mesh.points[to], atLeft = mesh.points[left], atRight = mesh.points[right];
    farCorners_.add(panel, {first + left, first + right, length(atRight - atLeft)});
    const BendAsCut cut = bendOf({first + from, first + to, first + left, first + right}, {atFrom, atTo, atLeft}, {atFrom, atTo, atRight}, stiffness.along(atRight - atLeft));
    bends_.add(panel, cut.bend);
    fabrics_.push_back(cut.fabric);
    slownesses_.push_back(mesh.damping / 100.0 / (2.0 * std::numbers::pi));  // a loss factor at one swing a second
    panels_.push_back(static_cast<std::uint32_t>(panel));
}

void Bends::shareOut(std::span<const double> lightness, double h) {
    const std::span<Bend> bends = bends_.all();
    const std::span<Link> farCorners = farCorners_.all();
    for (std::size_t n = 0; n < bends.size(); ++n) {
        xpbd::shareOut(bends[n], fabrics_[n], lightness, h);
        xpbd::shareOut(farCorners[n], foldsBy(bend_, fabrics_[n].stiffness), lightness, h);
    }
    findSlowed(lightness, h);
}

void Bends::flatten(std::size_t panel, std::span<Vec3> places) const {
    Vec3* const at = places.data();
    for (const Bend& bend : bends_.of(panel)) {
        const std::array<uint32_t, 4> who = bend.particles;  // read once: the writes below cannot change it
        const Vec3 off = at[who[0]] * bend.curve[0] + at[who[1]] * bend.curve[1] + at[who[2]] * bend.curve[2] + at[who[3]] * bend.curve[3];
        for (std::size_t k = 0; k < 4; ++k) at[who[k]] = at[who[k]] - off * bend.share[k];
    }
}

void Bends::keepFarCornersApart(std::size_t panel, std::span<Vec3> at) const { solve(farCorners_.of(panel), at); }

// Gone through from eight places of the cloth in turn: bends side by side share particles, and one after the other
// each would wait for the last to be worked out.
void Bends::findSlowed(std::span<const double> lightness, double h) {
    constexpr std::size_t places = 8;
    const std::span<const Bend> bends = bends_.all();
    const std::size_t run = (bends.size() + places - 1) / places;
    places_.resize(lightness.size());
    speeds_.resize(lightness.size());
    slowed_.assign(panels_.empty() ? 0 : panels_.back() + 1, {});
    for (std::size_t n = 0; n < run * places; ++n) {
        const std::size_t which = n / places + n % places * run;
        if (which >= bends.size()) continue;
        const Bend& bend = bends[which];
        double moved = 0.0;
        for (std::size_t k = 0; k < 4; ++k) moved += lightness[bend.particles[k]] * bend.curve[k] * bend.curve[k];
        if (slownesses_[which] <= 0.0 || moved <= 0.0) continue;
        const double part = 1.0 / (moved + fabrics_[which].area / (3.0 * std::max(fabrics_[which].stiffness, 1e-12) * h * slownesses_[which]));
        Slowed& slowed = slowed_[panels_[which]].emplace_back(Slowed{.particles = bend.particles});
        for (std::size_t k = 0; k < 4; ++k) {
            slowed.curve[k] = static_cast<float>(bend.curve[k]);
            slowed.share[k] = static_cast<float>(part * lightness[bend.particles[k]] * bend.curve[k]);
        }
    }
}

// It acts on the speed left at the end of a sub-step, which is nothing in cloth at rest, so that how far the
// cloth sags is its stiffness's alone. Inside the corrections what gravity has just added would be slowed too.
// Only a bend that grows or goes is slowed: one that turns as a whole keeps its speed, so that a fold standing
// on the floor still falls over.
void Bends::slow(std::size_t panel, Particles of, std::span<const Vec3> at, std::span<Vec3> speed) {
    if (panel >= slowed_.size() || slowed_[panel].empty()) return;
    const auto rowOf = [](const Vec3& of) { return Row{static_cast<float>(of.x), static_cast<float>(of.y), static_cast<float>(of.z), 0.0F}; };
    for (std::size_t i = of.first; i < of.last; ++i) places_[i] = rowOf(at[i]), speeds_[i] = rowOf(speed[i]);
    Row* const speeds = speeds_.data();
    const Row* const places = places_.data();
    const __m128 least = _mm_set1_ps(1e-18F);
    const auto dotted = [](__m128 a, __m128 b) {  // in all four
        const __m128 each = _mm_mul_ps(a, b);
        const __m128 pairs = _mm_add_ps(each, _mm_shuffle_ps(each, each, _MM_SHUFFLE(2, 3, 0, 1)));
        return _mm_add_ps(pairs, _mm_shuffle_ps(pairs, pairs, _MM_SHUFFLE(1, 0, 3, 2)));
    };
    for (const Slowed& bend : slowed_[panel]) {
        const __m128 curve = _mm_loadu_ps(bend.curve.data()), share = _mm_loadu_ps(bend.share.data());
        const std::array<__m128, 4> curves{_mm_shuffle_ps(curve, curve, 0x00), _mm_shuffle_ps(curve, curve, 0x55), _mm_shuffle_ps(curve, curve, 0xAA), _mm_shuffle_ps(curve, curve, 0xFF)};
        const std::array<__m128, 4> shares{_mm_shuffle_ps(share, share, 0x00), _mm_shuffle_ps(share, share, 0x55), _mm_shuffle_ps(share, share, 0xAA), _mm_shuffle_ps(share, share, 0xFF)};
        std::array<__m128, 4> was{};
        __m128 rate = _mm_setzero_ps(), off = _mm_setzero_ps();
        for (std::size_t k = 0; k < 4; ++k) {
            was[k] = _mm_loadu_ps(speeds[bend.particles[k]].data());
            rate = _mm_add_ps(rate, _mm_mul_ps(was[k], curves[k]));
            off = _mm_add_ps(off, _mm_mul_ps(_mm_loadu_ps(places[bend.particles[k]].data()), curves[k]));
        }
        const __m128 taken = _mm_mul_ps(off, _mm_div_ps(dotted(rate, off), _mm_add_ps(dotted(off, off), least)));
        for (std::size_t k = 0; k < 4; ++k) _mm_storeu_ps(speeds[bend.particles[k]].data(), _mm_sub_ps(was[k], _mm_mul_ps(taken, shares[k])));
    }
    for (std::size_t i = of.first; i < of.last; ++i) speed[i] = {speeds_[i][0], speeds_[i][1], speeds_[i][2]};
}

} // namespace twintailor::sim::xpbd
