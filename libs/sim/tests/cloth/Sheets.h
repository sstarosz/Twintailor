#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <vector>

#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::cloth::tests {

enum class Lies : std::uint8_t {
    Flat,
    Upright,  // stands on an edge of it, along x, from `height` up
    Folded,   // its second half lies back over its first, 1 mm above it
    Arched,   // over a lying barrel of 60 cm, its top along z at x = 20 cm; `height` is that of its top
};
constexpr double barrel = 60.0_cm;
constexpr double topOfBarrel = 20.0_cm;

enum class Meshed : std::uint8_t {
    Evenly,          // as the program meshes a panel
    InRows,          // squares of the particle distance in rows along x and z, each cut from its low corner to its high one
    InRowsCutAcross  // the same squares, cut the other way
};

struct Sheet {
    double height = 0.0_cm;
    double thickness = 0.1_cm;
    Vec3 velocity{};
    Mobility mobility = Mobility::Dynamic;
    double weight = 200.0;   // g/m²
    double stiffness = 5.0;  // µN·m, both ways
    double side = 20.0_cm;
    Vec2 moved{};  // cm, along x and z
    double particleDistance = 2.0_cm;
    double turned = 0.0;  // degrees, about its middle, as it lies
    Lies lies = Lies::Flat;
    double slope = 0.0;  // degrees: all of it and its speed turned about the z axis, after the rest
    Meshed meshed = Meshed::Evenly;
    double friction = Fabric{}.friction;
};

enum class Laid : std::uint8_t {
    Aside,    // each a little beside the last, so that no particle lies exactly over a particle or a side
    Exactly,  // each particle over the same particle of the sheet below
};

// Square sheets of 20 cm that lie flat, one for each of `sheets`, each a cloth of its own.
struct Sheets {
    ClothRestShape restShape;
    Environment environment;
    ClothMotion start{.panels = {}, .seconds = 1.0_s};
    std::vector<std::vector<double>> areas;  // cm², of each particle of each sheet: a third of each triangle it is a corner of
    SimulationWorld world;

    explicit Sheets(const std::vector<Sheet>& sheets,
                    Laid laid = Laid::Aside) {
        Document document;
        for (const Sheet& sheet : sheets) {
            const PanelId panel = document.add(Panel{.name = "sheet",
                                                     .particleDistance = sheet.particleDistance,
                                                     .fabric = document.add(Fabric{.thickness = sheet.thickness,
                                                                                           .weight = sheet.weight,
                                                                                           .stiffnessWarp = sheet.stiffness,
                                                                                           .stiffnessWeft = sheet.stiffness,
                                                                                           .friction = sheet.friction})});
            document.add(panel, Rect{.width = Expr(sheet.side), .height = Expr(sheet.side)});
        }
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        for (std::size_t i = 0; i < sheets.size(); ++i) {
            PanelMesh& panel = mesh.panels[i];
            if (sheets[i].meshed != Meshed::Evenly) {
                const auto rows = static_cast<uint32_t>(std::lround(sheets[i].side / sheets[i].particleDistance)) + 1;
                panel.points.clear();
                panel.triangles.clear();
                for (uint32_t row = 0; row < rows; ++row) {
                    for (uint32_t column = 0; column < rows; ++column) {
                        panel.points.push_back({column * sheets[i].particleDistance, row * sheets[i].particleDistance});
                        if (row + 1 < rows && column + 1 < rows) {
                            const uint32_t a = row * rows + column, b = a + 1, d = a + rows, e = d + 1;
                            if (sheets[i].meshed == Meshed::InRows) {
                                panel.triangles.push_back({a, b, e});
                                panel.triangles.push_back({a, e, d});
                            } else {
                                panel.triangles.push_back({a, b, d});
                                panel.triangles.push_back({b, e, d});
                            }
                        }
                    }
                }
            }
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            const Vec2 low = {std::ranges::min(panel.points, {}, &Vec2::x).x, std::ranges::min(panel.points, {}, &Vec2::y).y};
            const double aside = laid == Laid::Aside ? 1.0_cm : 0.0_cm;
            const Sheet& sheet = sheets[i];
            const double turned = sheet.turned * std::numbers::pi / 180.0, slope = sheet.slope * std::numbers::pi / 180.0;
            const auto sloped = [&](Vec3 flat) {
                return Vec3{flat.x * std::cos(slope) - flat.y * std::sin(slope), flat.x * std::sin(slope) + flat.y * std::cos(slope), flat.z};
            };
            for (const Vec2 point : panel.points) {
                const Vec2 fromMiddle = point - low - Vec2{sheet.side / 2.0, sheet.side / 2.0};
                const double own = sheet.side / 2.0 + fromMiddle.x * std::cos(turned) - fromMiddle.y * std::sin(turned);
                const double x = own + sheet.moved.x + aside * 0.31 * static_cast<double>(i % 3);
                const double z = sheet.side / 2.0 + fromMiddle.x * std::sin(turned) + fromMiddle.y * std::cos(turned) + sheet.moved.y +
                                 aside * 0.17 * static_cast<double>(i % 2);
                Vec3 at{x, sheet.height, z};
                if (sheet.lies == Lies::Upright) {
                    at = {x, sheet.height + z - sheet.moved.y, sheet.moved.y};
                } else if (sheet.lies == Lies::Folded && own > sheet.side / 2.0) {
                    at = {x - 2.0 * (own - sheet.side / 2.0), sheet.height + 0.1_cm, z};
                } else if (sheet.lies == Lies::Arched) {
                    const double radius = barrel + sheet.height - 50.0_cm, round = (x - topOfBarrel) / radius;
                    at = {topOfBarrel + radius * std::sin(round), 50.0_cm - barrel + radius * std::cos(round), z};
                }
                motion.positions.push_back(sloped(at));
            }
            motion.velocities.assign(motion.positions.size(), sloped(sheet.velocity));
            std::vector<double>& ofSheet = areas.emplace_back(panel.points.size(), 0.0);
            for (const auto& [a, b, c] : panel.triangles) {
                const Vec2 ab = panel.points[b] - panel.points[a], ac = panel.points[c] - panel.points[a];
                const double third = std::abs(ab.x * ac.y - ab.y * ac.x) / 6.0;
                ofSheet[a] += third, ofSheet[b] += third, ofSheet[c] += third;
            }
            restShape.panels.push_back({.id = panel.panel,
                                        .mesh = std::make_shared<const PanelMesh>(std::move(panel)),
                                        .arrangement = {},
                                        .wearOrder = 0,
                                        .mobility = sheets[i].mobility});
        }
    }

    void begin() {
        Scene scene{std::make_shared<const ClothRestShape>(restShape), environment};
        const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, start);
        world.restore(std::move(scene), from);
    }
    Diagnostics step(int times,
                     const SolverSettings& settings = {}) {
        Diagnostics last;
        for (int i = 0; i < times; ++i) {
            last = world.step(settings);
        }
        return last;
    }
    std::vector<Vec3> at(std::size_t sheet) const { return world.snapshot()->motion.panels[sheet].positions; }
    double heightOf(std::size_t sheet) const {
        double sum = 0.0;
        const std::vector<Vec3> positions = at(sheet);
        for (const Vec3 each : positions) {
            sum += each.y;
        }
        return sum / static_cast<double>(positions.size());
    }
    // cm, the farthest that a particle of a sheet is sideways from where another state has it.
    double farthestSideways(std::size_t sheet,
                            const std::vector<Vec3>& from) const {
        double farthest = 0.0;
        const std::vector<Vec3> now = at(sheet);
        for (std::size_t k = 0; k < now.size(); ++k) {
            farthest = std::max(farthest, std::hypot(now[k].x - from[k].x, now[k].z - from[k].z));
        }
        return farthest;
    }
    // cm/s, the most that a particle of a sheet has another velocity than this, not counting the way `across`.
    double farthestFromVelocity(std::size_t sheet,
                                Vec3 velocity,
                                Vec3 across = {0, 1, 0}) const {
        const std::shared_ptr<const ClothSnapshot> now = world.snapshot();
        double farthest = 0.0;
        for (const Vec3 each : now->motion.panels[sheet].velocities) {
            const Vec3 off = each - velocity;
            farthest = std::max(farthest, length(off - across * dot(off, across)));
        }
        return farthest;
    }
    // cm/s, the mean over the area of one sheet.
    Vec3 velocityOf(std::size_t sheet) const {
        const std::shared_ptr<const ClothSnapshot> now = world.snapshot();
        Vec3 sum;
        double area = 0.0;
        for (std::size_t k = 0; k < areas[sheet].size(); ++k) {
            sum = sum + now->motion.panels[sheet].velocities[k] * areas[sheet][k];
            area += areas[sheet][k];
        }
        return sum * (1.0 / area);
    }
    // Of all sheets together, for sheets of one fabric: cm² of cloth times cm/s.
    Vec3 momentum() const {
        Vec3 sum;
        const Shared<ClothSnapshot> now = world.snapshot();
        for (std::size_t sheet = 0; sheet < areas.size(); ++sheet) {
            for (std::size_t k = 0; k < areas[sheet].size(); ++k) {
                sum = sum + now->motion.panels[sheet].velocities[k] * areas[sheet][k];
            }
        }
        return sum;
    }
};

}  // namespace twintailor::cloth::tests
