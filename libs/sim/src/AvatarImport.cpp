#include "twintailor/sim/AvatarImport.h"
#include "twintailor/core/Units.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "Faces.h"

namespace twintailor::sim {

namespace {

constexpr double shortestPerson = 120.0_cm, tallestPerson = 230.0_cm;
constexpr double usualPerson = 170.0;
constexpr double barelyLonger = 0.9;  // a side this much of the longest counts as long as it

constexpr Vec3 directionOf(Axis axis) {
    switch (axis) {
    case Axis::X: return {1, 0, 0};
    case Axis::Y: return {0, 1, 0};
    case Axis::Z: return {0, 0, 1};
    case Axis::MinusX: return {-1, 0, 0};
    case Axis::MinusY: return {0, -1, 0};
    case Axis::MinusZ: return {0, 0, -1};
    }
    return {0, 1, 0};
}

// The file's directions that become the document's x, y and z.
struct Frame {
    Vec3 right, up, facing;
    constexpr explicit Frame(const AvatarImport& how) : up(directionOf(how.up)), facing(directionOf(how.facing)) {
        right = cross(up, facing);
    }
    constexpr Vec3 turn(Vec3 file) const { return {dot(file, right), dot(file, up), dot(file, facing)}; }
    constexpr Vec3 turnBack(Vec3 here) const { return right * here.x + up * here.y + facing * here.z; }
};

// `how` with `moved` set so that a surface whose faces lie in the box `own`, as
// its file has it, stands on the floor in the middle of x and z.
AvatarImport stoodOn(const Bounds3& own,
                     AvatarImport how) {
    // The file's box, turned: its corners stay corners, as the turn only swaps and flips axes.
    const Frame frame(how);
    const std::array corners{frame.turn(own.min) * how.cmPerUnit(), frame.turn(own.max) * how.cmPerUnit()};
    const Bounds3 box = bounds(corners).value_or(Bounds3{});
    how.moved = {-box.middle().x, -box.min.y, -box.middle().z};
    return how;
}

}  // namespace

Bounds3 boxOfFaces(const BodySurface& surface) {
    if (surface.triangles.empty()) {
        return {};
    }
    // The points are marked and then taken once each: faces name every point
    // several times over, and a body can have millions of them.
    std::vector<char> used(surface.points.size(), 0);
    for (const std::array<std::uint32_t, 3>& triangle : surface.triangles) {
        for (const std::uint32_t corner : triangle) {
            used[corner] = 1;
        }
    }
    const Vec3 first = surface.points[surface.triangles.front().front()];
    Bounds3 box{first, first};
    for (std::size_t i = 0; i < used.size(); ++i) {
        if (used[i]) {
            box.include(surface.points[i]);
        }
    }
    return box;
}

Vec3 sizeOf(const BodySurface& file) {
    const Bounds3 box = boxOfFaces(file);
    return box.max - box.min;
}

double along(Vec3 size,
             Axis axis) {
    return std::abs(dot(size, directionOf(axis)));
}

Axis usualFacing(Axis up) {
    switch (up) {
    case Axis::Z: return Axis::MinusY;
    case Axis::MinusZ: return Axis::Y;
    default: return Axis::Z;
    }
}

AvatarImport guessImport(const BodySurface& file) {
    const Bounds3 own = boxOfFaces(file);
    const Vec3 size = own.max - own.min;
    const double longest = std::max({size.x, size.y, size.z});
    AvatarImport how;
    how.up = size.y >= barelyLonger * longest ? Axis::Y : size.z >= barelyLonger * longest ? Axis::Z : Axis::X;
    how.facing = usualFacing(how.up);
    const double tall = along(size, how.up);
    if (tall > 0.0) {
        // How many times too tall or too short a person it is in a unit.
        const auto off = [&](const FileUnit& unit) { return std::abs(std::log(tall * unit.cm / usualPerson)); };
        how.unit = std::ranges::min_element(fileUnits, {}, off)->cm;
        // No two units are near enough to both make a person of it: the nearest is the one that does, if any.
        const double nearest = tall * how.unit;
        if (nearest < shortestPerson || nearest > tallestPerson) {
            how.rescale = usualPerson / nearest;
        }
    }
    return stoodOn(own, how);
}

AvatarImport standing(const BodySurface& file,
                      AvatarImport how) {
    return stoodOn(boxOfFaces(file), how);
}

BodySurface imported(const BodySurface& file,
                     const AvatarImport& how) {
    const Frame frame(how);
    BodySurface surface{.points = {}, .triangles = file.triangles};
    surface.points.reserve(file.points.size());
    const double scale = how.cmPerUnit();
    for (const Vec3& p : file.points) {
        surface.points.push_back(frame.turn(p) * scale + how.moved);
    }
    return surface;
}

Avatar avatarOf(const BodySurface& file,
                std::string name,
                const AvatarImport& readAs) {
    return {.name = std::move(name), .surface = imported(file, readAs), .readAs = readAs};
}

Vec3 inFile(const AvatarImport& how,
            Vec3 point) {
    return Frame(how).turnBack((point - how.moved) * (1.0 / how.cmPerUnit()));
}

Vec3 directionInFile(const AvatarImport& how,
                     Vec3 direction) {
    return Frame(how).turnBack(direction);
}

}  // namespace twintailor::sim
