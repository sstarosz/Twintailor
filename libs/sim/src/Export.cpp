#include "twintailor/sim/Export.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <set>

#include "Arranging.h"
#include "twintailor/core/Text.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::sim {

namespace {

// The square of the table that the UVs' 0-1 square stands for.
struct UvSquare {
    Vec2 low;
    double side = 1.0;
    Vec2 uv(Vec2 point) const { return {(point.x - low.x) / side, (point.y - low.y) / side}; }
};

// Around every panel with cloth, those left out too: the others' UVs stay where they are.
UvSquare squareOf(const Document& doc, const ClothMesh& mesh) {
    std::vector<Vec2> there;
    for (const PanelMesh& panel : mesh.panels) {
        if (panel.triangles.empty() || !doc.contains(panel.panel)) continue;
        for (const Vec2& point : panel.points) there.push_back(onTable(doc.get(panel.panel), point));
    }
    const Bounds box = bounds(there).value_or(Bounds{});
    const double side = std::max(box.max.x - box.min.x, box.max.y - box.min.y);
    return side > 0.0 ? UvSquare{box.min, side} : UvSquare{};
}

// A panel's name as a group name: one word, with nothing an OBJ reader takes
// for a comment or a line that goes on, and no other group's.
std::string groupName(const std::string& name, std::set<std::string>& taken) {
    std::string word = name.empty() ? "panel" : name;
    for (char& c : word) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= ' ' || byte == 127 || c == '#' || c == '\\') c = '_';  // bytes above 127 are letters in UTF-8
    }
    std::string unique = word;
    for (int number = 2; !taken.insert(unique).second; ++number) unique = std::format("{}_{}", word, number);
    return unique;
}

// The unit of the avatar's file, as the first line names it.
std::string unitName(double cm) {
    const auto unit = std::ranges::find(fileUnits, cm, &FileUnit::cm);
    if (unit != fileUnits.end()) return std::string(unit->name);
    return std::format("1 unit = {}", formatValue(cm, Unit::Length));
}

} // namespace

Obj objOf(const Document& doc, const ClothMesh& mesh, const Placement& positions, const ObjOptions& options) {
    const Placement& standing = positions;
    Obj obj;
    std::vector<std::size_t> written;  // indices into the mesh's panels
    for (std::size_t i = 0; i < mesh.panels.size() && i < standing.size(); ++i) {
        const PanelMesh& panel = mesh.panels[i];
        if (!doc.contains(panel.panel)) continue;
        if (std::ranges::find(options.leftOut, panel.panel) != options.leftOut.end()) ++obj.leftOut;
        else if (panel.triangles.empty()) ++obj.unmeshed;
        else if (standing[i].size() == panel.points.size()) written.push_back(i);
    }
    obj.panels = written.size();

    const UvSquare square = squareOf(doc, mesh);
    const std::vector<std::vector<Vec3>> normals = clothNormals(mesh, standing);
    const std::vector<std::vector<Vec3>> foldedBack = foldedBackNormals(mesh, standing, normals);
    auto out = std::back_inserter(obj.text);
    // Written as the avatar's file was, so that the two line up where both are opened.
    const AvatarImport readAs = doc.avatar() ? doc.avatar()->readAs : AvatarImport{};
    std::format_to(out, "# Twintailor, {} panel{}, {}\n", written.size(), written.size() == 1 ? "" : "s", unitName(readAs.cmPerUnit()));
    std::set<std::string> taken;
    std::size_t first = 1;  // OBJ counts from 1, through the whole file
    std::size_t all = 0, folded = 0;  // particles written in all; folded-back normals so far
    for (const std::size_t i : written) all += mesh.panels[i].points.size();
    std::string foldedBackText;
    auto atTheEnd = std::back_inserter(foldedBackText);
    const auto writeNormal = [&](auto& into, Vec3 here) {
        const Vec3 n = directionInFile(readAs, here);
        std::format_to(into, "vn {:.6f} {:.6f} {:.6f}\n", n.x, n.y, n.z);
    };
    for (const std::size_t i : written) {
        const PanelMesh& panel = mesh.panels[i];
        const Panel& described = doc.get(panel.panel);
        std::format_to(out, "g {}\n", groupName(described.name, taken));
        for (const Vec3& here : standing[i]) {
            const Vec3 p = inFile(readAs, here);
            std::format_to(out, "v {:.6f} {:.6f} {:.6f}\n", p.x, p.y, p.z);
        }
        for (const Vec2& point : panel.points) {
            const Vec2 uv = square.uv(onTable(described, point));
            std::format_to(out, "vt {:.6f} {:.6f}\n", uv.x, uv.y);
        }
        for (const Vec3& here : normals[i]) writeNormal(out, here);
        // The folded-back normals follow every particle's own, at the file's end: each is numbered here.
        std::vector<std::size_t> foldedAt(panel.points.size());
        for (std::size_t k = 0; k < panel.points.size(); ++k)
            if (length(foldedBack[i][k]) > 0.0) {
                foldedAt[k] = all + ++folded;
                writeNormal(atTheEnd, foldedBack[i][k]);
            }
        for (const auto& t : panel.triangles) {
            const Vec3 face = cross(standing[i][t[1]] - standing[i][t[0]], standing[i][t[2]] - standing[i][t[0]]);
            std::array<std::size_t, 3> normal{};
            for (std::size_t corner = 0; corner < 3; ++corner)
                normal[corner] = dot(face, normals[i][t[corner]]) < 0.0 ? foldedAt[t[corner]] : first + t[corner];
            std::format_to(out, "f {0}/{0}/{3} {1}/{1}/{4} {2}/{2}/{5}\n", first + t[0], first + t[1], first + t[2], normal[0], normal[1],
                           normal[2]);
        }
        first += panel.points.size();
    }
    obj.text += foldedBackText;
    return obj;
}

} // namespace twintailor::sim
