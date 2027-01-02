#include "twintailor/sim/Export.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <limits>
#include <numeric>
#include <set>
#include <utility>

#include "Arranging.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::sim {

namespace {

constexpr std::size_t notWritten = std::numeric_limits<std::size_t>::max();

// The square of the table that the UVs' 0-1 square stands for.
struct UvSquare {
    Vec2 low;
    double side = 1.0;
    Vec2 uv(Vec2 point) const { return {(point.x - low.x) / side, (point.y - low.y) / side}; }
};

// Around every panel with cloth, those left out too: the others' UVs stay where they are.
UvSquare squareOf(const Document& doc,
                  const ClothMesh& mesh) {
    std::vector<Vec2> there;
    for (const PanelMesh& panel : mesh.panels) {
        if (panel.triangles.empty() || !doc.contains(panel.panel)) {
            continue;
        }
        for (const Vec2& point : panel.points) {
            there.push_back(onTable(doc.get(panel.panel), point));
        }
    }
    const Bounds box = bounds(there).value_or(Bounds{});
    const double side = std::max(box.max.x - box.min.x, box.max.y - box.min.y);
    return side > 0.0 ? UvSquare{box.min, side} : UvSquare{};
}

// A panel's name as a group name: one word, with nothing an OBJ reader takes
// for a comment or a line that goes on, and no other group's.
std::string groupName(const std::string& name,
                      std::set<std::string>& taken) {
    std::string word = name.empty() ? "panel" : name;
    for (char& c : word) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= ' ' || byte == 127 || c == '#' || c == '\\') {
            c = '_';  // bytes above 127 are letters in UTF-8
        }
    }
    std::string unique = word;
    for (int number = 2; !taken.insert(unique).second; ++number) {
        unique = std::format("{}_{}", word, number);
    }
    return unique;
}

// The unit of the avatar's file, as the first line names it.
std::string unitName(double cm) {
    if (const FileUnit* unit = findBy(fileUnits, cm, &FileUnit::cm)) {
        return std::string(unit->name);
    }
    return std::format("1 unit = {}", formatValue(cm, Unit::Length));
}

// Of each written particle, the first of those that a closed seam makes one vertex with it; itself, if none. Counted
// through the written panels, `starts` where each begins.
std::vector<std::size_t> weldedTo(const ClothMesh& mesh,
                                  const Placement& positions,
                                  const std::vector<std::size_t>& starts,
                                  std::size_t particles) {
    constexpr double closed = 1e-3_cm;
    std::vector<std::size_t> to(particles);
    std::ranges::iota(to, std::size_t{0});
    const auto first = [&](std::size_t i) {
        while (to[i] != i) {
            i = to[i] = to[to[i]];
        }
        return i;
    };
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.under != 0.0 || starts[stitch.panelA] == notWritten || starts[stitch.panelB] == notWritten) {
            continue;
        }
        if (length(positions[stitch.panelA][stitch.pointA] - positions[stitch.panelB][stitch.pointB]) > closed) {
            continue;
        }
        const std::size_t a = first(starts[stitch.panelA] + stitch.pointA);
        const std::size_t b = first(starts[stitch.panelB] + stitch.pointB);
        to[std::max(a, b)] = std::min(a, b);
    }
    for (std::size_t& i : to) {
        i = first(i);
    }
    // Where that would leave a triangle with a corner twice, as at the tip of a dart, they stay apart.
    std::set<std::size_t> apart;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (starts[p] != notWritten) {
            for (const auto& t : mesh.panels[p].triangles) {
                for (std::size_t c = 0; c < 3; ++c) {
                    if (const std::size_t one = to[starts[p] + t[c]]; one == to[starts[p] + t[(c + 1) % 3]]) {
                        apart.insert(one);
                    }
                }
            }
        }
    }
    for (std::size_t i = 0; i < to.size(); ++i) {
        if (apart.contains(to[i])) {
            to[i] = i;
        }
    }
    return to;
}

}  // namespace

Obj objOf(const Document& doc,
          const ClothMesh& mesh,
          const Placement& positions,
          const ObjOptions& options) {
    Obj obj;
    std::vector<std::size_t> written;  // indices into the mesh's panels
    for (std::size_t i = 0; i < mesh.panels.size() && i < positions.size(); ++i) {
        const PanelMesh& panel = mesh.panels[i];
        if (!doc.contains(panel.panel)) {
            continue;
        }
        if (std::ranges::find(options.leftOut, panel.panel) != options.leftOut.end()) {
            ++obj.leftOut;
        } else if (panel.triangles.empty()) {
            ++obj.unmeshed;
        } else if (positions[i].size() == panel.points.size()) {
            written.push_back(i);
        }
    }
    obj.panels = written.size();

    const UvSquare square = squareOf(doc, mesh);
    const std::vector<std::vector<Vec3>> normals = clothNormals(mesh, positions);
    auto out = std::back_inserter(obj.text);
    // Written as the avatar's file was, so that the two line up where both are opened.
    const AvatarImport readAs = doc.avatar() ? doc.avatar()->readAs : AvatarImport{};
    std::format_to(out, "# Twintailor, {} panel{}, {}\n", written.size(), written.size() == 1 ? "" : "s", unitName(readAs.cmPerUnit()));
    std::set<std::string> taken;
    std::vector<std::size_t> starts(mesh.panels.size(), notWritten);
    std::size_t particles = 0;
    for (const std::size_t i : written) {
        starts[i] = std::exchange(particles, particles + mesh.panels[i].points.size());
    }
    const std::vector<std::size_t> welded = weldedTo(mesh, positions, starts, particles);
    std::vector<std::size_t> vertexOf(particles, 0);  // OBJ counts from 1, through the whole file
    std::size_t vertices = 0;
    for (const std::size_t i : written) {
        const PanelMesh& panel = mesh.panels[i];
        const Panel& described = doc.get(panel.panel);
        std::format_to(out, "g {}\n", groupName(described.name, taken));
        for (std::size_t k = 0; k < positions[i].size(); ++k) {
            const std::size_t particle = starts[i] + k;
            if (welded[particle] != particle) {
                vertexOf[particle] = vertexOf[welded[particle]];
                continue;
            }
            vertexOf[particle] = ++vertices;
            const Vec3 p = inFile(readAs, positions[i][k]);
            std::format_to(out, "v {:.6f} {:.6f} {:.6f}\n", p.x, p.y, p.z);
        }
        for (const Vec2& point : panel.points) {
            const Vec2 uv = square.uv(onTable(described, point));
            std::format_to(out, "vt {:.6f} {:.6f}\n", uv.x, uv.y);
        }
        for (const Vec3& here : normals[i]) {
            const Vec3 n = directionInFile(readAs, here);
            std::format_to(out, "vn {:.6f} {:.6f} {:.6f}\n", n.x, n.y, n.z);
        }
        const auto corner = [&](uint32_t k) { return std::format("{0}/{1}/{1}", vertexOf[starts[i] + k], starts[i] + k + 1); };
        for (const auto& t : panel.triangles) {
            std::format_to(out, "f {} {} {}\n", corner(t[0]), corner(t[1]), corner(t[2]));
        }
    }
    return obj;
}

}  // namespace twintailor::sim
