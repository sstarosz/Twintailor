#pragma once
// A rounded limb as triangles, for tests that need a surface made in memory: a
// ball of one radius at one end, a ball of the other at the other end, and
// everything between them. With both ends in one place it is a ball.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Math.h"

namespace twintailor::tests {

// Closed, its triangles counter-clockwise seen from outside, with `around`
// points round it (6 at least).
inline BodySurface limb(Vec3 from,
                        Vec3 to,
                        double fromRadius,
                        double toRadius,
                        int around = 14) {
    around = std::max(around, 6);
    constexpr int rings = 4;  // from an end's pole to its widest ring
    BodySurface surface;
    Vec3 along = to - from;
    const double span = length(along);
    along = span > 1e-9 ? along * (1.0 / span) : Vec3{0, 1, 0};
    // Two directions square to the limb.
    const Vec3 helper = std::abs(along.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    const Vec3 u = normalized(cross(helper, along));
    const Vec3 v = cross(along, u);

    // Rings of points from the pole at one end to the pole at the other.
    struct Ring {
        Vec3 centre;
        double radius;
    };
    std::vector<Ring> profile;
    for (int k = 1; k <= rings; ++k) {
        const double angle = (pi / 2.0) * k / rings;
        profile.push_back({from - along * (fromRadius * std::cos(angle)), fromRadius * std::sin(angle)});
    }
    for (int k = rings; k >= 1; --k) {
        const double angle = (pi / 2.0) * k / rings;
        profile.push_back({to + along * (toRadius * std::cos(angle)), toRadius * std::sin(angle)});
    }
    surface.points.push_back(from - along * fromRadius);
    for (const Ring& ring : profile) {
        for (int i = 0; i < around; ++i) {
            const double angle = 2.0 * pi * i / around;
            surface.points.push_back(ring.centre + (u * std::cos(angle) + v * std::sin(angle)) * ring.radius);
        }
    }
    const auto last = static_cast<std::uint32_t>(surface.points.size());
    surface.points.push_back(to + along * toRadius);

    const auto at = [&](std::size_t ring, int i) {
        return 1 + static_cast<std::uint32_t>(ring) * around + static_cast<std::uint32_t>(i % around);
    };
    for (int i = 0; i < around; ++i) {
        surface.triangles.push_back({0, at(0, i + 1), at(0, i)});
        for (std::size_t r = 0; r + 1 < profile.size(); ++r) {
            surface.triangles.push_back({at(r, i), at(r, i + 1), at(r + 1, i + 1)});
            surface.triangles.push_back({at(r, i), at(r + 1, i + 1), at(r + 1, i)});
        }
        surface.triangles.push_back({last, at(profile.size() - 1, i), at(profile.size() - 1, i + 1)});
    }
    return surface;
}

}  // namespace twintailor::tests
