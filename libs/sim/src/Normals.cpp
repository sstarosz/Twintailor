#include "twintailor/sim/Normals.h"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <span>
#include <utility>

#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

std::vector<std::vector<Vec3>> clothNormals(const ClothMesh& mesh,
                                            const Placement& positions) {
    std::vector<const PanelMesh*> panels;
    for (const PanelMesh& panel : mesh.panels) {
        panels.push_back(&panel);
    }
    return clothNormals(panels, mesh.stitches, {positions.begin(), positions.end()});
}

std::vector<std::vector<Vec3>> clothNormals(std::span<const PanelMesh* const> panels,
                                            std::span<const Stitch> stitches,
                                            const std::vector<std::span<const Vec3>>& positions) {
    // For every panel's particles, the faces around each added up.
    std::vector<std::vector<Vec3>> sums(panels.size());
    std::vector<std::uint32_t> first(panels.size() + 1, 0);  // where each panel's particles start among all
    // Beside the faces added up: how much face there is round each particle, and which way leads away from it all.
    std::vector<std::vector<double>> aroundOf(panels.size());
    std::vector<std::vector<Vec3>> awayOf(panels.size());
    for (std::size_t i = 0; i < panels.size(); ++i) {
        const PanelMesh& panel = *panels[i];
        const bool placed = i < positions.size() && positions[i].size() == panel.points.size();
        first[i + 1] = first[i] + (placed ? static_cast<std::uint32_t>(panel.points.size()) : 0);
        if (!placed) {
            continue;
        }
        sums[i].resize(panel.points.size());
        std::vector<double>& around = aroundOf[i];
        std::vector<Vec3>& away = awayOf[i];
        around.assign(panel.points.size(), 0.0);
        away.assign(panel.points.size(), Vec3{});
        for (const auto& t : panel.triangles) {
            const Vec3 face =
                cross(positions[i][t[1]] - positions[i][t[0]], positions[i][t[2]] - positions[i][t[0]]);  // its length is twice the area
            const Vec3 middle = (positions[i][t[0]] + positions[i][t[1]] + positions[i][t[2]]) * (1.0 / 3.0);
            for (const std::uint32_t corner : t) {
                sums[i][corner] = sums[i][corner] + face;
                around[corner] += length(face);
                away[corner] = away[corner] + (positions[i][corner] - middle) * length(face);
            }
        }
        // At a fold the faces on its two sides face apart, and added up they leave little, right back nothing:
        // the cloth there faces out of the fold, away from both its sides, by as much as the faces cancel. A
        // fold turned towards the front has the cloth's front inside it, so there the front faces into the fold.
        // On a crease, out of the fold is square to the crease's line there, however the triangles round it lie.
        std::vector<char> towardsFront(panel.points.size(), 0);
        std::vector<char> creased(panel.points.size(), 0);
        std::vector<Vec3> along(panel.points.size());
        for (const Hinge& hinge : panel.hinges) {
            if (hinge.a >= creased.size() || hinge.b >= creased.size() || hinge.crease >= panel.creases.size()) {
                continue;
            }
            if (panel.roundOf(panel.creases[hinge.crease]) > 0.0) {
                continue;  // a round fold is lit as the cloth lies
            }
            for (const std::uint32_t end : {hinge.a, hinge.b}) {
                creased[end] = 1;
                towardsFront[end] = panel.creases[hinge.crease].angleAt(panel.points[end]) > 0.0 ? 1 : 0;
                along[end] = along[end] + (positions[i][hinge.b] - positions[i][hinge.a]);
            }
        }
        for (std::size_t k = 0; k < sums[i].size(); ++k) {
            if (const double line = length(along[k]); creased[k] && line > 0.0) {
                away[k] = away[k] - along[k] * (dot(away[k], along[k]) / (line * line));
            }
            const double out = length(away[k]);
            if (around[k] <= 0.0 || out <= 0.0) {
                continue;
            }
            const double cancelled = 1.0 - std::min(length(sums[i][k]) / around[k], 1.0);
            const bool inside = creased[k] ? towardsFront[k] != 0 : dot(sums[i][k], away[k]) < 0.0;
            sums[i][k] = sums[i][k] + away[k] * ((inside ? -1.0 : 1.0) * cancelled * around[k] / out);
        }
    }

    // The particles closed stitches bring together, gathered into groups: each
    // points towards its group's first, and says whether it is turned round
    // against the one it points to.
    std::vector<std::uint32_t> towards(first.back());
    std::iota(towards.begin(), towards.end(), 0U);  // NOLINT(modernize-use-ranges): GCC 13 has no std::ranges::iota
    std::vector<char> turned(first.back(), 0);
    const auto firstOfGroup = [&](std::uint32_t particle) {
        bool flipped = false;
        while (towards[particle] != particle) {
            flipped = flipped != (turned[particle] != 0);
            particle = towards[particle];
        }
        return std::pair{particle, flipped};
    };
    struct Member {
        std::uint32_t panel, point;
    };
    std::vector<Member> members;
    for (const Stitch& stitch : stitches) {
        const std::size_t a = stitch.panelA;
        const std::size_t b = stitch.panelB;
        if (a >= sums.size() || b >= sums.size() || stitch.pointA >= sums[a].size() || stitch.pointB >= sums[b].size()) {
            continue;
        }
        if (stitch.seam == SeamId{} || stitch.under != 0.0) {
            continue;  // it holds a pleat down, or a layer inside one: one layer on another, not two edges that meet
        }
        if (length(positions[a][stitch.pointA] - positions[b][stitch.pointB]) > joinedWithin) {
            continue;
        }
        const auto [groupA, flippedA] = firstOfGroup(first[a] + stitch.pointA);
        const auto [groupB, flippedB] = firstOfGroup(first[b] + stitch.pointB);
        if (groupA != groupB) {
            towards[groupB] = groupA;
            turned[groupB] = static_cast<char>((flippedA != flippedB) != stitch.reversed);
        }
        members.push_back({stitch.panelA, stitch.pointA});
        members.push_back({stitch.panelB, stitch.pointB});
    }
    // Each particle once, however many stitches hold it.
    const auto order = [](const Member& m) { return std::pair{m.panel, m.point}; };
    std::ranges::sort(members, {}, order);
    const auto repeated = std::ranges::unique(members, {}, order);
    members.erase(repeated.begin(), repeated.end());

    std::vector<Vec3> shared(first.back());
    std::vector<Vec3> away(first.back());
    std::vector<double> around(first.back(), 0.0);
    for (const Member& m : members) {
        const auto [group, flipped] = firstOfGroup(first[m.panel] + m.point);
        shared[group] = shared[group] + sums[m.panel][m.point] * (flipped ? -1.0 : 1.0);
        around[group] += aroundOf[m.panel][m.point];
        away[group] = away[group] + awayOf[m.panel][m.point];
    }
    // Cloth folded along a seam faces out of the fold there, as cloth folded inside a panel does: its two sides
    // share that normal, and the seam is no sharp line.
    for (std::size_t group = 0; group < shared.size(); ++group) {
        const double out = length(away[group]);
        if (around[group] <= 0.0 || out <= 0.0) {
            continue;
        }
        const double cancelled = 1.0 - std::min(length(shared[group]) / around[group], 1.0);
        const bool inside = dot(shared[group], away[group]) < 0.0;
        shared[group] = shared[group] + away[group] * ((inside ? -1.0 : 1.0) * cancelled * around[group] / out);
    }
    for (const Member& m : members) {
        const auto [group, flipped] = firstOfGroup(first[m.panel] + m.point);
        sums[m.panel][m.point] = shared[group] * (flipped ? -1.0 : 1.0);
    }

    for (std::vector<Vec3>& panel : sums) {
        for (Vec3& sum : panel) {
            sum = length(sum) > 0.0 ? normalized(sum) : Vec3{0.0, 1.0, 0.0};
        }
    }
    return sums;
}

}  // namespace twintailor::sim
