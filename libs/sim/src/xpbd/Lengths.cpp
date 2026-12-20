#include "Lengths.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

#include <emmintrin.h>

namespace twintailor::sim::xpbd {

void shareOut(Link& link, double gives, std::span<const double> lightness, double h) {
    const double wa = lightness[link.a], wb = lightness[link.b];
    const double whole = wa + wb + gives / (h * h);
    link.shareA = wa + wb > 0.0 ? wa / whole : 0.0;
    link.shareB = wa + wb > 0.0 ? wb / whole : 0.0;
}

void solve(std::span<const Link> links, std::span<Vec3> places) {
    Vec3* const at = places.data();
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

void Lengths::add(std::size_t panel, const PanelMesh& mesh, std::uint32_t first, std::span<const Side> sides) {
    for (const Side& side : sides) sides_.add(panel, {first + side.from, first + side.to, length(mesh.points[side.to] - mesh.points[side.from])});
    if (std::max({mesh.stretchWarp, mesh.stretchWeft, mesh.stretchBias}) > 0.0) addWeaves(panel, mesh, first);
}

void Lengths::addWeaves(std::size_t panel, const PanelMesh& mesh, std::uint32_t first) {
    // g/s2 for each % a fabric stretches: the pull it is measured with (Fabric::stretchWarp), over the part longer it
    // gets. On the bias the threads only turn, and cloth is four times as easy to shear as to stretch so.
    constexpr double stretchPull = 98.07 * 1000.0 * 100.0, biasPull = 98.07 * 1000.0 * 5.0 / 4.0;
    constexpr std::size_t lookedBack = 32;  // weaves: one of the latest has room nearly always
    const double grain = mesh.grain * std::numbers::pi / 180.0;
    const Vec2 warp{-std::sin(grain), std::cos(grain)}, weft{std::cos(grain), std::sin(grain)};
    for (const std::array<std::uint32_t, 3>& t : mesh.triangles) {
        const Vec2 a = mesh.points[t[0]], b = mesh.points[t[1]], c = mesh.points[t[2]];
        const double twice = cross(b - a, c - a), area = std::abs(twice) / 2.0;
        if (std::abs(twice) <= 1e-9) continue;
        const std::array<std::uint32_t, 3> who{first + t[0], first + t[1], first + t[2]};
        const auto takes = [&](const Weave& weave) {
            return weave.used < Weave::lanes && std::ranges::none_of(weave.particles, [&](const auto& corner) {
                return std::ranges::any_of(std::span(corner).first(weave.used), [&](std::uint32_t particle) { return std::ranges::contains(who, particle); });
            });
        };
        const std::span<Weave> begun = weaves_.of(panel), recent = begun.last(std::min(begun.size(), lookedBack));
        const auto found = std::ranges::find_if(recent, takes);
        Weave& weave = found != recent.end() ? *found : weaves_.add(panel, {});
        for (std::size_t lane = weave.used++; lane < Weave::lanes; ++lane) {
            for (std::size_t k = 0; k < 3; ++k) weave.particles[k][lane] = who[k];
            weave.warp[0][lane] = static_cast<float>(cross(a - c, warp) / twice), weave.warp[1][lane] = static_cast<float>(cross(b - a, warp) / twice);
            weave.weft[0][lane] = static_cast<float>(cross(a - c, weft) / twice), weave.weft[1][lane] = static_cast<float>(cross(b - a, weft) / twice);
            weave.warpGives[lane] = static_cast<float>(mesh.stretchWarp / (stretchPull * area));
            weave.weftGives[lane] = static_cast<float>(mesh.stretchWeft / (stretchPull * area));
            weave.biasGives[lane] = static_cast<float>(mesh.stretchBias / (biasPull * area));
        }
    }
}

void Lengths::shareOut(std::span<const double> lightness, double h) {
    for (Link& link : sides_.all()) xpbd::shareOut(link, sidesGive_, lightness, h);
    for (Weave& weave : weaves_.all()) shareOut(weave, lightness, h);
}

void Lengths::keep(std::size_t panel, bool byFabric, std::span<Vec3> at) const {
    if (const std::span<const Weave> weaves = weaves_.of(panel); byFabric && !weaves.empty()) solve(weaves, at);
    else xpbd::solve(sides_.of(panel), at);
}

// Each triangle is put right twice in a sub-step, and gives each time: twice as compliant, it gives as much
// as its fabric does.
void Lengths::shareOut(Weave& weave, std::span<const double> lightness, double h) {
    const double twice = 2.0 / (h * h);
    for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
        const std::array<double, 3> warp{-weave.warp[0][lane] - weave.warp[1][lane], weave.warp[0][lane], weave.warp[1][lane]};
        const std::array<double, 3> weft{-weave.weft[0][lane] - weave.weft[1][lane], weave.weft[0][lane], weave.weft[1][lane]};
        double alongWarp = weave.warpGives[lane] * twice, alongWeft = weave.weftGives[lane] * twice, square = weave.biasGives[lane] * twice, sheared = 0.0;
        std::array<double, 3> light{};
        for (std::size_t k = 0; k < 3; ++k) {
            light[k] = lightness[weave.particles[k][lane]];
            alongWarp += light[k] * warp[k] * warp[k];
            alongWeft += light[k] * weft[k] * weft[k];
            square += light[k] * (warp[k] * warp[k] + weft[k] * weft[k]);
            sheared += 2.0 * light[k] * warp[k] * weft[k];
        }
        // Pinned at all its corners, a triangle moves none of them, whatever it is divided by.
        for (std::size_t k = 0; k < 3; ++k) {
            weave.light[k][lane] = static_cast<float>(light[k]);
            weave.warpShare[k][lane] = alongWarp > 0.0 ? static_cast<float>(light[k] * warp[k] / alongWarp) : 0.0F;
            weave.weftShare[k][lane] = alongWeft > 0.0 ? static_cast<float>(light[k] * weft[k] / alongWeft) : 0.0F;
        }
        weave.square[lane] = square > 0.0 ? static_cast<float>(square) : 1.0F;
        weave.sheared[lane] = static_cast<float>(sheared);
    }
}

namespace {

// Four vectors at once.
struct Vec3x4 {
    __m128 x, y, z;
};
Vec3x4 operator+(const Vec3x4& a, const Vec3x4& b) { return {_mm_add_ps(a.x, b.x), _mm_add_ps(a.y, b.y), _mm_add_ps(a.z, b.z)}; }
Vec3x4 operator-(const Vec3x4& a, const Vec3x4& b) { return {_mm_sub_ps(a.x, b.x), _mm_sub_ps(a.y, b.y), _mm_sub_ps(a.z, b.z)}; }
Vec3x4 operator*(const Vec3x4& a, __m128 by) { return {_mm_mul_ps(a.x, by), _mm_mul_ps(a.y, by), _mm_mul_ps(a.z, by)}; }
__m128 dot(const Vec3x4& a, const Vec3x4& b) { return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x, b.x), _mm_mul_ps(a.y, b.y)), _mm_mul_ps(a.z, b.z)); }

} // namespace

// The sides are read in full precision and worked on in half of it: what they are put right by is small.
void Lengths::solve(std::span<const Weave> weaves, std::span<Vec3> places) {
    Vec3* const at = places.data();
    const auto four = [](const Weave::Four& values) { return _mm_loadu_ps(values.data()); };
    const __m128 one = _mm_set1_ps(1.0F);
    for (const Weave& weave : weaves) {
        const auto side = [&](std::size_t corner) {
            std::array<Weave::Four, 3> from{};
            for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
                const Vec3 way = at[weave.particles[corner][lane]] - at[weave.particles[0][lane]];
                from[0][lane] = static_cast<float>(way.x), from[1][lane] = static_cast<float>(way.y), from[2][lane] = static_cast<float>(way.z);
            }
            return Vec3x4{four(from[0]), four(from[1]), four(from[2])};
        };
        Vec3x4 toB = side(1), toC = side(2);
        std::array<Vec3x4, 3> off{};
        {
            const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]);
            // 1 - 1 / length, near enough to stay within -1 and 1 however short or long it is.
            const __m128 squared = dot(warp, warp);
            const Vec3x4 over = warp * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            for (std::size_t k = 0; k < 3; ++k) off[k] = over * four(weave.warpShare[k]);
            toB = toB - (off[1] - off[0]), toC = toC - (off[2] - off[0]);
        }
        {
            const Vec3x4 weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
            const __m128 squared = dot(weft, weft);
            const Vec3x4 over = weft * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            std::array<Vec3x4, 3> more{};
            for (std::size_t k = 0; k < 3; ++k) more[k] = over * four(weave.weftShare[k]), off[k] = off[k] + more[k];
            toB = toB - (more[1] - more[0]), toC = toC - (more[2] - more[0]);
        }
        const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]), weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
        const __m128 shear = dot(warp, weft);
        // Far askew the sum comes near nothing, or under it, and the cloth would fly apart.
        const __m128 square = four(weave.square);
        const __m128 by = _mm_div_ps(shear, _mm_max_ps(_mm_add_ps(square, _mm_mul_ps(four(weave.sheared), shear)), _mm_mul_ps(square, _mm_set1_ps(0.5F))));
        const Vec3x4 alongWarp = warp * by, alongWeft = weft * by;
        const Vec3x4 atB = (alongWeft * four(weave.warp[0]) + alongWarp * four(weave.weft[0])), atC = (alongWeft * four(weave.warp[1]) + alongWarp * four(weave.weft[1]));
        off[0] = off[0] - (atB + atC) * four(weave.light[0]);
        off[1] = off[1] + atB * four(weave.light[1]);
        off[2] = off[2] + atC * four(weave.light[2]);
        for (std::size_t k = 0; k < 3; ++k) {
            std::array<Weave::Four, 3> moved{};
            _mm_storeu_ps(moved[0].data(), off[k].x), _mm_storeu_ps(moved[1].data(), off[k].y), _mm_storeu_ps(moved[2].data(), off[k].z);
            for (std::size_t lane = 0; lane < weave.used; ++lane) {
                Vec3& particle = at[weave.particles[k][lane]];
                particle = particle - Vec3{moved[0][lane], moved[1][lane], moved[2][lane]};
            }
        }
    }
}

} // namespace twintailor::sim::xpbd
