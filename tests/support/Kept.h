#pragma once
// What the programs that compare two versions of the solver keep in a folder from one to the other: plain values and lists as
// they are in memory, and where a cloth's particles are.
//
//   keeping::write(out, count), keeping::writeAll(out, times), keeping::writePlaces(out, mesh, cloth.positions());
//   if (!keeping::read(in, count) || !keeping::readAll(in, times)) ...
//   const std::optional<sim::Placement> at = keeping::readPlaces(in, mesh);  // none: they are of another mesh

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <numeric>
#include <optional>
#include <type_traits>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::keeping {

template <class T>
void write(std::ofstream& out, const T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    out.write(reinterpret_cast<const char*>(&value), sizeof value);
}
template <class T>
bool read(std::ifstream& in, T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof value));
}
template <class T>
void writeAll(std::ofstream& out, const std::vector<T>& values) {
    static_assert(std::is_trivially_copyable_v<T>);
    write(out, values.size());
    out.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
}
template <class T>
bool readAll(std::ifstream& in, std::vector<T>& values) {
    std::size_t count = 0;
    if (!read(in, count) || count > (std::size_t{1} << 28)) return false;  // more is a damaged file
    values.resize(count);
    return static_cast<bool>(in.read(reinterpret_cast<char*>(values.data()), static_cast<std::streamsize>(count * sizeof(T))));
}

// A panel's particles by their flat places: two versions may number the same particles in other orders.
inline std::vector<uint32_t> byPlace(const sim::PanelMesh& panel) {
    std::vector<uint32_t> order(panel.points.size());
    std::iota(order.begin(), order.end(), 0U);
    std::ranges::sort(order, [&](uint32_t a, uint32_t b) {
        const Vec2 p = panel.points[a], q = panel.points[b];
        return p.x != q.x ? p.x < q.x : p.y < q.y;
    });
    return order;
}

inline void writePlaces(std::ofstream& out, const sim::ClothMesh& mesh, const sim::Placement& at) {
    write(out, mesh.panels.size());
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        std::vector<Vec2> flat;
        std::vector<Vec3> places;
        for (const uint32_t i : byPlace(mesh.panels[p])) flat.push_back(mesh.panels[p].points[i]), places.push_back(at[p][i]);
        writeAll(out, flat), writeAll(out, places);
    }
}
inline std::optional<sim::Placement> readPlaces(std::ifstream& in, const sim::ClothMesh& mesh) {
    std::size_t panels = 0;
    if (!read(in, panels) || panels != mesh.panels.size()) return std::nullopt;
    sim::Placement at(panels);
    for (std::size_t p = 0; p < panels; ++p) {
        const std::vector<Vec2>& points = mesh.panels[p].points;
        std::vector<Vec2> flat;
        std::vector<Vec3> places;
        if (!readAll(in, flat) || !readAll(in, places) || flat.size() != points.size() || places.size() != points.size()) return std::nullopt;
        at[p].resize(points.size());
        std::size_t k = 0;
        for (const uint32_t i : byPlace(mesh.panels[p])) {
            if (std::hypot(flat[k].x - points[i].x, flat[k].y - points[i].y) > 1e-6) return std::nullopt;
            at[p][i] = places[k++];
        }
    }
    return at;
}

} // namespace twintailor::keeping
