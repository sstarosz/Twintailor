// A program that asks the cloth solver questions of physics with a known right answer: the angle a seam's fold turns
// to, how far apart layers lie and whether they pass through each other, on what slope cloth slides, how it falls and
// closes while it is sewn, what shape a piece takes that has several seams, and whether a stretched band holds on a body. Each set-up is as small as the question
// allows and runs with coarse and fine particles: the answer must not change with them. No garment is in it.
//
//   twintailor_cloth_physics --name main --out out/physics/main
//   twintailor_cloth_physics --name mine --out out/physics/mine --beside out/physics/main
//   twintailor_cloth_physics --out out/physics/try --only fold
//   twintailor_cloth_physics --out out/physics/try --at-once 4
//   twintailor_cloth_physics --out out/physics/try --twice
//   twintailor_cloth_physics --out out/physics/try --chance --sizes 1.90,1.92,1.94,1.96,1.98,2.00,2.02,2.04
//
// The folder gets index.html, where each set-up plays in 3D with the right answer drawn in it, results.csv, a line a
// question, and run.json, which a later run shows beside its own. It rates and never fails: a no is for a person to weigh.

#include <cstdint>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "Helpers.h"
#include "Limb.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;

namespace {

constexpr double gravity = 981.0;          // cm/s²
constexpr cloth::Air air{};                // the still air cloth moves in
constexpr const char* usualSizes = "2,1";  // cm between particles
// How fast a closing seam gathers speed, and how fast it closes at least: no physics but the solver's settings.
constexpr double seamGathers = cloth::SolverSettings{}.seamGathers;
constexpr double drawnIn = cloth::SolverSettings{}.seamClosesAt;
constexpr int framesShown = 30;       // of cloth that moves slowly; more are kept while it moves fast
constexpr double movesAFrame = 1.0;   // cm: the way of any particle after which the next frame is kept
constexpr double hardlyMoves = 0.05;  // cm: cloth that has moved less than this shows nothing new
constexpr double kept = 100.0;        // places are kept for the page in tenths of a mm: layers lie half a mm apart

// One question: the right answer, what the solver gave, and how far off still earns half of the points.
// The time of what never came about: it is worth no points, and the page says "never".
constexpr double never = std::numeric_limits<double>::infinity();

// In mm. A seam that is shut is one cloth: it has no opening, whatever pulls at it.
constexpr double openStitch = 0.1;

struct Asked {
    std::string what;
    double right = 0.0, got = 0.0, halfAt = 1.0;
    std::string unit;
    bool atMost = false;             // less than the right answer is as good
    bool onTheWay = false;           // of the time before the cloth is sewn and at rest: shown, but not in the set-up's points
    double within = 0.0;             // so far off is as good as right
    std::string shownOnlyBecause{};  // not empty: shown, but not in the set-up's points, and this is why
    double off() const { return std::max(0.0, (atMost ? got - right : std::abs(got - right)) - within); }
    double points() const { return std::isfinite(got) ? 100.0 * std::pow(0.5, off() / halfAt) : 0.0; }
};

// What of the solver a set-up tests: one of these alone, or how they work together.
enum class Property : uint8_t { Weight, Stretch, Stiffness, Damping, Friction, Fold, Seam, OnItself, OnCloth, OnBody, Hand, Rest };
using Properties = std::vector<Property>;

const char* nameOf(Property property) {
    switch (property) {
    case Property::Weight: return "weight and air";
    case Property::Stretch: return "stretch";
    case Property::Stiffness: return "stiffness";
    case Property::Damping: return "damping";
    case Property::Friction: return "friction";
    case Property::Fold: return "fold";
    case Property::Seam: return "seam";
    case Property::OnItself: return "cloth on itself";
    case Property::OnCloth: return "cloth on cloth";
    case Property::OnBody: return "cloth on a body";
    case Property::Hand: return "pulled by a hand";
    case Property::Rest: return "rest";
    }
    return "";
}

// The cloth at one time, as the page draws it.
struct Moment {
    double time = 0.0;
    std::vector<Vec3> points;           // of all panels
    double raised = 0.0;                // how far the body has risen
    int hand = -1;                      // the point a hand holds; -1 if none does
    std::vector<std::size_t> crossing;  // the triangles that go through another, by pairs
};

struct Case {
    std::string test;     // the kind of scene, which the page takes its camera from
    std::string group;    // the group it is in on the page
    std::string title;    // of the test on the page, which the set-ups that ask one question share
    std::string label{};  // what tells it from the others of its test
    std::string name;
    bool endsByChance = false;   // a hair more between particles and the cloth goes another way: one size of it says little
    bool nextMilestone = false;  // asks for what the program does not do yet: in a score of its own, and in no other
    double particles = 0.0;
    Properties properties{};
    std::string added{};  // when it came into the rating, as 2026-12-22 23:00, one time for all that came together; none for the first ones
    std::string says{};   // one plain line under its title: what happens, and what should
    std::vector<Asked> asked{};
    double milliseconds = 0.0;  // a step, on average
    double lengthIterations = 0.0;
    // What the solve of the lengths took, over all steps: iterations in one solve, and how many of a hundred solves
    // stopped at the limit.
    double iterationsASolve = 0.0, solvesAtLimit = 0.0;
    // A step on average: how often the lengths were solved, and the time of each part of it (cloth::StepPart). The
    // farthest a solve that stopped at the limit left a particle off, in mm: ever, and in the last step.
    double solvesAStep = 0.0;
    std::array<double, cloth::stepParts> partMilliseconds{};
    double farthestOffAtLimit = 0.0, farthestOffAtLimitAtEnd = 0.0;
    double lastSolveAtLimit = 0.0;  // s: the cloth's time when a solve last stopped at the limit; 0 when none did
    // Cloth on cloth: the contacts that press after the last step, the solves a step needed more for their pressure on
    // average, and the small steps that ended with it unsettled, over all steps.
    double contactsPressing = 0.0, solvesForPressure = 0.0, partsWithPressureUnsettled = 0.0;
    // The search for cloth near cloth, in a step on average: its time, the pairs it measured, those that see each other
    // and those nearer than their fabrics need; and the most any pair ever was nearer than that, in mm.
    double searchMilliseconds = 0.0, pairsMeasured = 0.0, pairsNear = 0.0, pairsTooNear = 0.0, deepestInThickness = 0.0;
    double trianglesMet = 0.0, trianglesInOpenCloth = 0.0;
    std::array<double, cloth::NearCloth::stages> searchStages{};  // ms in a step on average, by NearCloth::Stage
    std::size_t particleCount = 0;
    std::vector<std::array<uint32_t, 3>> triangles{};
    std::vector<std::size_t> panels{};                                   // where each panel's points begin
    std::vector<double> thick{};                                         // each panel's cloth, in cm
    std::vector<std::pair<Fabric, std::vector<std::size_t>>> fabrics{};  // each with the panels cut from it
    std::vector<std::array<std::size_t, 2>> stitches{};                  // the two points each joins, of all panels
    std::vector<Moment> film{};
    std::vector<std::size_t> pinned{};   // the points that are held where they are
    std::vector<std::size_t> creased{};  // the points along a crease
    bool ground = false;                 // it has a floor, at height 0
    BodySurface body{};
    std::vector<std::vector<Vec3>> right{};  // lines drawn where the cloth should be
    bool lost = false;                       // a place of it is no number: then no answer of it is worth anything
};

// The parts of the solver a set-up needs that are not built yet. Such a set-up cannot be right, and what it gets says
// nothing of the parts that are built: the page shows it in a score of its own, and in no other.
// TODO(refactor/solver): each part goes from here when it comes into the solver's step.
std::vector<std::string> waitsFor(const Case& made) {
    const auto asks = [&](Property property) { return std::ranges::contains(made.properties, property); };
    std::vector<std::string> parts;
    if (asks(Property::OnItself) || asks(Property::OnCloth)) {
        parts.emplace_back("cloth against cloth");
    }
    return parts;
}

// A flat piece laid in space: where its middle is, and which way its width and its height run.
struct Laid {
    Vec3 middle, across, up;
};

struct Setup {
    Document document;
    std::vector<Laid> laid;                       // by panel
    std::vector<std::function<Vec3(Vec2)>> bent;  // instead, if it is not flat
    std::vector<uint32_t> pinned;                 // panels held still
    BodySurface body;
    bool ground = false;
    bool inEmptySpace = false;  // nothing has weight and there is no air

    PanelId sheet(double width,
                  double height,
                  FabricId fabric,
                  double particles,
                  Laid where,
                  OpRef<Rect>* rect = nullptr) {
        const PanelId panel =
            document.add(Panel{.name = "sheet " + std::to_string(laid.size() + 1), .particleDistance = particles, .fabric = fabric});
        const OpRef<Rect> made = document.add(panel, Rect{.width = width, .height = height});
        if (rect) {
            *rect = made;
        }
        laid.push_back(where);
        bent.emplace_back();
        return panel;
    }
};

// The solver's settings for this run: its own, unless the command line says another (--small-steps).
cloth::SolverSettings solverSettings;

// A set-up as it runs: it is stepped and looked at, and what is seen is kept for the page.
class Bench {
public:
    Bench(const Setup& setup,
          Case& into,
          int steps,
          int frames = framesShown)
        : m_into(into), m_every(std::max(1, steps / frames)) {
        m_mesh = sim::meshOf(setup.document, evaluate(setup.document));
        if (m_mesh.panels.size() != setup.laid.size()) {
            throw std::runtime_error(into.name + ": a panel has no m_cloth.");
        }
        cloth::ClothMotion start;
        for (std::size_t p = 0; p < m_mesh.panels.size(); ++p) {
            Vec2 low{1e9, 1e9};
            Vec2 high{-1e9, -1e9};
            for (const Vec2 at : m_mesh.panels[p].points) {
                low = {std::min(low.x, at.x), std::min(low.y, at.y)}, high = {std::max(high.x, at.x), std::max(high.y, at.y)};
            }
            const Vec2 middle = (low + high) * 0.5;
            cloth::PanelMotion& in = start.panels.emplace_back(m_mesh.panels[p].panel);
            m_flat.emplace_back();
            for (const Vec2 at : m_mesh.panels[p].points) {
                m_flat.back().push_back(at - middle),
                    in.positions.push_back(setup.bent[p] ? setup.bent[p](at - middle)
                                                         : setup.laid[p].middle + setup.laid[p].across * (at.x - middle.x) +
                                                               setup.laid[p].up * (at.y - middle.y));
            }
            in.velocities.assign(in.positions.size(), Vec3{});
        }
        for (const PanelMesh& panel : m_mesh.panels) {
            if (panel.triangles.empty()) {
                throw std::runtime_error(into.name + ": a panel has no triangles.");
            }
            const auto first = static_cast<uint32_t>(into.panels.empty() ? 0 : m_count);
            into.panels.push_back(first);
            into.thick.push_back(panel.thickness);
            m_firstTriangle.push_back(into.triangles.size());
            for (const auto& t : panel.triangles) {
                into.triangles.push_back({t[0] + first, t[1] + first, t[2] + first});
            }
            m_count += panel.points.size();
            m_meshes.push_back(std::make_shared<const PanelMesh>(panel));
        }
        for (std::size_t p = 0; p < m_mesh.panels.size(); ++p) {
            const Fabric& fabric = setup.document.get(setup.document.fabricOf(m_mesh.panels[p].panel));
            auto known = std::ranges::find(into.fabrics, fabric, &std::pair<Fabric, std::vector<std::size_t>>::first);
            if (known == into.fabrics.end()) {
                known = into.fabrics.insert(known, {fabric, {}});
            }
            known->second.push_back(p);
            m_wearOrders.push_back(setup.document.get(m_mesh.panels[p].panel).wearOrder);
        }
        for (const Stitch& s : m_mesh.stitches) {
            into.stitches.push_back({into.panels[s.panelA] + s.pointA, into.panels[s.panelB] + s.pointB});
        }
        m_environment.ground.enabled = setup.ground;
        // The floor and the body are as rough as the cloth, so friction is what the question says of its fabric.
        m_environment.ground.friction = into.fabrics.empty() ? cloth::usualFriction : into.fabrics.front().first.friction;
        if (setup.inEmptySpace) {
            m_environment.gravity = {};
            m_environment.air.density = 0.0;
        }
        into.ground = setup.ground;
        if (!setup.body.points.empty()) {
            setBody(sim::bodyFrom(setup.body));
        }
        into.body = setup.body;
        for (std::size_t p = 0; p < m_mesh.panels.size(); ++p) {
            for (const CreaseLine& crease : m_mesh.panels[p].creases) {
                const Vec2 along = crease.end - crease.start;
                for (std::size_t i = 0; i < m_mesh.panels[p].points.size(); ++i) {
                    const Vec2 from = m_mesh.panels[p].points[i] - crease.start;
                    const double share = dot(from, along) / dot(along, along);
                    if (share > -1e-6 && share < 1.0 + 1e-6 && length(from - along * share) < 1e-3) {
                        into.creased.push_back(into.panels[p] + i);
                    }
                }
            }
        }
        m_pinnedPanels = setup.pinned;
        for (const uint32_t p : m_pinnedPanels) {
            for (std::size_t i = 0; i < m_mesh.panels[p].points.size(); ++i) {
                into.pinned.push_back(into.panels[p] + i);
            }
        }
        place(std::move(start), {});
        m_into.film.push_back(now());
    }
    void step(int times = 1) {
        for (int i = 0; i < times; ++i) {
            m_last = m_world.step(solverSettings);
            m_spent += m_last.whole();
            m_iterations += m_last.lengthIterations;
            m_solves += m_last.lengthSolves;
            m_solvesAtLimit += m_last.lengthSolvesAtLimit;
            m_into.farthestOffAtLimit = std::max(m_into.farthestOffAtLimit, m_last.farthestOffAtLimit * 10.0);
            m_into.farthestOffAtLimitAtEnd = m_last.farthestOffAtLimit * 10.0;
            if (m_last.lengthSolvesAtLimit > 0) {
                m_into.lastSolveAtLimit = m_last.seconds;
            }
            m_into.contactsPressing = static_cast<double>(m_last.contactsPressing);
            m_forPressure += m_last.solvesForPressure;
            m_into.partsWithPressureUnsettled += m_last.partsWithPressureUnsettled;
            for (std::size_t part = 0; part < m_parts.size(); ++part) {
                m_parts[part] += m_last.milliseconds[part];
            }
            m_searched += m_last.milliseconds[static_cast<std::size_t>(cloth::StepPart::NearCloth)];
            m_pairsMeasured += m_last.pairsMeasured, m_pairsNear += m_last.pairsNear, m_pairsTooNear += m_last.pairsTooNear;
            m_trianglesMet += m_last.trianglesMet;
            m_trianglesInOpenCloth += m_last.trianglesInOpenCloth;
            for (std::size_t stage = 0; stage < m_stages.size(); ++stage) {
                m_stages[stage] += m_last.searchMilliseconds[stage];
            }
            m_into.deepestInThickness = std::max(m_into.deepestInThickness, m_last.deepestInThickness * 10.0);
            ++m_taken;
            m_now = m_world.snapshot();
            keep();
        }
        m_into.milliseconds = m_spent / m_taken;
        m_into.lengthIterations = static_cast<double>(m_iterations) / m_taken;
        m_into.iterationsASolve = static_cast<double>(m_iterations) / static_cast<double>(std::max(1LL, m_solves));
        m_into.solvesAtLimit = 100.0 * static_cast<double>(m_solvesAtLimit) / static_cast<double>(std::max(1LL, m_solves));
        m_into.particleCount = m_last.particles;
        m_into.solvesAStep = static_cast<double>(m_solves) / m_taken;
        m_into.solvesForPressure = static_cast<double>(m_forPressure) / m_taken;
        for (std::size_t part = 0; part < m_parts.size(); ++part) {
            m_into.partMilliseconds[part] = m_parts[part] / m_taken;
        }
        m_into.searchMilliseconds = m_searched / m_taken;
        m_into.pairsMeasured = static_cast<double>(m_pairsMeasured) / m_taken;
        m_into.pairsNear = static_cast<double>(m_pairsNear) / m_taken;
        m_into.pairsTooNear = static_cast<double>(m_pairsTooNear) / m_taken;
        m_into.trianglesMet = static_cast<double>(m_trianglesMet) / m_taken;
        m_into.trianglesInOpenCloth = static_cast<double>(m_trianglesInOpenCloth) / m_taken;
        for (std::size_t stage = 0; stage < m_stages.size(); ++stage) {
            m_into.searchStages[stage] = m_stages[stage] / m_taken;
        }
    }
    // An outfit is put on one garment at a time: `later` wait where they are laid while the others drape for so many
    // steps, and are then sewn over them.
    void drapeBefore(const std::vector<uint32_t>& later,
                     int steps) {
        place(m_now->motion, later);
        step(steps);
        place(m_now->motion, {});
    }
    const std::vector<Vec3>& at(uint32_t panel) const { return m_now->motion.panels[panel].positions; }
    Vec3 middleOf(uint32_t panel) const {
        Vec3 sum{};
        for (const Vec3& each : at(panel)) {
            sum = sum + each;
        }
        return sum * (1.0 / static_cast<double>(at(panel).size()));
    }
    // Where its weight is: each particle counts by the m_cloth around it, as those of an edge have less than the others.
    Vec3 centreOf(uint32_t panel) const {
        Vec3 sum{};
        double all = 0.0;
        for (const auto& t : m_mesh.panels[panel].triangles) {
            const Vec2 a = m_flat[panel][t[1]] - m_flat[panel][t[0]];
            const Vec2 b = m_flat[panel][t[2]] - m_flat[panel][t[0]];
            const double area = std::abs(a.x * b.y - a.y * b.x);
            sum = sum + (at(panel)[t[0]] + at(panel)[t[1]] + at(panel)[t[2]]) * (area / 3.0), all += area;
        }
        return sum * (1.0 / all);
    }
    // The particle nearest to a place now.
    uint32_t nearest(uint32_t panel,
                     Vec3 place) const {
        return static_cast<uint32_t>(std::ranges::min_element(at(panel), {}, [&](const Vec3& each) { return length(each - place); }) -
                                     at(panel).begin());
    }
    Placement positions() const {
        Placement all;
        for (const cloth::PanelMotion& panel : m_now->motion.panels) {
            all.push_back(panel.positions);
        }
        return all;
    }
    std::size_t crossings() const { return sim::testing::crossings(m_mesh, positions()); }
    std::size_t skinThrough() const { return sim::testing::skinThrough(m_mesh, positions(), m_into.body); }
    std::size_t mostCrossings() const { return m_most; }  // at any step so far
    double widestStitch() const {
        double widest = 0.0;
        for (const Stitch& s : m_mesh.stitches) {
            widest =
                std::max(widest, length(at(static_cast<uint32_t>(s.panelA))[s.pointA] - at(static_cast<uint32_t>(s.panelB))[s.pointB]));
        }
        return widest;
    }

    const ClothMesh& mesh() const { return m_mesh; }
    const std::vector<std::vector<Vec2>>& flat() const { return m_flat; }  // each panel's particles, from the middle of its pattern
    const sim::Body& body() const { return m_body; }
    void setBody(sim::Body body) {
        m_body = std::move(body);
        m_environment.colliders = {
            cloth::Collider{.geometry = m_body.field, .friction = m_environment.ground.friction, .clearance = m_body.leastClothDistance}};
        if (m_now) {
            m_world.apply({m_now->restShape, m_environment});
        }
    }
    void pin(uint32_t panel,
             uint32_t point) {
        m_pins.push_back({m_mesh.panels[panel].panel, point});
        m_into.pinned.push_back(m_into.panels[panel] + point);
        m_world.pin(m_pins.back());
    }
    // A hand takes the particle to a place; it has hold of it until it lets go.
    void lead(uint32_t panel,
              uint32_t point,
              Vec3 to) {
        if (!m_world.grabbed()) {
            m_world.beginGrab({.panel = m_mesh.panels[panel].panel, .materialPoint = m_mesh.panels[panel].points[point], .target = to});
        }
        m_world.moveGrab(to);
    }
    void letGo() { m_world.endGrab(); }
    // A panel that was held whole is let go.
    void release(uint32_t panel) {
        std::erase(m_pinnedPanels, panel);
        place(m_now->motion, {});
    }
    double seconds() const { return m_now->motion.seconds; }
    double fastest() const { return m_last.largestMove / solverSettings.deltaTime; }  // cm per second, over the last step
    bool sound() const { return m_last.finite; }
    // Stitches that are not shut yet: those a step still works on, and those between cloth that nothing moves.
    std::size_t stitchesClosing() const { return m_last.stitchesClosing; }
    std::size_t stitchesWaiting() const { return m_last.stitchesWaiting; }
    std::size_t particles() const { return m_last.particles; }
    void hold(int point) { m_held = point; }  // of all points: a hand holds it; -1: none
    // The drape as a file keeps it, given to the world anew.
    void saveAndLoad() { place(m_now->motion, {}); }
    // Every particle goes at this speed from now on.
    void sendOff(Vec3 speed) {
        cloth::ClothMotion motion = m_now->motion;
        for (cloth::PanelMotion& panel : motion.panels) {
            std::ranges::fill(panel.velocities, speed);
        }
        place(std::move(motion), {});
    }
    double raised() const { return m_raised; }
    // The body goes up in the next step, until it is so far above where it was put.
    void raise(double by) {
        m_raised = by;
        for (cloth::Collider& collider : m_environment.colliders) {
            collider.pose.origin = {0, by, 0};
        }
        m_world.apply({m_now->restShape, m_environment});
    }
    double distanceToBody(Vec3 point) const { return sim::distanceTo(m_body, point - Vec3{0, m_raised, 0}); }

private:
    // The cloth as given, with these panels waiting where they are.
    void place(cloth::ClothMotion state,
               const std::vector<uint32_t>& waiting) {
        cloth::ClothRestShape model{.panels = {}, .stitches = m_mesh.stitches};
        for (uint32_t p = 0; p < m_meshes.size(); ++p) {
            model.panels.push_back({.id = m_mesh.panels[p].panel,
                                    .mesh = m_meshes[p],
                                    .arrangement = {},
                                    .wearOrder = m_wearOrders[p],
                                    .mobility = std::ranges::contains(waiting, p) ? cloth::Mobility::Excluded : cloth::Mobility::Dynamic});
        }
        auto shared = std::make_shared<const cloth::ClothRestShape>(std::move(model));
        m_now = std::make_shared<const cloth::ClothSnapshot>(shared, std::move(state));
        m_world.restore({shared, m_environment}, m_now);
        for (const cloth::Pin& pin : m_pins) {
            m_world.pin(pin);
        }
        for (const uint32_t p : m_pinnedPanels) {
            for (uint32_t i = 0; i < m_mesh.panels[p].points.size(); ++i) {
                m_world.pin({m_mesh.panels[p].panel, i});
            }
        }
    }
    // Cloth that waits is not in the world yet: nothing touches it, and cloth that is where it waits goes through nothing.
    bool isExcluded(std::size_t panel) const { return m_now->restShape->panels[panel].mobility == cloth::Mobility::Excluded; }
    Moment now() const {
        Moment made{.time = seconds(), .points = {}, .raised = m_raised, .hand = m_held, .crossing = {}};
        for (const cloth::PanelMotion& panel : m_now->motion.panels) {
            made.points.insert(made.points.end(), panel.positions.begin(), panel.positions.end());
        }
        for (const auto& [one, other] : sim::testing::crossingPairs(m_mesh, positions())) {
            if (isExcluded(one.panel) || isExcluded(other.panel)) {
                continue;
            }
            for (const auto& of : {one, other}) {
                made.crossing.push_back(m_firstTriangle[of.panel] + of.triangle);
            }
        }
        return made;
    }
    // A step is kept for the page when the m_cloth has moved since the last one kept, or when more m_cloth goes through
    // m_cloth than ever before. The newest step is always there, until the next takes its place.
    void keep() {
        if (!sound()) {  // the film ends with the last step that had places for all of it
            m_into.lost = true;
            return;
        }
        Moment made = now();
        if (m_newestOnly) {
            m_into.film.pop_back();
        }
        const Moment& from = m_into.film.back();
        double moved = 0.0;
        for (std::size_t i = 0; i < made.points.size(); ++i) {
            moved = std::max(moved, length(made.points[i] - from.points[i]));
        }
        const std::size_t crossing = made.crossing.size() / 2;
        m_newestOnly = moved <= movesAFrame && (moved <= hardlyMoves || m_taken % m_every != 0) && crossing <= m_most;
        m_most = std::max(m_most, crossing);
        m_into.film.push_back(std::move(made));
    }
    Case& m_into;
    int m_every = 1, m_taken = 0;
    double m_spent = 0.0;
    long long m_iterations = 0, m_solves = 0, m_solvesAtLimit = 0;
    double m_searched = 0.0;
    std::size_t m_pairsMeasured = 0, m_pairsNear = 0, m_pairsTooNear = 0, m_trianglesMet = 0, m_trianglesInOpenCloth = 0;
    std::array<double, cloth::NearCloth::stages> m_stages{};
    std::array<double, cloth::stepParts> m_parts{};
    long long m_forPressure = 0;
    std::size_t m_count = 0, m_most = 0;
    bool m_newestOnly = false;                 // the last frame is there only as the newest
    std::vector<std::size_t> m_firstTriangle;  // of each panel, in the case's triangles
    ClothMesh m_mesh;
    std::vector<cloth::Shared<PanelMesh>> m_meshes;
    std::vector<int> m_wearOrders;
    std::vector<std::vector<Vec2>> m_flat;
    sim::Body m_body;
    cloth::Environment m_environment;
    std::vector<cloth::Pin> m_pins;
    std::vector<uint32_t> m_pinnedPanels;
    cloth::SimulationWorld m_world;
    cloth::Shared<cloth::ClothSnapshot> m_now;
    cloth::Diagnostics m_last;
    int m_held = -1;
    double m_raised = 0.0;
};

std::string words(const char* how,
                  double value) {
    std::array<char, 128> text{};
    std::snprintf(text.data(), text.size(), how, value);
    return text.data();
}

// Cloth through cloth, where it ends and while it is sewn.
void askCrossings(Case& made,
                  const Bench& bench) {
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"most crossings on the way", 0, static_cast<double>(bench.mostCrossings()), 5, "", false, true});
}

// cm/s² that still air takes from a flat piece of cloth of `weight` g/m² that faces `normal` and moves at `speed`: half
// the air's density, the drag coefficient, the area and the square of the speed, over its mass. Much through its face,
// little along it.
Vec3 airSlows(Vec3 speed,
              Vec3 normal,
              double weight = Fabric{}.weight) {
    const double throughFace = dot(speed, normal);
    const Vec3 along = speed - normal * throughFace;
    return (normal * (air.dragOnFace * std::abs(throughFace) * throughFace) + along * (air.dragAlongCloth * length(along))) *
           (0.5 * air.density / (weight * 1e-4));
}

// The speed at which the air takes as much as `acceleration` gives.
double balancedSpeed(double acceleration,
                     double drag,
                     double weight) {
    return std::sqrt(2.0 * weight * 1e-4 * acceleration / (air.density * drag));
}

// How far cloth goes from rest in `t` seconds with this acceleration, straight, in still air: along itself, or with its
// face first (`drag` is air.dragOnFace then).
double wayOf(double acceleration,
             double t,
             double drag = air.dragAlongCloth,
             double weight = Fabric{}.weight) {
    if (acceleration <= 0.0) {
        return 0.0;
    }
    const double most = balancedSpeed(acceleration, drag, weight);
    return most * most / acceleration * std::log(std::cosh(acceleration * t / most));
}

// And how fast it is then.
double speedOf(double acceleration,
               double t,
               double drag = air.dragAlongCloth,
               double weight = Fabric{}.weight) {
    const double most = balancedSpeed(acceleration, drag, weight);
    return most * std::tanh(acceleration * t / most);
}

// A flat sheet that keeps facing `normal`, `seconds` after it had this speed with only its weight and the air on it:
// how far it went and how fast it is. The equation of its middle, taken in parts of a hundred-thousandth of a second.
struct Flight {
    Vec3 gone, speed;
};
Flight flightOf(double seconds,
                Vec3 speed,
                Vec3 normal,
                double weight = Fabric{}.weight) {
    constexpr double part = 1e-5;
    Flight flight{.gone = {}, .speed = speed};
    const auto gains = [&](Vec3 at) { return Vec3{0, -gravity, 0} - airSlows(at, normal, weight); };
    for (int i = 0; i < static_cast<int>(std::lround(seconds / part)); ++i) {
        const Vec3 half = flight.speed + gains(flight.speed) * (part / 2.0);
        flight.gone = flight.gone + half * part;
        flight.speed = flight.speed + gains(half) * part;
    }
    return flight;
}

std::vector<Vec3> outline(const Laid& laid,
                          double width,
                          double height) {
    const Vec3 a = laid.across * (width / 2.0);
    const Vec3 b = laid.up * (height / 2.0);
    return {laid.middle - a - b, laid.middle + a - b, laid.middle + a + b, laid.middle - a + b, laid.middle - a - b};
}

// A piece of a strip: how long it is, and its stiffness and its weight, each in any unit that all the pieces share so
// that stiffness / weight is in cm³.
struct StripPiece {
    double length, stiffness, weight;
};

// A strip that bends under its own weight, however far: held at one end, where it runs `from` degrees up from level, to
// the right. Where two pieces are joined the moment is the same in both, so the softer one is bent more sharply there.
// How hard its held end is turned is tried out until its free end is not bent at all. A strip that can stand upright does.
std::vector<Vec3> bentLine(const std::vector<StripPiece>& pieces,
                           double from) {
    constexpr int parts = 2000;  // of each piece
    double weight = 0.0;
    double softest = 1e30;
    double length = 0.0;
    for (const StripPiece& piece : pieces) {
        weight += piece.weight * piece.length, length += piece.length, softest = std::min(softest, piece.stiffness);
    }
    std::vector<Vec3> line;
    const auto draw = [&](double moment) {
        line.assign(1, {});
        double angle = -from * pi / 180.0;  // downwards from level
        double carried = weight;            // of what is further out
        double found = 0.0;                 // on the way already: over 0 if it is turned too hard, under 0 if too little
        for (const StripPiece& piece : pieces) {
            const double step = piece.length / parts;
            for (int i = 0; i < parts; ++i) {
                const double middle = angle + moment / piece.stiffness * step / 2.0;
                const double less = (carried - piece.weight * step / 2.0) * std::cos(middle) * step;
                line.push_back(line.back() + Vec3{std::cos(middle), -std::sin(middle), 0} * step);
                angle += (moment - less / 2.0) / piece.stiffness * step, moment -= less, carried -= piece.weight * step;
                // It never hangs further than straight down, and is bent one way all along: past either, more or less of
                // a turn at its held end brings it round again and again.
                if (found == 0.0 && (angle > pi / 2.0 || moment < 0.0)) {
                    found = angle > pi / 2.0 ? 1.0 : -1.0;
                }
            }
        }
        return found == 0.0 ? moment : found;
    };
    double few = 1e-6 * softest;
    double many = length * weight;
    for (int i = 0; i < 60; ++i) {
        const double middle = (few + many) / 2.0;
        (draw(middle) < 0.0 ? few : many) = middle;
    }
    return line;
}

// The same for a strip of one piece: `bend` is its stiffness beside its weight, in cm³.
std::vector<Vec3> bentLine(double bend,
                           double length,
                           double from) {
    return bentLine({{.length = length, .stiffness = bend, .weight = 1.0}}, from);
}

// The same for a strip much longer than it bends round in, held `from` degrees up from level. Drawn from its free end,
// which hangs almost straight down: how little it is off that is tried out until its foot is as it is held.
std::vector<Vec3> hungOver(double bend,
                           double length,
                           double from) {
    constexpr int parts = 2000;
    const double step = length / parts;
    std::vector<Vec3> line;
    const auto draw = [&](double off) {
        line.assign(1, {});
        double angle = pi / 2.0 - off;
        double bent = 0.0;  // downwards from level
        for (int i = 0; i < parts; ++i) {
            const double middle = angle - bent * step / 2.0;
            const double pull = (i + 0.5) * step * std::cos(middle) / bend * step;
            line.push_back(line.back() - Vec3{std::cos(middle), -std::sin(middle), 0} * step);
            angle -= (bent + pull / 2.0) * step, bent += pull;
        }
        return angle;
    };
    // Bent much more it rolls up, and its foot comes by that angle again and again: the first time counts.
    double most = std::log(1e-30);
    while (draw(std::exp(most)) > -from * pi / 180.0) {
        most += 0.1;
    }
    double least = most - 0.1;
    for (int i = 0; i < 100; ++i) {
        const double middle = (least + most) / 2.0;
        (draw(std::exp(middle)) > -from * pi / 180.0 ? least : most) = middle;
    }
    draw(std::exp(most));
    std::ranges::reverse(line);
    const Vec3 foot = line.front();
    for (Vec3& at : line) {
        at = at - foot;
    }
    return line;
}

// Stiffness beside weight, in cm³: the length a strip bends far at is a few times its cube root.
double bendOf(double stiffness,
              double weight) {
    return stiffness * 1e-6 / (weight * 1e-3 * 9.81) * 1e6;
}

// How far a strip lies from the line it should lie on: each particle from the place of the line that is as far along it.
// `strip` has for each how far along it is and where it is from the line's beginning. `within` is how far off cloth
// may be: at a fold it cannot turn more sharply than its own thickness.
void askOnLine(Case& made,
               const std::string& what,
               const std::vector<Vec3>& line,
               double length,
               const std::vector<std::pair<double, Vec3>>& strip,
               double within = 0.0) {
    double most = 0.0;
    for (const auto& [along, at] : strip) {
        const Vec3 should =
            line[static_cast<std::size_t>(std::lround(std::clamp(along / length, 0.0, 1.0) * static_cast<double>(line.size() - 1)))];
        most = std::max(most, std::hypot(at.x - should.x, at.y - should.y));
    }
    made.asked.push_back({.what = what, .right = 0, .got = most, .halfAt = 0.1 * length, .unit = "cm", .within = within});
}

std::function<Vec3(Vec2)> flatAt(const Laid& laid) {
    return [laid](Vec2 at) { return laid.middle + laid.across * at.x + laid.up * at.y; };
}

// Whether cloth of this panel is beyond `place`, looked at along `out`.
bool coveredBy(const Bench& bench,
               uint32_t panel,
               Vec3 place,
               Vec3 out) {
    return std::ranges::any_of(bench.mesh().panels[panel].triangles, [&](const auto& t) {
        const Vec3 one = bench.at(panel)[t[0]];
        const Vec3 u = bench.at(panel)[t[1]] - one;
        const Vec3 v = bench.at(panel)[t[2]] - one;
        const Vec3 across = cross(out, v);
        const Vec3 from = place - one;
        const double whole = dot(u, across);
        if (std::abs(whole) < 1e-9) {
            return false;
        }
        const Vec3 along = cross(from, u);
        const double towardsU = dot(from, across) / whole;
        const double towardsV = dot(out, along) / whole;
        return towardsU >= 0.0 && towardsV >= 0.0 && towardsU + towardsV <= 1.0 && dot(v, along) / whole > 0.0;
    });
}

// Cloth that ends whole on the wrong side of other cloth crosses nothing. So of the panels that should be the outer ones,
// asked is the part that is under the inner ones. `outwards` says which way is out at a place.
void askCovered(Case& made,
                const Bench& bench,
                const std::string& what,
                std::initializer_list<uint32_t> outer,
                std::initializer_list<uint32_t> inner,
                const std::function<Vec3(Vec3)>& outwards) {
    std::size_t covered = 0;
    std::size_t all = 0;
    for (const uint32_t p : outer) {
        for (const Vec3& place : bench.at(p)) {
            covered += std::ranges::any_of(inner, [&](uint32_t q) { return coveredBy(bench, q, place, outwards(place)); }) ? 1U : 0U;
            ++all;
        }
    }
    made.asked.push_back({what, 0, 100.0 * static_cast<double>(covered) / static_cast<double>(all), 5, "%"});
}

// Away from the middle line of a limb that runs along x at a height of 100.
Vec3 awayFromArm(Vec3 place) { return normalized(Vec3{0, place.y - 100.0, place.z}); }

// By how many degrees cloth turns from one way to the next, looked at from below: seen so, a fold to the front is positive.
double turnBetween(Vec3 one,
                   Vec3 next) {
    return std::atan2(next.z * one.x - next.x * one.z, one.x * next.x + one.z * next.z) * 180.0 / pi;
}

// The way from the first to the last particle along the lower edge of a panel, of those between two places of its width.
Vec3 alongHem(const Bench& bench,
              uint32_t panel,
              double from,
              double to) {
    double low = 1e9;
    for (const Vec2 at : bench.flat()[panel]) {
        low = std::min(low, at.y);
    }
    std::vector<std::pair<double, Vec3>> hem;
    for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
        if (const Vec2 at = bench.flat()[panel][i]; at.y < low + 0.01 && at.x > from - 0.01 && at.x < to + 0.01) {
            hem.emplace_back(at.x, bench.at(panel)[i]);
        }
    }
    const auto [first, last] = std::ranges::minmax(hem, {}, &std::pair<double, Vec3>::first);
    return last.second - first.second;
}

// How far the cloth that is farthest from it lies from the shape it should have. Of each panel `shape` says it.
double farthestFrom(const Bench& bench,
                    const std::vector<std::function<Vec3(Vec2)>>& shape) {
    double farthest = 0.0;
    for (uint32_t p = 0; p < shape.size(); ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            farthest = std::max(farthest, length(bench.at(p)[i] - shape[p](bench.flat()[p][i])));
        }
    }
    return farthest;
}

// Two strips sewn edge to edge with a fold, or one sheet with a crease across its middle: the two fold by one rule.
// The lower half is held still. The upper is as stiff as card, so that all of it shows the angle the fold holds, or
// of cotton, which has that angle at the fold alone and hangs down in the line of a strip that is held there.
Case fold(double angle,
          bool stiff,
          bool crease,
          double particles) {
    Case made{.test = "fold",
              .group = "folds",
              .title = crease ? "Crease folds to its angle" : "Seam folds to its angle",
              .label = words(stiff ? "card %.0f°" : "cotton %.0f°", angle),
              .name = stiff ? words(crease ? "a crease of %.0f degrees" : "a seam that folds %.0f degrees", angle) + ", stiff as card"
                            : words(crease ? "a flap of cotton on a crease of %.0f degrees"
                                           : "a flap of cotton on a seam that folds %.0f degrees",
                                    angle),
              .particles = particles,
              .properties = crease ? Properties{Property::Fold} : Properties{Property::Fold, Property::Seam}};
    if (!stiff) {
        made.properties.push_back(Property::Stiffness);
        made.added = "2026-12-23 11:30";
        made.says =
            "The lower half is held still. The upper is turned by the fold and then bends down by its own weight, as soft cotton does right from the fold on. It should lie on the dashed line.";
    } else {
        made.says = std::string("The lower half is held still. ") + (crease ? "The crease" : "The seam") +
                    " turns the upper one, which is too stiff to bend much. It should stand at the angle that was asked for, as dashed.";
    }
    constexpr double width = 16.0;
    constexpr double tall = 5.0;
    Setup setup;
    const FabricId fabric = setup.document.add(stiff ? Fabric{.name = "card", .stiffnessWarp = 1000.0, .stiffnessWeft = 1000.0} : Fabric{});
    if (crease) {
        OpRef<Rect> rect;
        const PanelId sheet = setup.sheet(width, 2.0 * tall, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 1, 0}}, &rect);
        setup.document.add(
            sheet, Crease{.line = lineOnEdges(setup.document, sheet, {rect.left(), 0.5}, {rect.right(), 0.5}).line.line(), .angle = angle});
    } else {
        OpRef<Rect> held;
        OpRef<Rect> free;
        const PanelId lower = setup.sheet(width, tall, fabric, particles, {{0, 100.0 - tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, &held);
        const PanelId upper = setup.sheet(width, tall, fabric, particles, {{0, 100.1 + tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, &free);
        Seam seam = Seam::between({lower, held.top()}, {upper, free.bottom()});
        seam.fold = angle;
        setup.document.add(seam);
    }
    Bench bench(setup, made, 240);
    // The lower half is held still. What is asked is the upper half: all of it, or its triangles with a side on the fold.
    const uint32_t turning = crease ? 0 : 1;
    const std::vector<Vec3> began = bench.at(turning);
    for (uint32_t p = 0; p < bench.mesh().panels.size(); ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.at(p)[i].y < 100.01) {
                bench.pin(p, i);
            }
        }
    }
    bench.step(240);
    const double turn = angle * pi / 180.0;
    const Vec3 up{0, std::cos(turn), std::sin(turn)};
    if (stiff) {
        Vec3 facing{};
        for (const auto& t : bench.mesh().panels[turning].triangles) {
            if (began[t[0]].y + began[t[1]].y + began[t[2]].y > 300.03) {  // not of the half held still
                facing =
                    facing + cross(bench.at(turning)[t[1]] - bench.at(turning)[t[0]], bench.at(turning)[t[2]] - bench.at(turning)[t[0]]);
            }
        }
        facing = normalized(facing);
        double turned = -std::atan2(facing.y, facing.z) * 180.0 / pi;
        if (turned < angle - 180.0) {
            turned += 360.0;
        }
        made.asked.push_back({"angle of the half that turns", angle, turned, 10.0, "degrees"});
        made.right.push_back(outline({Vec3{0, 100, 0} + up * (tall / 2.0), {1, 0, 0}, up}, width, tall));
    } else {
        const std::vector<Vec3> line = bentLine(bendOf(Fabric{}.stiffnessWarp, Fabric{}.weight), tall, 90.0 - angle);
        std::vector<std::pair<double, Vec3>> strip;
        for (uint32_t i = 0; i < began.size(); ++i) {
            if (const double along = bench.flat()[turning][i].y + (crease ? 0.0 : tall / 2.0); along >= 0.0) {
                strip.emplace_back(along, Vec3{bench.at(turning)[i].z, bench.at(turning)[i].y - 100.0, 0});
            }
        }
        askOnLine(made, "furthest it is from the dashed line", line, tall, strip, Fabric{}.thickness);
        std::vector<Vec3>& drawn = made.right.emplace_back();
        for (std::size_t i = 0; i < line.size(); i += 100) {
            drawn.push_back({width / 2.0, 100.0 + line[i].y, line[i].x});
        }
    }
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.asked.push_back({"most crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    return made;
}

// A sheet with two knife pleats pressed by creases, each fold two particle distances wide, hangs from its upper edge.
// Its layers lie on each other, or nearly: it should come to rest with no cloth through cloth, and be folded at its lower
// edge as it is pressed, which its weight does not pull open (worked out by the least energy of such a sheet: to 1 degree).
Case pleated(double angle,
             double particles) {
    Case made{
        .test = "fold",
        .group = "folds",
        .title = "Knife pleats stay folded",
        .label = words("%.0f°", angle),
        .name = words("two knife pleats with creases of %.0f degrees, hung", angle),
        .particles = particles,
        .properties = {Property::Fold, Property::OnItself, Property::Rest},
        .added = "2026-12-23 11:30",
        .says =
            "The sheet is held flat at its top and has four creases from top to bottom, which make two knife pleats. At its lower edge nothing holds the pleats open: each crease should be turned as far as it is pressed."};
    const double scale = particles / 1.5;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(24.0 * scale, 20, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 1, 0}}, &rect);
    for (const auto& [at, turn] : {std::pair{6.0, -1.0}, {9.0, 1.0}, {15.0, 1.0}, {18.0, -1.0}}) {
        const OpRef<LineBetween> line = setup.document.add(sheet, LineBetween{.from = rect.bottomLeft(),
                                                                              .fromOffset = {Expr(at * scale), 0_cm},
                                                                              .to = rect.topLeft(),
                                                                              .toOffset = {Expr(at * scale), 0_cm}});
        setup.document.add(sheet, Crease{.line = line.line(), .angle = turn * angle});
    }
    Bench bench(setup, made, 360, 2 * framesShown);
    double top = -1e9;
    for (const Vec3& p : bench.at(0)) {
        top = std::max(top, p.y);
    }
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].y > top - 0.01) {
            bench.pin(0, i);
        }
    }
    double fastest = 0.0;
    for (int i = 0; i < 360; ++i) {
        bench.step();
        if (i >= 240) {
            fastest = std::max(fastest, bench.fastest());
        }
    }
    const std::array<double, 6> folds{0.0, 6.0, 9.0, 15.0, 18.0, 24.0};
    const std::array<double, 4> turns{-angle, angle, angle, -angle};
    double least = angle;
    for (std::size_t i = 0; i < turns.size(); ++i) {
        const auto face = [&](std::size_t k) { return alongHem(bench, 0, (folds[k] - 12.0) * scale, (folds[k + 1] - 12.0) * scale); };
        double turned = turnBetween(face(i), face(i + 1)) * (turns[i] < 0.0 ? -1.0 : 1.0);
        if (turned < angle - 180.0) {
            turned += 360.0;
        }
        if (std::abs(turned - angle) > std::abs(least - angle)) {
            least = turned;
        }
    }
    made.asked.push_back({"turn at the lower edge of the crease that is farthest from right", angle, least, 20, "degrees"});
    made.asked.push_back({"speed of the fastest particle from 4 to 6 s", 0, fastest, 5, "cm/s"});
    askCrossings(made, bench);
    return made;
}

constexpr const char* touchingAdded = "2026-12-31 15:40";

// A sheet dropped on one held still: how far apart they come to rest. Half of each fabric's thickness is between their
// middles, whichever of the two lies below.
Case lying(double below,
           double above,
           double particles) {
    const bool alike = below == above;
    const double apart = (below + above) / 2.0;
    Case made{.test = "layers",
              .group = "layers",
              .title = "Sheets lie on each other",
              .label = alike ? "2 sheets" : words("%.1f mm on ", above * 10.0) + words("%.1f mm", below * 10.0),
              .name = alike ? words("lying, %.0f mm thick", above * 10.0)
                            : words("lying, %.1f mm thick on ", above * 10.0) + words("%.1f mm thick", below * 10.0),
              .particles = particles,
              .properties = {Property::OnCloth},
              .added = alike ? "" : touchingAdded};
    made.says = alike ? "A sheet falls on one that is held flat. It should come to lie on it, as far above it as the fabric is thick."
                      : "A sheet falls on one of another fabric that is held flat. Their middles should come to lie half of the one's "
                        "thickness and half of the other's apart, the same whichever of the two is below.";
    Setup setup;
    setup.sheet(26, 26, setup.document.add(Fabric{.name = "below", .thickness = below}), particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.sheet(20, 20, setup.document.add(Fabric{.name = "above", .thickness = above}), particles,
                {{0.3, 101.5, 0.2}, {1, 0, 0}, {0, 0, -1}});
    setup.pinned = {0};
    Bench bench(setup, made, 180);
    bench.step(180);
    made.asked.push_back({"distance between the layers", apart * 10.0, (bench.middleOf(1).y - 100.0) * 10.0, 0.5, "mm"});
    made.asked.push_back({"most crossings, ever", 0, static_cast<double>(bench.mostCrossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline({{0.3, 100 + apart, 0.2}, {1, 0, 0}, {0, 0, -1}}, 20, 20));
    return made;
}

// Two sheets that touch fly on together where nothing has weight and there is no air. Nothing acts on them, so nothing
// may change: what keeps cloth from going through cloth takes no speed from cloth that does not come nearer.
Case flyingTogether(double speed,
                    double particles) {
    constexpr double thickness = 0.1;
    constexpr int steps = 60;
    Case made{.test = "layers",
              .group = "layers",
              .title = "Two sheets fly on together",
              .label = words("%.0f cm/s", speed),
              .name = words("two sheets that touch fly on together at %.0f cm/s", speed),
              .particles = particles,
              .properties = {Property::OnCloth},
              .added = touchingAdded,
              .says = "Two sheets lie on each other, one thickness apart, where nothing has weight and there is no air. Both are sent "
                      "off at the same speed, the lower one towards the upper. They should keep their speed and their distance."};
    Setup setup;
    setup.inEmptySpace = true;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    for (const double height : {100.0, 100.0 + thickness}) {
        setup.sheet(20, 20, fabric, particles, {{0, height, 0}, {1, 0, 0}, {0, 0, -1}});
    }
    Bench bench(setup, made, steps);
    bench.sendOff({0, speed, 0});
    const std::array<double, 2> from{bench.middleOf(0).y, bench.middleOf(1).y};
    bench.step(steps);
    const double seconds = steps * solverSettings.deltaTime;
    double lost = 0.0;
    for (const uint32_t sheet : {0U, 1U}) {
        lost = std::max(lost, std::abs(speed - (bench.middleOf(sheet).y - from[sheet]) / seconds));
    }
    made.asked.push_back({"speed that a sheet lost or won in 1 s", 0, lost, speed * 0.01, "cm/s"});
    made.asked.push_back({"distance between the layers at the end", thickness * 10.0,
                          (bench.middleOf(1).y - bench.middleOf(0).y) * 10.0, 0.5, "mm"});
    made.asked.push_back({"most crossings, ever", 0, static_cast<double>(bench.mostCrossings()), 5, ""});
    return made;
}

// What the search for cloth near cloth costs, on cloth that is held as it is laid: no physics is asked, and it is run
// only when it is named (--only search).
enum class Laying : std::uint8_t { OneSheet, TwoFarApart, TwoTouching, PileOfFive, Folded };
Case searchCost(Laying laying,
                double particles) {
    constexpr double thickness = 0.1, side = 40.0;
    const char* const name = laying == Laying::OneSheet      ? "a flat sheet alone"
                             : laying == Laying::TwoFarApart ? "two sheets far apart"
                             : laying == Laying::TwoTouching ? "two sheets that touch"
                             : laying == Laying::PileOfFive  ? "five sheets in a pile"
                                                             : "a sheet folded over itself";
    Case made{.test = "search",
              .group = "search",
              .title = "Cost of the search for near cloth",
              .label = name,
              .name = std::string("search: ") + name,
              .particles = particles,
              .added = touchingAdded,
              .says = "Cloth of 40 cm by 40 cm is held as it is laid. Nothing is asked of the physics: the search for cloth near "
                      "cloth is timed, and its pairs are counted."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    const int sheets = laying == Laying::OneSheet || laying == Laying::Folded ? 1 : laying == Laying::PileOfFive ? 5 : 2;
    for (int i = 0; i < sheets; ++i) {
        const double higher = laying == Laying::TwoFarApart ? 30.0 * i : thickness * i;
        setup.sheet(side, side, fabric, particles, {{0.3 * (i % 3), 100 + higher, 0.2 * (i % 2)}, {1, 0, 0}, {0, 0, -1}});
        setup.pinned.push_back(static_cast<uint32_t>(i));
    }
    if (laying == Laying::Folded) {
        // Folded in the middle round half a circle, so that the two halves lie a thickness apart.
        const double radius = thickness / 2.0, round = std::numbers::pi * radius;
        setup.bent[0] = [=](Vec2 at) {
            if (at.x < 0.0) {
                return Vec3{at.x, 100.0, -at.y};
            }
            if (at.x < round) {
                const double turned = at.x / radius;
                return Vec3{radius * std::sin(turned), 100.0 + radius * (1.0 - std::cos(turned)), -at.y};
            }
            return Vec3{-(at.x - round), 100.0 + thickness, -at.y};
        };
    }
    constexpr int steps = 120;
    Bench bench(setup, made, steps);
    bench.step(steps);
    const std::string why = "a measurement of the search, not physics";
    made.asked.push_back({"time of the search in a step", 0, made.searchMilliseconds, 1, "ms", false, false, 0.0, why});
    for (const auto& [stage, of] : {std::pair{cloth::NearCloth::Stage::Boxes, "boxes round the triangles"},
                                    {cloth::NearCloth::Stage::Tree, "the tree of boxes"},
                                    {cloth::NearCloth::Stage::Meeting, "finding the triangles whose boxes meet"},
                                    {cloth::NearCloth::Stage::Measuring, "measuring their pairs"}}) {
        made.asked.push_back({std::string("of that, ") + of, 0, made.searchStages[static_cast<std::size_t>(stage)], 1, "ms", false,
                              false, 0.0, why});
    }
    made.asked.push_back({"triangles that lie open and were not looked at", 0, made.trianglesInOpenCloth, 1, "", false, false, 0.0, why});
    made.asked.push_back({"pairs of triangles whose boxes meet", 0, made.trianglesMet, 1, "", false, false, 0.0, why});
    made.asked.push_back({"pairs it measured", 0, made.pairsMeasured, 1, "", false, false, 0.0, why});
    made.asked.push_back({"pairs that see each other", 0, made.pairsNear, 1, "", false, false, 0.0, why});
    made.asked.push_back({"pairs nearer than the fabrics need", 0, made.pairsTooNear, 1, "", false, false, 0.0, why});
    return made;
}

// A towel lies over a line of cloth that is held at both ends, beside a line with nothing on it. Cloth carries cloth: the
// line under the towel sags as its own weight and the towel's make it. A strip of length L, held at its ends without
// slack, that carries q for each cm of its length and takes EA to get longer by its whole length, sags in its middle by
// the third root of 3 q L^4 / (64 EA), while the sag is small beside its length.
Case towelOnALine(double particles) {
    constexpr double length = 30.0, lineWide = 6.0, towelLong = 40.0, aside = 44.0;
    const Fabric knit{.name = "Knit", .stretchWarp = 20.0, .stretchWeft = 20.0, .stretchBias = 20.0};
    const Fabric towel{.name = "Towel"};
    // In gf and cm: the fabric gets longer by `stretchWarp` % for 100 gf on each cm of its width.
    const double takes = 100.0 / (knit.stretchWarp / 100.0) * lineWide;
    const auto sagUnder = [&](double carried) { return std::cbrt(3.0 * carried * std::pow(length, 4.0) / (64.0 * takes)); };
    const double ofItsOwn = knit.weight * 1e-4 * lineWide;
    const double bare = sagUnder(ofItsOwn);
    const double loaded = sagUnder(ofItsOwn + towel.weight * 1e-4 * towelLong);
    Case made{.test = "layers",
              .group = "layers",
              .title = "Towel over a line of cloth",
              .label = "towel on a line",
              .name = "a towel laid over a line of cloth, beside a line with nothing on it",
              .particles = particles,
              .properties = {Property::OnCloth, Property::Stretch, Property::Weight, Property::Rest},
              .added = touchingAdded,
              .says = "Two strips of stretchy cloth are held at both ends. A towel falls on one and hangs over it. The towel should "
                      "stay on its line, and its weight should make that line sag by " +
                      words("%.2f", loaded) + " cm, where the line with nothing on it sags by " + words("%.2f", bare) +
                      " cm (the dashed lines)."};
    Setup setup;
    const FabricId ofLines = setup.document.add(knit);
    for (const double at : {0.0, aside}) {
        setup.sheet(length, lineWide, ofLines, particles, {{at, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    }
    setup.sheet(length, towelLong, setup.document.add(towel), particles, {{0, 101.5, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, 360, 2 * framesShown);
    for (const uint32_t line : {0U, 1U}) {
        for (uint32_t i = 0; i < bench.at(line).size(); ++i) {
            if (std::abs(bench.flat()[line][i].x) > length / 2.0 - 0.01) {
                bench.pin(line, i);
            }
        }
    }
    bench.step(360);
    // Of the particles of a panel across its middle: how high they are, on average.
    const auto middleHeight = [&](uint32_t panel, double reach) {
        double sum = 0.0;
        int on = 0;
        for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
            if (const Vec2 at = bench.flat()[panel][i]; std::abs(at.x) < particles * 0.6 && std::abs(at.y) < reach) {
                sum += bench.at(panel)[i].y, ++on;
            }
        }
        return sum / on;
    };
    const double underTowel = 100.0 - middleHeight(0, lineWide);
    const double alone = 100.0 - middleHeight(1, lineWide);
    made.asked.push_back({.what = "sag of the line with nothing on it",
                          .right = bare,
                          .got = alone,
                          .halfAt = 0.2,
                          .unit = "cm",
                          .within = std::max(0.05, bare * 0.05)});
    made.asked.push_back({.what = "how much more the line under the towel sags",
                          .right = loaded - bare,
                          .got = underTowel - alone,
                          .halfAt = 0.2,
                          .unit = "cm",
                          .within = std::max(0.05, (loaded - bare) * 0.05)});
    made.asked.push_back({"middle of the towel above its line", (knit.thickness + towel.thickness) / 2.0 * 10.0,
                          (middleHeight(2, particles * 0.6) - (100.0 - underTowel)) * 10.0, 0.5, "mm"});
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    for (const auto& [at, sag] : {std::pair{0.0, loaded}, {aside, bare}}) {
        std::vector<Vec3>& line = made.right.emplace_back();
        for (int i = 0; i <= 20; ++i) {
            const double along = (i / 10.0 - 1.0) * length / 2.0;
            line.push_back({at + along, 100.0 - sag * (1.0 - std::pow(along / (length / 2.0), 2.0)), 0});
        }
    }
    return made;
}

// Two pieces sewn along one edge, as every seam is sewn: one lies on the other. The upper one is let fall shut on the
// lower, which is held. At the seam they are one cloth and nothing is between them; away from it they lie one thickness
// apart. Cloth that is sewn to cloth is not cloth that touches it.
Case shutOnItsSeam(double particles) {
    constexpr double side = 12.0, opened = 25.0, thickness = 0.1, fromTheSeam = 4.0;
    Case made{.test = "layers",
              .group = "layers",
              .title = "Piece falls shut on the one it is sewn to",
              .label = "shut on its seam",
              .name = "a piece falls shut on the one it is sewn to along its seam",
              .particles = particles,
              .properties = {Property::OnCloth, Property::Seam, Property::Rest},
              .added = touchingAdded,
              .says = "Two pieces are sewn along their left edge. The lower one is held flat, the upper one falls shut on it. At the "
                      "seam they are one, and from " +
                      words("%.0f", fromTheSeam) + " cm beside it they should lie as far apart as the fabric is thick, and rest."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    OpRef<Rect> lower;
    OpRef<Rect> upper;
    const PanelId a = setup.sheet(side, side, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &lower);
    const PanelId b = setup.sheet(side, side, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &upper);
    const double turn = opened * std::numbers::pi / 180.0;
    setup.bent[1] = [=](Vec2 at) {
        const double out = at.x + side / 2.0;
        return Vec3{-side / 2.0 + out * std::cos(turn), 100.0 + out * std::sin(turn), -at.y};
    };
    setup.document.add(Seam{.a = {SeamStretch::whole({a, lower.left()})}, .b = {SeamStretch::whole({b, upper.left()})}});
    setup.pinned = {0};
    Bench bench(setup, made, 240);
    bench.step(240);
    double sum = 0.0, highest = -1e9;
    int on = 0;
    for (uint32_t i = 0; i < bench.at(1).size(); ++i) {
        const double above = bench.at(1)[i].y - 100.0;
        highest = std::max(highest, above);
        if (bench.flat()[1][i].x + side / 2.0 >= fromTheSeam) {
            sum += above, ++on;
        }
    }
    made.asked.push_back({words("distance between the pieces from %.0f cm beside the seam", fromTheSeam), thickness * 10.0,
                          sum / on * 10.0, 0.5, "mm"});
    made.asked.push_back({.what = "highest place of the upper piece above the lower, at most",
                          .right = thickness * 10.0,
                          .got = highest * 10.0,
                          .halfAt = 0.5,
                          .unit = "mm",
                          .atMost = true});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A hand leads the middle of an edge, then holds it for half a second and lets go for two. `whileHeld` looks at the cloth
// before the hand lets go.
void lead(
    Bench& bench,
    Case& made,
    uint32_t panel,
    uint32_t point,
    double speed,
    double way,
    const std::function<Vec3(double)>& path,
    const std::function<void()>& whileHeld = [] {}) {
    const int moving = std::max(1, static_cast<int>(std::lround(way / speed * 60.0)));
    bench.hold(static_cast<int>(made.panels[panel] + point));
    for (int i = 1; i <= moving + 30; ++i) {
        bench.lead(panel, point, path(std::min(1.0, static_cast<double>(i) / moving)));
        bench.step();
    }
    const double behind = length(bench.at(panel)[point] - path(1.0));
    const std::size_t most = bench.mostCrossings();
    whileHeld();
    bench.letGo();
    bench.hold(-1);
    bench.step(120);
    made.asked.push_back({"most crossings while led", 0, static_cast<double>(most), 5, ""});
    made.asked.push_back({"crossings 2 s after", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"cloth behind the hand", 0, behind, 3, "cm"});
}

int stepsOf(double way,
            double speed) {
    return static_cast<int>(std::lround(way / speed * 60.0)) + 150;
}

// A hand pushes one hanging curtain into another behind it.
Case pushing(double speed,
             double particles) {
    Case made{.test = "layers",
              .group = "layers",
              .title = "Curtain pushed into a curtain",
              .label = words("%.0f cm/s", speed),
              .name = words("a curtain pushed into another at %.0f cm/s", speed),
              .particles = particles,
              .properties = {Property::OnCloth, Property::Hand}};
    made.says =
        "Two curtains hang one behind the other. A hand takes the middle of the front one, pushes it 14 cm through where the other hangs, and lets go. The other should give way, and neither go through the other.";
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.sheet(30, 30, fabric, particles, {{0, 100, 2}, {1, 0, 0}, {0, 1, 0}});
    setup.sheet(30, 30, fabric, particles, {{0.4, 100.3, 0}, {1, 0, 0}, {0, 1, 0}});
    Bench bench(setup, made, stepsOf(14, speed), 2 * framesShown);
    for (uint32_t p = 0; p < 2; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.at(p)[i].y > 114.5) {
                bench.pin(p, i);
            }
        }
    }
    const uint32_t point = bench.nearest(0, {0, 95, 2});
    const Vec3 from = bench.at(0)[point];
    // The hand ends 12 cm behind where the other curtain hangs: that one lies behind the hand's, a thickness further.
    const uint32_t behindTheHand = bench.nearest(1, {from.x, from.y, 0});
    lead(
        bench, made, 0, point, speed, 14, [&](double way) { return from + Vec3{0, 0, -14} * way; },
        [&] {
            made.asked.push_back({"way the other curtain was pushed back where the hand is", 12.0 + Fabric{}.thickness,
                                  -bench.at(1)[behindTheHand].z, 2, "cm"});
        });
    return made;
}

// A sheet on the floor turned back over itself and drawn along, as a sleeve is pushed up.
Case turnedBack(double speed,
                double particles) {
    Case made{
        .test = "layers",
        .group = "layers",
        .title = "Sheet folded over itself by a hand",
        .label = words("%.0f cm/s", speed),
        .name = words("a sheet folded over itself by a hand at %.0f cm/s", speed),
        .particles = particles,
        .properties = {Property::OnItself, Property::Hand},
        .added = "2026-12-23 11:30",
        .says =
            "A hand takes the middle of the right edge of a sheet on the floor and draws it over the sheet to the left. The sheet should come along and lie folded in two, its fold at the dashed line."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.ground = true;
    setup.sheet(40, 20, fabric, particles, {{0, 0.4, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, stepsOf(45, speed), 2 * framesShown);
    const uint32_t point = bench.nearest(0, {20, 0.4, 0});
    const Vec3 from = bench.at(0)[point];
    lead(bench, made, 0, point, speed, 45, [&](double way) { return from + Vec3{-34.0 * way, 5.0 * std::sin(pi * way) + 0.8 * way, 0}; });
    // Led 34 cm, the cloth beside the hand is folded half as far from its old edge, less up to half a cm for the round
    // of the fold. Drawn at 3 m/s it takes the part that lies still along by some cm.
    double fold = -1e9;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (std::abs(bench.flat()[0][i].y) < 1.5) {
            fold = std::max(fold, bench.at(0)[i].x);
        }
    }
    made.asked.push_back({.what = "place of the fold, from the middle of where the sheet lay",
                          .right = 3,
                          .got = fold,
                          .halfAt = 2,
                          .unit = "cm",
                          .within = speed > 200.0 ? 3.0 : 0.5});
    made.right.push_back({{3, 0.4, 10}, {3, 0.4, -10}});
    return made;
}

// A sleeve drawn along an arm by a point of its front edge, over the bare arm or over a sleeve that is on it already
// and is held by its far edge, as at an armhole. It fits closely, as a jacket's sleeve over a shirt's: the two touch all
// the way round, not along the top alone. What is under it should make no difference to how it comes along.
Case drawnAlong(bool overCloth,
                double speed,
                double particles) {
    Case made{.test = "layers",
              .group = "layers",
              .title = "Sleeve drawn along an arm",
              .label = (overCloth ? "over a sleeve, " : "bare arm, ") + words("%.0f cm/s", speed),
              .name = std::string("a close sleeve drawn along ") + (overCloth ? "the outside of another on an arm" : "a bare arm") +
                      words(" at %.0f cm/s", speed),
              .particles = particles,
              .properties = overCloth ? Properties{Property::OnCloth, Property::OnBody, Property::Hand}
                                      : Properties{Property::OnBody, Property::Hand}};
    if (overCloth) {
        made.added = "2026-12-23 11:30";
        made.says =
            "A hand draws the short sleeve by a point of its front edge along an arm that wears a long one, held at its far end. All of it should come along, 18 cm, on the outside of the long one.";
    } else {
        made.says =
            "A hand draws a sleeve that fits closely by a point of its front edge along an arm. All of it should come along, 18 cm.";
    }
    constexpr double arm = 4.0;
    constexpr double way = 18.0;
    constexpr double wide = 14.0;
    constexpr double looser = 0.05;               // than cloth that touches all the way round
    constexpr double inner = arm + 0.3 + looser;  // cloth lies 3 mm off a body
    const double outer = overCloth ? inner + sim::apartWhenTouching(Fabric{}.thickness, Fabric{}.thickness) + looser : inner;
    Setup setup;
    setup.body = tests::limb({-30, 100, 0}, {30, 100, 0}, arm, arm, 48);
    const FabricId fabric = setup.document.add(Fabric{});
    // Bent round the arm, its seam underneath and open as far as it starts wider than it is: sewing draws it round what is
    // under it. The height of the pattern runs along the arm.
    const auto sleeve = [&](double radius, double start, double from, double length) {
        const double around = 2.0 * pi * radius;
        OpRef<Rect> rect;
        const PanelId panel = setup.sheet(around, length, fabric, particles, {}, &rect);
        setup.bent.back() = [=](Vec2 at) {
            const double angle = at.x / start;
            return Vec3{from + length / 2.0 + at.y, 100.0 + start * std::cos(angle), start * std::sin(angle)};
        };
        setup.document.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    if (overCloth) {
        sleeve(inner, inner, -22, 44);
    }
    sleeve(outer, outer + 0.5, -18, wide);
    constexpr int settling = 90;
    Bench bench(setup, made, settling + stepsOf(way, speed), 2 * framesShown);
    if (overCloth) {
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            if (bench.at(0)[i].x > 21.9) {
                bench.pin(0, i);
            }
        }
    }
    bench.step(settling);
    const uint32_t drawn = overCloth ? 1 : 0;
    const uint32_t point = bench.nearest(drawn, {-18 + wide, 100 + outer + 0.5, 0});
    const Vec3 from = bench.at(drawn)[point];
    const double middle = bench.middleOf(drawn).x;
    lead(bench, made, drawn, point, speed, way, [&](double part) { return from + Vec3{way * part, std::sin(pi * part), 0}; });
    made.asked.push_back({"way the whole sleeve came along", way, bench.middleOf(drawn).x - middle, 4, "cm"});
    if (overCloth) {
        askCovered(made, bench, "part of the sleeve that is under the other", {1}, {0}, awayFromArm);
    }
    return made;
}

// When the seams of a set-up are shut, and that they stay so, with the crossings on the way and at the end.
void askSewnOver(Case& made,
                 Bench& bench,
                 double gap,
                 int steps) {
    const double from = bench.seconds();
    double shutAt = never;
    for (int i = 0; i < steps; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) {
            shutAt = never;
        } else if (shutAt == never) {
            shutAt = bench.seconds() - from;
        }
    }
    made.asked.push_back({"seconds until all seams are shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askCrossings(made, bench);
}

// A sheet, arched a little, is drawn down by seams at two of its sides, to strips that are held, and meets a sheet that is
// held at its two ends 2 cm higher than the strips: as a jacket's panel is drawn onto a shirt. The upper one is wide
// enough to go round the lower, and hangs far under it if it goes through. A seam gathers speed as it closes, so the
// further off the sheet starts, the faster the two meet.
Case drawnDownOver(double speed,
                   double higher,
                   double particles) {
    Case made{.test = "over",
              .group = "layers",
              .title = "Sheet sewn down over a sheet",
              .name = words("a sheet drawn by its seams down over one held higher than they are, at %.0f cm/s", speed),
              .particles = particles,
              .properties = {Property::OnCloth, Property::Seam},
              .added = "2026-12-24 14:00",
              .says =
                  "The upper sheet is pulled down by seams at its left and right edge, at " + words("%.0f", speed) +
                  " cm/s, to strips that lie lower than the sheet under it. It should end lying over that sheet, and not go through it."};
    constexpr double wide = 30.0;
    constexpr double between = 28.0;
    constexpr double bend = 0.6387;  // a bow as long as the sheet is wide, its ends as far apart as the strips
    const double gap = speed * speed / (2.0 * seamGathers);
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    const Vec3 across{1, 0, 0};
    const Vec3 away{0, 0, -1};
    OpRef<Rect> left;
    OpRef<Rect> right;
    OpRef<Rect> drawn;
    const PanelId a = setup.sheet(4, 20, fabric, particles, {{-between / 2.0 - 2.0, 100, 0}, across, away}, &left);
    const PanelId b = setup.sheet(4, 20, fabric, particles, {{between / 2.0 + 2.0, 100, 0}, across, away}, &right);
    setup.sheet(20, 32, fabric, particles, {{0, 100 + higher, 0}, across, away});
    const PanelId c = setup.sheet(wide, 20, fabric, particles, {}, &drawn);
    setup.bent.back() = [=](Vec2 at) {
        const double radius = wide / (2.0 * bend);
        const double angle = at.x / radius;
        return Vec3{radius * std::sin(angle), 100.0 + gap + radius * (std::cos(angle) - std::cos(bend)), -at.y};
    };
    setup.pinned = {0, 1};
    setup.document.add(Seam::between({a, left.right()}, {c, drawn.left()}));
    setup.document.add(Seam::between({b, right.left()}, {c, drawn.right()}));
    constexpr int steps = 180;
    Bench bench(setup, made, steps);
    for (uint32_t i = 0; i < bench.at(2).size(); ++i) {
        if (std::abs(bench.at(2)[i].z) > 15.5) {
            bench.pin(2, i);
        }
    }
    askSewnOver(made, bench, gap, steps);
    askCovered(made, bench, "part of the sheet that is under the other", {3}, {2}, [](Vec3) { return Vec3{0, 1, 0}; });
    made.right.push_back(outline({{0, 100 + higher, 0}, across, away}, 20, 20));
    return made;
}

// A sleeve bent round an arm that runs along x, its seam underneath: it starts `start` from the arm's middle and is
// `radius` wide when it is shut. The height of its pattern runs along the arm.
PanelId sleeve(Setup& setup,
               FabricId fabric,
               double particles,
               double radius,
               double start,
               double from,
               double length,
               OpRef<Rect>* rect = nullptr) {
    OpRef<Rect> made;
    const PanelId panel = setup.sheet(2.0 * pi * radius, length, fabric, particles, {}, &made);
    setup.bent.back() = [=](Vec2 at) {
        const double angle = at.x / start;
        return Vec3{from + length / 2.0 + at.y, 100.0 + start * std::cos(angle), start * std::sin(angle)};
    };
    setup.document.add(Seam::between({panel, made.right()}, {panel, made.left()}));
    if (rect) {
        *rect = made;
    }
    return panel;
}

// What the solver costs, and how its solve of the lengths ends, on cloth that can be as it is asked: no physics is
// asked, and it is run only when it is named (--only baseline). Garments are no part of it.
enum class Baseline : std::uint8_t { Hung, OneSheet, TwoFarApart, TwoTouching, PileOfFive, PileOfTen, Folded, Tube, TwoTubes, FlyingTogether };
Case solveCost(Baseline of,
               double particles) {
    constexpr double thickness = 0.1, side = 40.0, arm = 5.0, clear = 0.3;
    const char* const name = of == Baseline::Hung          ? "a sheet hung by two corners"
                             : of == Baseline::OneSheet    ? "a sheet on the floor"
                             : of == Baseline::TwoFarApart ? "two sheets on the floor, far apart"
                             : of == Baseline::TwoTouching ? "two sheets on each other, on the floor"
                             : of == Baseline::PileOfFive  ? "five sheets in a pile on the floor"
                             : of == Baseline::PileOfTen   ? "ten sheets in a pile on the floor"
                             : of == Baseline::Folded      ? "a sheet folded over itself, on the floor"
                             : of == Baseline::Tube        ? "a tube round an arm, 1 cm to spare"
                             : of == Baseline::TwoTubes    ? "two tubes round an arm, one in the other"
                                                           : "two sheets that fly on together";
    Case made{.test = "baseline",
              .group = "baseline",
              .title = "Cost of a step",
              .label = name,
              .name = std::string("baseline: ") + name,
              .particles = particles,
              .added = "2026-12-31 16:40",
              .says = "Cloth that can be as it is asked, for 3 s. Nothing is asked of the physics: the step is timed, and how "
                      "the solve of the lengths ends is counted."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    if (of == Baseline::Tube || of == Baseline::TwoTubes) {
        // Round an arm of 5 cm along x; a tube is as wide as it is laid, so that its seam is shut from the start.
        setup.body = tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48);
        for (int i = 0; i < (of == Baseline::Tube ? 1 : 2); ++i) {
            sleeve(setup, fabric, particles, arm + 1.0 + i, arm + 1.0 + i, -12, 24);
        }
    } else if (of == Baseline::Hung) {
        setup.sheet(side, side, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 1, 0}});
    } else if (of == Baseline::FlyingTogether) {
        setup.inEmptySpace = true;
        for (const double height : {100.0, 100.0 + thickness}) {
            setup.sheet(side, side, fabric, particles, {{0, height, 0}, {1, 0, 0}, {0, 0, -1}});
        }
    } else {
        setup.ground = true;
        const int sheets = of == Baseline::OneSheet || of == Baseline::Folded ? 1
                           : of == Baseline::PileOfFive                      ? 5
                           : of == Baseline::PileOfTen                       ? 10
                                                                             : 2;
        for (int i = 0; i < sheets; ++i) {
            setup.sheet(side, side, fabric, particles,
                        {{of == Baseline::TwoFarApart ? 60.0 * i : 0.3 * (i % 3), clear + thickness * (i + 0.5), 0.2 * (i % 2)}, {1, 0, 0}, {0, 0, -1}});
        }
        if (of == Baseline::Folded) {
            // Folded in the middle round half a circle, so that the two halves lie a thickness apart.
            const double radius = thickness / 2.0, round = std::numbers::pi * radius, lowest = clear + thickness / 2.0;
            setup.bent[0] = [=](Vec2 at) {
                if (at.x < 0.0) {
                    return Vec3{at.x, lowest, -at.y};
                }
                if (at.x < round) {
                    const double turned = at.x / radius;
                    return Vec3{radius * std::sin(turned), lowest + radius * (1.0 - std::cos(turned)), -at.y};
                }
                return Vec3{-(at.x - round), lowest + thickness, -at.y};
            };
        }
    }
    constexpr int steps = 180;
    Bench bench(setup, made, steps);
    if (of == Baseline::FlyingTogether) {
        bench.sendOff({0, 100.0, 0});
    }
    if (of == Baseline::Hung) {
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            const Vec3 at = bench.at(0)[i];
            if (at.y > 100.0 + side / 2.0 - 0.01 && std::abs(at.x) > side / 2.0 - 0.01) {
                bench.pin(0, i);
            }
        }
    }
    bench.step(steps);
    const std::string why = "a measurement of the solver, not physics";
    const auto say = [&](std::string what, double got, const char* unit) {
        made.asked.push_back({std::move(what), 0, got, 1, unit, false, false, 0.0, why});
    };
    say("time of a step", made.milliseconds, "ms");
    for (const cloth::StepPart part :
         {cloth::StepPart::Lengths, cloth::StepPart::Ground, cloth::StepPart::NearCloth, cloth::StepPart::ClothOnCloth}) {
        say("of that, " + std::string(cloth::nameOf(part)), made.partMilliseconds[static_cast<std::size_t>(part)], "ms");
    }
    say("times the lengths are solved in a step", made.solvesAStep, "");
    say("iterations of a solve", made.iterationsASolve, "");
    say("solves of 100 that stop at the limit of iterations", made.solvesAtLimit, "");
    say("farthest such a solve left a particle off, ever", made.farthestOffAtLimit, "mm");
    say("and in the last step", made.farthestOffAtLimitAtEnd, "mm");
    say("when a solve last stopped at the limit", made.lastSolveAtLimit, "s");
    say("contacts that press, at the end", made.contactsPressing, "");
    say("of the solves in a step, those for the pressure between cloths", made.solvesForPressure, "");
    say("small steps that ended with the pressure unsettled", made.partsWithPressureUnsettled, "");
    say("most that any cloth was nearer to cloth than their fabrics need", made.deepestInThickness, "mm");
    say("speed of the fastest particle at the end", bench.fastest(), "cm/s");
    return made;
}

constexpr double armOfSleeves = 5.0;
Fabric shirting() {
    return {.name = "shirt",
            .thickness = 0.03,
            .weight = 120.0,
            .stiffnessWarp = 4.0,
            .stiffnessWeft = 3.0,
            .stretchWarp = 1.5,
            .stretchWeft = 3.0,
            .stretchBias = 4.0};
}
Fabric suiting() {
    return {.name = "jacket",
            .thickness = 0.1,
            .weight = 210.0,
            .stiffnessWarp = 10.6,
            .stiffnessWeft = 7.6,
            .stretchWarp = 2.0,
            .stretchWeft = 3.0,
            .stretchBias = 4.0};
}
// How wide a shirt's sleeve is that has so much to spare round the arm, and a jacket's sleeve that lies on it.
double shirtRound(double spare) { return armOfSleeves + 0.3 + spare; }
double jacketRound(double spare) { return shirtRound(spare) + sim::apartWhenTouching(shirting().thickness, suiting().thickness) + 0.1; }

// A shirt's sleeve and a jacket's over it are drawn shut round one arm at the same time, both open underneath. The
// straight way between the two edges of a seam runs through the arm and what is worn on it: the edges have to go round.
Case twoSleeves(double spare,
                double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Jacket sleeve shut over a shirt's",
        .label = words("%.0f mm to spare", spare * 10.0),
        .name = words("a jacket's sleeve drawn shut over a shirt's that has %.1f cm to spare", spare),
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnBody, Property::Seam},
        .added = "2026-12-23 11:30",
        .says =
            "A shirt sleeve, " + words("%.1f", spare) +
            " cm wider than the arm, and a jacket sleeve over it are both open underneath and are sewn shut at the same time. The shirt should end inside the jacket, with none of it through the jacket."};
    Setup setup;
    setup.body = tests::limb({-40, 100, 0}, {40, 100, 0}, armOfSleeves, armOfSleeves, 48);
    sleeve(setup, setup.document.add(shirting()), particles, shirtRound(spare), shirtRound(spare) + 1.0, -12, 24);
    sleeve(setup, setup.document.add(suiting()), particles, jacketRound(spare), jacketRound(spare) + 2.0, -12, 24);
    constexpr int steps = 180;
    Bench bench(setup, made, steps);
    askSewnOver(made, bench, 2.0 * pi * 2.0, steps);
    askCovered(made, bench, "part of the jacket's sleeve that is under the shirt's", {1}, {0}, awayFromArm);
    return made;
}

// An outfit is put on one garment at a time. A shirt's loose sleeve is sewn and hangs on the arm; then a jacket's
// sleeve is laid round the arm, `clear` of its skin, and sewn shut.
Case sleeveOverDraped(double clear,
                      double particles) {
    constexpr double spare = 1.0;
    Case made{.test = "over",
              .group = "layers",
              .title = "Sleeve put on over a draped one",
              .name = words("a sleeve put on over a draped one, laid %.1f cm off the arm", clear),
              .particles = particles,
              .properties = {Property::OnCloth, Property::OnBody, Property::Seam},
              .added = "2026-12-23 00:37",
              .says =
                  "A loose shirt sleeve is sewn first and hangs on the arm for two seconds. Then a jacket sleeve is laid round the arm, " +
                  words("%.1f", clear) + " cm off the skin, and sewn shut. The shirt should end inside the jacket."};
    Setup setup;
    setup.body = tests::limb({-40, 100, 0}, {40, 100, 0}, armOfSleeves, armOfSleeves, 48);
    sleeve(setup, setup.document.add(shirting()), particles, shirtRound(spare), shirtRound(spare) + 1.0, -14, 28);
    sleeve(setup, setup.document.add(suiting()), particles, jacketRound(spare), armOfSleeves + clear, -12, 24);
    constexpr int before = 120;
    constexpr int steps = 180;
    Bench bench(setup, made, before + steps);
    bench.drapeBefore({1}, before);
    made.asked.push_back({"crossings when the jacket is laid", 0, static_cast<double>(bench.crossings()), 1, "", false, true});
    askSewnOver(made, bench, 2.0 * pi * 2.0, steps);
    askCovered(made, bench, "part of the jacket's sleeve that is under the shirt's", {1}, {0}, awayFromArm);
    return made;
}

// A jacket's sleeve is drawn shut round an arm and, at the same time, along it to an armhole: a ring of cloth that is
// held and stands across the arm, as the body of the jacket does. The arm is bare, or wears a shirt's sleeve that is
// shut already and held where it goes through the armhole.
Case armhole(bool overSleeve,
             double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Sleeve sewn to an armhole",
        .label = overSleeve ? "over a shirt's" : "bare arm",
        .name = std::string("a sleeve sewn to an armhole and shut, ") + (overSleeve ? "over a shirt's sleeve" : "on a bare arm"),
        .particles = particles,
        .properties =
            overSleeve ? Properties{Property::OnCloth, Property::OnBody, Property::Seam} : Properties{Property::OnBody, Property::Seam},
        .added = overSleeve ? "2026-12-23 11:30" : "2026-12-22",
        .says =
            std::string(
                "A jacket sleeve is sewn shut round the arm and, at the same time, pulled along it to the ring, which is held like the body of the jacket.") +
            (overSleeve ? " The arm wears a shirt sleeve already. The shirt should stay inside the jacket sleeve."
                        : " The seams should shut, with no cloth through cloth.")};
    constexpr double spare = 1.0;
    constexpr double gap = 6.0;
    constexpr double at = 12.0;
    constexpr double wide = 4.0;
    constexpr double length = 20.0;
    const double round = jacketRound(spare);
    Setup setup;
    setup.body = tests::limb({-40, 100, 0}, {40, 100, 0}, armOfSleeves, armOfSleeves, 48);
    const FabricId jacket = setup.document.add(suiting());
    OpRef<Rect> hole;
    OpRef<Rect> drawn;
    const PanelId ring = setup.sheet(2.0 * pi * round, wide, jacket, particles, {}, &hole);
    setup.bent.back() = [=](Vec2 on) {
        const double angle = on.x / round;
        const double out = round + wide / 2.0 + on.y;
        return Vec3{at, 100.0 + out * std::cos(angle), out * std::sin(angle)};
    };
    setup.document.add(Seam::between({ring, hole.right()}, {ring, hole.left()}));
    const PanelId outer = sleeve(setup, jacket, particles, round, round + 2.0, at - gap - length, length, &drawn);
    setup.document.add(Seam::between({ring, hole.bottom()}, {outer, drawn.top()}));
    if (overSleeve) {
        sleeve(setup, setup.document.add(shirting()), particles, shirtRound(spare), shirtRound(spare), at - 36, 40);
    }
    setup.pinned = {0};
    constexpr int steps = 180;
    Bench bench(setup, made, steps);
    if (overSleeve) {
        for (uint32_t i = 0; i < bench.at(2).size(); ++i) {
            if (bench.at(2)[i].x > at + 3.9) {
                bench.pin(2, i);
            }
        }
    }
    askSewnOver(made, bench, std::max(gap, 2.0 * pi * 2.0), steps);
    if (overSleeve) {
        askCovered(made, bench, "part of the jacket's sleeve that is under the shirt's", {1}, {2}, awayFromArm);
    }
    return made;
}

// A shirt and a jacket over it, each a front and a back that start flat before and behind a post with a round top and
// are sewn at both sides and along the top, all six seams at once, as an outfit is put on: each hangs on the post as
// a pillowcase would.
Case twoBodies(double spare,
               double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Jacket body sewn round a shirt's",
        .label = words("%.0f mm to spare", spare * 10.0),
        .name = words("a jacket's body sewn round a shirt's with %.1f cm to spare", spare),
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnBody, Property::Seam},
        .added = "2026-12-23 11:30",
        .says =
            "A shirt, " + words("%.1f", spare) +
            " cm wider than the post, and a jacket over it: each is a front and a back, sewn at both sides and along the top at the same time. Both should hang on the post, the shirt inside the jacket everywhere, also at the top corners, and their hems at one height."};
    constexpr double post = 9.0;
    constexpr double tall = 28.0;
    Setup setup;
    setup.body = tests::limb({0, 60, 0}, {0, 108, 0}, post, post, 48);
    const double shirt = post + 0.3 + spare;
    const double jacket = shirt + sim::apartWhenTouching(shirting().thickness, suiting().thickness) + 0.1;
    double gap = 0.0;
    const auto garment = [&](Fabric of, double round, double off) {
        const FabricId fabric = setup.document.add(std::move(of));
        OpRef<Rect> front;
        OpRef<Rect> back;
        const PanelId a = setup.sheet(pi * round, tall, fabric, particles, {{0, 105, post + off}, {1, 0, 0}, {0, 1, 0}}, &front);
        const PanelId b = setup.sheet(pi * round, tall, fabric, particles, {{0, 105, -post - off}, {-1, 0, 0}, {0, 1, 0}}, &back);
        setup.document.add(Seam::between({a, front.right()}, {b, back.left()}));
        setup.document.add(Seam::between({a, front.left()}, {b, back.right()}));
        setup.document.add(Seam::between({a, front.top()}, {b, back.top()}));
        gap = std::max(gap, 2.0 * (post + off));
    };
    garment(shirting(), shirt, 1.5);
    garment(suiting(), jacket, 3.5);
    constexpr int steps = 240;
    Bench bench(setup, made, steps);
    askSewnOver(made, bench, gap, steps);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    // Both are as long and hang from the top of the post: a garment that rides up the post, or slides down it, shows at its hem.
    const auto hem = [&](uint32_t panel) { return std::ranges::min(bench.at(panel), {}, &Vec3::y).y; };
    askCovered(made, bench, "part of the jacket that is under the shirt", {2, 3}, {0, 1},
               [](Vec3 place) { return normalized(place - Vec3{0, std::min(place.y, 108.0), 0}); });
    made.asked.push_back({"hem of the jacket above the hem of the shirt", 0, std::min(hem(2), hem(3)) - std::min(hem(0), hem(1)), 1, "cm"});
    return made;
}

// A flat slab, sloping down towards +x.
BodySurface slab(double slope,
                 double length) {
    const Vec3 down{std::cos(slope), -std::sin(slope), 0};
    const Vec3 out{std::sin(slope), std::cos(slope), 0};
    const Vec3 side{0, 0, 1};
    const Vec3 middle{0, 100, 0};
    BodySurface surface;
    for (const double x : {-length / 2.0, length / 2.0}) {
        for (const double y : {-12.0, 0.0}) {
            for (const double z : {-25.0, 25.0}) {
                surface.points.push_back(middle + down * x + out * y + side * z);
            }
        }
    }
    // Counter-clockwise from outside.
    surface.triangles = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1},
                         {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
    return surface;
}

// A sheet laid on a slope, of a body or of cloth held still. It slides only where the slope is steeper than its
// friction holds, and then as fast as what is left of its weight pulls it.
Case sloping(double degreesDown,
             bool onCloth,
             double friction,
             double particles) {
    Case made{.test = "slope",
              .group = "slides",
              .title = onCloth ? "Holds or slides on cloth" : "Holds or slides on a body",
              .label = words("%.0f°, ", degreesDown) + words("friction %.2f", friction),
              .name = words("%.0f degrees, ", degreesDown) + (onCloth ? "on cloth" : "on a body") + words(", friction %.2f", friction),
              .particles = particles,
              .properties = onCloth ? Properties{Property::Friction, Property::OnCloth} : Properties{Property::Friction, Property::OnBody}};
    const double slope = degreesDown * pi / 180.0;
    const double seconds = 1.0;
    const double right = wayOf(std::max(0.0, gravity * (std::sin(slope) - friction * std::cos(slope))), seconds);
    made.says = std::string("A sheet lies on a slope") + (onCloth ? " of cloth that is held still. " : ". ") +
                (right > 0.0 ? "It is steeper than friction holds, so the sheet should slide to the dashed square in 1 s."
                             : "Friction should hold the sheet where it lies.");
    // So long that the sheet, which starts 20 cm from its upper end, is on it all the time.
    const double length = std::max(130.0, right + 38.0);
    const Vec3 down{std::cos(slope), -std::sin(slope), 0};
    const Vec3 out{std::sin(slope), std::cos(slope), 0};
    const Vec3 side{0, 0, -1};
    const Vec3 top = Vec3{0, 100, 0} - down * (length / 2.0 - 20.0);
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.friction = friction});
    if (onCloth) {
        setup.sheet(length, 24, fabric, particles, {{0, 100, 0}, down, side});
        setup.pinned = {0};
    } else {
        setup.body = slab(slope, length + 10.0);
    }
    const uint32_t loose = onCloth ? 1 : 0;
    const Laid start{top + out * (onCloth ? 0.2 : 0.3), down, side};
    setup.sheet(16, 16, fabric, particles, start);
    Bench bench(setup, made, 60);
    const Vec3 from = bench.middleOf(loose);
    bench.step(60);
    const Vec3 went = bench.middleOf(loose) - from;
    const double slid = dot(went, down);
    made.asked.push_back({"way slid in 1 s", right, slid, std::max(1.0, right * 0.2), "cm"});
    made.asked.push_back({"way it left the slope", 0, std::abs(dot(went, out)), 0.5, "cm"});
    made.right.push_back(outline({start.middle + down * right, down, side}, 16, 16));
    return made;
}

// A loose sheet falls while a seam elsewhere is being drawn shut: it falls as any sheet does.
Case fallingWhileSewing(double particles) {
    Case made{.test = "seam",
              .group = "alone",
              .title = "Falls while a seam closes elsewhere",
              .name = "a loose sheet falls while a seam closes",
              .particles = particles,
              .properties = {Property::Weight, Property::Seam}};
    made.says =
        "A seam draws one sheet up to another, and a loose sheet beside them is let go at the same moment. It should fall as if it were alone.";
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> left;
    OpRef<Rect> right;
    const PanelId a = setup.sheet(8, 12, fabric, particles, {{-14, 150, 0}, {1, 0, 0}, {0, 1, 0}}, &left);
    const PanelId b = setup.sheet(8, 12, fabric, particles, {{14, 150, 0}, {1, 0, 0}, {0, 1, 0}}, &right);
    const Laid start{{45, 150, 0}, {1, 0, 0}, {0, 1, 0}};
    setup.sheet(12, 12, fabric, particles, start);
    setup.pinned = {0, 1};  // held apart, so that the seam goes on closing
    setup.document.add(Seam::between({a, left.right()}, {b, right.left()}));
    Bench bench(setup, made, 24);
    const double from = bench.middleOf(2).y;
    bench.step(24);
    const double way = wayOf(gravity, 0.4);
    made.asked.push_back({"way fallen in 0.4 s", way, from - bench.middleOf(2).y, way * 0.01, "cm"});
    made.right.push_back(outline({start.middle - Vec3{0, way, 0}, start.across, start.up}, 12, 12));
    return made;
}

// A seam lifts a hanging sheet to one held still: as a thread drawn in at the speed the solver names, whatever hangs on it.
Case lifting(double gap,
             double weight,
             double turned,
             double particles) {
    Case made{
        .test = "seam",
        .group = "seams",
        .title = "Seam lifts a sheet",
        .label = words("%.0f g/m²", weight) + (turned != 0.0 ? words(", fold %.0f°", turned) : std::string()),
        .name = words("a seam lifts a sheet of %.0f g/m² ", weight) + words("by %.0f cm", gap) +
                (turned != 0.0 ? words(", with a fold of %.0f degrees", turned) : std::string()),
        .particles = particles,
        .properties =
            turned != 0.0 ? Properties{Property::Seam, Property::Weight, Property::Fold} : Properties{Property::Seam, Property::Weight},
        .added = "2026-12-23 11:30",
        .says =
            turned != 0.0
                ? "A seam with a fold draws the lower sheet up to the piece above, which is held. At the seam the sheet should stand out to the front and bend down from there by its weight, along the dashed line."
                : "A seam draws the lower sheet up to the piece above, which is held. The sheet should end straight below it, as long as it is, in the dashed outline."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.weight = weight});
    OpRef<Rect> held;
    OpRef<Rect> hung;
    const PanelId a = setup.sheet(16, 6, fabric, particles, {{0, 153, 0}, {1, 0, 0}, {0, 1, 0}}, &held);
    const Laid start{{0, 150 - gap - 10, 0}, {1, 0, 0}, {0, 1, 0}};
    const PanelId b = setup.sheet(16, 20, fabric, particles, start, &hung);
    setup.pinned = {0};
    Seam seam = Seam::between({a, held.bottom()}, {b, hung.top()});
    seam.fold = turned;
    setup.document.add(seam);
    Bench bench(setup, made, 180);
    double shutAt = never;
    for (int i = 0; i < 180; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) {
            shutAt = never;
        } else if (shutAt == never) {
            shutAt = bench.seconds();
        }
    }
    made.asked.push_back({"seconds until it is shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"widest stitch with the weight on it", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    if (turned == 0.0) {
        made.asked.push_back({"farthest from its right place", 0,
                              farthestFrom(bench, {flatAt(setup.laid[0]), flatAt({{0, 140, 0}, start.across, start.up})}), 1, "cm"});
        made.right.push_back(outline({{0, 140, 0}, start.across, start.up}, 16, 20));
    } else {
        const std::vector<Vec3> line = hungOver(bendOf(Fabric{}.stiffnessWarp, weight), 20, turned - 90.0);
        // Further down it hangs straight, whatever its fold is.
        constexpr double nearIt = 5.0;
        std::vector<std::pair<double, Vec3>> strip;
        for (uint32_t i = 0; i < bench.at(1).size(); ++i) {
            if (const double along = 10.0 - bench.flat()[1][i].y; along <= nearIt) {
                strip.emplace_back(along, Vec3{bench.at(1)[i].z, bench.at(1)[i].y - 150.0, 0});
            }
        }
        askOnLine(made, "furthest its upper 5 cm are from the dashed line",
                  {line.begin(), line.begin() + static_cast<std::ptrdiff_t>(line.size() / 4 + 1)}, nearIt, strip);
        std::vector<Vec3>& drawn = made.right.emplace_back();
        for (std::size_t i = 0; i < line.size(); i += 50) {
            drawn.push_back({8, 150.0 + line[i].y, line[i].x});
        }
    }
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A strip that hangs from its upper edge, 10 cm wide and 40 cm long, and the way its length runs in its fabric.
enum class HungCut : uint8_t { Warp, Weft, Bias };
constexpr double hungWide = 10.0;
constexpr double hungTall = 40.0;
constexpr double hungTop = 100.0 + hungTall / 2.0;
constexpr double hungWeight = 2000.0;  // g/m²: heavy, so that its own weight is a pull worth measuring
constexpr const char* stretchAdded = "2026-12-29 22:50";
constexpr const char* stiffAdded = "2026-12-30 00:10";

// What a fabric gives, in %: along its threads for 100 gf on each cm of width, on the bias for 5 gf (Fabric::stretchWarp).
struct Gives {
    double warp, weft, bias;
};
constexpr Gives stretchy{100.0, 100.0, 10.0};
constexpr Gives cotton{Fabric{}.stretchWarp, Fabric{}.stretchWeft, Fabric{}.stretchBias};

// How much longer a strip gets, as a part of its length, for a pull of 1 gf on each cm of its width.
constexpr double givesAlong(HungCut cut,
                            Gives fabric) {
    return cut == HungCut::Warp   ? fabric.warp / 100.0 / 100.0
           : cut == HungCut::Weft ? fabric.weft / 100.0 / 100.0
                                  : fabric.bias / 100.0 / 5.0;
}

// And how much narrower. Pulled along its threads cloth keeps its width. On the bias its threads turn against each
// other: the pull that makes it longer by the turning makes it narrower by as much, and the stretch of the threads
// themselves, a quarter of each for either way, makes it wider again.
constexpr double narrowsAlong(HungCut cut,
                              Gives fabric) {
    return cut == HungCut::Bias ? givesAlong(cut, fabric) - (fabric.warp + fabric.weft) / 100.0 / 100.0 / 2.0 : 0.0;
}

PanelId addHungStrip(Setup& setup,
                     HungCut cut,
                     Gives gives,
                     double weight,
                     double particles,
                     double aside = 0.0) {
    const FabricId fabric = setup.document.add(
        Fabric{.name = "strip", .weight = weight, .stretchWarp = gives.warp, .stretchWeft = gives.weft, .stretchBias = gives.bias});
    if (cut == HungCut::Weft) {
        return setup.sheet(hungTall, hungWide, fabric, particles, {{aside, 100, 0}, {0, 1, 0}, {-1, 0, 0}});
    }
    const PanelId panel = setup.sheet(hungWide, hungTall, fabric, particles, {{aside, 100, 0}, {1, 0, 0}, {0, 1, 0}});
    if (cut == HungCut::Bias) {
        setup.document.setGrain(panel, 45.0);
    }
    return panel;
}

Setup hungStrip(HungCut cut,
                Gives gives,
                double weight,
                double particles) {
    Setup setup;
    addHungStrip(setup, cut, gives, weight, particles);
    return setup;
}

void pinUpperEdge(Bench& bench,
                  uint32_t panel = 0) {
    for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
        if (bench.at(panel)[i].y > hungTop - 0.01) {
            bench.pin(panel, i);
        }
    }
}

double lengthOf(const Bench& bench,
                uint32_t panel = 0) {
    double lowest = 1e9;
    for (const Vec3& each : bench.at(panel)) {
        lowest = std::min(lowest, each.y);
    }
    return hungTop - lowest;
}

// By how much its own weight makes the strip longer: the pull grows from nothing at the lower end to the whole weight
// at the upper, half of it on average.
double longerByItsWeight(HungCut cut,
                         Gives gives,
                         double weight) {
    const double pull = weight * 1e-4 * hungTall;  // gf on each cm of width at the upper edge
    return hungTall * givesAlong(cut, gives) * pull / 2.0;
}

// Where a place on a side edge of the hung strip is now: side -1 the left edge and 1 the right, down 0 at the upper
// edge and 1 at the lower. Between the two particles of that edge that hung next above and below the place at the start.
Vec3 onSideEdge(const Bench& bench,
                std::span<const Vec3> atTheStart,
                double side,
                double down) {
    const double x = side * hungWide / 2.0;
    const double y = hungTop - hungTall * down;
    uint32_t above = 0;
    uint32_t below = 0;
    double aboveBy = 1e9;
    double belowBy = 1e9;
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        if (std::abs(atTheStart[i].x - x) < 1e-6) {
            const double by = atTheStart[i].y - y;
            if (by >= 0.0 && by < aboveBy) {
                above = i, aboveBy = by;
            }
            if (by < 0.0 && -by < belowBy) {
                below = i, belowBy = -by;
            }
        }
    }
    return bench.at(0)[above] + (bench.at(0)[below] - bench.at(0)[above]) * (aboveBy / (aboveBy + belowBy));
}

// A strip hangs from its upper edge and is stretched by its own weight: by as much as its fabric gives for that pull
// along the way it is cut, and half as much at half the weight. Stiff cloth as exactly as cloth that gives: a solver
// that makes stiff cloth soft shows here.
Case hanging(HungCut cut,
             Gives gives,
             double weight,
             double particles) {
    const bool stiff = gives.warp < 50.0;
    const std::string way = cut == HungCut::Warp ? "warp" : cut == HungCut::Weft ? "weft" : "bias";
    Case made{.test = "stretch",
              .group = "stretch",
              .title = stiff ? "Stiff strip stays its length" : "Strip gets longer by its weight",
              .label = way + (stiff                 ? (weight < hungWeight ? "" : ", heavy")
                              : weight < hungWeight ? ", half the weight"
                                                    : ""),
              .name = words("a strip of %.0f g/m² ", weight) + (stiff ? "of cotton" : "that gives") + ", hung along its " + way,
              .particles = particles,
              .properties = {Property::Stretch},
              .added = stiff                                         ? stiffAdded
                       : cut == HungCut::Bias || weight < hungWeight ? stretchAdded
                                                                     : ""};
    const double right = longerByItsWeight(cut, gives, weight);
    const double narrower = hungWide * narrowsAlong(cut, gives) * weight * 1e-4 * hungTall / 2.0;  // half way down, where half of it hangs
    made.says = std::string(stiff ? "A strip of stiff cotton " : "A heavy strip ") +
                "hangs from its upper edge. Its weight should make it longer by " + words("%.2f", right) +
                " cm, which is what its fabric gives that way for that pull" +
                (stiff ? ": nothing to see. It should not sag, and not bounce on the way."
                       : ", down to the dashed line: twice the weight, twice as much.") +
                (cut == HungCut::Bias ? " On the bias its threads turn against each other, so it should also get narrower." : "");
    Bench bench(hungStrip(cut, gives, weight, particles), made, 300);
    pinUpperEdge(bench);
    const std::vector<Vec3> atTheStart(bench.at(0).begin(), bench.at(0).end());
    double furthest = 0.0;
    for (int i = 0; i < 300; ++i) {
        bench.step();
        furthest = std::max(furthest, lengthOf(bench) - hungTall);
    }
    // Stiff cloth is asked to the half millimetre: less cannot be seen.
    const double half = stiff ? std::max(0.05, right * 0.2) : std::max(0.2, right * 0.2);
    made.asked.push_back({"longer by", right, lengthOf(bench) - hungTall, half, "cm"});
    if (cut == HungCut::Bias) {
        // Later, with a hold that lets the upper edge slide sideways (a curtain rod), the whole strip can be asked.
        made.asked.back().shownOnlyBecause = "the pinned edge cannot get narrower, so the cloth beside it gives less";
    }
    // Away from both ends: the pinned edge cannot get narrower, so cloth on the bias gives less beside it. Above the
    // middle half hangs a quarter of the strip and below it three quarters of its weight pull, so it gets longer by
    // half of what the whole strip does.
    const auto heightAt = [&](double down) {
        return 0.5 * (onSideEdge(bench, atTheStart, -1.0, down).y + onSideEdge(bench, atTheStart, 1.0, down).y);
    };
    made.asked.push_back({"its middle half longer by", right / 2.0, heightAt(0.25) - heightAt(0.75) - hungTall / 2.0, half / 2.0, "cm"});
    if (stiff) {
        made.asked.push_back(
            {"furthest it was longer on the way, twice what it hangs at, at most", 2.0 * right, furthest, half, "cm", true});
    }
    if (cut == HungCut::Bias) {
        made.asked.push_back({"narrower by, half way down", narrower,
                              hungWide - (onSideEdge(bench, atTheStart, 1.0, 0.5).x - onSideEdge(bench, atTheStart, -1.0, 0.5).x),
                              std::max(0.05, narrower * 0.25), "cm"});
    }
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline({{0, 100 - right / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, hungWide, hungTall + right));
    return made;
}

// What should make no difference to how a strip hangs.
enum class Alike : uint8_t { CoarseAndFine, TrianglesTurned };

// Two strips of one fabric hang side by side with their warp down. They differ only in how they are made of
// triangles: coarse and fine, or turned by a quarter. The fabric decides how cloth behaves, not its triangles.
Case hangingAlike(Alike what,
                  bool stiff,
                  double particles) {
    // Its weft gives less than its warp, so that a strip that takes the wrong threads shows.
    const Gives gives = stiff ? cotton : Gives{100.0, 30.0, 5.0};
    const double weight = stiff ? Fabric{}.weight : hungWeight;
    Case made{
        .test = "stretch",
        .group = "stretch",
        .title = what == Alike::CoarseAndFine ? "Coarse and fine cloth stretch alike" : "Stretch does not depend on how the triangles lie",
        .label = stiff ? "cotton" : "cloth that gives",
        .name =
            std::string(what == Alike::CoarseAndFine ? "a coarse strip and a fine one" : "two strips with triangles turned by a quarter") +
            (stiff ? ", of cotton" : ", of cloth that gives"),
        .particles = particles,
        .properties = {Property::Stretch},
        .added = stiffAdded};
    const double right = longerByItsWeight(HungCut::Warp, gives, weight);
    made.says =
        std::string("Two strips of one fabric hang side by side, both with their warp down. ") +
        (what == Alike::CoarseAndFine
             ? "The left one has particles twice as far apart as the right one has."
             : "The right one is laid out across the pattern and its grain is turned by a quarter, so its threads run the same way but its triangles lie turned.") +
        " Both should get longer by " + words("%.2f", right) + " cm, to the dashed lines, and by the same.";
    Setup setup;
    if (what == Alike::CoarseAndFine) {
        addHungStrip(setup, HungCut::Warp, gives, weight, 2.0 * particles, -8.0);
        addHungStrip(setup, HungCut::Warp, gives, weight, particles, 8.0);
    } else {
        addHungStrip(setup, HungCut::Warp, gives, weight, particles, -8.0);
        setup.document.setGrain(addHungStrip(setup, HungCut::Weft, gives, weight, particles, 8.0), 90.0);
    }
    Bench bench(setup, made, 300);
    pinUpperEdge(bench, 0);
    pinUpperEdge(bench, 1);
    bench.step(300);
    const double half = stiff ? std::max(0.05, right * 0.2) : std::max(0.2, right * 0.2);
    made.asked.push_back({"left strip longer by", right, lengthOf(bench, 0) - hungTall, half, "cm"});
    made.asked.push_back({"right strip longer by", right, lengthOf(bench, 1) - hungTall, half, "cm"});
    made.asked.push_back({"one longer than the other", 0, std::abs(lengthOf(bench, 0) - lengthOf(bench, 1)) * 10.0, 0.5, "mm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    for (const double aside : {-8.0, 8.0}) {
        made.right.push_back(outline({{aside, 100 - right / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, hungWide, hungTall + right));
    }
    return made;
}

// Stretch is not kept: when what pulled is gone the cloth is as long as before, and it does not get longer with time.
Case hungAgain(bool pulled,
               double particles) {
    Case made{.test = "stretch",
              .group = "stretch",
              .title = pulled ? "Stretched strip goes back" : "Hung strip does not creep",
              .name = pulled ? "a hung strip is pulled 5 cm longer by a hand and let go" : "a hung strip, after 3 s and after 6 s",
              .particles = particles,
              .properties = pulled ? Properties{Property::Stretch, Property::Hand} : Properties{Property::Stretch},
              .added = stretchAdded};
    made.says =
        pulled ? "A heavy strip hangs from its upper edge. A hand takes the middle of its lower edge, pulls it 5 cm down in half a second, "
                 "holds it for half a second and lets go. After 4 s more the strip should be as long as its own weight makes it, at "
                 "the dashed line, and hang still: stretch is not kept."
               : "A heavy strip hangs from its upper edge for 6 s. It should be as long as its own weight makes it, at the dashed "
                 "line, and no longer after 6 s than after 3 s.";
    constexpr double weight = 2000.0;
    Bench bench(hungStrip(HungCut::Warp, stretchy, weight, particles), made, 360);
    pinUpperEdge(bench);
    const double right = longerByItsWeight(HungCut::Warp, stretchy, weight);
    if (pulled) {
        const uint32_t point = bench.nearest(0, {0, hungTop - hungTall, 0});
        const Vec3 from = bench.at(0)[point];
        bench.hold(static_cast<int>(point));
        for (int i = 1; i <= 60; ++i) {
            bench.lead(0, point, from - Vec3{0, 5.0 * std::min(1.0, i / 30.0), 0});
            bench.step();
        }
        const double held = lengthOf(bench) - hungTall;
        bench.letGo();
        bench.hold(-1);
        bench.step(240);
        made.asked.push_back({"longer by, while the hand holds it", 5, held, 0.5, "cm"});
        made.asked.push_back({"longer by, 4 s after the hand let go", right, lengthOf(bench) - hungTall, std::max(0.2, right * 0.2), "cm"});
    } else {
        bench.step(180);
        const double early = lengthOf(bench);
        bench.step(180);
        made.asked.push_back({"longer by, after 6 s", right, lengthOf(bench) - hungTall, std::max(0.2, right * 0.2), "cm"});
        made.asked.push_back({"longer after 6 s than after 3 s", 0, std::abs(lengthOf(bench) - early) * 10.0, 0.2, "mm"});
    }
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline({{0, 100 - right / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, hungWide, hungTall + right));
    return made;
}

// A strip let go at its cut length drops into its stretch and goes up and down about where it will hang: as often as a
// hanging bar of that stiffness and mass does, which is the speed of a pull along it over four times its length.
Case hungBouncing(double particles) {
    Case made{.test = "stretch",
              .group = "stretch",
              .title = "Hung strip bounces at its own rate",
              .name = "a hung strip is let go at its cut length and bounces",
              .particles = particles,
              .properties = {Property::Stretch, Property::Damping},
              .added = stretchAdded};
    constexpr double weight = 2000.0;
    // dyn on each cm of width for a stretch of 100 %, and g on each cm²: a pull runs along the strip at the root of one over the other.
    const double stiffness = gravity / givesAlong(HungCut::Warp, stretchy);
    const double often = std::sqrt(stiffness / (weight * 1e-4)) / (4.0 * hungTall);
    made.says =
        "A heavy strip is held by its upper edge at its cut length and let go. It drops into its stretch and bounces up and down about the "
        "dashed line. It should bounce " +
        words("%.1f", often) + " times a second, as a hanging bar of its stiffness and mass does, less and less far.";
    Bench bench(hungStrip(HungCut::Warp, stretchy, weight, particles), made, 120, 2 * framesShown);
    pinUpperEdge(bench);
    const double right = longerByItsWeight(HungCut::Warp, stretchy, weight);
    std::vector<double> through;  // when its lower edge goes through where it will hang, in s
    double before = -right;
    double furthest = 0.0;
    for (int i = 1; i <= 120; ++i) {
        bench.step();
        const double now = lengthOf(bench) - hungTall - right;
        if (before * now < 0.0) {
            through.push_back((i - 1 + before / (before - now)) / 60.0);
        }
        furthest = std::max(furthest, now + right);
        before = now;
    }
    // Through the middle twice for each bounce: the first few, while it still bounces.
    const std::size_t taken = std::min<std::size_t>(through.size(), 9);
    made.asked.push_back({"bounces a second", often,
                          taken > 1 ? static_cast<double>(taken - 1) / 2.0 / (through[taken - 1] - through[0]) : 0.0, 0.03 * often, "1/s"});
    made.asked.push_back(
        {"furthest it was longer on the way, twice what it hangs at, at most", 2.0 * right, furthest, 0.2 * right, "cm", true});
    made.right.push_back(outline({{0, 100 - right / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, hungWide, hungTall + right));
    return made;
}

// A sheet falls on a ball or on an arm, which then may rise 15 cm, gently enough at both ends for the cloth to stay on
// it: no particle goes under the skin, the cloth lies as far off as the solver keeps it, stays where it lay and rests.
Case onBody(bool arm,
            double rises,
            double particles) {
    Case made{.test = "body",
              .group = "body",
              .title = rises > 0.0 ? "Sheet on an arm that rises" : "Sheet hung over a shape",
              .label = rises > 0.0 ? words("in %.1f s", rises)
                       : arm       ? "arm"
                                   : "ball",
              .name = std::string(arm ? "a sheet hung over an arm" : "a sheet hung over a ball") +
                      (rises > 0.0 ? words(" that rises in %.1f s", rises) : std::string()),
              .nextMilestone = rises > 0.0,
              .particles = particles,
              .properties = {Property::OnBody, Property::Rest},
              .added = "2026-12-23 11:30",
              .says = std::string("The sheet falls on the ") + (arm ? "arm" : "ball") +
                      " and should hang down round it, 3 mm off the skin and never under it, and rest" +
                      (rises > 0.0 ? ". Then the arm rises 15 cm, and the sheet should ride along." : ".")};
    constexpr double radius = 6.0;
    constexpr double lifted = 15.0;
    const Vec3 end = arm ? Vec3{14, 0, 0} : Vec3{};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.body = tests::limb(Vec3{0, 100, 0} - end, Vec3{0, 100, 0} + end, radius, radius, 32);
    setup.sheet(30, 30, fabric, particles, {{0.3, 100 + radius + 1.0, 0.2}, {1, 0, 0}, {0, 0, -1}});
    const int moving = static_cast<int>(std::lround(rises * 60.0));
    Bench bench(setup, made, 180 + moving + (moving ? 120 : 0));
    double deepest = 0.0;
    const auto look = [&] {
        for (const Vec3& each : bench.at(0)) {
            deepest = std::max(deepest, -bench.distanceToBody(each));
        }
    };
    for (int i = 0; i < 180; ++i) {
        bench.step(), look();
    }
    const Vec3 lay = bench.middleOf(0);
    for (int i = 1; i <= moving; ++i) {
        bench.raise(lifted * (1.0 - std::cos(pi * i / moving)) / 2.0);
        bench.step(), look();
    }
    for (int i = 0; i < (moving ? 120 : 0); ++i) {
        bench.step(), look();
    }
    double nearest = 100.0;
    const Vec3 lies = bench.middleOf(0) - Vec3{0, bench.raised(), 0};
    for (const Vec3& each : bench.at(0)) {
        nearest = std::min(nearest, bench.distanceToBody(each));
    }
    // On a ball its edge flares in folds, but even where cloth stands off as far as 45 degrees it stays below 1 cm above
    // the middle. The middle of an edge that hangs straight down is 5.1 cm below it, so lower the sheet has fallen off.
    double edge = -1e9;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (const Vec2 at = bench.flat()[0][i]; std::max(arm ? 0.0 : std::abs(at.x), std::abs(at.y)) > 14.99) {
            edge = std::max(edge, bench.at(0)[i].y - bench.raised() - 100.0);
        }
    }
    made.asked.push_back({.what = "highest place of its edges that hang down, above the middle of the body",
                          .right = -2.5,
                          .got = edge,
                          .halfAt = 1,
                          .unit = "cm",
                          .within = 3.5});
    made.asked.push_back({"deepest under the skin, ever", 0, deepest * 10.0, 1, "mm"});
    made.asked.push_back({"distance from the skin where it lies", cloth::Collider{}.clearance * 10.0, nearest * 10.0, 1, "mm"});
    if (moving) {
        made.asked.push_back({"way it moved on the arm", 0, length(lies - lay), 1, "cm"});
    }
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A sheet hangs over the round tip of a post, as cloth does on a shoulder or a breast: the skin shows through nowhere,
// between the particles either.
Case overATip(double radius,
              double particles) {
    Case made{.test = "body",
              .group = "body",
              .title = "Sheet hung over a shape",
              .label = words("tip %.0f cm", radius),
              .name = words("a sheet hung over a tip of %.1f cm", radius),
              .particles = particles,
              .properties = {Property::OnBody},
              .added = "2026-12-23 11:30",
              .says = "The sheet falls on the round tip of a post and should hang over it, with the skin showing through nowhere."};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    const Vec3 tip{0.37, 100.0 - radius, 0.21};
    setup.body = tests::limb(tip - Vec3{0, 40, 0}, tip, 6.0, radius, 24);
    setup.sheet(24, 24, fabric, particles, {{0, 101, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, 240);
    std::size_t most = 0;
    for (int i = 0; i < 240; ++i) {
        bench.step();
        if (i >= 120) {
            most = std::max(most, bench.skinThrough());
        }
    }
    made.asked.push_back({"triangles the skin shows through, in the last 2 s", 0, static_cast<double>(most), 1, ""});
    // Cloth that fell off it shows no skin either, nor does a flat board that lies on it. Soft cotton hangs down nearly
    // straight 4 cm out, and its edge is 12 cm out: held up by its folds it is still 3 cm lower than the tip,
    // and no lower than 14 cm unless the sheet has fallen off.
    double highest = -1e9;
    double edge = -1e9;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const double up = bench.at(0)[i].y;
        highest = std::max(highest, up);
        if (const Vec2 at = bench.flat()[0][i]; std::max(std::abs(at.x), std::abs(at.y)) > 11.99) {
            edge = std::max(edge, up);
        }
    }
    made.asked.push_back({"highest place of the sheet above the tip", 0.3, highest - 100.0, 1, "cm"});
    made.asked.push_back(
        {.what = "highest place of its edges above the tip", .right = -8.5, .got = edge - 100.0, .halfAt = 1, .unit = "cm", .within = 5.5});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// Sheets fall on one that is held, one on the other: each lies a thickness higher than the one under it.
Case pile(int sheets,
          double particles) {
    Case made{.test = "layers",
              .group = "layers",
              .title = "Sheets lie on each other",
              .label = std::to_string(sheets) + " sheets",
              .name = "a pile of " + std::to_string(sheets) + " sheets, 1 mm thick",
              .particles = particles,
              .properties = {Property::OnCloth, Property::Rest}};
    made.says =
        "Sheets fall on one that is held flat, one on the other. Each should lie as far above the one below as the fabric is thick, and rest.";
    constexpr double thickness = 0.1;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    setup.sheet(26, 26, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    for (int i = 1; i <= sheets; ++i) {
        setup.sheet(20, 20, fabric, particles, {{0.3 * (i % 3), 100 + 1.5 * i, 0.2 * (i % 2)}, {1, 0, 0}, {0, 0, -1}});
    }
    setup.pinned = {0};
    Bench bench(setup, made, 240);
    bench.step(240);
    // Each gap by itself: one too wide and one too narrow would give the right height of the pile.
    double worst = thickness;
    for (uint32_t i = 1; i <= static_cast<uint32_t>(sheets); ++i) {
        if (const double gap = bench.middleOf(i).y - bench.middleOf(i - 1).y; std::abs(gap - thickness) > std::abs(worst - thickness)) {
            worst = gap;
        }
    }
    made.asked.push_back({"distance between two sheets, where it is farthest from right", thickness * 10.0,
                          worst * 10.0, 0.5, "mm"});
    made.asked.push_back({"most crossings, ever", 0, static_cast<double>(bench.mostCrossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline({{0, 100 + sheets * thickness, 0}, {1, 0, 0}, {0, 0, -1}}, 20, 20));
    return made;
}

// A row of particles along a straight line across a sheet, from a place on one edge to a place on another, where the
// cloth is as flat and bends as anywhere else. What is held up to that line is held up to it exactly; without it the
// last held particles lie somewhere before the line, and the cloth is free from there.
// The mesher lays such a row along a crease only, and a crease of no angle is none: it is one of a hundredth of a
// degree, which lifts the end of 10 cm of cloth by 0.002 cm.
void rowOnTheLine(Setup& setup,
                  PanelId sheet,
                  EdgePoint from,
                  EdgePoint to) {
    setup.document.add(sheet, Crease{.line = lineOnEdges(setup.document, sheet, from, to).line.line(), .angle = 0.01});
}

// A strip is held flat up to an edge and sticks out over it: it droops as a beam does under its own weight.
Case drooping(double stiffness,
              double length,
              double particles) {
    Case made{
        .test = "stiffness",
        .group = "bends",
        .title = "Strip bends over an edge",
        .label = words("%.0f, ", stiffness) + words("%.0f cm", length),
        .name = words("a strip of stiffness %.0f, ", stiffness) + words("%.0f cm over an edge", length),
        .particles = particles,
        .properties = {Property::Stiffness},
        .added = "2026-12-23 14:00",
        .says =
            "The strip is held flat up to an edge and sticks out over it. It should droop by its own weight to the dashed line, as a thin strip of its stiffness does."};
    constexpr double wide = 8.0;
    constexpr double held = 6.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "stiff", .stiffnessWarp = stiffness, .stiffnessWeft = stiffness});
    OpRef<Rect> rect;
    const PanelId sheet =
        setup.sheet(held + length, wide, fabric, particles, {{(length - held) / 2.0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &rect);
    rowOnTheLine(setup, sheet, {rect.bottom(), held / (held + length)}, {rect.top(), length / (held + length)});
    Bench bench(setup, made, 360);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].x < 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(360);
    // The strip's end by where it was cut: a strip that droops far has its end nearer the edge.
    double end = 0.0;
    int ends = 0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].x > (held + length) / 2.0 - 0.01) {
            end += 100.0 - bench.at(0)[i].y, ++ends;
        }
    }
    const std::vector<Vec3> bent = bentLine(bendOf(stiffness, Fabric{}.weight), length, 0);
    const double right = -bent.back().y;
    made.asked.push_back({"way its end droops", right, ends ? end / ends : 0.0, std::max(0.1, right * 0.2), "cm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    std::vector<Vec3>& line = made.right.emplace_back();
    for (std::size_t i = 0; i < bent.size(); i += 100) {
        line.push_back({bent[i].x, 100.0 + bent[i].y, 0});
    }
    return made;
}

// Four pieces sewn into one, each to two others, so that four corners meet in the middle; or a band across two pieces
// that are sewn to each other, as a waistband lies across a seam of a skirt, so that three meet. The upper ones hang
// from their upper edge, and the lower ones are drawn to them. Where the corners meet no hole may stay, whatever the pieces' particles and fabrics are.
Case meeting(bool band,
             bool mixedParticles,
             bool mixedFabrics,
             double folded,
             double particles) {
    Case made{
        .test = "meeting",
        .group = "seams",
        .title = band ? "Band across a seam" : "Four corners meet, hung",
        .label = folded != 0.0    ? words("fold %.0f°", folded)
                 : mixedFabrics   ? "2 fabrics"
                 : mixedParticles ? "2 particle sizes"
                                  : "alike",
        .name = std::string(band ? "two pieces sewn to a band and to each other" : "four pieces sewn round one middle") +
                (mixedParticles ? ", particles of two sizes" : "") + (mixedFabrics ? ", stretchy sewn to stiff" : "") +
                (folded != 0.0 ? words(", the seam under it folds %.0f degrees", folded) : std::string()),
        .particles = particles,
        .properties = folded != 0.0 ? Properties{Property::Seam, Property::Fold} : Properties{Property::Seam},
        .added = "2026-12-23 11:30",
        .says =
            folded != 0.0
                ? "Two pieces are sewn to each other with a fold, and both to a band above them, which is held. No hole may stay where the three meet, and at its lower end the seam should be folded to the side it asks: right beside it nearly as far, and less further off, as the band above holds the pieces flat."
            : band
                ? "Two pieces are sewn to each other and both to a band above them, which is held at its upper edge, all seams at once. No hole may stay where the three meet, and all should hang flat in the dashed outlines."
                : "Four pieces are sewn into one, all seams at once, and the upper two are held at their upper edge. No hole may stay where the four corners meet, and all should hang flat in the dashed outlines."};
    constexpr double side = 12.0;
    constexpr double strip = 5.0;
    constexpr double gap = 1.5;
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};
    const Vec3 middle{0, 100, 0};
    Setup setup;
    const FabricId plain = setup.document.add(Fabric{});
    const FabricId other =
        mixedFabrics
            ? setup.document.add(Fabric{
                  .name = "stretchy and stiff", .stiffnessWarp = 200.0, .stiffnessWeft = 200.0, .stretchWarp = 30.0, .stretchWeft = 30.0})
            : plain;
    const double coarser = mixedParticles ? particles * 1.37 : particles;
    std::vector<std::function<Vec3(Vec2)>> shape;
    std::vector<PanelId> panels;
    std::vector<OpRef<Rect>> rects;
    const auto piece = [&](double wide, double tall, Vec3 ends, Vec3 apart, bool odd) {
        OpRef<Rect> rect;
        panels.push_back(setup.sheet(wide, tall, odd ? other : plain, odd ? coarser : particles, {ends + apart, x, y}, &rect));
        rects.push_back(rect);
        shape.push_back(flatAt({ends, x, y}));
        if (folded == 0.0) {
            made.right.push_back(outline({ends, x, y}, wide, tall));  // folded, its shape is not known
        }
    };
    const auto sew = [&](int a, const auto& of, int with, const auto& its) {
        setup.document.add(Seam::between({panels[a], of}, {panels[with], its}));
    };
    std::vector<std::pair<uint32_t, Vec3>> corners;  // the corners that meet, each where it begins
    if (band) {
        piece(2 * side, strip, middle + y * (strip / 2.0), {}, false);
        piece(side, side, middle + Vec3{-side / 2.0, -side / 2.0, 0}, Vec3{-gap, -gap, 0}, true);
        piece(side, side, middle + Vec3{side / 2.0, -side / 2.0, 0}, Vec3{gap, -gap, 0}, false);
        Seam under = Seam::between({panels[1], rects[1].right()}, {panels[2], rects[2].left()});
        under.fold = folded;  // as a pleat folds under a waistband
        setup.document.add(under);
        setup.document.add(Seam{.a = {{panels[0], {rects[0].bottom(), 0.0}, {rects[0].bottom(), 0.5}, true}},
                                .b = {SeamStretch::whole({panels[1], rects[1].top()}, false)}});
        setup.document.add(Seam{.a = {{panels[0], {rects[0].bottom(), 0.5}, {rects[0].bottom(), 1.0}, true}},
                                .b = {SeamStretch::whole({panels[2], rects[2].top()}, false)}});
        corners = {{0, middle}, {1, middle + Vec3{-gap, -gap, 0}}, {2, middle + Vec3{gap, -gap, 0}}};
    } else {
        for (const int row : {1, -1}) {
            for (const int column : {-1, 1}) {
                piece(side, side, middle + Vec3{column * side / 2.0, row * side / 2.0, 0}, row > 0 ? Vec3{} : Vec3{column * gap, -gap, 0},
                      row != column);
            }
        }
        sew(0, rects[0].right(), 1, rects[1].left());
        sew(2, rects[2].right(), 3, rects[3].left());
        sew(0, rects[0].bottom(), 2, rects[2].top());
        sew(1, rects[1].bottom(), 3, rects[3].top());
        for (uint32_t p = 0; p < 4; ++p) {
            corners.emplace_back(p, setup.laid[p].middle + Vec3{p % 2 ? -side / 2.0 : side / 2.0, p < 2 ? -side / 2.0 : side / 2.0, 0});
        }
    }
    Bench bench(setup, made, 240);
    std::vector<uint32_t> points;
    for (const auto& [panel, place] : corners) {
        points.push_back(bench.nearest(panel, place));
    }
    const double top = band ? 100.0 + strip : 100.0 + side;
    for (uint32_t p = 0; p < bench.mesh().panels.size(); ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.at(p)[i].y > top - 0.01) {
                bench.pin(p, i);
            }
        }
    }
    double shutAt = never;
    for (int i = 0; i < 240; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) {
            shutAt = never;
        } else if (shutAt == never) {
            shutAt = bench.seconds();
        }
    }
    double hole = 0.0;
    for (std::size_t a = 0; a < corners.size(); ++a) {
        for (std::size_t c = a + 1; c < corners.size(); ++c) {
            hole = std::max(hole, length(bench.at(corners[a].first)[points[a]] - bench.at(corners[c].first)[points[c]]));
        }
    }
    made.asked.push_back({"hole where the corners meet", 0, hole * 10.0, 1, "mm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"seconds until all seams are shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    if (folded == 0.0) {
        made.asked.push_back({"farthest from its right place", 0, farthestFrom(bench, shape), 1, "cm"});
    } else {
        // Right beside the seam cloth turns as far as the fold asks. The band holds the pieces flat above and their weight
        // pulls them straight, so they bend back from there, and more than bending alone asks: such a shape curves both ways,
        // which a sheet cannot without being stretched. The least energy of a sheet with this fabric's bends, lengths and
        // weight has about 28 % of the turn left from 2.6 cm on one side to 2.6 cm on the other, at 90 degrees and at 170 (67 %
        // if it could be stretched for nothing). Measured over the same width at every particle size.
        // Worked out without the solver by tests/rating/answers/band_across_a_seam.py.
        constexpr double beside = 2.6;
        const double left = folded * 0.28;
        double turned =
            turnBetween(alongHem(bench, 1, side / 2.0 - beside, side / 2.0), alongHem(bench, 2, -side / 2.0, beside - side / 2.0));
        if (turned * folded < 0.0 && std::abs(turned) > 90.0) {
            turned += folded > 0.0 ? 360.0 : -360.0;
        }
        made.asked.push_back({"fold of the seam at its lower end", left, turned, 10, "degrees"});
    }
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A seam that is shut is one cloth: a hand that pulls at it far harder than the cloth gives makes the cloth longer, and
// the seam stays shut.
Case seamPulledHard(double particles) {
    Case made{
        .test = "meeting",
        .group = "seams",
        .title = "Shut seam holds against a hard pull",
        .name = "a piece sewn below a held one, pulled down hard by a hand",
        .particles = particles,
        .properties = {Property::Seam, Property::Hand, Property::Stretch},
        .added = "2026-12-29 16:40",
        .says =
            "A piece is sewn below one that is held at its upper edge. When the seam is shut, a hand takes the middle of the lower edge, pulls it 8 cm down, far more than the cloth gives, holds it for a second and lets go. The seam should never open, the cloth gives the length, and it should hang again in the dashed outlines after."};
    constexpr double wide = 14.0;
    constexpr double tall = 10.0;
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};
    const Laid upper{{0, 100 + tall / 2.0, 0}, x, y};
    const Laid lower{{0, 100 - tall / 2.0, 0}, x, y};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> above;
    OpRef<Rect> below;
    const PanelId held = setup.sheet(wide, tall, fabric, particles, upper, &above);
    const PanelId hung = setup.sheet(wide, tall, fabric, particles, lower, &below);
    setup.document.add(Seam::between({held, above.bottom()}, {hung, below.top()}));
    Bench bench(setup, made, 300);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].y > 100 + tall - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(60);
    const uint32_t point = bench.nearest(1, {0, 100 - tall, 0});
    const Vec3 from = bench.at(1)[point];
    double widest = bench.widestStitch();
    bench.hold(static_cast<int>(made.panels[1] + point));
    for (int i = 1; i <= 120; ++i) {
        bench.lead(1, point, from + Vec3{0, -8.0 * std::min(1.0, i / 60.0), 0});
        bench.step();
        widest = std::max(widest, bench.widestStitch());
    }
    bench.letGo();
    bench.hold(-1);
    bench.step(120);
    made.asked.push_back({"widest stitch while the hand pulls", 0, widest * 10.0, openStitch, "mm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"farthest from its right place", 0, farthestFrom(bench, {flatAt(upper), flatAt(lower)}), 1, "cm"});
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline(upper, wide, tall));
    made.right.push_back(outline(lower, wide, tall));
    return made;
}

// Four pieces lie apart on the floor, each to be sewn to two others: all four seams close at once, and the four
// corners meet in one middle, where it was. Nothing is held.
Case fourApart(double gap,
               bool mixedParticles,
               double particles) {
    Case made{.test = "meeting",
              .group = "seams",
              .title = "Four corners meet on the floor",
              .label = mixedParticles ? "2 particle sizes" : "alike",
              .name = words("four pieces on the floor, all %.1f cm apart", gap) + (mixedParticles ? ", particles of two sizes" : ""),
              .particles = particles,
              .properties = {Property::Seam}};
    made.says =
        "Each piece is sewn to two others, all four seams at once, and none is held. They should slide together and lie flat in the dashed squares, without a hole in the middle.";
    constexpr double side = 12.0;
    const Vec3 x{1, 0, 0};
    const Vec3 back{0, 0, -1};
    const Vec3 middle{0, 0.4, 0};
    Setup setup;
    setup.ground = true;
    const FabricId fabric = setup.document.add(Fabric{});
    std::array<PanelId, 4> panels;
    std::array<OpRef<Rect>, 4> rects;
    std::vector<std::pair<uint32_t, Vec3>> corners;
    for (uint32_t p = 0; p < 4; ++p) {
        const double column = p % 2 ? 1.0 : -1.0;
        const double row = p < 2 ? 1.0 : -1.0;
        const Vec3 away = x * (column * gap / 2.0) + back * (row * gap / 2.0);
        const Vec3 ends = middle + x * (column * side / 2.0) + back * (row * side / 2.0);
        panels[p] = setup.sheet(side, side, fabric, mixedParticles && (p == 1 || p == 2) ? particles * 1.37 : particles,
                                {ends + away, x, back}, &rects[p]);
        corners.emplace_back(p, middle + away);
        made.right.push_back(outline({ends, x, back}, side, side));
    }
    const auto sew = [&](int a, const auto& of, int with, const auto& its) {
        setup.document.add(Seam::between({panels[a], of}, {panels[with], its}));
    };
    sew(0, rects[0].right(), 1, rects[1].left());
    sew(2, rects[2].right(), 3, rects[3].left());
    sew(0, rects[0].bottom(), 2, rects[2].top());
    sew(1, rects[1].bottom(), 3, rects[3].top());
    Bench bench(setup, made, 180, 2 * framesShown);
    std::vector<uint32_t> points;
    for (const auto& [panel, place] : corners) {
        points.push_back(bench.nearest(panel, place));
    }
    double shutAt = never;
    for (int i = 0; i < 180; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) {
            shutAt = never;
        } else if (shutAt == never) {
            shutAt = bench.seconds();
        }
    }
    double hole = 0.0;
    double highest = 0.0;
    for (std::size_t a = 0; a < 4; ++a) {
        for (std::size_t c = a + 1; c < 4; ++c) {
            hole = std::max(hole, length(bench.at(corners[a].first)[points[a]] - bench.at(corners[c].first)[points[c]]));
        }
    }
    for (uint32_t p = 0; p < 4; ++p) {
        for (const Vec3& each : bench.at(p)) {
            highest = std::max(highest, each.y);
        }
    }
    made.asked.push_back({"hole where the corners meet", 0, hole * 10.0, 1, "mm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"seconds until all seams are shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    // Pulled together evenly from all sides, the whole has no reason to go anywhere or to turn.
    const Vec3 centre = (bench.middleOf(0) + bench.middleOf(1) + bench.middleOf(2) + bench.middleOf(3)) * 0.25;
    const Vec3 across = bench.middleOf(3) - bench.middleOf(0);
    made.asked.push_back({"way the whole moved on the floor", 0, length(Vec3{centre.x, 0, centre.z}), 1, "cm"});
    made.asked.push_back({"angle the whole turned", 0, std::abs(std::atan2(across.z, across.x) * 180.0 / pi - 45.0), 3, "degrees"});
    made.asked.push_back({"highest wrinkle at the end", 0, std::max(0.0, highest - 0.5) * 10.0, 3, "mm"});
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// Pieces that are held by several seams at once. `shape` says where each panel should end, as `bent` says where it
// begins: every seam is to be shut in the time its gap needs alone, and the cloth to lie in that shape and rest.
void sewnTogether(const Setup& setup,
                  Case& made,
                  double gap,
                  const std::vector<std::function<Vec3(Vec2)>>& shape,
                  int steps = 240) {
    Bench bench(setup, made, steps);
    double shutAt = never;
    for (int i = 0; i < steps; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) {
            shutAt = never;
        } else if (shutAt == never) {
            shutAt = bench.seconds();
        }
    }
    made.asked.push_back({"farthest from its right place", 0, farthestFrom(bench, shape), 1, "cm"});
    made.asked.push_back({"seconds until all seams are shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
}

// A square is drawn in from 10 cm in front of its place between held pieces: by all four sides, or by two that stand
// a little too far apart, so that it is stretched between them.
Case square(bool allSides,
            double particles) {
    Case made{.test = "several",
              .group = "seams",
              .title = "Square held by its seams",
              .label = allSides ? "4 sides" : "pulled tight",
              .name = allSides ? "a square sewn on four sides" : "a square pulled tight between two seams",
              .particles = particles,
              .properties = {Property::Seam}};
    made.says =
        allSides
            ? "The square is drawn in from 10 cm in front, between four pieces that are held. All four seams should shut at once and leave it flat between them."
            : "The square is drawn in from 10 cm in front, between two pieces that stand 4 % too far apart. Both seams should shut and hold it stretched flat between them.";
    constexpr double side = 16.0;
    constexpr double strip = 5.0;
    constexpr double gap = 10.0;
    const double wide = allSides ? side : side * 1.04;
    const double off = (side + strip) / 2.0;
    const double aside = (wide + strip) / 2.0;
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};
    const Vec3 place{0, 100, 0};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> middle;
    OpRef<Rect> left;
    OpRef<Rect> right;
    OpRef<Rect> above;
    OpRef<Rect> below;
    const PanelId sewn = setup.sheet(side, side, fabric, particles, {place + Vec3{0, 0, gap}, x, y}, &middle);
    const PanelId l = setup.sheet(strip, side, fabric, particles, {place - x * aside, x, y}, &left);
    const PanelId r = setup.sheet(strip, side, fabric, particles, {place + x * aside, x, y}, &right);
    setup.document.add(Seam::between({sewn, middle.left()}, {l, left.right()}));
    setup.document.add(Seam::between({sewn, middle.right()}, {r, right.left()}));
    setup.pinned = {1, 2};
    if (allSides) {
        const PanelId a = setup.sheet(side, strip, fabric, particles, {place + y * off, x, y}, &above);
        const PanelId b = setup.sheet(side, strip, fabric, particles, {place - y * off, x, y}, &below);
        setup.document.add(Seam::between({sewn, middle.top()}, {a, above.bottom()}));
        setup.document.add(Seam::between({sewn, middle.bottom()}, {b, below.top()}));
        setup.pinned = {1, 2, 3, 4};
    }
    sewnTogether(setup, made, gap, {flatAt({place, x * (wide / side), y})});
    made.right.push_back(outline({place, x, y}, wide, side));
    return made;
}

// Three pieces hang in a row from one that is held: the first seam carries the weight of all.
Case row(double particles) {
    Case made{.test = "several",
              .group = "seams",
              .title = "Three pieces hang in a row",
              .name = "three pieces in a row, hanging",
              .particles = particles,
              .properties = {Property::Seam}};
    made.says =
        "Three pieces are sewn in a row below one that is held, all seams at once. They should hang straight in the dashed outlines, as long as they were cut.";
    constexpr double wide = 16.0;
    constexpr double tall = 8.0;
    constexpr double gap = 5.0;
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    std::array<PanelId, 4> panels;
    std::array<OpRef<Rect>, 4> rects;
    std::vector<std::function<Vec3(Vec2)>> shape;
    for (int i = 0; i < 4; ++i) {
        const Laid ends{{0, 150.0 - tall * i, 0}, x, y};
        panels[i] = setup.sheet(wide, tall, fabric, particles, {ends.middle - y * (gap * i), x, y}, &rects[i]);
        shape.push_back(flatAt(ends));
        if (i > 0) {
            setup.document.add(Seam::between({panels[i - 1], rects[i - 1].bottom()}, {panels[i], rects[i].top()}));
            made.right.push_back(outline(ends, wide, tall));
        }
    }
    setup.pinned = {0};
    sewnTogether(setup, made, 3 * gap, shape);
    return made;
}

// A box: four walls round a base that is held, each sewn to it and to both its neighbours. The walls start turned half
// way, or lie flat: then nothing but the fold of the base's seams says to which side they go.
Case box(bool standing,
         bool flat,
         double particles) {
    Case made{
        .test = "several",
        .group = "seams",
        .title = "Box sewn from flat walls",
        .label = std::string(standing ? "card" : "cotton") + (flat ? ", flat" : ", half way"),
        .name = std::string(standing ? "a standing box of card" : "a hanging box of cotton") + ", its corners folded 90, its base too" +
                (flat ? ", from flat" : ", from half way"),
        .particles = particles,
        .properties = {Property::Seam, Property::Fold},
        .added = "2026-12-23 11:30",
        .says =
            std::string("Four walls are sewn to a base that is held and to each other, all at once. ") +
            (flat ? "They start flat beside the base, so only the fold of the seams says which way they turn. "
                  : "They start turned half way up. ") +
            "With 90 degrees at all its seams the box should be square, as dashed. A seam with no fold there would push the walls out, as one flat cloth does."};
    constexpr double side = 12.0;
    constexpr double tall = 6.0;
    constexpr double gap = 2.0;
    const Vec3 y{0, standing ? 1.0 : -1.0, 0};
    const Vec3 base{0, 100, 0};
    Setup setup;
    const FabricId fabric =
        setup.document.add(standing ? Fabric{.name = "card", .stiffnessWarp = 1000.0, .stiffnessWeft = 1000.0} : Fabric{});
    OpRef<Rect> floor;
    const PanelId held = setup.sheet(side, side, fabric, particles, {base, {1, 0, 0}, {0, 0, -1}}, &floor);
    setup.pinned = {0};
    std::vector<std::function<Vec3(Vec2)>> shape{flatAt(setup.laid[0])};
    // The way out and the way along of each side of the base, one after the other as its outline runs backwards.
    const std::array<std::array<Vec3, 2>, 4> sides{{{Vec3{0, 0, -1}, Vec3{1, 0, 0}},
                                                    {Vec3{1, 0, 0}, Vec3{0, 0, 1}},
                                                    {Vec3{0, 0, 1}, Vec3{-1, 0, 0}},
                                                    {Vec3{-1, 0, 0}, Vec3{0, 0, -1}}}};
    std::array<PanelId, 4> walls;
    std::array<OpRef<Rect>, 4> rects;
    for (int i = 0; i < 4; ++i) {
        const auto [outward, along] = sides[i];
        const Vec3 leaning = flat ? outward : normalized(outward + y);
        walls[i] = setup.sheet(side, tall, fabric, particles,
                               {base + outward * (side / 2.0 + gap) + leaning * (tall / 2.0), along, leaning}, &rects[i]);
        const Laid ends{base + outward * (side / 2.0) + y * (tall / 2.0), along, y};
        shape.push_back(flatAt(ends));
        made.right.push_back(outline(ends, side, tall));
        Seam seam = Seam::between({held, i == 0   ? floor.top()
                                         : i == 1 ? floor.right()
                                         : i == 2 ? floor.bottom()
                                                  : floor.left()},
                                  {walls[i], rects[i].bottom()});
        seam.fold = standing ? 90.0 : -90.0;
        setup.document.add(seam);
    }
    for (int i = 0; i < 4; ++i) {
        Seam corner = Seam::between({walls[i], rects[i].right()}, {walls[(i + 1) % 4], rects[(i + 1) % 4].left()});
        corner.fold = standing ? 90.0 : -90.0;
        setup.document.add(corner);
    }
    // The upper corners of two walls are farthest apart.
    sewnTogether(setup, made, std::sqrt(2.0) * (gap + tall), shape);
    return made;
}

// A sleeve: a tube sewn to itself while its upper end is sewn to a ring that is held.
Case tube(double particles) {
    Case made{.test = "several",
              .group = "seams",
              .title = "Tube sewn to a ring",
              .name = "a tube sewn to itself and to a ring",
              .particles = particles,
              .properties = {Property::Seam}};
    made.says =
        "A sleeve is sewn shut and to a ring that is held, both at once. It should hang below the ring as a round tube, between the dashed circles.";
    constexpr double radius = 8.0;
    constexpr double ring = 4.0;
    constexpr double tall = 18.0;
    constexpr double gap = 6.0;
    constexpr double around = 2.0 * pi * radius;
    // Bent round, with the seam at the back, `open` of the way left open and the middle at this height.
    const auto round = [](double level, double open, double out) {
        return [=](Vec2 at) {
            const double angle = at.x / around * 2.0 * pi * (1.0 - open);
            return Vec3{(radius + out) * std::sin(angle), level + at.y, (radius + out) * std::cos(angle)};
        };
    };
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> armhole;
    OpRef<Rect> sleeve;
    const PanelId a = setup.sheet(around, ring, fabric, particles, {}, &armhole);
    const PanelId b = setup.sheet(around, tall, fabric, particles, {}, &sleeve);
    const double level = 150.0 - (ring + tall) / 2.0;
    setup.bent = {round(150, 0, 0), round(level - gap, 0.1, 1.0)};
    setup.pinned = {0};
    setup.document.add(Seam::between({a, armhole.right()}, {a, armhole.left()}));
    setup.document.add(Seam::between({b, sleeve.right()}, {b, sleeve.left()}));
    setup.document.add(Seam::between({a, armhole.bottom()}, {b, sleeve.top()}));
    sewnTogether(setup, made, gap, {round(150, 0, 0), round(level, 0, 0)});
    for (const double end : {tall / 2.0, -tall / 2.0}) {
        std::vector<Vec3>& line = made.right.emplace_back();
        for (int i = 0; i <= 48; ++i) {
            line.push_back(round(level, 0, 0)({around * (i / 48.0 - 0.5), end}));
        }
    }
    return made;
}

// A band sewn round a post, as a waistband round a waist. Stretched it presses on the post, and holds unless the post
// narrows downwards by more than its friction holds; looser than the post it falls.
Case band(double narrowing,
          double size,
          double particles) {
    Case made{.test = "band",
              .group = "slides",
              .title = "Band stays up on a post",
              .label =
                  (narrowing == 0.0 ? std::string("straight") : words("narrows %.0f°", narrowing)) + (size < 1.0 ? ", tight" : ", loose"),
              .name = (narrowing == 0.0 ? std::string("straight post, ") : words("narrowing by %.0f degrees, ", narrowing)) +
                      (size < 1.0 ? "a band 5 % tight sewn round it" : "a band 10 % loose sewn round it"),
              .particles = particles,
              .properties = {Property::Friction, Property::Stretch, Property::OnBody},
              .added = "2026-12-23 11:30"};
    constexpr double height = 5.0;
    constexpr double radius = 14.0;
    constexpr double level = 100.0;
    constexpr double half = 20.0;
    const double steep = narrowing * pi / 180.0;
    const double wider = half * std::tan(steep);
    Setup setup;
    setup.body = tests::limb({0, level - half, 0}, {0, level + half, 0}, radius - wider, radius + wider, 48);
    const double around = 2.0 * pi * (radius + 0.3) * size;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> rect;
    const PanelId panel = setup.sheet(around, height, fabric, particles, {}, &rect);
    const double round = std::max(radius + 0.3 + height / 2.0 * std::tan(steep), around / (2.0 * pi)) + 0.2;
    setup.bent[0] = [=](Vec2 at) {
        const double angle = at.x / around * 2.0 * pi * 0.985;
        return Vec3{round * std::sin(angle), level + at.y, round * std::cos(angle)};
    };
    setup.document.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    Bench bench(setup, made, 90);
    // Until its seam is shut nothing holds it: its way counts from there.
    constexpr double shows = 10.0;
    constexpr double seconds = 3.0;
    double shutAt = 0.0;
    double from = level;
    double went = seconds;
    double dashed = 0.0;
    for (int i = 0; i < 180 && level - bench.middleOf(0).y < 40.0; ++i) {
        bench.step();
        const double now = bench.middleOf(0).y;
        if (shutAt == 0.0) {
            dashed = std::max(dashed, level - now - wayOf(gravity, bench.seconds()));
        }
        if (shutAt == 0.0 && bench.widestStitch() < 0.2) {
            shutAt = bench.seconds(), from = now;
        }
        if (shutAt > 0.0 && went == seconds && from - now >= shows) {
            went = bench.seconds() - shutAt;
        }
    }
    const bool holds = size < 1.0 && std::tan(steep) <= Fabric{}.friction;
    if (holds) {
        made.says =
            "The band is sewn shut round the post and presses on it. Friction should hold it where it is when its seam is shut, and until then it should not go down faster than it would fall.";
        made.asked.push_back({"way it slips once its seam is shut", 0, from - bench.middleOf(0).y, 1, "cm"});
        // Within these few steps cloth that falls goes 1 cm, so half as much more is a lot.
        made.asked.push_back({"way it was further down than cloth that falls, before its seam was shut", 0, dashed, 0.5, "cm"});
    } else {
        // Where friction does not hold it, what presses on it pushes it down as well: it is no slower than its weight
        // makes it on so steep a skin.
        const double right = std::sqrt(2.0 * shows / (gravity * std::cos(steep) * std::cos(steep)));
        made.says =
            "The band is sewn shut round the post. Friction cannot hold it, so it should be 10 cm lower at once, as fast as cloth falls.";
        made.asked.push_back({"seconds from when its seam is shut until it is 10 cm down, at most", right, went, 0.15, "s", true});
    }
    std::vector<Vec3> ring;
    for (int i = 0; i <= 48; ++i) {
        ring.push_back({(round + 0.3) * std::sin(i * pi / 24.0), level - (holds ? 0.0 : 10.0), (round + 0.3) * std::cos(i * pi / 24.0)});
    }
    made.right.push_back(std::move(ring));
    return made;
}

// How long a flat piece is along its width now, over all its cloth: what each triangle is long now for what was 1 cm of
// it. Cloth that is folded keeps it, and cloth that is squeezed does not. `up` asks along its height.
double lengthNow(const Bench& bench,
                 uint32_t panel,
                 double cut,
                 bool up = false) {
    double all = 0.0;
    double now = 0.0;
    for (const auto& t : bench.mesh().panels[panel].triangles) {
        const Vec2 a = bench.flat()[panel][t[0]];
        const Vec2 u = bench.flat()[panel][t[1]] - a;
        const Vec2 v = bench.flat()[panel][t[2]] - a;
        const Vec3 at = bench.at(panel)[t[0]];
        const Vec3 x = bench.at(panel)[t[1]] - at;
        const Vec3 y = bench.at(panel)[t[2]] - at;
        all += u.x * v.y - u.y * v.x;
        now += up ? length(y * u.x - x * v.x) : length(x * v.y - y * u.y);
    }
    return cut * now / all;
}

// Cloth that is pushed together has to go somewhere: it keeps its length and bends. A strip starts pushed
// together between its two ends, which are held, uneven by 1 mm, as cloth always is. It sags in one bow, whose depth its
// length alone gives.
Case pushedTogether(double part,
                    double particles) {
    Case made{
        .test = "wrinkles",
        .group = "wrinkles",
        .title = "Strip pushed together",
        .label = words("by %.0f %%", part * 100.0),
        .name = words("a strip pushed together by %.0f %%", part * 100.0),
        .particles = particles,
        .properties = {Property::Stretch, Property::Weight},
        .added = "2026-12-22 23:00",
        .says =
            "The two ends of the strip are held closer together than it is long. It should sag in one bow as deep as the dashed line and keep its length, not shrink."};
    constexpr double wide = 10.0;
    constexpr double tall = 30.0;
    constexpr double level = 100.0;
    Setup setup;
    setup.sheet(tall, wide, setup.document.add(Fabric{}), particles, {});
    setup.bent.back() = [=](Vec2 at) { return Vec3{at.x * (1.0 - part), level - 0.1 * std::cos(pi * at.x / tall), -at.y}; };
    Bench bench(setup, made, 240);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (std::abs(bench.flat()[0][i].x) > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(240);
    double lowest = level;
    for (const Vec3& each : bench.at(0)) {
        lowest = std::min(lowest, each.y);
    }
    made.asked.push_back({"length along the strip", tall, lengthNow(bench, 0, tall), 0.5, "cm"});
    // A thread as long hangs in y = a cosh(x / a), and `half` = a sinh(span / 2a) of it are on each side.
    const double span = tall * (1.0 - part);
    double few = 1.0;
    double many = 1000.0;
    for (int i = 0; i < 60; ++i) {
        const double a = std::sqrt(few * many);
        (2.0 * a * std::sinh(span / (2.0 * a)) > tall ? few : many) = a;
    }
    const double a = few;
    const double deep = a * (std::cosh(span / (2.0 * a)) - 1.0);
    made.asked.push_back({"depth of the bow", deep, level - lowest, 0.5, "cm"});
    std::vector<Vec3>& line = made.right.emplace_back();
    for (int i = 0; i <= 24; ++i) {
        const double x = span * (i / 24.0 - 0.5);
        line.push_back({x, level - deep + a * (std::cosh(x / a) - 1.0), wide / 2.0});
    }
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A sheet held at all four sides, pulled longer one way and pushed together the other: it folds along the pull. Few wide
// folds bend the cloth less, many narrow ones lengthen it less at its held ends. The two are least together when a fold
// and the hollow beside it are 2 sqrt(pi) (stiffness / pull)^(1/4) sqrt(length) wide (Cerda and Mahadevan, 2003).
Case pulledTight(double stiffness,
                 double particles) {
    Case made{
        .test = "wrinkles",
        .group = "wrinkles",
        .title = "Folds in a tight sheet",
        .label = words("stiffness %.0f", stiffness),
        .name = words("folds in a sheet pulled tight and pushed together, stiffness %.0f", stiffness),
        .particles = particles,
        .properties = {Property::Stiffness, Property::Stretch},
        .added = "2026-12-23 11:30",
        .says =
            "The sheet is held at its four sides, pulled 10 % longer up and down, and pushed together by 5 % from the sides. It should fold up and down, in as many folds as its stiffness and the pull say."};
    constexpr double wide = 48.0;
    constexpr double tall = 40.0;
    constexpr double longer = 0.1;
    constexpr double closer = 0.05;
    Setup setup;
    setup.sheet(wide, tall,
                setup.document.add(Fabric{
                    .name = "gives lengthwise", .stiffnessWarp = stiffness, .stiffnessWeft = stiffness, .stretchWarp = longer * 100.0}),
                particles, {});
    // Uneven by 1 mm, in no order that would give the number of folds away.
    setup.bent.back() = [=](Vec2 at) {
        double bump = 0.0;
        for (const double waves : {1.0, 2.3, 3.7, 4.9, 6.1, 7.3, 8.9}) {
            bump += 0.03 * std::sin(waves * (2.0 * pi * at.x / wide + waves));
        }
        const double inside = std::cos(pi * at.x / wide) * std::cos(pi * at.y / tall);
        return Vec3{at.x * (1.0 - closer), 100.0 + at.y * (1.0 + longer), bump * inside};
    };
    Bench bench(setup, made, 300);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (std::abs(bench.flat()[0][i].x) > wide / 2.0 - 0.01 || std::abs(bench.flat()[0][i].y) > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    const std::vector<Vec3> began = bench.at(0);
    bench.step(300);
    // Half way up, from one side to the other: each time the cloth goes from one side of the flat sheet to the other
    // counts as half a fold, if it then stands out by a fifth of the highest at least.
    std::vector<std::pair<double, double>> across;
    double most = 0.0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (std::abs(bench.flat()[0][i].y) < 0.6 * particles) {
            across.emplace_back(bench.at(0)[i].x, bench.at(0)[i].z), most = std::max(most, std::abs(bench.at(0)[i].z));
            // Cloth that has left the frame it is held in has no folds to count.
            if (length(bench.at(0)[i] - began[i]) > tall) {
                across.clear(), most = 0.0;
                break;
            }
        }
    }
    std::ranges::sort(across);
    int halves = 0;
    double side = 0.0;
    for (const auto& [x, z] : across) {
        if (std::abs(z) > 0.2 * most && z * side <= 0.0) {
            side = z, ++halves;
        }
    }
    constexpr double pull = 98.0665;  // N/m: 100 gf for each cm, for which the fabric gives its 10 %
    const double fold = 2.0 * std::sqrt(pi) * std::pow(stiffness * 1e-6 / pull, 0.25) * std::sqrt(tall * 0.01) * 100.0;
    const double folds = wide / fold;
    // One fold more or less costs the cloth hardly any more to bend and to stretch.
    made.asked.push_back({.what = "folds side by side, one more or less is as good",
                          .right = folds,
                          .got = halves / 2.0,
                          .halfAt = 0.25 * folds,
                          .unit = "",
                          .within = 1.0});
    // Of a wave: its length is (pi x height / width)^2 longer than its width. So the fewer folds it has, the higher they are.
    const double high = fold / pi * std::sqrt(closer);
    const double itsHigh = halves == 0 ? high : wide / (halves / 2.0) / pi * std::sqrt(closer);
    made.asked.push_back({"height of the highest fold, for as many as it has", itsHigh * 10.0, most * 10.0, 0.4 * high * 10.0, "mm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    // Which way the first fold goes is as good as the other: the line has it as the cloth does.
    const auto wave = [&](double x) { return high * std::sin(2.0 * pi * (x / (1.0 - closer) + wide / 2.0) / fold); };
    double alike = 0.0;
    for (const auto& [x, z] : across) {
        alike += z * wave(x);
    }
    std::vector<Vec3>& line = made.right.emplace_back();
    for (int i = 0; i <= 120; ++i) {
        const double x = wide * (1.0 - closer) * (i / 120.0 - 0.5);
        line.push_back({x, 100.0, alike < 0.0 ? -wave(x) : wave(x)});
    }
    return made;
}

// A strip sewn by its long edge to an edge half or a third as long, as a ruffle is: the seam draws it together, and what
// is too long for the seam has to stand in waves.
Case ruffle(double times,
            double particles) {
    Case made{
        .test = "wrinkles",
        .group = "wrinkles",
        .title = "Ruffle",
        .label = words("× %.0f", times),
        .name = words("a ruffle %.0f times as long as its seam", times),
        .particles = particles,
        .properties = {Property::Seam, Property::OnItself},
        .added = "2026-12-22 23:00",
        .says =
            "The lower strip is " + words("%.0f", times) +
            " times as long as the edge it is sewn to. The seam should shut, and the strip should hang down from it in waves that keep its length and do not go through each other."};
    constexpr double side = 16.0;
    constexpr double tall = 7.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> held;
    OpRef<Rect> hung;
    const PanelId a = setup.sheet(side, 4, fabric, particles, {{0, 102, 0}, {1, 0, 0}, {0, 1, 0}}, &held);
    const PanelId b = setup.sheet(side * times, tall, fabric, particles, {}, &hung);
    // Flat, but for a bump of 1 mm.
    setup.bent.back() = [=](Vec2 at) {
        return Vec3{at.x, 99.0 - tall / 2.0 + at.y, 0.1 * std::sin(at.x * 1.7) * std::sin(at.x * 0.6 + 1.0)};
    };
    setup.pinned = {0};
    setup.document.add(Seam::between({a, held.bottom()}, {b, hung.top()}));
    Bench bench(setup, made, 360);
    bench.step(360);
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    // Along its free edge: at the seam it cannot fold finer than its particles are.
    std::vector<std::pair<double, uint32_t>> edge;
    for (uint32_t i = 0; i < bench.at(1).size(); ++i) {
        if (bench.flat()[1][i].y < -tall / 2.0 + 0.01) {
            edge.emplace_back(bench.flat()[1][i].x, i);
        }
    }
    std::ranges::sort(edge);
    double way = 0.0;
    for (std::size_t i = 1; i < edge.size(); ++i) {
        way += length(bench.at(1)[edge[i].second] - bench.at(1)[edge[i - 1].second]);
    }
    made.asked.push_back({"length of its free edge", side * times, way, 0.05 * side * times, "cm"});
    double highest = -1e9;
    for (const auto& [along, i] : edge) {
        highest = std::max(highest, bench.at(1)[i].y);
    }
    made.asked.push_back({"how far its free edge stands above the seam", 0, std::max(0.0, highest - 100.0), 1, "cm"});
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A sleeve on an arm, its two ends held closer together than it is long, as when it is pushed up: it lies in folds.
Case pushedUp(double particles) {
    Case made{
        .test = "wrinkles",
        .group = "wrinkles",
        .title = "Sleeve pushed up an arm",
        .name = "a sleeve pushed up an arm by 20 %",
        .particles = particles,
        .properties = {Property::OnItself, Property::OnBody},
        .added = "2026-12-22 23:00",
        .says =
            "The two ends of the sleeve are held closer together than it is long, as when it is pushed up. It should fold round the arm and keep its length, with no cloth through cloth and no skin showing."};
    constexpr double arm = 4.0;
    constexpr double inner = arm + 1.5;
    constexpr double tall = 24.0;
    constexpr double around = 2.0 * pi * inner;
    constexpr double part = 0.2;
    Setup setup;
    setup.body = tests::limb({-20, 100, 0}, {20, 100, 0}, arm, arm, 48);
    OpRef<Rect> rect;
    const PanelId panel = setup.sheet(around, tall, setup.document.add(Fabric{}), particles, {}, &rect);
    setup.bent.back() = [=](Vec2 at) {
        const double angle = at.x / inner;
        const double out = inner + 0.1 * std::cos(pi * at.y / tall) * (1.0 + std::sin(at.y * 1.3));
        return Vec3{at.y * (1.0 - part), 100.0 + out * std::cos(angle), out * std::sin(angle)};
    };
    setup.document.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    Bench bench(setup, made, 300);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (std::abs(bench.flat()[0][i].y) > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(300);
    made.asked.push_back({"length of the sleeve along the arm", tall, lengthNow(bench, 0, tall, true), 0.05 * tall, "cm"});
    askCrossings(made, bench);
    made.asked.push_back({"triangles the skin shows through", 0, static_cast<double>(bench.skinThrough()), 1, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A sheet is sewn by its left edge to its right one and falls on the floor: a loop that lies flat, one layer on the other.
Case flatLoop(double particles) {
    Case made{
        .test = "layers",
        .group = "layers",
        .title = "Loop dropped on the floor",
        .name = "a loop of cloth dropped on the floor",
        .particles = particles,
        .properties = {Property::OnItself},
        .added = "2026-12-22 23:00",
        .says =
            "The left edge of the sheet is sewn to its right edge, and the loop falls on the floor. Its upper half should come to lie on its lower half, not in it."};
    constexpr double around = 40.0;
    constexpr double wide = 14.0;
    constexpr double round = around / (2.0 * pi);
    Setup setup;
    setup.ground = true;
    OpRef<Rect> rect;
    const PanelId panel = setup.sheet(around, wide, setup.document.add(Fabric{}), particles, {}, &rect);
    setup.bent.back() = [=](Vec2 at) {
        const double angle = at.x / around * 2.0 * pi * 0.95;
        return Vec3{(round + 0.3) * std::cos(angle), round + 2.0 + (round + 0.3) * std::sin(angle), -at.y};
    };
    setup.document.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    Bench bench(setup, made, 300, 2 * framesShown);
    bench.step(300);
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    // The upper and the lower half as they started, over the middle of the loop: which one lies on the other now.
    double upper = 0.0;
    double lower = 0.0;
    int above = 0;
    int below = 0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const double quarter = bench.flat()[0][i].x / around;
        if (std::abs(quarter - 0.25) < 0.1) {
            upper += bench.at(0)[i].y, ++above;
        }
        if (std::abs(quarter + 0.25) < 0.1) {
            lower += bench.at(0)[i].y, ++below;
        }
    }
    made.asked.push_back(
        {"distance between the halves over the middle", Fabric{}.thickness * 10.0, (upper / above - lower / below) * 10.0, 0.25, "mm"});
    askCrossings(made, bench);
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A tight band is drawn shut over a loose tube that hangs on a post, as a waistband over a shirt that is tucked in.
Case bandOver(double spare,
              double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Tight band over a loose tube",
        .label = words("%.0f cm to spare", spare),
        .name = words("a tight band drawn shut over a tube with %.0f cm to spare", spare),
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnBody, Property::Seam},
        .added = "2026-12-22 23:00",
        .says =
            "A tube of cloth, " + words("%.0f", spare) +
            " cm wider than the post, hangs on it, held at its top. A band 5 % tighter than the post is sewn shut over it, as a waistband over a shirt. The band should shut and hold, and the tube should stay under it in folds."};
    constexpr double post = 9.0;
    constexpr double height = 4.0;
    constexpr double tall = 26.0;
    constexpr double level = 100.0;
    Setup setup;
    setup.body = tests::limb({0, 70, 0}, {0, 130, 0}, post, post, 48);
    const double tube = post + 0.3 + spare;
    const double tight = 0.95 * (post + 0.3);
    const double start = tube + 1.0;
    OpRef<Rect> shirt;
    OpRef<Rect> waist;
    const PanelId a = setup.sheet(2.0 * pi * tube, tall, setup.document.add(shirting()), particles, {}, &shirt);
    setup.bent.back() = [=](Vec2 at) { return Vec3{tube * std::sin(at.x / tube), level + at.y, tube * std::cos(at.x / tube)}; };
    const PanelId b = setup.sheet(2.0 * pi * tight, height, setup.document.add(Fabric{}), particles, {}, &waist);
    setup.bent.back() = [=](Vec2 at) { return Vec3{start * std::sin(at.x / start), level + at.y, start * std::cos(at.x / start)}; };
    setup.document.add(Seam::between({a, shirt.right()}, {a, shirt.left()}));
    setup.document.add(Seam::between({b, waist.right()}, {b, waist.left()}));
    constexpr int steps = 240;
    Bench bench(setup, made, steps);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    askSewnOver(made, bench, 2.0 * pi * (start - tight), steps);
    // Soon shut, at rest and with no crossing is worth nothing to a band that ended under the tube: these are shown alone.
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    for (Asked& each : made.asked) {
        each.onTheWay = true;
    }
    made.asked.push_back({"widest gap in the band's seam", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    // A band that has gone through the tube whole crosses nothing any more: so it is looked at from outside.
    askCovered(made, bench, "part of the band that is under the tube", {1}, {0},
               [](Vec3 place) { return normalized(Vec3{place.x, 0, place.z}); });
    made.asked.push_back({"way the band slipped, up or down", 0, std::abs(level - bench.middleOf(1).y), 1, "cm"});
    return made;
}

// Sheets fall edge on: as fast as their weight and the solver's air let them, whether one falls alone or five side by side.
Case fallingFar(int sheets,
                double particles) {
    Case made{
        .test = "fast",
        .group = "falls",
        .title = "Sheets fall 2 m",
        .label = sheets == 1 ? "1 sheet" : std::to_string(sheets) + " sheets",
        .name = sheets == 1 ? "a sheet falls 2 m" : std::to_string(sheets) + " sheets 5 mm apart fall 2 m",
        .particles = particles,
        .properties = sheets == 1 ? Properties{Property::Weight} : Properties{Property::Weight, Property::OnCloth},
        .added = "2026-12-22 23:00",
        .says = std::string(sheets == 1 ? "A sheet falls" : "Sheets hang close side by side and fall together") +
                ", edge first, with nothing in the way. After 0.75 s it should be where the dashed square is, as fast as anything falls."};
    constexpr double seconds = 0.75;
    constexpr double side = 16.0;
    const double way = wayOf(gravity, seconds);
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    for (int i = 0; i < sheets; ++i) {
        setup.sheet(side, side, fabric, particles, {{0, 300, 0.5 * i}, {1, 0, 0}, {0, 1, 0}});
    }
    constexpr int steps = 45;
    Bench bench(setup, made, steps);
    const auto inside = static_cast<uint32_t>(sheets / 2);
    const Vec3 from = bench.middleOf(inside);
    bench.step(steps - 6);
    const double before = bench.middleOf(inside).y;
    bench.step(6);
    made.asked.push_back({"way fallen in 0.75 s", way, from.y - bench.middleOf(inside).y, way * 0.01, "cm"});
    const double speed = speedOf(gravity, seconds - 0.05);
    made.asked.push_back({"speed at the end", speed, (before - bench.middleOf(inside).y) * 10.0, speed * 0.01, "cm/s"});
    askCrossings(made, bench);
    made.right.push_back(outline({from - Vec3{0, way, 0}, {1, 0, 0}, {0, 1, 0}}, side, side));
    return made;
}

// By how much the side of a triangle that is pulled longest is longer than it was cut, in %.
double longestSide(const Bench& bench,
                   uint32_t panel) {
    double most = 0.0;
    for (const auto& t : bench.mesh().panels[panel].triangles) {
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t a = t[k];
            const uint32_t b = t[(k + 1) % 3];
            const Vec2 cut = bench.flat()[panel][b] - bench.flat()[panel][a];
            most = std::max(most, 100.0 * (length(bench.at(panel)[b] - bench.at(panel)[a]) / std::hypot(cut.x, cut.y) - 1.0));
        }
    }
    return most;
}

// A hand draws a sheet along a longer one that is held flat: it comes along as fast as the hand goes, bent and trailing
// as it likes. The hand keeps 1 cm above the cloth under it, as cloth beside a hand is let through other cloth.
Case drawnOver(double speed,
               double particles) {
    Case made{
        .test = "fast",
        .group = "layers",
        .title = "Sheet drawn over cloth",
        .label = words("%.0f cm/s", speed),
        .name = words("a sheet drawn over cloth at %.0f cm/s", speed),
        .particles = particles,
        .properties = {Property::Hand, Property::Stretch, Property::OnCloth},
        .added = "2026-12-22 23:00",
        .says =
            "A hand pulls the short sheet by the middle of its front edge over the long one, which is held, 1 cm above it and at " +
            words("%.0f", speed) +
            " cm/s. The sheet may bend and trail, but it should come along as fast as the hand, hardly stretch, and stay on top of the other."};
    constexpr double way = 90.0;
    constexpr double length = 16.0;
    constexpr double lifted = 1.0;
    constexpr int faster = 6;  // steps in which the hand gathers its speed: at once, it would tear at the cloth
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.sheet(130, 24, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.sheet(length, 12, fabric, particles, {{-52, 100.15, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.pinned = {0};
    const int moving = static_cast<int>(std::lround(way / speed * 60.0)) + faster / 2;
    Bench bench(setup, made, 120 + moving, 2 * framesShown);
    bench.step(30);
    const uint32_t point = bench.nearest(1, {-52 + length / 2.0, 100.15, 0});
    const Vec3 from = bench.at(1)[point];
    bench.hold(static_cast<int>(made.panels[1] + point));
    double before = 0.0;
    double led = 0.0;
    double stretched = 0.0;
    const int last = moving / 3;
    for (int i = 1; i <= moving; ++i) {
        if (i == moving - last + 1) {
            before = bench.middleOf(1).x;
        }
        led = std::min(way, led + speed / 60.0 * std::min(1.0, (i - 0.5) / faster));
        bench.lead(1, point, from + Vec3{led, lifted * std::min(1.0, 6.0 * i / moving), 0});
        bench.step();
        stretched = std::max(stretched, longestSide(bench, 1));
    }
    // It sways a little behind the hand.
    made.asked.push_back({.what = "speed of the sheet over the last third of the way",
                          .right = speed,
                          .got = (bench.middleOf(1).x - before) / last * 60.0,
                          .halfAt = speed * 0.1,
                          .unit = "cm/s",
                          .within = speed * 0.05});
    // Cloth gives a little beside the hand, where one place of it carries the whole pull.
    made.asked.push_back({"most a triangle's side was stretched on the way, at most", 10, stretched, 10, "%", true});
    // Beside the hand cloth may go through cloth while it is held. It stops, lets go, and a second later none does.
    bench.step(30);
    bench.letGo();
    bench.hold(-1);
    bench.step(60);
    made.asked.push_back({"crossings 1 s after the hand let go", 0, static_cast<double>(bench.crossings()), 5, ""});
    // Cloth that is under the other whole crosses nothing.
    made.asked.push_back({"part of the sheet that is under the other", 0,
                          100.0 * static_cast<double>(std::ranges::count_if(bench.at(1), [](const Vec3& each) { return each.y < 99.95; })) /
                              static_cast<double>(bench.at(1).size()),
                          5, "%"});
    return made;
}

// What happens elsewhere that a sheet at rest has nothing to do with.
enum class Elsewhere : uint8_t { SeamCannotShut, HandLetsGo };

// A sheet lies on a ball, at rest. A metre away a seam between two held pieces cannot shut and waits, or a hand
// lets go of other cloth: the sheet must not notice.
Case atRest(Elsewhere what,
            double particles) {
    const std::string happens = what == Elsewhere::SeamCannotShut
                                    ? "a seam elsewhere joins two held pieces, which it cannot move, for 3 s. It stays open"
                                    : "a hand elsewhere lets go";
    Case made{.test = "rest",
              .group = "alone",
              .title = "Lies still while others move",
              .label = what == Elsewhere::SeamCannotShut ? "seam cannot shut" : "hand lets go",
              .name = "a sheet at rest on a ball while " + happens,
              .particles = particles,
              .properties = {Property::Rest, Property::OnBody},
              .added = "2026-12-22 23:00",
              .says = "The sheet has come to rest on the ball. Then " + happens + ". The sheet should not move at all."};
    constexpr double radius = 8.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.body = tests::limb({0, 100, 0}, {0, 100, 0}, radius, radius, 48);
    setup.sheet(26, 26, fabric, particles, {{0.3, 100 + radius + 0.6, 0.2}, {1, 0, 0}, {0, 0, -1}});
    if (what == Elsewhere::SeamCannotShut) {
        OpRef<Rect> left;
        OpRef<Rect> right;
        const PanelId a = setup.sheet(6, 10, fabric, particles, {{94, 100, 0}, {1, 0, 0}, {0, 1, 0}}, &left);
        const PanelId b = setup.sheet(6, 10, fabric, particles, {{106, 100, 0}, {1, 0, 0}, {0, 1, 0}}, &right);
        setup.document.add(Seam::between({a, left.right()}, {b, right.left()}));
        setup.pinned = {1, 2};
    }
    if (what == Elsewhere::HandLetsGo) {
        setup.sheet(12, 12, fabric, particles, {{100, 100, 0}, {1, 0, 0}, {0, 1, 0}});
    }
    Bench bench(setup, made, 480);
    double heldMoved = 0.0;
    if (what == Elsewhere::SeamCannotShut) {
        const std::array<std::vector<Vec3>, 2> began{bench.at(1), bench.at(2)};
        bench.step(180);
        for (uint32_t p = 0; p < 2; ++p) {
            for (std::size_t i = 0; i < began[p].size(); ++i) {
                heldMoved = std::max(heldMoved, length(bench.at(p + 1)[i] - began[p][i]));
            }
        }
    } else {
        for (uint32_t i = 0; i < bench.at(1).size(); ++i) {
            if (bench.at(1)[i].y > 105.9) {
                bench.pin(1, i);
            }
        }
        const uint32_t point = bench.nearest(1, {100, 94, 0});
        const Vec3 from = bench.at(1)[point];
        bench.hold(static_cast<int>(made.panels[1] + point));
        for (int i = 1; i <= 300; ++i) {
            bench.lead(1, point, from + Vec3{0, 0, 6.0 * std::min(1.0, i / 60.0)});
            bench.step();
        }
        bench.letGo();
        bench.hold(-1);
    }
    const std::vector<Vec3> lay = bench.at(0);
    double farthest = 0.0;
    double fastest = 0.0;
    for (int i = 0; i < 120; ++i) {
        const std::vector<Vec3> before = bench.at(0);
        bench.step();
        for (std::size_t p = 0; p < lay.size(); ++p) {
            farthest = std::max(farthest, length(bench.at(0)[p] - lay[p]));
            fastest = std::max(fastest, length(bench.at(0)[p] - before[p]) * 60.0);
        }
    }
    made.asked.push_back({"way the sheet moved in the 2 s after", 0, farthest * 10.0, 3, "mm"});
    made.asked.push_back({"its highest speed in them", 0, fastest, 3, "cm/s"});
    if (what == Elsewhere::SeamCannotShut) {
        made.asked.push_back({"way the held pieces moved", 0, heldMoved * 10.0, openStitch, "mm"});
    }
    return made;
}

Fabric asStiffAs(double stiffness) {
    return Fabric{.name = words("stiffness %.0f", stiffness), .stiffnessWarp = stiffness, .stiffnessWeft = stiffness};
}

void askAtRest(Case& made,
               const Bench& bench) {
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
}

void showLine(Case& made,
              const std::vector<Vec3>& line,
              const std::function<Vec3(Vec3)>& place) {
    std::vector<Vec3>& shown = made.right.emplace_back();
    for (std::size_t i = 0; i < line.size(); i += 50) {
        shown.push_back(place(line[i]));
    }
}

// How far a place went to and fro in the steps from `first` up to `last`.
double rangeOf(const std::vector<Vec3>& way,
               std::size_t first,
               std::size_t last) {
    Vec3 low = way[first];
    Vec3 high = low;
    for (std::size_t i = first; i < last; ++i) {
        low = {std::min(low.x, way[i].x), std::min(low.y, way[i].y), std::min(low.z, way[i].z)};
        high = {std::max(high.x, way[i].x), std::max(high.y, way[i].y), std::max(high.z, way[i].z)};
    }
    return length(high - low);
}

// A crease that is bent back, the other way than it was pressed, and let go: it goes back to its own angle, as a pressed
// trouser crease does when the leg is bent against it. A solver that takes the fold for one that went all the way round
// pushes it on, shut on its wrong side.
Case creaseBentBack(double angle,
                    double back,
                    double particles) {
    Case made{
        .test = "fold",
        .group = "folds",
        .title = "Crease bent back returns",
        .label = words("%.0f°, ", angle) + words("back %.0f°", back),
        .name = words("a crease of %.0f degrees, ", angle) + words("bent back %.0f degrees and let go", back),
        .particles = particles,
        .properties = {Property::Fold},
        .added = "2026-12-30 19:30",
        .says =
            words("A sheet of card has a crease of %.0f degrees. Its lower half is held still, and its upper half starts ", angle) +
            words(
                "bent %.0f degrees the other way. Let go, it should turn back the way it came and stand at the crease's angle, as dashed.",
                back)};
    constexpr double width = 16.0;
    constexpr double tall = 5.0;
    Setup setup;
    const FabricId fabric = setup.document.add(asStiffAs(1000.0));
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(width, 2.0 * tall, fabric, particles, {}, &rect);
    setup.document.add(
        sheet, Crease{.line = lineOnEdges(setup.document, sheet, {rect.left(), 0.5}, {rect.right(), 0.5}).line.line(), .angle = angle});
    const double began = -back * pi / 180.0;
    setup.bent.back() = [=](Vec2 at) {
        return at.y > 0.0 ? Vec3{at.x, 100.0 + at.y * std::cos(began), at.y * std::sin(began)} : Vec3{at.x, 100.0 + at.y, 0.0};
    };
    Bench bench(setup, made, 240);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y < 0.01) {
            bench.pin(0, i);
        }
    }
    const auto turned = [&] {
        Vec3 facing{};
        for (const auto& t : bench.mesh().panels[0].triangles) {
            if (bench.flat()[0][t[0]].y + bench.flat()[0][t[1]].y + bench.flat()[0][t[2]].y > 0.03) {  // not of the half held still
                facing = facing + cross(bench.at(0)[t[1]] - bench.at(0)[t[0]], bench.at(0)[t[2]] - bench.at(0)[t[0]]);
            }
        }
        return -std::atan2(facing.y, facing.z) * 180.0 / pi;
    };
    // Turning on from where it began it would go through the half that is held, shut on its wrong side.
    bool wentOn = false;
    for (int i = 0; i < 240; ++i) {
        bench.step();
        wentOn = wentOn || turned() < -back - 10.0 || turned() > 170.0;
    }
    made.asked.push_back({"angle of the half that turns", angle, turned(), 10.0, "degrees"});
    made.asked.push_back({"it turned on the wrong way, through the half that is held (1 if so)", 0, wentOn ? 1.0 : 0.0, 0.1, ""});
    askAtRest(made, bench);
    const double turn = angle * pi / 180.0;
    const Vec3 up{0, std::cos(turn), std::sin(turn)};
    made.right.push_back(outline({Vec3{0, 100, 0} + up * (tall / 2.0), {1, 0, 0}, up}, width, tall));
    return made;
}

// The end of a strip held at one end, on its way to rest: from the second half second to a time later it should lose of
// its swing what the damping of its fabric, which works as it bends, and the air take.
void askSwingOut(Case& made,
                 const std::vector<Vec3>& way,
                 double stiffness,
                 double length,
                 int later) {
    constexpr std::size_t half = 30;  // steps
    const double often = 3.516 * std::sqrt(stiffness * 1e-6 / (Fabric{}.weight * 1e-3)) / (length * length * 1e-4) /
                         (2.0 * pi);  // swings a second, without its weight
    // TODO(refactor/solver): what the air takes of a swing is not in this answer yet. It only makes the swing smaller.
    const double fades = pi * Fabric{}.damping / 100.0 * often * often;
    const std::size_t then = half * (1 + 2 * static_cast<std::size_t>(later));
    made.asked.push_back({words("how far its end goes to and fro from %.1f", static_cast<double>(then) / 60.0) +
                              words(" to %.1f s, at most", static_cast<double>(then + half) / 60.0),
                          rangeOf(way, half, 2 * half) * std::exp(-fades * later), rangeOf(way, then, then + half), 0.5, "cm", true});
}

// A strip stuck out over an edge so far that it hangs down steeply, where the short beam of `drooping` says nothing any
// more. In one piece, or sewn together half way: a seam bends no easier than the cloth beside it.
Case bentFar(double stiffness,
             double times,
             bool sewn,
             double particles) {
    const double bend = bendOf(stiffness, Fabric{}.weight);
    const double length = times * std::cbrt(bend);
    Case made{
        .test = sewn ? "joined" : "stiffness",
        .group = "bends",
        .title = sewn ? "Sewn strip bends as one" : "Strip bends over an edge",
        .label = sewn ? std::string() : words("%.0f, ", stiffness) + words("%.1f cm", length),
        .name = words(sewn ? "%.1f cm over an edge, a seam half way" : "%.1f cm over an edge, bent far", length) +
                words(", stiffness %.0f", stiffness),
        .particles = particles,
        .properties = sewn ? Properties{Property::Stiffness, Property::Seam} : Properties{Property::Stiffness, Property::Damping},
        .added = "2026-12-23 02:00",
        .says =
            sewn
                ? "Two pieces are sewn into one strip, which sticks out over an edge. It should bend evenly down to the dashed line, as a strip in one piece does. It should not bend sharply at its seam."
                : "A strip sticks out so far over an edge that it hangs down steeply. It should come to lie on the dashed line, whatever the size of its particles, and soon stop swinging."};
    constexpr double held = 6.0;
    constexpr double wide = 8.0;
    const double first = sewn ? length / 2.0 : length;
    Setup setup;
    const FabricId fabric = setup.document.add(asStiffAs(stiffness));
    OpRef<Rect> inner;
    OpRef<Rect> outer;
    const PanelId a = setup.sheet(held + first, wide, fabric, particles, {{(first - held) / 2.0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &inner);
    if (sewn) {
        const PanelId b =
            setup.sheet(length - first, wide, fabric, particles, {{(length + first) / 2.0 + 0.05, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &outer);
        setup.document.add(Seam::between({a, inner.right()}, {b, outer.left()}));
    }
    rowOnTheLine(setup, a, {inner.bottom(), held / (held + first)}, {inner.top(), first / (held + first)});
    Bench bench(setup, made, 480);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].x < 0.01) {
            bench.pin(0, i);
        }
    }
    const uint32_t last = sewn ? 1 : 0;
    const double most = std::ranges::max(bench.flat()[last], {}, &Vec2::x).x;
    const auto end = [&] {
        Vec3 sum{};
        int ends = 0;
        for (uint32_t i = 0; i < bench.at(last).size(); ++i) {
            if (bench.flat()[last][i].x > most - 0.01) {
                sum = sum + bench.at(last)[i], ++ends;
            }
        }
        return sum * (1.0 / ends) - Vec3{0, 100, 0};
    };
    std::vector<Vec3> way{end()};
    for (int i = 0; i < 480; ++i) {
        bench.step(), way.push_back(end());
    }
    const std::vector<Vec3> line = bentLine(bend, length, 0);
    std::vector<std::pair<double, Vec3>> strip;
    for (uint32_t p = 0; p <= last; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            strip.emplace_back(bench.flat()[p][i].x + (p ? (length + first) / 2.0 : (first - held) / 2.0),
                               bench.at(p)[i] - Vec3{0, 100, 0});
        }
    }
    std::erase_if(strip, [](const auto& each) { return each.first < 0.0; });
    askOnLine(made, "furthest it is from the dashed line", line, length, strip);
    if (!sewn) {
        askSwingOut(made, way, stiffness, length, 1);
    }
    askAtRest(made, bench);
    showLine(made, line, [&](Vec3 at) { return at + Vec3{0, 100, wide / 2.0}; });
    return made;
}

// Cloth ten times as stiff along its warp as along its weft: two strips of it over an edge, one cut each way.
Case bothWays(double particles) {
    Case made{
        .test = "stiffness",
        .group = "bends",
        .title = "Stiff one way, soft the other",
        .name = "one cloth cut along its warp and along its weft",
        .particles = particles,
        .properties = {Property::Stiffness},
        .added = "2026-12-23 02:00",
        .says =
            "Two strips of one cloth stick out 8 cm over an edge. It is ten times as stiff along its warp as along its weft, so the strip cut along the weft should hang down much further. Each should lie on its dashed line."};
    constexpr double held = 6.0;
    constexpr double over = 8.0;
    constexpr double wide = 8.0;
    constexpr double beside = 12.0;
    constexpr double warp = 200.0;
    constexpr double weft = 20.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "stiff warp", .stiffnessWarp = warp, .stiffnessWeft = weft});
    OpRef<Rect> lengthwise;
    OpRef<Rect> across;
    const PanelId weftStrip =
        setup.sheet(held + over, wide, fabric, particles, {{(over - held) / 2.0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &lengthwise);
    const PanelId warpStrip = setup.sheet(wide, held + over, fabric, particles, {{(over - held) / 2.0, 100, beside}, {0, 0, 1}, {1, 0, 0}},
                                          &across);  // the warp runs up a pattern
    rowOnTheLine(setup, weftStrip, {lengthwise.bottom(), held / (held + over)}, {lengthwise.top(), over / (held + over)});
    rowOnTheLine(setup, warpStrip, {across.right(), held / (held + over)}, {across.left(), over / (held + over)});
    Bench bench(setup, made, 480);
    for (uint32_t p = 0; p < 2; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.at(p)[i].x < 0.01) {
                bench.pin(p, i);
            }
        }
    }
    bench.step(480);
    for (uint32_t p = 0; p < 2; ++p) {
        std::vector<std::pair<double, Vec3>> strip;
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (const double along = (p ? bench.flat()[p][i].y : bench.flat()[p][i].x) + (over - held) / 2.0; along >= 0.0) {
                strip.emplace_back(along, bench.at(p)[i] - Vec3{0, 100, 0});
            }
        }
        const std::vector<Vec3> line = bentLine(bendOf(p ? warp : weft, Fabric{}.weight), over, 0);
        askOnLine(made, p ? "furthest the strip along the warp is from its line" : "furthest the strip along the weft is from its line",
                  line, over, strip);
        showLine(made, line, [&](Vec3 at) { return at + Vec3{0, 100, p * beside + wide / 2.0}; });
    }
    askAtRest(made, bench);
    return made;
}

// A strip of card stands on its held end. Up to 1.986 times the cube root of its stiffness beside its weight it can
// stand (Greenhill, 1881); a higher one bends over, the further the higher it is.
Case standing(double times,
              double particles) {
    constexpr double stiffness = 300.0;
    constexpr double held = 4.0;
    constexpr double wide = 8.0;
    const double bend = bendOf(stiffness, Fabric{}.weight);
    const double tall = times * std::cbrt(bend);
    const bool stands = times < 1.986;
    Case made{
        .test = "stiffness",
        .group = "bends",
        .title = "Card stands on its edge",
        .label = words("%.1f cm high", tall),
        .name = words("a strip of card %.1f cm high, held at its foot", tall),
        .particles = particles,
        .properties = stands ? Properties{Property::Stiffness} : Properties{Property::Stiffness, Property::Damping},
        .added = "2026-12-23 02:00",
        .says =
            stands
                ? "The strip starts a little bent. It is short enough to carry its own weight: it should stand up straight and stay so."
                : "The strip is too high to carry its own weight, so it should bend over under it, down to the dashed line, and soon stop swinging."};
    Setup setup;
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(wide, held + tall, setup.document.add(asStiffAs(stiffness)), particles, {}, &rect);
    rowOnTheLine(setup, sheet, {rect.right(), held / (held + tall)}, {rect.left(), tall / (held + tall)});
    setup.bent.back() = [=](Vec2 at) {
        const double up = at.y + (tall - held) / 2.0;
        return Vec3{up > 0.0 ? 0.3 * (up / tall) * (up / tall) : 0.0, 100.0 + up, at.x};
    };
    Bench bench(setup, made, 480);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].y < 100.01) {
            bench.pin(0, i);
        }
    }
    const auto end = [&] {
        Vec3 sum{};
        int ends = 0;
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            if (bench.flat()[0][i].y > (held + tall) / 2.0 - 0.01) {
                sum = sum + bench.at(0)[i], ++ends;
            }
        }
        return sum * (1.0 / ends) - Vec3{0, 100, 0};
    };
    std::vector<Vec3> way{end()};
    for (int i = 0; i < 480; ++i) {
        bench.step(), way.push_back(end());
    }
    const Vec3 top = way.back();
    const std::vector<Vec3> line = bentLine(bend, tall, 90);
    std::vector<std::pair<double, Vec3>> strip;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (const double along = bench.flat()[0][i].y + (tall - held) / 2.0; along >= 0.0) {
            strip.emplace_back(along, Vec3{top.x < 0.0 ? -bench.at(0)[i].x : bench.at(0)[i].x, bench.at(0)[i].y - 100.0, 0});
        }
    }
    askOnLine(made, "furthest it is from the dashed line", line, tall, strip);
    if (!stands) {
        askSwingOut(made, way, stiffness, tall, 2);
    }
    askAtRest(made, bench);
    // Which way it falls is as good as the other.
    showLine(made, line, [&](Vec3 at) { return Vec3{top.x < 0.0 ? -at.x : at.x, 100.0 + at.y, wide / 2.0}; });
    return made;
}

// Card sewn into a ring, in one piece or in two halves as a sleeve or a skirt is: it bends the same everywhere, its seams
// too, so it is round.
Case ringOf(int pieces,
            double particles) {
    Case made{
        .test = "joined",
        .group = "bends",
        .title = "Ring of card is round",
        .label = pieces == 1 ? "1 seam" : "2 seams",
        .name = pieces == 1 ? "a strip of card sewn into a ring" : "two strips of card sewn into a ring",
        .particles = particles,
        .properties = {Property::Stiffness, Property::Seam},
        .added = "2026-12-23 02:00",
        .says =
            std::string(pieces == 1 ? "A strip of card is sewn end to end and stands"
                                    : "Two strips of card are sewn together at both ends and stand") +
            " on a smooth floor: 40 cm round, 5 cm high, stiffness 300, friction 0.05. It should be a round ring, as the dashed one, with no corner where it is sewn."};
    constexpr double around = 40.0;
    constexpr double tall = 5.0;
    constexpr double radius = around / (2.0 * pi);
    Setup setup;
    setup.ground = true;
    Fabric card = asStiffAs(300);
    card.friction = 0.05;
    const FabricId fabric = setup.document.add(card);
    std::vector<PanelId> strips;
    std::vector<OpRef<Rect>> rects(static_cast<std::size_t>(pieces));
    for (int p = 0; p < pieces; ++p) {
        strips.push_back(setup.sheet(around / pieces, tall, fabric, particles, {}, &rects[static_cast<std::size_t>(p)]));
        setup.bent.back() = [=](Vec2 at) {
            const double angle = at.x / radius * 0.98 + 2.0 * pi * p / pieces;  // the seams are 1 % of it open
            return Vec3{radius * std::sin(angle), 0.4 + tall / 2.0 + at.y, radius * std::cos(angle)};
        };
    }
    for (std::size_t p = 0; p < strips.size(); ++p) {
        const std::size_t next = (p + 1) % strips.size();
        setup.document.add(Seam::between({strips[p], rects[p].right()}, {strips[next], rects[next].left()}));
    }
    Bench bench(setup, made, 300);
    bench.step(300);
    // How wide it is across, from every side.
    double narrowest = 1e9;
    double widest = 0.0;
    Vec3 middle{};
    for (uint32_t p = 0; p < strips.size(); ++p) {
        middle = middle + bench.middleOf(p) * (1.0 / pieces);
    }
    for (int turn = 0; turn < 180; ++turn) {
        const Vec3 across{std::cos(turn * pi / 180.0), 0, std::sin(turn * pi / 180.0)};
        double low = 1e9;
        double high = -1e9;
        for (uint32_t p = 0; p < strips.size(); ++p) {
            for (const Vec3& each : bench.at(p)) {
                low = std::min(low, dot(each, across)), high = std::max(high, dot(each, across));
            }
        }
        narrowest = std::min(narrowest, high - low), widest = std::max(widest, high - low);
    }
    made.asked.push_back({"how wide it is where it is widest", 2.0 * radius, widest, 1, "cm"});
    made.asked.push_back({"how wide it is where it is narrowest", 2.0 * radius, narrowest, 1, "cm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askAtRest(made, bench);
    std::vector<Vec3>& ring = made.right.emplace_back();
    for (int i = 0; i <= 72; ++i) {
        ring.push_back({middle.x + radius * std::sin(i * pi / 36.0), tall + 0.4, middle.z + radius * std::cos(i * pi / 36.0)});
    }
    return made;
}

// A hand draws a sheet along, through the air or over a floor, and lets go: the sheet goes on. Its middle goes the way
// of any thrown body from the speed it has then, by its weight, the air and the floor's friction, however it bends.
Case letGo(bool onFloor,
           double speed,
           double particles) {
    Case made{
        .test = "fast",
        .group = onFloor ? "slides" : "falls",
        .title = onFloor ? "Sheet let go on a floor" : "Sheet let go in the air",
        .label = words("%.0f cm/s", speed),
        .name = words(onFloor ? "a sheet let go on a floor at %.0f cm/s" : "a sheet thrown at %.0f cm/s", speed),
        .particles = particles,
        .properties = onFloor ? Properties{Property::Hand, Property::Friction} : Properties{Property::Hand, Property::Weight},
        .added = "2026-12-23 02:00",
        .says =
            "A hand pulls the sheet " + std::string(onFloor ? "over the floor" : "through empty air") +
            " by the middle of its front edge for half a second at " + words("%.0f", speed) + " cm/s and lets go. " +
            (onFloor
                 ? "The sheet should slide on, straight, until friction stops it in the dashed rectangle."
                 : "The middle of the sheet should fly on along the dashed curve, which begins where it is when the hand lets go. The whole sheet should have come with the hand, and it should not stop in the air, stretch or go through itself.")};
    constexpr int led = 30;
    constexpr int faster = 6;  // steps: it is led for so many, and the hand gathers its speed in so many
    const int free = onFloor ? 90 : 24;
    const double level = onFloor ? 0.3 : 200.0;
    Setup setup;
    setup.ground = onFloor;
    setup.sheet(16, 12, setup.document.add(Fabric{}), particles, {{0, level, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, led + free, 2 * framesShown);
    const Vec3 lay = bench.centreOf(0);
    const uint32_t point = bench.nearest(0, {8, level, 0});
    const Vec3 from = bench.at(0)[point];
    bench.hold(static_cast<int>(point));
    double gone = 0.0;
    double stretched = 0.0;
    Vec3 before{};
    // Steps in which its speed is measured. On the floor it comes along straight and evenly, over a tenth of a second. In the
    // air it still swings, so only the last one tells the speed it has. Not the first one after: what is lost there is asked.
    const int measured = onFloor ? 6 : 1;
    for (int i = 1; i <= led; ++i) {
        if (i == led - measured + 1) {
            before = bench.centreOf(0);
        }
        gone += speed / 60.0 * std::min(1.0, (i - 0.5) / faster);
        bench.lead(0, point, from + Vec3{gone, 0, 0});
        bench.step();
        stretched = std::max(stretched, longestSide(bench, 0));
    }
    bench.letGo();
    bench.hold(-1);
    const Vec3 start = bench.centreOf(0);
    Vec3 goes = (start - before) * (60.0 / measured);
    Vec3 place = start;
    if (!bench.sound()) {
        goes = {speed, 0, 0}, place = {gone, level, 0};  // the cloth is lost: as if it had come along
    }
    const Vec3 thrown = place;
    std::vector<Vec3> way;
    constexpr int parts = 100;  // of a step
    for (int i = 0; i < free * parts; ++i) {
        if (i % (2 * parts) == 0) {
            way.push_back(place);
        }
        const double h = 1.0 / (60.0 * parts);
        if (onFloor) {
            goes = {std::max(0.0, goes.x - (airSlows(goes, {0, 1, 0}).x + Fabric{}.friction * gravity) * h), 0, 0};
        } else {
            goes = goes - (airSlows(goes, {0, 1, 0}) + Vec3{0, gravity, 0}) * h;
        }
        place = place + goes * h;
    }
    way.push_back(place);
    if (onFloor) {
        made.right = {{{0, level, 0}, {place.x, level, 0}}, outline({{place.x, level, 0}, {1, 0, 0}, {0, 0, -1}}, 16, 12)};
    } else {
        made.right = {way};
    }
    bench.step(free);
    const Vec3 now = bench.centreOf(0);
    const double on = place.x - thrown.x;
    const double fallen = thrown.y - place.y;
    // On the floor it comes along straight behind the hand. In the air it swings under it: its own speed then is not the hand's.
    if (onFloor) {
        made.asked.push_back(
            {"speed of its middle when the hand lets go", speed, (start.x - before.x) * 60.0 / measured, 0.15 * speed, "cm/s"});
    }
    if (!onFloor) {
        // The sheet may hang under the hand, half its length behind it at most.
        made.asked.push_back({"way its middle came with the hand", gone, start.x - lay.x, 8, "cm"});
    }
    made.asked.push_back({"way it goes on when it is let go", on, now.x - start.x, std::max(1.0, 0.15 * on), "cm"});
    if (onFloor) {
        made.asked.push_back({"way it drifts off to the side", 0, std::abs(now.z), 2, "cm"});
    } else {
        made.asked.push_back({"way it falls when it is let go", fallen, start.y - now.y, 0.01 * fallen, "cm"});
    }
    made.asked.push_back({"most a triangle's side was stretched on the way, at most", 10, stretched, 10, "%", true});
    askCrossings(made, bench);
    return made;
}

// Two sheets start through each other and fall with nothing in the way: what they do to each other cannot hold them up.
Case tangledFall(double particles) {
    Case made{
        .test = "fast",
        .group = "repairs",
        .title = "Two sheets start through each other",
        .label = "falling",
        .name = "two sheets that start through each other fall",
        .particles = particles,
        .properties = {Property::Weight, Property::OnCloth},
        .added = "2026-12-23 02:00",
        .says =
            "Two sheets start through each other and fall with nothing in the way. They may stay tangled, but after 0.4 s they should be where the dashed squares are: nothing holds them up."};
    constexpr double seconds = 0.4;
    constexpr double side = 16.0;
    constexpr double turned = 0.6;
    constexpr int steps = 24;
    const double way = wayOf(gravity, seconds);
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    const std::array starts{Laid{{0, 300, 0}, {std::cos(turned), 0, std::sin(turned)}, {0, 1, 0}},
                            Laid{{0.3, 300.4, 0}, {std::cos(turned), 0, -std::sin(turned)}, {0, 1, 0}}};
    for (const Laid& each : starts) {
        setup.sheet(side, side, fabric, particles, each);
    }
    Bench bench(setup, made, steps);
    const auto level = [&] { return (bench.middleOf(0).y + bench.middleOf(1).y) / 2.0; };
    const double from = level();
    bench.step(steps - 6);
    const double before = level();
    bench.step(6);
    made.asked.push_back({"way fallen in 0.4 s", way, from - level(), way * 0.01, "cm"});
    const double speed = speedOf(gravity, seconds - 0.05);
    made.asked.push_back({"speed at the end", speed, (before - level()) * 10.0, speed * 0.01, "cm/s"});
    for (const Laid& each : starts) {
        made.right.push_back(outline({each.middle - Vec3{0, way, 0}, each.across, each.up}, side, side));
    }
    return made;
}

// The lower of two sheets on the floor is pulled away and friction takes the upper along. Pulled so gently that friction
// can keep up, the two go as one. Pulled harder, the upper slips back until it has caught up, and then goes along.
Case carriedAlong(bool gently,
                  double particles) {
    const double speed = gently ? 50.0 : 100.0;
    const double way = gently ? 40.0 : 60.0;
    const int faster = gently ? 30 : 6;  // steps in which the hand gathers its speed
    Case made{
        .test = "slope",
        .group = "slides",
        .title = "Goes along with the cloth below",
        .label = gently ? "pulled gently" : "pulled hard",
        .name = words(gently ? "a cloth on another that is pulled gently, to %.0f cm/s"
                             : "a cloth on another that is pulled hard, to %.0f cm/s",
                      speed),
        .particles = particles,
        .properties = {Property::Friction, Property::OnCloth, Property::Hand},
        .added = "2026-12-23 02:00",
        .says =
            gently
                ? "Two sheets lie on the floor and a hand pulls the lower one, slowly at first. Friction between them, 0.35, is enough to take the upper one along: the two should go as one, and the upper should end in the dashed square."
                : "Two sheets lie on the floor and a hand pulls the lower one, at once at full speed. That is more than friction between them, 0.35, can pass on: the upper one should slip back 12 cm in the first third of a second and then go along as fast as the lower, into the dashed square."};
    constexpr double sheet = 60.0;
    constexpr double side = 14.0;
    constexpr double starts = -6.0;
    Setup setup;
    setup.ground = true;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.sheet(sheet, 20, fabric, particles, {{0, 0.35, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.sheet(side, side, fabric, particles, {{starts, 0.6, 0}, {1, 0, 0}, {0, 0, -1}});
    const int moving = static_cast<int>(std::lround(way / speed * 60.0)) + faster / 2;
    Bench bench(setup, made, 30 + moving, 2 * framesShown);
    bench.step(30);
    const uint32_t point = bench.nearest(0, {sheet / 2.0, 0.35, 0});
    const Vec3 from = bench.at(0)[point];
    const Vec3 lay = bench.centreOf(1);
    const Vec3 under = bench.centreOf(0);
    bench.hold(static_cast<int>(point));
    double led = 0.0;
    double right = 0.0;
    double goes = 0.0;
    for (int i = 1; i <= moving; ++i) {
        constexpr int parts = 100;  // of a step
        for (int k = 0; k < parts; ++k) {
            const double hand = speed * std::min(1.0, (i - 1 + (k + 0.5) / parts) / faster);
            const double h = 1.0 / (60.0 * parts);
            goes = std::min(hand, goes + (Fabric{}.friction * gravity - airSlows({goes, 0, 0}, {0, 1, 0}).x) * h);
            led += hand * h, right += goes * h;
        }
        bench.lead(0, point, from + Vec3{led, 0, 0});
        bench.step();
    }
    const double lower = bench.centreOf(0).x - under.x;
    made.asked.push_back({"way the upper sheet slipped back on the lower", led - right, lower - (bench.centreOf(1).x - lay.x), 2, "cm"});
    made.asked.push_back({"way the lower sheet came", led, lower, 0.05 * led, "cm"});
    askCrossings(made, bench);
    made.right.push_back(outline({{starts + right, 0.7, 0}, {1, 0, 0}, {0, 0, -1}}, side, side));
    return made;
}

// Light cloth held at its top carries heavy cloth sewn to its lower edge, as a lining carries a coat. It gets longer by
// what its own fabric gives for that weight, however much heavier the other is.
Case carrying(double heavy,
              double particles) {
    constexpr double light = 60.0;
    constexpr double wide = 10.0;
    constexpr double tall = 20.0;
    constexpr double below = 60.0;
    Case made{
        .test = "stretch",
        .group = "stretch",
        .title = "Light cloth carries heavy",
        .name = words("cloth of 60 g/m² carries 60 cm of %.0f g/m²", heavy),
        .particles = particles,
        .properties = {Property::Stretch, Property::Seam},
        .added = "2026-12-23 02:00",
        .says =
            "Light cloth is held at its top and carries heavy cloth that is sewn to its lower edge. For that weight its fabric gives " +
            words("%.1f", heavy * 1e-4 * below * 0.01 * tall * 0.1) +
            " mm on 20 cm: too little to see. So the light cloth should look as long as it was cut, and the seam should hang at the dashed line."};
    Setup setup;
    OpRef<Rect> upper;
    OpRef<Rect> lower;
    const PanelId a = setup.sheet(wide, tall, setup.document.add(Fabric{.name = "light", .weight = light}), particles,
                                  {{0, 100, 0}, {1, 0, 0}, {0, 1, 0}}, &upper);
    const PanelId b = setup.sheet(wide, below, setup.document.add(Fabric{.name = "heavy", .weight = heavy}), particles,
                                  {{0, 100.0 - (tall + below) / 2.0 - 0.05, 0}, {1, 0, 0}, {0, 1, 0}}, &lower);
    setup.document.add(Seam::between({a, upper.bottom()}, {b, lower.top()}));
    Bench bench(setup, made, 300);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(300);
    const double load = (heavy * below + light * tall / 2.0) * 1e-4;                  // gf for each cm of width, on average
    const double right = tall * (1.0 + Fabric{}.stretchWarp / 100.0 * load / 100.0);  // stretchWarp is given for 100 gf
    double seam = 0.0;
    int on = 0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y < -tall / 2.0 + 0.01) {
            seam += bench.at(0)[i].y, ++on;
        }
    }
    const double top = 100.0 + tall / 2.0;
    made.asked.push_back({"length of the light cloth", right, top - seam / on, 0.01 * tall, "cm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askAtRest(made, bench);
    made.right.push_back({{-wide / 2.0 - 1.0, top - right, 0}, {wide / 2.0 + 1.0, top - right, 0}});
    return made;
}

constexpr const char* sewnAdded = "2026-12-31 02:20";

// A fabric of the set-ups that sew one to another.
struct Sewn {
    std::string name;
    Fabric fabric;
};

// Two pieces, each 20 cm of the strip's length, are sewn into one strip and hang: each gets longer as its own fabric
// does under what hangs below it. The seam hands the whole pull on, and gives nothing itself.
Case sewnHung(const Sewn& above,
              const Sewn& below,
              double particles) {
    constexpr double tall = hungTall / 2.0;
    // For the weight of each cm² below, times the length it pulls at (see longerByItsWeight).
    const auto longer = [](const Fabric& fabric, double carries) {
        return tall * fabric.stretchWarp / 100.0 / 100.0 * (carries + fabric.weight * 1e-4 * tall / 2.0);
    };
    const double ofUpper = longer(above.fabric, below.fabric.weight * 1e-4 * tall);
    const double ofLower = longer(below.fabric, 0.0);
    Case made{.test = "sewn",
              .group = "seams",
              .title = "Two fabrics sewn, hung",
              .label = above.name + " above " + below.name,
              .name = above.name + " cloth with " + below.name + " cloth sewn below it, hung",
              .particles = particles,
              .properties = {Property::Seam, Property::Stretch},
              .added = sewnAdded,
              .says = "Two heavy pieces are sewn into one strip, which hangs. Each should get longer as its own fabric does for what hangs "
                      "below: the upper one by " +
                      words("%.2f", ofUpper) + " cm, the lower one by " + words("%.2f", ofLower) +
                      " cm, to the dashed lines. The seam should give nothing."};
    Setup setup;
    OpRef<Rect> upper;
    OpRef<Rect> lower;
    constexpr double apart = 1.0;
    const PanelId a = setup.sheet(hungWide, tall, setup.document.add(above.fabric), particles,
                                  {{0, hungTop - tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, &upper);
    const PanelId b = setup.sheet(hungWide, tall, setup.document.add(below.fabric), particles,
                                  {{0, hungTop - tall * 1.5 - apart, 0}, {1, 0, 0}, {0, 1, 0}}, &lower);
    setup.document.add(Seam::between({a, upper.bottom()}, {b, lower.top()}));
    Bench bench(setup, made, 300);
    pinUpperEdge(bench);
    bench.step(300);
    const auto edge = [&](uint32_t panel, double end) {
        double sum = 0.0;
        int on = 0;
        for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
            if (std::abs(bench.flat()[panel][i].y - end * tall / 2.0) < 0.01) {
                sum += bench.at(panel)[i].y, ++on;
            }
        }
        return sum / on;
    };
    const double seam = edge(0, -1.0);
    made.asked.push_back({"upper piece longer by", ofUpper, hungTop - seam - tall, std::max(0.05, ofUpper * 0.1), "cm"});
    made.asked.push_back({"lower piece longer by", ofLower, seam - edge(1, -1.0) - tall, std::max(0.05, ofLower * 0.1), "cm"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"stitches the solver still works on at the end", 0, static_cast<double>(bench.stitchesClosing()), 1, ""});
    askAtRest(made, bench);
    const double seamAt = hungTop - tall - ofUpper;
    for (const double height : {seamAt, seamAt - tall - ofLower}) {
        made.right.push_back({{-hungWide / 2.0 - 1.0, height, 0}, {hungWide / 2.0 + 1.0, height, 0}});
    }
    return made;
}

// Two pieces are sewn into one strip that sticks out over an edge, the seam on the way: each bends as its own fabric
// does, and the seam hands on what turns it.
Case sewnDroops(const Sewn& inner,
                const Sewn& outer,
                double length,
                double particles) {
    Case made{
        .test = "sewn",
        .group = "seams",
        .title = "Two fabrics sewn, over an edge",
        .label = inner.name + ", then " + outer.name,
        .name = inner.name + " sewn to " + outer.name + ", over an edge",
        .particles = particles,
        .properties = {Property::Seam, Property::Stiffness},
        .added = sewnAdded,
        .says =
            "Two fabrics are sewn into one strip, which is held flat up to an edge and sticks out over it, with the seam half way out. Each half should bend as its own fabric does, along the dashed line: the seam should be no hinge and no stiff bar, and neither fabric should become like the other."};
    constexpr double held = 6.0;
    constexpr double wide = 8.0;
    const double half = length / 2.0;
    Setup setup;
    OpRef<Rect> first;
    OpRef<Rect> second;
    const PanelId a = setup.sheet(held + half, wide, setup.document.add(inner.fabric), particles,
                                  {{(half - held) / 2.0, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &first);
    const PanelId b =
        setup.sheet(half, wide, setup.document.add(outer.fabric), particles, {{half * 1.5 + 0.05, 100, 0}, {1, 0, 0}, {0, 0, -1}}, &second);
    setup.document.add(Seam::between({a, first.right()}, {b, second.left()}));
    rowOnTheLine(setup, a, {first.bottom(), held / (held + half)}, {first.top(), half / (held + half)});
    Bench bench(setup, made, 480);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].x < 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(480);
    const auto piece = [&](const Fabric& fabric) {
        return StripPiece{.length = half, .stiffness = bendOf(fabric.stiffnessWarp, 1.0), .weight = fabric.weight};
    };
    const std::vector<Vec3> line = bentLine({piece(inner.fabric), piece(outer.fabric)}, 0);
    std::vector<std::pair<double, Vec3>> strip;
    for (uint32_t p = 0; p < 2; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            strip.emplace_back(bench.flat()[p][i].x + (p ? half * 1.5 : (half - held) / 2.0), bench.at(p)[i] - Vec3{0, 100, 0});
        }
    }
    std::erase_if(strip, [](const auto& each) { return each.first < 0.0; });
    askOnLine(made, "furthest it is from the dashed line", line, length, strip);
    // The outer end alone: of a stiff piece it says how far the soft one before it lets it turn.
    double end = 0.0;
    int ends = 0;
    for (const auto& [along, at] : strip) {
        if (along > length - 0.01) {
            end -= at.y, ++ends;
        }
    }
    made.asked.push_back({"way its end droops", -line.back().y, end / ends, std::max(0.1, -line.back().y * 0.1), "cm"});
    askAtRest(made, bench);
    showLine(made, line, [&](Vec3 at) { return at + Vec3{0, 100, wide / 2.0}; });
    return made;
}

// A sheet in one piece, and beside it one that is sewn from two, both hung by their upper corners: they hang alike.
Case sewnAsUncut(double particles) {
    Case made{
        .test = "sewn",
        .group = "seams",
        .title = "Sewn hangs as uncut",
        .name = "a sheet sewn from two pieces beside one in one piece, both hung by two corners",
        .particles = particles,
        .properties = {Property::Seam, Property::Stretch, Property::Stiffness},
        .added = sewnAdded,
        .says =
            "Two sheets hang by their upper corners. The left one is in one piece, the right one is sewn from two pieces, one below the other. Once it is sewn it is one cloth, so both should hang alike."};
    constexpr double side = 30.0;
    constexpr double aside = 20.0;
    constexpr double sags = 0.9;  // of its width: how far apart its corners are held
    // Bent forward in a shallow bow, as the corners are nearer to each other than the sheet is wide.
    const auto bowed = [](double middle, double height) {
        return [=](Vec2 at) {
            const double share = at.x / side;  // -0.5 to 0.5
            const double deep = side * std::sqrt(1.0 - sags * sags) / 2.0;
            return Vec3{middle + at.x * sags, height + at.y, deep * (1.0 - 2.0 * std::abs(share)) * 0.9};
        };
    };
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> upper;
    OpRef<Rect> lower;
    setup.sheet(side, side, fabric, particles, {});
    const PanelId a = setup.sheet(side, side / 2.0, fabric, particles, {}, &upper);
    const PanelId b = setup.sheet(side, side / 2.0, fabric, particles, {}, &lower);
    setup.document.add(Seam::between({a, upper.bottom()}, {b, lower.top()}));
    setup.bent = {bowed(-aside, 100), bowed(aside, 100 + side / 4.0), bowed(aside, 100 - side / 4.0 - 0.5)};
    Bench bench(setup, made, 720);
    const double top = 100.0 + side / 2.0;
    for (const uint32_t p : {0U, 1U}) {
        const double middle = p ? aside : -aside;
        for (const double end : {-0.5, 0.5}) {
            bench.pin(p, bench.nearest(p, {middle + end * side * sags, top, 0}));
        }
    }
    bench.step(720);
    // Where a place of the sheet is, from the middle between its corners.
    const auto placeOf = [&](bool sewn, Vec2 of) {
        const uint32_t panel = !sewn ? 0 : of.y > 0.0 ? 1 : 2;
        const Vec2 in = !sewn ? of : of - Vec2{0, of.y > 0.0 ? side / 4.0 : -side / 4.0};
        const std::vector<Vec2>& flat = bench.flat()[panel];
        const auto nearest = std::ranges::min_element(flat, {}, [&](Vec2 each) { return length(each - in); });
        return bench.at(panel)[static_cast<std::size_t>(nearest - flat.begin())] - Vec3{sewn ? aside : -aside, 100, 0};
    };
    const auto apart = [&](const std::string& what, Vec2 of) {
        made.asked.push_back({what, 0, length(placeOf(true, of) - placeOf(false, of)), 1, "cm"});
    };
    // Edges only: there both have a particle at the same place of the cloth.
    apart("its lower left corner, from that of the other", {-side / 2.0, -side / 2.0});
    apart("its lower right corner, from that of the other", {side / 2.0, -side / 2.0});
    apart("the middle of its upper edge, from that of the other", {0, side / 2.0});
    apart("the middle of its lower edge, from that of the other", {0, -side / 2.0});
    made.asked.push_back({"stitches the solver still works on at the end", 0, static_cast<double>(bench.stitchesClosing()), 1, ""});
    return made;
}

// Two loose pieces fall edge to edge and are drawn together: what draws the one draws the other as hard, so the light
// one goes further and they meet where they would balance.
Case meetByWeight(double particles) {
    constexpr double light = 100.0;
    constexpr double heavy = 400.0;
    constexpr double side = 12.0;
    constexpr double gap = 10.0;
    const double right = gap / 2.0 - gap * light / (light + heavy);  // from the middle of the gap, to the heavy one's side
    Case made{.test = "sewn",
              .group = "seams",
              .title = "Light cloth goes to heavy cloth",
              .name = "a piece of 100 g/m² and one of 400 g/m² sewn together as they fall",
              .particles = particles,
              .properties = {Property::Seam, Property::Weight},
              .added = sewnAdded,
              .says =
                  "A light piece and one four times as heavy fall side by side, 10 cm apart, and a seam draws them together. Nothing holds "
                  "them, so the light one should come four times as far, and the seam should shut at the dashed line."};
    Setup setup;
    OpRef<Rect> one;
    OpRef<Rect> other;
    const double off = (gap + side) / 2.0;
    const PanelId a = setup.sheet(side, side, setup.document.add(Fabric{.name = "light", .weight = light}), particles,
                                  {{-off, 150, 0}, {1, 0, 0}, {0, 1, 0}}, &one);
    const PanelId b = setup.sheet(side, side, setup.document.add(Fabric{.name = "heavy", .weight = heavy}), particles,
                                  {{off, 150, 0}, {1, 0, 0}, {0, 1, 0}}, &other);
    setup.document.add(Seam::between({a, one.right()}, {b, other.left()}));
    Bench bench(setup, made, 30);
    double shutAt = never;
    double met = never;
    for (int i = 0; i < 30; ++i) {
        bench.step();
        if (shutAt == never && bench.stitchesClosing() == 0) {
            shutAt = bench.seconds();
            double sum = 0.0;
            for (const Stitch& stitch : bench.mesh().stitches) {
                sum += bench.at(static_cast<uint32_t>(stitch.panelA))[stitch.pointA].x;
            }
            met = sum / static_cast<double>(bench.mesh().stitches.size());
        }
    }
    const double middle = (bench.centreOf(0).x * light + bench.centreOf(1).x * heavy) / (light + heavy);
    const double began = off * (heavy - light) / (light + heavy);
    made.asked.push_back({"seconds until it is shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"where its seam shuts, from the middle to the heavy one", right, met, 0.5, "cm"});
    made.asked.push_back({"way both together were moved to a side", 0, std::abs(middle - began), 0.2, "cm"});
    const double fell = wayOf(gravity, 0.5);
    made.right.push_back({{right, 150 + side / 2.0 - fell, 0}, {right, 150 - side / 2.0 - fell, 0}});
    return made;
}

// Two pieces that are held apart: their seam waits and moves neither. When one is let go it closes, and only that one
// comes.
Case seamWaits(double particles) {
    Case made{.test = "sewn",
              .group = "seams",
              .title = "Seam waits for held cloth",
              .name = "a seam between two held pieces, one of them let go after 1 s",
              .particles = particles,
              .properties = {Property::Seam},
              .added = sewnAdded,
              .says =
                  "Two pieces are held 6 cm apart, and a seam joins them. For 1 s it should stay open and move neither. Then the lower one "
                  "is let go: the seam should lift it to the upper one, which stays, and hold it in the dashed outline."};
    constexpr double wide = 12.0;
    constexpr double tall = 10.0;
    constexpr double gap = 6.0;
    const Laid upper{{0, 100 + tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}};
    const Laid lower{{0, 100 - tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> one;
    OpRef<Rect> other;
    const PanelId a = setup.sheet(wide, tall, fabric, particles, upper, &one);
    const PanelId b = setup.sheet(wide, tall, fabric, particles, {lower.middle - Vec3{0, gap, 0}, lower.across, lower.up}, &other);
    setup.document.add(Seam::between({a, one.bottom()}, {b, other.top()}));
    setup.pinned = {0, 1};
    Bench bench(setup, made, 240);
    const std::array<std::vector<Vec3>, 2> began{bench.at(0), bench.at(1)};
    const auto moved = [&](uint32_t panel) {
        double most = 0.0;
        for (std::size_t i = 0; i < began[panel].size(); ++i) {
            most = std::max(most, length(bench.at(panel)[i] - began[panel][i]));
        }
        return most * 10.0;
    };
    bench.step(60);
    made.asked.push_back({"way the held pieces moved while the seam waits", 0, std::max(moved(0), moved(1)), openStitch, "mm"});
    made.asked.push_back({"stitches the solver works on while the seam waits", 0, static_cast<double>(bench.stitchesClosing()), 1, ""});
    bench.release(1);
    const double from = bench.seconds();
    double shutAt = never;
    for (int i = 0; i < 180; ++i) {
        bench.step();
        if (shutAt == never && bench.stitchesClosing() + bench.stitchesWaiting() == 0) {
            shutAt = bench.seconds() - from;
        }
    }
    made.asked.push_back({"seconds from then until it is shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"way the piece moved that is still held", 0, moved(0), openStitch, "mm"});
    made.asked.push_back({"farthest from its right place", 0, farthestFrom(bench, {flatAt(upper), flatAt(lower)}), 1, "cm"});
    askAtRest(made, bench);
    made.right.push_back(outline(lower, wide, tall));
    return made;
}

// An arm is between the two sides of a seam, as where a sleeve starts on the wrong side of it: the straight way from one
// side to the other goes through the arm. The free piece has to come round it.
Case seamRoundAnArm(double particles) {
    Case made{.test = "sewn",
              .group = "seams",
              .title = "Seam comes round an arm",
              .name = "a piece in front of an arm sewn to a piece behind it",
              .particles = particles,
              .properties = {Property::Seam, Property::OnBody},
              .added = "2026-12-31 04:10",
              .says =
                  "One piece is held in front of an arm, another hangs behind it, and the seam between them starts straight through the "
                  "arm. It should not get stuck there: the free piece should come round under the arm and hang from the held one, in the "
                  "dashed outline."};
    constexpr double wide = 12.0;
    constexpr double tall = 10.0;
    constexpr double radius = 4.0;
    constexpr double level = 100.0;
    constexpr double off = radius + 0.4;  // from the middle of the arm
    const Laid upper{{0, level + 0.5 + tall / 2.0, off}, {1, 0, 0}, {0, 1, 0}};
    const Laid lower{upper.middle - Vec3{0, tall, 0}, {1, 0, 0}, {0, 1, 0}};
    Setup setup;
    setup.body = tests::limb({-10, level, 0}, {10, level, 0}, radius, radius, 48);
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> one;
    OpRef<Rect> other;
    const PanelId a = setup.sheet(wide, tall, fabric, particles, upper, &one);
    const PanelId b = setup.sheet(wide, tall, fabric, particles, {{0, level - 2.0 - tall / 2.0, -off}, {1, 0, 0}, {0, 1, 0}}, &other);
    setup.document.add(Seam::between({a, one.bottom()}, {b, other.top()}));
    setup.pinned = {0};
    Bench bench(setup, made, 240);
    double shutAt = never;
    for (int i = 0; i < 300; ++i) {
        bench.step();
        if (shutAt == never && bench.stitchesClosing() == 0) {
            shutAt = bench.seconds();
        }
    }
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    made.asked.push_back({"seconds until it is shut, at most", pi * off / cloth::SolverSettings{}.seamClosesAt, shutAt, 0.3, "s", true});
    made.asked.push_back({"farthest from its right place", 0, farthestFrom(bench, {flatAt(upper), flatAt(lower)}), 1, "cm"});
    askAtRest(made, bench);
    made.right.push_back(outline(lower, wide, tall));
    return made;
}

// How many times a second a hanging strip swings that is held at its upper end: the first swing of a beam held at one
// end, which its stiffness and its own weight hanging from it bring back. The fabric's damping holds against the bending
// only, a time `damping / 2 pi` long, and that makes the swing slower. Length in cm.
double swingsASecond(double stiffness,
                     double length,
                     double damping) {
    const double metres = length * 0.01;
    const double byStiffness = 12.36 * stiffness * 1e-6 / (Fabric{}.weight * 1e-3 * std::pow(metres, 4));
    const double byWeight = 1.571 * gravity * 0.01 / metres;
    const double dampingTime = damping / 100.0 / (2.0 * pi);
    return std::sqrt(byStiffness + byWeight - std::pow(byStiffness * dampingTime / 2.0, 2)) / (2.0 * pi);
}

// A strip of card hangs from its held end, is bent aside and let go. It swings as often as its stiffness, its weight and
// gravity say, and the swing dies down by the air and by the damping of its fabric.
Case swinging(double damping,
              double particles) {
    constexpr double stiffness = 1000.0;
    constexpr double held = 4.0;
    constexpr double wide = 6.0;
    constexpr double tall = 12.0;
    constexpr double aside = 3.0;
    const double often = swingsASecond(stiffness, tall, damping);
    Case made{.test = "stiffness",
              .group = "bends",
              .title = "Card swings and rests",
              .label = words("damping %.0f %%", damping),
              .name = words("a strip of card swings, damping %.0f %%", damping),
              .particles = particles,
              .properties = {Property::Stiffness, Property::Damping},
              .added = "2026-12-23 02:00",
              .says = words("A strip of card is held at its top, bent 3 cm aside and let go. It should swing %.1f times a second ", often) +
                      (damping > 0.0 ? "and hang still after 1 s, as the threads of its fabric rub on each other."
                                     : "for long, as only the air slows it.")};
    Fabric card = asStiffAs(stiffness);
    card.damping = damping;
    Setup setup;
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(wide, held + tall, setup.document.add(card), particles, {}, &rect);
    rowOnTheLine(setup, sheet, {rect.left(), held / (held + tall)}, {rect.right(), tall / (held + tall)});
    // Bent as a beam is by its own weight, which is near the shape it swings in.
    setup.bent.back() = [=](Vec2 at) {
        const double down = (tall - held) / 2.0 - at.y;
        const double part = std::max(0.0, down / tall);
        return Vec3{aside * part * part * (6.0 - 4.0 * part + part * part) / 3.0, 100.0 - down, at.x};
    };
    constexpr int steps = 180;
    constexpr int second = 60;
    Bench bench(setup, made, steps, 3 * framesShown);
    std::vector<uint32_t> end;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > (tall - held) / 2.0 - 0.01) {
            bench.pin(0, i);
        }
        if (bench.flat()[0][i].y < -(held + tall) / 2.0 + 0.01) {
            end.push_back(i);
        }
    }
    const auto swung = [&] {
        double sum = 0.0;
        for (const uint32_t i : end) {
            sum += bench.at(0)[i].x;
        }
        return sum / static_cast<double>(end.size());
    };
    std::vector<double> way{swung()};
    std::vector<double> through;  // where its end is at each step, and when it goes through the middle, in s
    for (int i = 1; i <= steps; ++i) {
        bench.step();
        way.push_back(swung());
        const double before = way[way.size() - 2];
        const double now = way.back();
        if (before * now < 0.0) {
            through.push_back((i - 1 + before / (before - now)) / 60.0);
        }
    }
    // Through the middle twice for each swing: the first few, while there is a swing left.
    const std::size_t taken = std::min<std::size_t>(through.size(), 5);
    made.asked.push_back({"swings a second", often,
                          taken > 1 ? static_cast<double>(taken - 1) / 2.0 / (through[taken - 1] - through[0]) : 0.0, 0.1 * often, "1/s"});
    std::size_t widest = second;
    for (std::size_t i = second; i < 2 * second; ++i) {
        if (std::abs(way[i]) > std::abs(way[widest])) {
            widest = i;
        }
    }
    const double left = std::abs(way[widest]);
    // Damped by 30 %, less than a tenth is left, whether the loss grows with how fast it swings or not.
    if (damping > 0.0) {
        made.asked.push_back({"how far it still swings after 1 s, at most", 0.1 * aside, left, 0.1 * aside, "cm", true});
    } else {
        // TODO(refactor/solver): what the air takes of a swing in a second is not worked out yet: it may not grow.
        made.asked.push_back({"how far it still swings after 1 s, at most", aside, left, 0.2 * aside, "cm", true});
    }
    made.right.push_back({{0, 100, wide / 2.0}, {0, 100.0 - tall, wide / 2.0}});
    return made;
}

constexpr const char* squeezeAdded = "2026-12-24 02:00";
constexpr const char* insideAdded = "2026-12-25 12:00";

// How fast the cloth goes at most from one step to another, which should be not at all.
void askStillBetween(Case& made,
                     Bench& bench,
                     int from,
                     int to) {
    bench.step(from);
    double fastest = 0.0;
    for (int i = from; i < to; ++i) {
        bench.step();
        fastest = std::max(fastest, bench.fastest());
    }
    made.asked.push_back({words("highest speed from %.0f", from / 60.0) + words(" to %.0f s", to / 60.0), 0, fastest, 5, "cm/s"});
}

BodySurface both(BodySurface one,
                 const BodySurface& other) {
    const auto first = static_cast<uint32_t>(one.points.size());
    one.points.insert(one.points.end(), other.points.begin(), other.points.end());
    for (const auto& t : other.triangles) {
        one.triangles.push_back({t[0] + first, t[1] + first, t[2] + first});
    }
    return one;
}

// A sheet hangs between two arms that leave it little room, as a sleeve does between the arm and the body.
Case squeezed(double room,
              double particles) {
    Case made{.test = "body",
              .group = "body",
              .title = "Sheet between two arms",
              .name = words("a sheet hung between two arms %.0f mm apart", room * 10.0),
              .particles = particles,
              .properties = {Property::OnBody, Property::Rest},
              .added = "2026-12-23 02:00",
              .says = "The sheet is 1 mm thick and hangs from its upper edge between two arms " + words("%.0f", room * 10.0) +
                      " mm apart. It fits between them, so it should hang down still, as long as it was cut."};
    constexpr double arm = 4.0;
    constexpr double tall = 30.0;
    const double out = arm + room / 2.0;
    Setup setup;
    setup.body =
        both(tests::limb({-15, 100, out}, {15, 100, out}, arm, arm, 48), tests::limb({-15, 100, -out}, {15, 100, -out}, arm, arm, 48));
    setup.sheet(20, tall, setup.document.add(Fabric{}), particles, {{0, 100, 0}, {1, 0, 0}, {0, 1, 0}});
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(120);
    double fastest = 0.0;
    for (int i = 0; i < 120; ++i) {
        bench.step();
        fastest = std::max(fastest, bench.fastest());
    }
    made.asked.push_back({"highest speed from 2 to 4 s", 0, fastest, 5, "cm/s"});
    made.asked.push_back({"length of the sheet", tall, lengthNow(bench, 0, tall, true), 0.02 * tall, "cm"});
    double aside = 0.0;
    double deepest = 0.0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const Vec3 at = bench.at(0)[i];
        if (bench.flat()[0][i].y < -tall / 2.0 + 0.01) {
            aside = std::max(aside, std::abs(at.z));
        }
        deepest = std::max(deepest, arm - std::hypot(at.y - 100.0, std::abs(at.z) - out));
    }
    made.asked.push_back({"deepest it is under the skin of an arm", 0, deepest * 10.0, 1, "mm"});
    made.asked.push_back({"furthest its lower edge is pushed aside", 0, aside, 1, "cm"});
    made.right.push_back(outline({{0, 100, 0}, {1, 0, 0}, {0, 1, 0}}, 20, tall));
    return made;
}

// Three sheets hang between two arms that leave them hardly more room than they are thick, as the layers of an outfit
// have between an arm and the side. The arms press on the outer two, and those on the middle one.
Case squeezedLayers(double room,
                    double particles) {
    constexpr int sheets = 3;
    Case made{
        .test = "body",
        .group = "layers",
        .title = "Three sheets between two arms",
        .label = words("%.0f mm apart", room * 10.0),
        .name = words("three sheets hung between two arms %.0f mm apart", room * 10.0),
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnBody, Property::Rest},
        .added = squeezeAdded,
        .says =
            "Three sheets, each 1 mm thick, hang from their upper edges between two arms " + words("%.0f", room * 10.0) +
            " mm apart. They fit, one beside the other, so they should hang still in the order they began in, none through another or through an arm."};
    constexpr double arm = 4.0;
    constexpr double tall = 30.0;
    const double out = arm + room / 2.0;
    const double apart = sim::apartWhenTouching(Fabric{}.thickness, Fabric{}.thickness);
    Setup setup;
    setup.body =
        both(tests::limb({-15, 100, out}, {15, 100, out}, arm, arm, 48), tests::limb({-15, 100, -out}, {15, 100, -out}, arm, arm, 48));
    const FabricId fabric = setup.document.add(Fabric{});
    for (int k = 0; k < sheets; ++k) {
        setup.sheet(20, tall, fabric, particles, {{0.3 * k, 100, apart * (k - 1)}, {1, 0, 0}, {0, 1, 0}});
    }
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t p = 0; p < sheets; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.flat()[p][i].y > tall / 2.0 - 0.01) {
                bench.pin(p, i);
            }
        }
    }
    askStillBetween(made, bench, 120, 240);
    askCrossings(made, bench);
    made.asked.push_back({"triangles an arm shows through", 0, static_cast<double>(bench.skinThrough()), 5, ""});
    for (uint32_t p = 0; p < sheets; ++p) {
        made.asked.push_back({std::string("length of the ") +
                                  (p == 0   ? "back"
                                   : p == 1 ? "middle"
                                            : "front") +
                                  " sheet",
                              tall, lengthNow(bench, p, tall, true), 0.02 * tall, "cm"});
    }
    for (const uint32_t p : {0U, 1U}) {
        askCovered(made, bench,
                   p == 0 ? "part of the back sheet that is before the middle one"
                          : "part of the middle sheet that is before the front one",
                   {p}, {p + 1}, [](Vec3) { return Vec3{0, 0, -1}; });
    }
    return made;
}

// The armpit of a jacket worn over a shirt: both sleeves are on the arm, and the arm lies nearly on the side.
Case armpit(double room,
            double particles) {
    Case made{
        .test = "body",
        .group = "layers",
        .title = "Jacket sleeve worn close to the side",
        .name = words("a jacket's sleeve over a shirt's, the arm %.0f mm from the side", room * 10.0),
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnBody, Property::Rest},
        .added = squeezeAdded,
        .says =
            "A shirt sleeve and a jacket sleeve over it fit closely round an arm that lies " + words("%.0f", room * 10.0) +
            " mm from the side of a body. Where they are squeezed between the two they should rest, the jacket outside the shirt, and no skin should show through."};
    constexpr double side = 8.0;
    Setup setup;
    setup.body = both(tests::limb({-30, 100, 0}, {30, 100, 0}, armOfSleeves, armOfSleeves, 48),
                      tests::limb({-30, 100, -(armOfSleeves + room + side)}, {30, 100, -(armOfSleeves + room + side)}, side, side, 48));
    sleeve(setup, setup.document.add(shirting()), particles, shirtRound(0.0), shirtRound(0.0), -12, 24);
    sleeve(setup, setup.document.add(suiting()), particles, jacketRound(0.0), jacketRound(0.0), -12, 24);
    Bench bench(setup, made, 240, 2 * framesShown);
    askStillBetween(made, bench, 120, 240);
    askCrossings(made, bench);
    made.asked.push_back({"triangles the skin shows through", 0, static_cast<double>(bench.skinThrough()), 5, ""});
    askCovered(made, bench, "part of the jacket's sleeve that is under the shirt's", {1}, {0}, awayFromArm);
    return made;
}

// A sheet falls on a rod thinner than its particles are apart, as a strap or a hanger is.
Case onARod(double radius,
            double particles) {
    Case made{
        .test = "body",
        .group = "body",
        .title = "Sheet hung over a shape",
        .label = words("rod %.0f cm", 2.0 * radius),
        .name = words("a sheet falls on a rod %.0f cm thick", 2.0 * radius),
        .particles = particles,
        .properties = {Property::OnBody, Property::Rest},
        .added = "2026-12-23 02:00",
        .says =
            "The sheet falls 20 cm on a rod. It should come to hang over it on both sides, and the rod should not show through the cloth."};
    constexpr double level = 100.0;
    Setup setup;
    setup.body = tests::limb({0, level, -15}, {0, level, 15}, radius, radius, 32);
    setup.sheet(24, 16, setup.document.add(Fabric{}), particles, {{0.3, level + 20.0, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, 180);
    bench.step(180);
    made.asked.push_back({"triangles the rod shows through", 0, static_cast<double>(bench.skinThrough()), 5, ""});
    double highest = -1e9;
    for (const Vec3& each : bench.at(0)) {
        highest = std::max(highest, each.y);
    }
    made.asked.push_back({"way it slipped off the rod", 0, std::max(0.0, level - highest), 1, "cm"});
    askAtRest(made, bench);
    return made;
}

// How cloth that starts up to `deep` inside a body has ended: outside, between its particles too, whole and at rest. It comes
// out calmly, but nobody should have to wait for it.
void askCameOut(Case& made,
                Bench& bench,
                double deep,
                int steps) {
    constexpr double calmly = 20.0;  // cm/s
    double outAt = steps / 60.0;
    double deepest = 0.0;
    for (int i = 0; i < steps; ++i) {
        bench.step();
        deepest = 0.0;
        for (const std::vector<Vec3>& panel : bench.positions()) {
            for (const Vec3& each : panel) {
                deepest = std::max(deepest, -sim::distanceTo(bench.body(), each));
            }
        }
        if (deepest > 0.1) {
            outAt = steps / 60.0;
        } else if (outAt == steps / 60.0) {
            outAt = bench.seconds();
        }
    }
    made.asked.push_back({"deepest under the skin at the end", 0, deepest * 10.0, 1, "mm"});
    made.asked.push_back({"triangles the skin shows through", 0, static_cast<double>(bench.skinThrough()), 5, ""});
    made.asked.push_back({"seconds until all of it is out, at most", deep / calmly, outAt, 0.3, "s", true});
    double longest = 0.0;
    for (uint32_t p = 0; p < bench.mesh().panels.size(); ++p) {
        longest = std::max(longest, longestSide(bench, p));
    }
    made.asked.push_back(
        {.what = "side pulled longest", .right = 0, .got = longest, .halfAt = 20, .unit = "%", .atMost = true, .within = 15});
    askCrossings(made, bench);
    askAtRest(made, bench);
}

// A sheet hangs from its upper edge beside an arm, askew, so that its lower edge starts inside the arm and crosses the
// arm's middle: as the shoulder of a panel does that is arranged a little off. To the nearest way out one end of the edge
// leaves in front of the arm and the other behind it, and the cloth is round the arm. All of it leaves by one side.
Case edgeInAnArm(double particles) {
    Case made{.test = "body",
              .group = "repairs",
              .title = "Starts deep in a body",
              .label = "edge askew in an arm",
              .name = "a hung sheet whose lower edge starts askew inside an arm",
              .particles = particles,
              .properties = {Property::OnBody, Property::Rest},
              .added = "2026-12-31 01:40",
              .says = "The sheet hangs from its upper edge in front of an arm, turned by 15 degrees, so that its lower edge starts "
                      "inside the arm: most of it before the arm's middle, one end behind it. All of the cloth should come out "
                      "in front of the arm, where most of it is, and hang there at rest; none should stay behind the arm."};
    constexpr double radius = 4.0;
    constexpr double wide = 20.0;
    constexpr double tall = 16.0;
    constexpr double level = 100.0;
    const double turned = 15.0 * pi / 180.0;
    Setup setup;
    setup.body = tests::limb({-16, level, 0}, {16, level, 0}, radius, radius, 32);
    setup.sheet(wide, tall, setup.document.add(Fabric{}), particles,
                {{0, level - 1.0 + tall / 2.0, 1.0}, {std::cos(turned), 0, std::sin(turned)}, {0, 1, 0}});
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    // The end behind the middle has the longest way to the front: through the arm.
    askCameOut(made, bench, radius + wide / 2.0 * std::sin(turned) - 1.0, 240);
    int behind = 0;
    for (const Vec3& each : bench.at(0)) {
        behind += each.y < level + radius && each.z < 0.0 ? 1 : 0;
    }
    made.asked.push_back({"particles behind the arm at the end", 0, static_cast<double>(behind), 2, ""});
    return made;
}

// A sheet hangs from its upper edge, and a ball sticks in it from behind, up to `deep` past the sheet: the way out is to
// the front. Further than 4 cm in no surface was known to the solver, and up was taken for the way out.
Case hungInABall(double deep,
                 double particles) {
    Case made{
        .test = "body",
        .group = "repairs",
        .title = "Starts deep in a body",
        .label = words("ball, %.0f cm", deep),
        .name = words("a hung sheet that starts %.0f cm deep in a ball", deep),
        .particles = particles,
        .properties = {Property::OnBody, Property::Rest},
        .added = insideAdded,
        .says =
            "The sheet hangs from its upper edge, and a ball sticks " + words("%.0f", deep) +
            " cm through it from behind. The cloth inside should come out to the front, and the sheet hang down over the front of the ball, whole and at rest."};
    constexpr double radius = 12.0;
    constexpr double wide = 40.0;
    constexpr double tall = 44.0;
    constexpr double level = 100.0;
    const Vec3 middle{0.3, level + 2.0, 0.0};
    Setup setup;
    setup.body = tests::limb(middle, middle, radius, radius, 48);
    setup.sheet(wide, tall, setup.document.add(Fabric{}), particles, {{0, level, radius - deep}, {1, 0, 0}, {0, 1, 0}});
    Bench bench(setup, made, 360, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    askCameOut(made, bench, deep, 360);
    // Its upper edge holds it out to both sides as a tent, so it may hang further out than the foremost place of the ball.
    double front = 0.0;
    double low = 0.0;
    int count = 0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (const Vec2 at = bench.flat()[0][i]; at.y < -tall / 2.0 + 0.01 && std::abs(at.x) < 4.0) {
            front += bench.at(0)[i].z, low += bench.at(0)[i].y, ++count;
        }
    }
    if (count == 0) {
        throw std::runtime_error(made.name + ": no particle is at the middle of its lower edge.");
    }
    const double hangs = tall - std::hypot(level + tall / 2.0 - middle.y, deep);
    made.asked.push_back({"way its lower edge is behind the front of the ball, at most", 0, radius - front / count, 1, "cm", true});
    made.asked.push_back({.what = "its lower edge, below the middle of the ball",
                          .right = hangs,
                          .got = middle.y - low / count,
                          .halfAt = 1,
                          .unit = "cm",
                          .within = 1});
    return made;
}

// Two halves of a tube are laid round a limb and beside its middle, so that one side starts up to `deep` in it, as a sleeve
// or a trouser leg does that is laid roughly in its place, and are sewn to each other there. The limb is an arm, level,
// or a thigh, upright and wider below, where up is no way out.
Case halvesInside(bool thigh,
                  double deep,
                  double particles) {
    const std::string limb = thigh ? "a thigh" : "an arm";
    Case made{.test = "body",
              .group = "repairs",
              .title = "Starts deep in a body",
              .label = (thigh ? "thigh" : "arm") + words(", %.0f cm", deep),
              .name = (thigh ? "a trouser leg" : "a sleeve") + words(" of two halves that starts %.0f cm deep in ", deep) + limb,
              .particles = particles,
              .properties = {Property::OnBody, Property::Seam, Property::Rest},
              .added = insideAdded,
              .says = "Two halves are laid round " + limb + ", but so far to one side that some of the cloth starts " +
                      words("%.0f", deep) +
                      " cm deep in it, and are sewn together there. All of it should come out, on its own side, and end round " + limb +
                      ", shut, as long as it was cut and with none of it through itself."};
    constexpr double tall = 24.0;
    const double radius = thigh ? 10.0 : armOfSleeves;
    const double round = radius + (thigh ? 2.0 : 1.5);
    const double aside = deep + round - radius;
    const Vec3 middle{0, 100, 0};
    const Vec3 along = thigh ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    const Vec3 u = thigh ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 v = cross(along, u);
    Setup setup;
    setup.body = tests::limb(middle - along * 40, middle + along * 40, radius + (thigh ? 4.0 : 0.0), radius - (thigh ? 4.0 : 0.0), 48);
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> one;
    OpRef<Rect> other;
    const auto half = [&](double from, OpRef<Rect>& rect) {
        const PanelId panel = setup.sheet(pi * round, tall, fabric, particles, {}, &rect);
        setup.bent.back() = [=](Vec2 at) {
            // Neither the seams nor the middle of a half lies right on the way out. The seams start a little open.
            constexpr double towards = pi / 3.0;
            constexpr double open = 0.94;
            const double angle = from + at.x / round * open;
            return middle + (u * std::cos(towards) + v * std::sin(towards)) * aside + along * at.y +
                   (u * std::cos(angle) + v * std::sin(angle)) * round;
        };
        return panel;
    };
    const PanelId a = half(pi / 2.0, one);
    const PanelId b = half(1.5 * pi, other);
    setup.document.add(Seam::between({a, one.right()}, {b, other.left()}));
    setup.document.add(Seam::between({b, other.right()}, {a, one.left()}));
    Bench bench(setup, made, 240, 2 * framesShown);
    askCameOut(made, bench, deep, 240);
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    // Where its upper and its lower edge are along the limb: on average, and where they come nearest to each other.
    double upper = 0.0;
    double lower = 0.0;
    double high = 1e9;
    double low = -1e9;
    int above = 0;
    int below = 0;
    for (const uint32_t p : {0U, 1U}) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            const double at = dot(bench.at(p)[i] - middle, along);
            if (bench.flat()[p][i].y > tall / 2.0 - 0.01) {
                upper += at, high = std::min(high, at), ++above;
            }
            if (bench.flat()[p][i].y < -tall / 2.0 + 0.01) {
                lower += at, low = std::max(low, at), ++below;
            }
        }
    }
    made.asked.push_back({.what = "length along " + limb,
                          .right = tall,
                          .got = upper / above - lower / below,
                          .halfAt = 0.05 * tall,
                          .unit = "cm",
                          .within = 0.02 * tall});
    // Cloth that came out on the wrong side lies beside the limb and leaves its skin bare: looked at from the skin
    // between the two edges, out to all sides.
    constexpr int levels = 9;
    constexpr int ways = 24;
    int bare = 0;
    for (int i = 0; i < levels; ++i) {
        for (int k = 0; k < ways; ++k) {
            const double at = low + (high - low) * (i + 0.5) / levels;
            const double angle = 2.0 * pi * k / ways + 0.01;
            const Vec3 out = u * std::cos(angle) + v * std::sin(angle);
            const Vec3 skin = middle + along * at + out * (radius - (thigh ? at / 10.0 : 0.0));
            bare += high > low && (coveredBy(bench, 0, skin, out) || coveredBy(bench, 1, skin, out)) ? 0 : 1;
        }
    }
    made.asked.push_back({"part of " + limb + " that is bare between the two edges", 0, 100.0 * bare / (levels * ways), 5, "%"});
    return made;
}

// A piece turned over onto the piece it goes on from, as a collar is over its stand or an edge that is rolled up. The
// piece below is upright and held still, its upper edge at `foldAt`; its front looks along z.
constexpr double foldAt = 108.0;

PanelId upright(Setup& setup,
                double width,
                double bottom,
                double top,
                FabricId fabric,
                double particles,
                OpRef<Rect>* rect = nullptr,
                double front = 0.0) {
    return setup.sheet(width, top - bottom, fabric, particles, {{0, (bottom + top) / 2.0, front}, {1, 0, 0}, {0, 1, 0}}, rect);
}

Case turnedDown(double particles) {
    Case made{
        .test = "turned",
        .group = "folds",
        .title = "Flap lies flat when turned over",
        .label = "by a crease",
        .name = "a flap pressed down by a crease",
        .particles = particles,
        .properties = {Property::Fold, Property::OnItself},
        .added = "2026-12-23 02:00",
        .says =
            "One sheet of soft cotton has a crease of 180 degrees across it, as pressed with an iron. The part below the crease is held still. The upper part should turn over the front and lie flat on it, from the fold to its free edge."};
    constexpr double wide = 24.0;
    constexpr double held = 8.0;
    constexpr double tall = 7.0;
    constexpr double part = held / (held + tall);
    Setup setup;
    OpRef<Rect> rect;
    const PanelId sheet = upright(setup, wide, foldAt - held, foldAt + tall, setup.document.add(Fabric{}), particles, &rect);
    setup.document.add(
        sheet,
        Crease{.line = lineOnEdges(setup.document, sheet, {rect.left(), 1.0 - part}, {rect.right(), part}).line.line(), .angle = 180.0});
    Bench bench(setup, made, 240);
    std::vector<uint32_t> turned;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.at(0)[i].y > foldAt + 0.01) {
            turned.push_back(i);
        } else {
            bench.pin(0, i);
        }
    }
    bench.step(240);
    double most = 0.0;
    double highest = -1e9;
    std::size_t behind = 0;
    for (const uint32_t i : turned) {
        const Vec3 at = bench.at(0)[i];
        if (at.z < 0.0) {
            ++behind;
        }
        most = std::max(most, std::abs(at.z));
        if (bench.flat()[0][i].y > (held + tall) / 2.0 - 0.01) {
            highest = std::max(highest, at.y);
        }
    }
    made.asked.push_back(
        {"of it that is not on the front", 0, 100.0 * static_cast<double>(behind) / static_cast<double>(turned.size()), 5, "%"});
    made.asked.push_back({"its free edge below the fold, where it is least", tall, foldAt - highest, 1, "cm"});
    made.asked.push_back({"furthest it stands off the cloth it lies on", Fabric{}.thickness * 10.0, most * 10.0, 0.5, "mm"});
    askCrossings(made, bench);
    askAtRest(made, bench);
    return made;
}

// The flap starts beside the piece it is sewn to, so it has to go over the edge. A fold of 180 degrees turns it forward,
// one of -180 backward.
Case sewnOnFromBehind(double particles) {
    Case made{
        .test = "turned",
        .group = "folds",
        .title = "Flap lies flat when turned over",
        .label = "sewn on",
        .name = "a flap sewn on from behind",
        .particles = particles,
        .properties = {Property::Fold, Property::Seam, Property::OnCloth},
        .added = "2026-12-23 02:00",
        .says =
            "The flap starts 5 cm behind a piece that is held still and is sewn to its upper edge. The seam is pressed over: its fold is set to 180 degrees, not left as it is by default. The flap should lie flat on the front of that piece, as a fold of 180 turns it forward and one of -180 backward, and never go through it."};
    constexpr double wide = 24.0;
    constexpr double held = 8.0;
    constexpr double tall = 7.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> stand;
    OpRef<Rect> flap;
    const PanelId lower = upright(setup, wide, foldAt - held, foldAt, fabric, particles, &stand);
    const PanelId upper = upright(setup, wide, foldAt - tall, foldAt, fabric, particles, &flap, -5.0);
    Seam seam = Seam::between({lower, stand.top()}, {upper, flap.bottom()});
    seam.fold = 180.0;
    setup.document.add(seam);
    setup.pinned = {0};
    Bench bench(setup, made, 240);
    bench.step(240);
    std::size_t front = 0;
    std::size_t back = 0;
    double most = 0.0;
    double highest = -1e9;
    for (uint32_t i = 0; i < bench.at(1).size(); ++i) {
        const Vec3 at = bench.at(1)[i];
        most = std::max(most, std::abs(at.z));
        if (at.y < foldAt - 0.5) {
            ++(at.z > 0.0 ? front : back);
        }
        if (bench.flat()[1][i].y > tall / 2.0 - 0.01) {
            highest = std::max(highest, at.y);
        }
    }
    made.asked.push_back({"its free edge below the fold, where it is least", tall, foldAt - highest, 1, "cm"});
    made.asked.push_back({"of it that is not on the front", 0,
                          100.0 * static_cast<double>(back) / static_cast<double>(std::max<std::size_t>(front + back, 1)), 5, "%"});
    made.asked.push_back({"furthest it stands off the cloth it lies on", Fabric{}.thickness * 10.0, most * 10.0, 0.5, "mm"});
    askCrossings(made, bench);
    made.asked.push_back({"widest gap at the seam", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askAtRest(made, bench);
    return made;
}

// As a sleeve is rolled up, but straight. The end starts folded over the part below it already, so that only the two
// together have to turn.
Case rolledUp(double particles) {
    Case made{
        .test = "turned",
        .group = "folds",
        .title = "Edge rolled up twice",
        .name = "an edge rolled up twice",
        .particles = particles,
        .properties = {Property::Fold, Property::OnItself},
        .added = "2026-12-23 02:00",
        .says =
            "One sheet of soft cotton has two creases of 180 degrees, as pressed with an iron, and no seam. Its lowest part is held still, and its end starts folded over the middle part. The two should turn over the front as one and lie flat on it, the end between the others."};
    constexpr double wide = 18.0;
    constexpr double held = 8.0;
    constexpr double tall = 6.0;
    constexpr double end = 5.5;
    constexpr double all = held + tall + end;
    Setup setup;
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(wide, all, setup.document.add(Fabric{}), particles, {}, &rect);
    setup.bent.back() = [=](Vec2 at) {
        const double past = at.y + all / 2.0 - held - tall;  // the second crease
        if (past <= 0.0) {
            return Vec3{at.x, foldAt + tall + past, 0};
        }
        return past < 0.8 ? Vec3{at.x, foldAt + tall - past * std::sqrt(0.75), past * 0.5}
                          : Vec3{at.x, foldAt + tall - 0.8 * std::sqrt(0.75) - (past - 0.8), 0.4};
    };
    for (const double height : {held, held + tall}) {
        setup.document.add(sheet, Crease{.line = setup.document
                                                     .add(sheet, LineBetween{.from = rect.bottomLeft(),
                                                                             .fromOffset = {0_cm, Expr(height)},
                                                                             .to = rect.bottomRight(),
                                                                             .toOffset = {0_cm, Expr(height)}})
                                                     .line(),
                                         .angle = 180.0});
    }
    Bench bench(setup, made, 240);
    const auto up = [&](uint32_t i) { return bench.flat()[0][i].y + all / 2.0; };
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (up(i) < held + 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(240);
    double most = 0.0;
    double lowest = 1e9;
    double freeEdge = 1e9;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const Vec3 at = bench.at(0)[i];
        if (up(i) > held + 0.01 && up(i) < held + tall + 0.01) {
            most = std::max(most, std::abs(at.z)), lowest = std::min(lowest, at.y);
        }
        if (up(i) > all - 0.01) {
            freeEdge = std::min(freeEdge, at.y);
        }
    }
    made.asked.push_back({"the roll reaches below its fold", tall, foldAt - lowest, 1, "cm"});
    made.asked.push_back({"free edge above the lower end of the roll", end, freeEdge - lowest, 1, "cm"});
    made.asked.push_back({"furthest the roll stands off the cloth it lies on", 2.0 * Fabric{}.thickness * 10.0, most * 10.0, 0.5, "mm"});
    askCrossings(made, bench);
    askAtRest(made, bench);
    return made;
}

// No fold is asked for: cloth held upright bends over by its own weight, and the hand only says to which side.
Case turnedByHand(double particles) {
    Case made{
        .test = "turned",
        .group = "folds",
        .title = "Flap lies flat when turned over",
        .label = "by a hand",
        .name = "a flap a hand turns over to the other side",
        .particles = particles,
        .properties = {Property::Hand, Property::OnItself, Property::Stiffness},
        .added = "2026-12-23 02:00",
        .says =
            "No fold is set. The lower part of a sheet is held upright. A hand lays the upper part over the front, lets go, takes its edge again, leads it over to the back at 30 cm/s and lets go. All of it should hang there, bent as the dashed line, which is how cloth of this stiffness and weight hangs."};
    constexpr double wide = 20.0;
    constexpr double held = 6.0;
    constexpr double tall = 14.0;
    constexpr double speed = 30.0;
    constexpr double over = 160.0 * pi / 180.0;
    Setup setup;
    const Fabric cloth = asStiffAs(40.0);
    upright(setup, wide, foldAt - held, foldAt + tall, setup.document.add(cloth), particles);
    const auto stepsFor = [&](double turn) { return static_cast<int>(std::lround(turn * tall / speed * 60.0)); };
    Bench bench(setup, made, stepsFor(over) + stepsFor(2.0 * over) + 240, 2 * framesShown);
    std::vector<char> turned;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        turned.push_back(bench.at(0)[i].y > foldAt + 0.01 ? 1 : 0);
        if (!turned.back()) {
            bench.pin(0, i);
        }
    }
    const uint32_t point = bench.nearest(0, {0, foldAt + tall, 0});
    std::size_t most = 0;
    const auto turn = [&](double from, double to) {
        const int steps = stepsFor(std::abs(to - from));
        bench.hold(static_cast<int>(made.panels[0] + point));
        for (int i = 1; i <= steps; ++i) {
            const double angle = from + (to - from) * i / steps;
            bench.lead(0, point, Vec3{0, foldAt, 0} + Vec3{0, std::cos(angle), std::sin(angle)} * (0.98 * tall));
            bench.step();
        }
        most = std::max(most, bench.mostCrossings());
        bench.letGo();
        bench.hold(-1);
    };
    turn(0.0, over);
    bench.step(60);
    turn(over, -over);
    bench.step(180);
    std::size_t front = 0;
    std::size_t all = 0;
    double highest = -1e9;
    double lowest = 1e9;
    for (uint32_t i = 0; i < turned.size(); ++i) {
        const Vec3 at = bench.at(0)[i];
        if (!turned[i]) {
            continue;
        }
        if (++all, at.z > 0.0) {
            ++front;
        }
        if (bench.flat()[0][i].y > (held + tall) / 2.0 - 0.01) {
            highest = std::max(highest, at.y), lowest = std::min(lowest, at.y);
        }
    }
    const std::vector<Vec3> line = hungOver(bendOf(cloth.stiffnessWarp, cloth.weight), tall, 90);
    made.asked.push_back({"of it left on the front", 0, 100.0 * static_cast<double>(front) / static_cast<double>(all), 5, "%"});
    made.asked.push_back({"its edge below the fold", -line.back().y, foldAt - (highest + lowest) / 2.0, 1, "cm"});
    made.asked.push_back({"its edge out of level", 0, highest - lowest, 1, "cm"});
    askCrossings(made, bench);
    askAtRest(made, bench);
    for (const double side : {-1.0, 1.0}) {
        showLine(made, line, [&](Vec3 at) { return Vec3{side * wide / 2.0, foldAt + at.y, -std::abs(at.x)}; });
    }
    return made;
}

// The same sheet is draped twice, alone and with a patch of finer cloth in the scene that never touches it.
Case besideFiner(double particles) {
    Case made{
        .test = "rest",
        .group = "alone",
        .title = "Same drape with finer cloth beside",
        .name = "a sheet hung by its four corners, finer cloth beside it",
        .particles = particles,
        .properties = {Property::Rest},
        .added = "2026-12-23 02:00",
        .says =
            "The sheet hangs by its four corners. 20 cm beside it is a small patch of cloth with particles of 0.5 cm, held still. The patch is there to see whether the solver treats one cloth differently because of another: the sheet should hang just as it does alone, which the dashed lines show. Action shows where it is furthest from them."};
    constexpr double side = 30.0;
    double fastest = 0.0;
    const auto drape = [&](Case& into, bool beside) {
        Setup setup;
        const FabricId fabric = setup.document.add(Fabric{});
        setup.sheet(side, side, fabric, particles, {});
        setup.bent.back() = [](Vec2 at) { return Vec3{at.x * 0.8, 100.0 + 0.1 * std::cos(at.x * 0.3), -at.y}; };
        if (beside) {
            setup.sheet(8, 8, fabric, 0.5, {{36, 100, 0}, {1, 0, 0}, {0, 1, 0}}), setup.pinned = {1};
        }
        Bench bench(setup, into, 240);
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            if (std::abs(bench.flat()[0][i].x) > side / 2.0 - 0.01 && std::abs(bench.flat()[0][i].y) > side / 2.0 - 0.01) {
                bench.pin(0, i);
            }
        }
        bench.step(240);
        fastest = bench.fastest();
        return std::pair{bench.at(0), bench.flat()[0]};
    };
    Case alone;
    const auto [without, flat] = drape(alone, false);
    const std::vector<Vec3> with = drape(made, true).first;
    double most = 0.0;
    for (std::size_t i = 0; i < with.size(); ++i) {
        most = std::max(most, length(with[i] - without[i]));
    }
    made.asked.push_back({"furthest a place of it is from where it hangs alone", 0, most * 10.0, 1, "mm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, fastest, 5, "cm/s"});
    // Its edges, and the rows of particles nearest to its middle both ways.
    for (const bool upwards : {false, true}) {
        for (const double at : {-side / 2.0, 0.0, side / 2.0}) {
            std::vector<std::pair<double, std::size_t>> row;
            for (std::size_t i = 0; i < flat.size(); ++i) {
                if (std::abs((upwards ? flat[i].x : flat[i].y) - at) < (at == 0.0 ? 0.3 * particles : 0.01)) {
                    row.emplace_back(upwards ? flat[i].y : flat[i].x, i);
                }
            }
            std::ranges::sort(row);
            std::vector<Vec3>& line = made.right.emplace_back();
            for (const auto& [along, i] : row) {
                line.push_back(without[i]);
            }
        }
    }
    return made;
}

// Cloth that is let go has the energy of its height and no other: it can only lose it, by the air, by friction and as it
// bends. What it has more of later, it was given by the solver. Told as the height that all of the cloth would have to
// be lifted for it. Speeds are those from one step to the next, so a step's height is the one halfway.
class Energy {
public:
    explicit Energy(const Bench& bench) : m_bench(bench) {
        for (uint32_t p = 0; p < bench.mesh().panels.size(); ++p) {
            std::vector<double>& of = m_area.emplace_back(bench.at(p).size(), 0.0);
            for (const auto& t : bench.mesh().panels[p].triangles) {
                const Vec2 a = bench.flat()[p][t[1]] - bench.flat()[p][t[0]];
                const Vec2 b = bench.flat()[p][t[2]] - bench.flat()[p][t[0]];
                const double third = std::abs(a.x * b.y - a.y * b.x) / 6.0;
                for (const uint32_t i : t) {
                    of[i] += third;
                }
                m_all += 3.0 * third;
            }
        }
        m_before = bench.positions();
    }
    // In cm, over the step that was just taken. All panels are of one fabric.
    double now() {
        double sum = 0.0;
        for (uint32_t p = 0; p < m_area.size(); ++p) {
            for (std::size_t i = 0; i < m_area[p].size(); ++i) {
                const Vec3 at = m_bench.at(p)[i];
                const Vec3 went = (at - m_before[p][i]) * 60.0;
                sum += m_area[p][i] * ((at.y + m_before[p][i].y) / 2.0 + dot(went, went) / (2.0 * gravity));
            }
        }
        m_before = m_bench.positions();
        return sum / m_all;
    }

private:
    const Bench& m_bench;
    std::vector<std::vector<double>> m_area;  // of the cloth round each particle
    double m_all = 0.0;
    Placement m_before;
};

// A hand leads a point of the cloth from where it is by `by`, holds it still for a second and lets go. Cloth that the hand
// kept stretched gives that back in its first step: then its energy counts from after that step, and a push it got in
// that step is not seen.
void pullAndLetGo(Bench& bench,
                  Case& made,
                  uint32_t point,
                  Vec3 by,
                  int after,
                  bool stretched) {
    constexpr double speed = 40.0;
    const Vec3 from = bench.at(0)[point];
    const int moving = static_cast<int>(std::lround(length(by) / speed * 60.0));
    bench.hold(static_cast<int>(point));
    Energy energy(bench);
    double first = 0.0;
    for (int i = 1; i <= moving + 60; ++i) {
        bench.lead(0, point, from + by * std::min(1.0, static_cast<double>(i) / moving));
        bench.step();
        first = energy.now();
    }
    bench.letGo();
    bench.hold(-1);
    double gained = 0.0;
    double fastest = 0.0;
    for (int i = 0; i < after; ++i) {
        bench.step();
        const double now = energy.now();
        if (i == 0 && stretched) {
            first = now;
        }
        gained = std::max(gained, now - first);
        if (i >= after - 60) {
            fastest = std::max(fastest, bench.fastest());
        }
    }
    made.asked.push_back({.what = "energy it has more of than when it was let go, as a height",
                          .right = 0,
                          .got = gained * 10.0,
                          .halfAt = 2,
                          .unit = "mm",
                          .atMost = true});
    made.asked.push_back({"highest speed in the last second", 0, fastest, 5, "cm/s"});
}

// A curtain is pulled aside by its lower corner and let go. Whatever it does on its way, it ends hanging as it was cut.
Case curtainLetGo(double particles) {
    Case made{
        .test = "rest",
        .group = "rest",
        .title = "Comes to rest after a pull",
        .label = "curtain",
        .name = "a curtain pulled aside by a corner and let go",
        .particles = particles,
        .properties = {Property::Hand, Property::Rest, Property::Weight},
        .added = squeezeAdded,
        .says =
            "A hand takes the lower right corner of a hanging curtain, pulls it 20 cm aside and to the front, holds it for a second and lets go. The curtain should swing out and hang still and straight in the dashed square after 6 s, and never have more energy than when it was let go."};
    constexpr double side = 30.0;
    Setup setup;
    const Laid laid{{0, 100, 0}, {1, 0, 0}, {0, 1, 0}};
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, laid);
    constexpr int after = 360;
    Bench bench(setup, made, after + 90, 3 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > side / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    pullAndLetGo(bench, made, bench.nearest(0, {side / 2.0, 100.0 - side / 2.0, 0}), {-12, 8, 14}, after, false);
    made.asked.push_back({"furthest a place of it is from where it hung", 0, farthestFrom(bench, {flatAt(laid)}), 1, "cm"});
    askCrossings(made, bench);
    made.right.push_back(outline(laid, side, side));
    return made;
}

// A pin set while the cloth moves holds the particle where it is at that moment: an artist pins a sleeve that is still
// swinging. A solver that keeps something of the particle's motion carries it off.
Case pinnedOnTheWay(double particles) {
    Case made{.test = "rest",
              .group = "rest",
              .title = "A pin set on moving cloth holds",
              .name = "a sheet swings down and a corner of it is pinned on the way",
              .particles = particles,
              .properties = {Property::Hand, Property::Weight},
              .added = "2026-12-30 18:30",
              .says = "A sheet is held level by one edge and let fall. After a quarter of a second, while it swings down, its "
                      "front right corner is pinned. The corner should stay exactly where it was at that moment, and the sheet "
                      "should hang from the edge and from the corner, at rest after 6 s."};
    constexpr double side = 30.0;
    Setup setup;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    constexpr int before = 15;
    constexpr int after = 345;
    Bench bench(setup, made, before + after);
    uint32_t corner = 0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const Vec2 flat = bench.flat()[0][i];
        if (flat.y > side / 2.0 - 0.01) {
            bench.pin(0, i);
        }
        if (flat.x - flat.y > bench.flat()[0][corner].x - bench.flat()[0][corner].y) {
            corner = i;
        }
    }
    bench.step(before);
    const Vec3 pinnedAt = bench.at(0)[corner];
    bench.pin(0, corner);
    double furthest = 0.0;
    for (int i = 0; i < after; ++i) {
        bench.step();
        furthest = std::max(furthest, length(bench.at(0)[corner] - pinnedAt));
    }
    made.asked.push_back({"furthest the corner went from where it was pinned", 0, furthest, 0.05, "cm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// A worn sleeve is pulled away from the arm by its hem and let go, as an artist sets it right.
Case sleeveLetGo(double particles) {
    Case made{
        .test = "rest",
        .group = "rest",
        .title = "Comes to rest after a pull",
        .label = "worn sleeve",
        .name = "a worn sleeve pulled at its hem and let go",
        .particles = particles,
        .properties = {Property::Hand, Property::Rest, Property::OnBody},
        .added = squeezeAdded,
        .says =
            "A loose sleeve hangs on an arm. A hand takes the lowest point of its hem, pulls it 5 cm down and 4 cm along the arm, holds it for a second and lets go. The sleeve should come to rest on the arm within two seconds, about where it lay, and never gain energy. The energy is counted from one step after the hand lets go: the count has height and speed in it, not the stretch the hand gave, which the cloth gives back in that step."};
    constexpr double spare = 1.0;
    Setup setup;
    setup.body = tests::limb({-40, 100, 0}, {40, 100, 0}, armOfSleeves, armOfSleeves, 48);
    sleeve(setup, setup.document.add(shirting()), particles, shirtRound(spare), shirtRound(spare), -12, 24);
    constexpr int after = 180;
    Bench bench(setup, made, 60 + 90 + after, 2 * framesShown);
    bench.step(60);
    const Vec3 lay = bench.middleOf(0);
    pullAndLetGo(bench, made, bench.nearest(0, {12, 100.0 - shirtRound(spare) - spare, 0}), {4, -5, 0}, after, true);
    made.asked.push_back({"way its middle is from where it lay before the pull", 0, length(bench.middleOf(0) - lay), 2, "cm"});
    askCrossings(made, bench);
    made.asked.push_back({"triangles the arm shows through", 0, static_cast<double>(bench.skinThrough()), 5, ""});
    return made;
}

constexpr const char* fundamentalsAdded = "2026-12-29 17:10";

// How much of a set-up's film is another one when it is made again: to the last digit, at any moment.
void askSameAs(Case& made,
               const std::vector<Case>& others) {
    double farthest = 0.0;
    for (const Case& again : others) {
        if (made.lost || again.lost) {
            farthest = std::numeric_limits<double>::quiet_NaN();  // lost cloth is not the same cloth
            break;
        }
        const auto compare = [&](const Moment& one, const Moment& other) {
            for (std::size_t i = 0; i < one.points.size(); ++i) {
                farthest = std::max(farthest, length(one.points[i] - other.points[i]));
            }
        };
        for (std::size_t f = 0; f < std::min(made.film.size(), again.film.size()); ++f) {
            compare(made.film[f], again.film[f]);
        }
        compare(made.film.back(), again.film.back());  // a film has more pictures where the cloth moves more
    }
    made.asked.push_back({"furthest a place is from where it was the first time, at any moment", 0, farthest * 10.0, 0.001, "mm"});
}

// The solver has no chance in it: a drape that is made again is the same drape, one after the other or four at once on
// four threads. It counts only for a drape that is right, so what the set-up asks itself is asked too.
Case madeAgain(const std::function<Case()>& setup,
               bool atOnce) {
    std::vector<std::future<Case>> running;
    for (int i = 0; atOnce && i < 3; ++i) {
        running.push_back(std::async(std::launch::async, setup));
    }
    Case made = setup();
    std::vector<Case> others;
    for (std::future<Case>& each : running) {
        others.push_back(each.get());
    }
    if (!atOnce) {
        others.push_back(setup());
    }
    made.test = "rest", made.group = "same", made.label = made.title,
    made.title = atOnce ? "Same drape with four at once" : "Same start, same drape",
    made.name += atOnce ? ", four at once" : ", done twice", made.properties = {Property::Rest},
    made.added = atOnce ? fundamentalsAdded : squeezeAdded;
    made.says =
        std::string(atOnce ? "The same thing is done four times at once, on four threads, and only the first is shown."
                           : "The same thing is done two times from the same start, and only the first is shown.") +
        " Every place of the cloth should be the same each time at every moment, to the last digit. It counts only for a drape that is right, so what the set-up asks itself is asked too.";
    std::erase_if(made.asked, [](const Asked& each) { return each.onTheWay; });
    askSameAs(made, others);
    return made;
}

// A sheet on the floor has nothing that moves it: laid there it stays, and dropped it lands and lies.
Case onTheFloor(bool dropped,
                double particles) {
    Case made{
        .test = "rest",
        .group = "rest",
        .title = dropped ? "Sheet dropped on the floor lies still" : "Sheet laid on the floor stays",
        .name = dropped ? "a sheet dropped flat from 20 cm" : "a sheet laid on the floor",
        .particles = particles,
        .properties = {Property::Rest},
        .added = fundamentalsAdded,
        .says =
            dropped
                ? "The sheet is let go flat, 20 cm above the floor. It should land where it was dropped, in the dashed square, and lie still and flat."
                : "The sheet lies flat on the floor, 3 mm above it, which is as far as the floor keeps cloth off by its setting. Nothing touches it for 3 s. It should not move at all, and not sink."};
    constexpr double side = 20.0;
    // Cloth lies as far above the floor as the floor keeps it off, which is a setting.
    const double lies = cloth::Ground{}.clearance;
    const Laid laid{{0, dropped ? 20.0 : lies, 0}, {1, 0, 0}, {0, 0, -1}};
    Setup setup;
    setup.ground = true;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, laid);
    Bench bench(setup, made, 210);
    bench.step(180);
    const std::vector<Vec3> before = bench.at(0);
    bench.step(30);
    double moved = 0.0;
    double from = 0.0;
    double highest = 0.0;
    double lowest = lies;
    for (std::size_t i = 0; i < before.size(); ++i) {
        const Vec3 at = bench.at(0)[i];
        const Vec3 began = flatAt(laid)(bench.flat()[0][i]);
        moved = std::max(moved, length(at - before[i]));
        from = std::max(from, length(Vec3{at.x - began.x, dropped ? 0.0 : at.y - began.y, at.z - began.z}));
        highest = std::max(highest, at.y);
        lowest = std::min(lowest, at.y);
    }
    made.asked.push_back(
        {dropped ? "furthest a place of it is from where it began, along the floor" : "furthest a place of it is from where it began", 0,
         from * 10.0, dropped ? 10.0 : 0.1, "mm"});
    made.asked.push_back({"highest place of it at the end, above where it lies flat", 0, std::max(0.0, highest - lies) * 10.0, 3, "mm"});
    made.asked.push_back({"deepest it is under where it lies flat", 0, std::max(0.0, lies - lowest) * 10.0, 0.1, "mm"});
    made.asked.push_back({"way it moved in the last half second", 0, moved * 10.0, 1, "mm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    askCrossings(made, bench);
    made.right.push_back(outline({{0, lies, 0}, laid.across, laid.up}, side, side));
    return made;
}

// How a falling sheet lies in the air.
enum class Lies : uint8_t { EdgeFirst, Flat, Tilted };

// A sheet that falls is still that sheet: no side of it gets longer and it does not turn. The air slows it by the way
// it lies: hardly edge first, much when flat, and tilted it glides to the side its lower edge points to.
Case fallingWhole(Lies how,
                  double particles) {
    Case made{
        .test = "fast",
        .group = "falls",
        .title = "Falling sheet keeps its shape",
        .label = how == Lies::EdgeFirst ? "edge first"
                 : how == Lies::Flat    ? "flat"
                                        : "tilted",
        .name = std::string("a sheet falls ") + (how == Lies::EdgeFirst ? "edge first"
                                                 : how == Lies::Flat    ? "flat"
                                                                        : "with one edge 8 cm lower than the other"),
        .particles = particles,
        .properties = {Property::Weight},
        .added = fundamentalsAdded,
        .says =
            std::string("A sheet is let go in the air, ") +
            (how == Lies::EdgeFirst ? "upright, so that the air hardly slows it"
             : how == Lies::Flat    ? "lying flat, so that the air slows it most"
                                    : "tilted by 30 degrees, so that one edge is 8 cm lower and the air pushes it to that side") +
            ", and falls for 0.75 s with nothing in the way. It should be in the dashed square then, with no side longer or shorter and not turned. The air pushes the same on all of a flat sheet, so it does not turn it."};
    constexpr double seconds = 0.75;
    constexpr double side = 16.0;
    constexpr int steps = 45;
    const double tilt = how == Lies::EdgeFirst ? pi / 2.0 : how == Lies::Flat ? 0.0 : pi / 6.0;
    const Laid laid{{0, 300, 0}, {1, 0, 0}, {0, std::sin(tilt), -std::cos(tilt)}};
    const Flight flight = flightOf(seconds, {}, {0, std::cos(tilt), std::sin(tilt)});
    Setup setup;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, laid);
    Bench bench(setup, made, steps);
    const std::vector<Vec3> began = bench.at(0);
    const Vec3 from = bench.middleOf(0);
    bench.step(steps);
    const Vec3 now = bench.middleOf(0);
    // Its two diagonals, before and after: what they turned by.
    double turned = 0.0;
    for (const auto& [a, b] : {std::pair{Vec2{-side / 2, -side / 2}, Vec2{side / 2, side / 2}},
                               std::pair{Vec2{side / 2, -side / 2}, Vec2{-side / 2, side / 2}}}) {
        const uint32_t one = bench.nearest(0, bench.at(0)[0] - began[0] + flatAt(laid)(a));
        const uint32_t other = bench.nearest(0, bench.at(0)[0] - began[0] + flatAt(laid)(b));
        const double alike = dot(normalized(began[other] - began[one]), normalized(bench.at(0)[other] - bench.at(0)[one]));
        turned = std::max(turned, std::acos(std::clamp(alike, -1.0, 1.0)) * 180.0 / pi);
    }
    const double fallen = -flight.gone.y;
    made.asked.push_back({"way fallen in 0.75 s", fallen, from.y - now.y, fallen * 0.01, "cm"});
    if (how == Lies::Tilted) {
        made.asked.push_back(
            {"way it glided to the side of its lower edge", flight.gone.z, now.z - from.z, std::abs(flight.gone.z) * 0.01, "cm"});
        made.asked.push_back({"way it went to the other side", 0, std::abs(now.x - from.x) * 10.0, 1, "mm"});
    } else {
        made.asked.push_back({"way it went to a side", 0, length(Vec3{now.x - from.x, 0, now.z - from.z}) * 10.0, 1, "mm"});
    }
    made.asked.push_back({"angle it turned", 0, turned, 1, "degrees"});
    made.asked.push_back({"most a triangle's side is longer than it was cut", 0, longestSide(bench, 0), 1, "%"});
    askCrossings(made, bench);
    made.right.push_back(outline({from + flight.gone, laid.across, laid.up}, side, side));
    return made;
}

// A heavy sheet falls faster than a light one: the air pushes on both alike, and the heavy one has more weight against it.
Case fallingWeights(double particles) {
    Case made{
        .test = "fast",
        .group = "falls",
        .title = "Heavy cloth falls faster than light",
        .name = "a light sheet and a heavy one fall flat side by side",
        .particles = particles,
        .properties = {Property::Weight},
        .added = fundamentalsAdded,
        .says =
            "A sheet of 60 g/m² (gold) and one of 600 g/m² (blue) are let go side by side, lying flat, and fall for 0.75 s. The air pushes on both alike, so the heavy one should fall much further. Each should be in its dashed square."};
    constexpr double seconds = 0.75;
    constexpr double side = 16.0;
    constexpr int steps = 45;
    constexpr std::array weights{60.0, 600.0};
    const std::array starts{Laid{{-12, 300, 0}, {1, 0, 0}, {0, 0, -1}}, Laid{{12, 300, 0}, {1, 0, 0}, {0, 0, -1}}};
    Setup setup;
    setup.sheet(side, side, setup.document.add(Fabric{.name = "light", .weight = weights[0]}), particles, starts[0]);
    setup.sheet(side, side, setup.document.add(Fabric{.name = "heavy", .weight = weights[1]}), particles, starts[1]);
    Bench bench(setup, made, steps);
    const std::array from{bench.middleOf(0).y, bench.middleOf(1).y};
    bench.step(steps);
    const std::array way{wayOf(gravity, seconds, air.dragOnFace, weights[0]), wayOf(gravity, seconds, air.dragOnFace, weights[1])};
    made.asked.push_back({"way the light one fell in 0.75 s", way[0], from[0] - bench.middleOf(0).y, way[0] * 0.01, "cm"});
    made.asked.push_back({"way the heavy one fell in 0.75 s", way[1], from[1] - bench.middleOf(1).y, way[1] * 0.01, "cm"});
    for (std::size_t i = 0; i < starts.size(); ++i) {
        made.right.push_back(outline({starts[i].middle - Vec3{0, way[i], 0}, starts[i].across, starts[i].up}, side, side));
    }
    return made;
}

// Cloth that falls long enough falls no faster: the air takes what its weight gives.
Case fallingLong(double particles) {
    Case made{
        .test = "fast",
        .group = "falls",
        .title = "Falling sheet reaches its highest speed",
        .name = "a sheet falls flat for 2 s",
        .particles = particles,
        .properties = {Property::Weight},
        .added = fundamentalsAdded,
        .says =
            "A sheet is let go lying flat and falls for 2 s with nothing in the way. It gets faster until the air takes as much speed as its weight gives, about 1.6 m/s for this cotton, and falls at that speed from then on, no faster."};
    constexpr double seconds = 2.0;
    constexpr double side = 16.0;
    constexpr int steps = 120;
    Setup setup;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, {{0, 300, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, steps);
    const double from = bench.middleOf(0).y;
    bench.step(steps - 36);
    const double early = bench.middleOf(0).y;
    bench.step(6);
    const double earlySpeed = (early - bench.middleOf(0).y) * 10.0;
    bench.step(24);
    const double before = bench.middleOf(0).y;
    bench.step(6);
    const double way = wayOf(gravity, seconds, air.dragOnFace);
    const double speed = speedOf(gravity, seconds - 0.05, air.dragOnFace);
    made.asked.push_back({"way fallen in 2 s", way, from - bench.middleOf(0).y, way * 0.01, "cm"});
    made.asked.push_back({"speed at the end", speed, (before - bench.middleOf(0).y) * 10.0, speed * 0.01, "cm/s"});
    made.asked.push_back({"speed it gained in the last half second", speed - speedOf(gravity, seconds - 0.55, air.dragOnFace),
                          (before - bench.middleOf(0).y) * 10.0 - earlySpeed, speed * 0.01, "cm/s"});
    made.asked.push_back({"most a triangle's side is longer than it was cut", 0, longestSide(bench, 0), 1, "%"});
    made.right.push_back(outline({Vec3{0, from - way, 0}, {1, 0, 0}, {0, 0, -1}}, side, side));
    return made;
}

// A sheet dropped flat lands when anything dropped from there lands, and lies.
Case landing(double particles) {
    Case made{
        .test = "rest",
        .group = "falls",
        .title = "Dropped sheet lands in time",
        .name = "a sheet dropped flat from 1 m lands",
        .particles = particles,
        .properties = {Property::Weight},
        .added = fundamentalsAdded,
        .says =
            "A sheet is let go flat, 1 m above the floor. It should reach the floor at the moment its weight and the air say, to a step of the solver, and lie there in the dashed square: not sooner, not later, and not bounce."};
    constexpr double side = 20.0;
    constexpr double above = 100.0;
    const double lies = cloth::Ground{}.clearance;
    const Laid laid{{0, above, 0}, {1, 0, 0}, {0, 0, -1}};
    Setup setup;
    setup.ground = true;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, laid);
    Bench bench(setup, made, 90);
    double low = 0.0;
    double high = 2.0;
    for (int i = 0; i < 60; ++i) {
        const double half = (low + high) / 2.0;
        (wayOf(gravity, half, air.dragOnFace) < above - lies ? low : high) = half;
    }
    double landed = never;
    double bounced = 0.0;
    for (int i = 0; i < 90; ++i) {
        bench.step();
        double lowest = 1e9;
        double highest = -1e9;
        for (const Vec3& each : bench.at(0)) {
            lowest = std::min(lowest, each.y), highest = std::max(highest, each.y);
        }
        if (landed == never && lowest <= lies + 0.01) {
            landed = bench.seconds();
        } else if (landed != never) {
            bounced = std::max(bounced, highest - lies);
        }
    }
    // A step is 1/60 s: the cloth is seen on the floor at the end of the step in which it lands.
    made.asked.push_back({.what = "seconds until it reaches the floor",
                          .right = high + 1.0 / 120.0,
                          .got = landed,
                          .halfAt = 1.0 / 60.0,
                          .unit = "s",
                          .within = 1.0 / 120.0});
    made.asked.push_back({"highest it comes off the floor again", 0, bounced * 10.0, 1, "mm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    made.right.push_back(outline({{0, lies, 0}, laid.across, laid.up}, side, side));
    return made;
}

// Cloth with only its weight and the air on it comes down, all of it, however it is bent. Air slows cloth; it never
// lifts it and never throws it about.
Case fallingBent(double particles) {
    Case made{
        .test = "rest",
        .group = "falls",
        .title = "Bent sheet comes down, all of it",
        .name = "a sheet bent in waves is dropped from 1.5 m",
        .particles = particles,
        .properties = {Property::Weight},
        .added = "2026-12-29 21:10",
        .says =
            "A sheet bent in waves 6 cm high is let go 1.5 m above the floor. The air pushes on every part of it by the way it faces, so it need not land flat or where it was dropped. But every part of it should be on the floor after 10 s, and none should ever be higher than the sheet was when it was let go."};
    constexpr double side = 40.0;
    constexpr double above = 150.0;
    constexpr double waves = 6.0;
    const double lies = cloth::Ground{}.clearance;
    Setup setup;
    setup.ground = true;
    setup.sheet(side, side, setup.document.add(Fabric{}), particles, {{0, above, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.bent.resize(1);
    setup.bent[0] = [=](Vec2 at) { return Vec3{at.x, above + waves * std::cos(at.x / 8.0), -at.y}; };
    Bench bench(setup, made, 600);
    double rose = 0.0;
    for (int i = 0; i < 600; ++i) {
        bench.step();
        for (const Vec3& each : bench.at(0)) {
            rose = std::isfinite(each.y) ? std::max(rose, each.y - (above + waves)) : never;
        }
    }
    double inTheAir = 0.0;
    for (const Vec3& each : bench.at(0)) {
        inTheAir += std::isfinite(each.y) && each.y <= lies + 0.01 ? 0.0 : 1.0;
    }
    made.asked.push_back({"particles that are not on the floor after 10 s", 0, inTheAir, 1, ""});
    made.asked.push_back({"highest a particle rose above where the sheet was let go", 0, rose, 1, "cm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// What happens beside a sheet that it has nothing to do with.
enum class Beside : uint8_t { Falls, HandPulls, SeamShuts };

// A sheet, and 25 cm beside it other cloth that it does not touch: a heavier one that falls, one that a hand pulls,
// two that a seam draws together. Done once with and once without the other cloth, the sheet is the same sheet.
Case leftAlone(Beside what,
               double particles) {
    Case made{
        .test = "rest",
        .group = "alone",
        .title = what == Beside::Falls       ? "Falls the same beside other cloth"
                 : what == Beside::HandPulls ? "A hand moves only the cloth it holds"
                                             : "A seam moves only the cloth it sews",
        .name = what == Beside::Falls       ? "a sheet falling beside a heavier, finer one"
                : what == Beside::HandPulls ? "a hung sheet beside one that a hand pulls"
                                            : "a hung sheet beside two pieces that a seam shuts",
        .particles = particles,
        .properties = what == Beside::Falls       ? Properties{Property::Weight}
                      : what == Beside::HandPulls ? Properties{Property::Rest, Property::Hand}
                                                  : Properties{Property::Rest, Property::Seam},
        .added = fundamentalsAdded,
        .says =
            what == Beside::Falls
                ? "The gold sheet is let go and falls for a third of a second. 25 cm beside it falls another, four times as heavy and with finer particles. The gold sheet should fall just as it does alone, which the dashed square shows: cloth does not fall faster or slower for what falls beside it."
            : what == Beside::HandPulls
                ? "The gold sheet hangs by its upper edge. 25 cm beside it hangs another, and a hand pulls its corner 10 cm aside and lets go. The gold sheet should hang just as it does alone, in the dashed square, and not move."
                : "The gold sheet hangs by its upper edge. 25 cm beside it a seam draws two pieces together from 5 cm apart. The gold sheet should hang just as it does alone, in the dashed square, and not move."};
    constexpr double side = 20.0;
    const int steps = what == Beside::Falls ? 20 : 180;
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};
    const Laid laid{{0, 100, 0}, x, y};
    const bool hung = what != Beside::Falls;
    double fastest = 0.0;
    const auto drape = [&](Case& into, bool beside) {
        Setup setup;
        const FabricId fabric = setup.document.add(Fabric{});
        setup.sheet(side, side, fabric, particles, laid);
        if (beside && what == Beside::Falls) {
            setup.sheet(side, side, setup.document.add(Fabric{.name = "heavy", .weight = 4.0 * Fabric{}.weight}), particles * 0.63,
                        {{side + 25, 100, 0}, x, y});
        }
        if (beside && what == Beside::HandPulls) {
            setup.sheet(side, side, fabric, particles, {{side + 25, 100, 0}, x, y});
        }
        if (beside && what == Beside::SeamShuts) {
            OpRef<Rect> left;
            OpRef<Rect> right;
            const PanelId a = setup.sheet(8, side, fabric, particles, {{side + 19, 100, 0}, x, y}, &left);
            const PanelId b = setup.sheet(8, side, fabric, particles, {{side + 32, 100, 0}, x, y}, &right);
            setup.document.add(Seam::between({a, left.right()}, {b, right.left()}));
        }
        Bench bench(setup, into, steps);
        const auto holdTopOf = [&](uint32_t panel) {
            for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
                if (bench.flat()[panel][i].y > side / 2.0 - 0.01) {
                    bench.pin(panel, i);
                }
            }
        };
        if (hung) {
            holdTopOf(0);
        }
        uint32_t point = 0;
        Vec3 from{};
        if (beside && what == Beside::HandPulls) {
            holdTopOf(1);
            point = bench.nearest(1, {side + 25 + side / 2.0, 100 - side / 2.0, 0});
            from = bench.at(1)[point];
        }
        if (beside && what == Beside::SeamShuts) {
            holdTopOf(1);
        }
        std::vector<Vec3> before;
        for (int i = 1; i <= steps; ++i) {
            if (beside && what == Beside::HandPulls && i > 30 && i <= 90) {
                bench.hold(static_cast<int>(into.panels[1] + point));
                bench.lead(1, point, from + Vec3{10.0 * std::min(1.0, (i - 30) / 30.0), 0, 6.0 * std::min(1.0, (i - 30) / 30.0)});
            } else if (beside && what == Beside::HandPulls && i == 91) {
                bench.letGo();
                bench.hold(-1);
            }
            before = bench.at(0);
            bench.step();
        }
        fastest = 0.0;
        for (std::size_t i = 0; i < before.size(); ++i) {
            fastest = std::max(fastest, length(bench.at(0)[i] - before[i]) * 60.0);
        }
        return std::pair{bench.at(0), bench.flat()[0]};
    };
    Case alone;
    const auto [without, flat] = drape(alone, false);
    const std::vector<Vec3> with = drape(made, true).first;
    double most = 0.0;
    for (std::size_t i = 0; i < with.size(); ++i) {
        most = std::max(most, length(with[i] - without[i]));
    }
    made.asked.push_back({"furthest a place of it is from where it is alone", 0, most * 10.0, 0.1, "mm"});
    if (hung) {
        made.asked.push_back({"its highest speed at the end", 0, fastest, 5, "cm/s"});
    }
    // Its outline as it is alone: the particles of its four corners.
    std::vector<Vec3>& line = made.right.emplace_back();
    for (const Vec2 corner : {Vec2{-side / 2, -side / 2}, Vec2{side / 2, -side / 2}, Vec2{side / 2, side / 2}, Vec2{-side / 2, side / 2},
                              Vec2{-side / 2, -side / 2}}) {
        line.push_back(without[static_cast<std::size_t>(
            std::ranges::min_element(flat, {}, [&](Vec2 each) { return length(each - corner); }) - flat.begin())]);
    }
    return made;
}

// A drape that is saved and opened again goes on as if nothing had happened: the file keeps all that the solver needs.
Case savedAndLoaded(double particles) {
    Case made{
        .test = "rest",
        .group = "same",
        .title = "Same drape after save and load",
        .name = "a curtain pulled and let go, saved and loaded on its way",
        .particles = particles,
        .properties = {Property::Rest, Property::Hand},
        .added = fundamentalsAdded,
        .says =
            "A hand pulls the corner of a hanging curtain aside and lets go. One second later, while it swings, the drape is saved and loaded again. Every place of the cloth should then be where it is without the save, at every moment and to the last digit, and the curtain should end hanging still in the dashed square."};
    constexpr double side = 30.0;
    const Laid laid{{0, 100, 0}, {1, 0, 0}, {0, 1, 0}};
    double fromRight = 0.0;
    double fastest = 0.0;
    const auto drape = [&](Case& into, bool saved) {
        Setup setup;
        setup.sheet(side, side, setup.document.add(Fabric{}), particles, laid);
        Bench bench(setup, into, 360);
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            if (bench.flat()[0][i].y > side / 2.0 - 0.01) {
                bench.pin(0, i);
            }
        }
        const uint32_t point = bench.nearest(0, {side / 2.0, 100.0 - side / 2.0, 0});
        const Vec3 from = bench.at(0)[point];
        bench.hold(static_cast<int>(point));
        for (int i = 1; i <= 60; ++i) {
            bench.lead(0, point, from + Vec3{-12, 8, 14} * std::min(1.0, i / 30.0));
            bench.step();
        }
        bench.letGo();
        bench.hold(-1);
        std::vector<std::vector<Vec3>> film;
        for (int i = 1; i <= 300; ++i) {
            if (saved && i == 61) {
                bench.saveAndLoad();
            }
            bench.step();
            film.push_back(bench.at(0));
        }
        fromRight = farthestFrom(bench, {flatAt(laid)});
        fastest = bench.fastest();
        return film;
    };
    Case straight;
    const std::vector<std::vector<Vec3>> without = drape(straight, false);
    const std::vector<std::vector<Vec3>> with = drape(made, true);
    double farthest = 0.0;
    for (std::size_t f = 0; f < with.size(); ++f) {
        for (std::size_t i = 0; i < with[f].size(); ++i) {
            farthest = std::max(farthest, length(with[f][i] - without[f][i]));
        }
    }
    made.asked.push_back({"furthest a place is from where it is without the save, at any moment", 0, farthest * 10.0, 0.001, "mm"});
    made.asked.push_back({"furthest a place of it is from where it hung", 0, fromRight, 1, "cm"});
    made.asked.push_back({"speed of the fastest particle at the end", 0, fastest, 5, "cm/s"});
    made.right.push_back(outline(laid, side, side));
    return made;
}

// Bent round an upright middle line, `radius` off it, the front outwards.
std::function<Vec3(Vec2)> roundPost(double radius,
                                    double level) {
    return [=](Vec2 at) { return Vec3{radius * std::sin(at.x / radius), level + at.y, radius * std::cos(at.x / radius)}; };
}
Vec3 awayFromPost(Vec3 place) { return normalized(Vec3{place.x, 0, place.z}); }

// Pins the upper edge of a panel, `tall` high.
void holdTop(Bench& bench,
             uint32_t panel,
             double tall) {
    for (uint32_t i = 0; i < bench.at(panel).size(); ++i) {
        if (bench.flat()[panel][i].y > tall / 2.0 - 0.01) {
            bench.pin(panel, i);
        }
    }
}

// A belt of two halves is put on over a loose dress that is worn already: it draws in all that the dress is wider than it.
// The post widens downwards as hips do, so a belt that has come loose slides down no further than to where it fits.
Case beltOver(double times,
              double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Belt over a wider tube",
        .label = words("× %.2f wide", times),
        .name = words("a belt sewn shut over a hanging tube %.2f times as wide", times),
        .nextMilestone = true,
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnItself, Property::OnBody, Property::Seam},
        .added = "2026-12-24 02:30",
        .says =
            "A tube of cloth hangs round a post that widens downwards, held at its top. After a second the two halves of a belt are sewn shut round it. The tube is " +
            words("%.2f", times) +
            " times as wide as the belt. The belt should end over the tube all the way round, and the tube should lie in folds under it."};
    constexpr double post = 10.0;
    constexpr double widens = 0.1;
    constexpr double height = 4.0;
    constexpr double tall = 26.0;
    constexpr double level = 100.0;
    constexpr double belt = post + 0.5;
    const double tube = belt * times;
    const double start = tube + 1.5;
    Setup setup;
    setup.body = tests::limb({0, level - 40, 0}, {0, level + 40, 0}, post + 40 * widens, post - 40 * widens, 48);
    OpRef<Rect> dress;
    OpRef<Rect> front;
    OpRef<Rect> back;
    const PanelId a = setup.sheet(2.0 * pi * tube, tall, setup.document.add(shirting()), particles, {}, &dress);
    setup.bent.back() = roundPost(tube, level);
    const FabricId strap = setup.document.add(Fabric{});
    const PanelId b = setup.sheet(pi * belt, height, strap, particles, {}, &front);
    setup.bent.back() = roundPost(start, level);
    const PanelId c = setup.sheet(pi * belt, height, strap, particles, {}, &back);
    setup.bent.back() = [behind = roundPost(start, level)](Vec2 at) {
        const Vec3 before = behind(at);
        return Vec3{-before.x, before.y, -before.z};
    };
    setup.document.add(Seam::between({a, dress.right()}, {a, dress.left()}));
    setup.document.add(Seam::between({b, front.right()}, {c, back.left()}));
    setup.document.add(Seam::between({c, back.right()}, {b, front.left()}));
    constexpr int before = 60;
    constexpr int steps = 240;
    Bench bench(setup, made, before + steps);
    holdTop(bench, 0, tall);
    bench.drapeBefore({1, 2}, before);
    holdTop(bench, 0, tall);
    askSewnOver(made, bench, pi * (start - belt), steps);
    askAtRest(made, bench);
    // All that is worth nothing to a belt that fell through the tube: it is shut and at rest, and crosses nothing. So one
    // question counts all that can be wrong, and it alone gives points. A belt that is gone whole, under the tube or off its
    // place, is worse than any that is stuck half through: it counts as a thousand places.
    for (Asked& each : made.asked) {
        each.onTheWay = true;
    }
    double gone = 0.0;
    for (const uint32_t p : {1U, 2U}) {
        for (const Vec3& place : bench.at(p)) {
            gone += std::abs(place.y - level) > height / 2.0 + (belt - post) / widens || coveredBy(bench, 0, place, awayFromPost(place))
                        ? 1.0
                        : 0.0;
        }
    }
    const double wrong =
        static_cast<double>(bench.crossings()) + 1000.0 * gone / static_cast<double>(bench.at(1).size() + bench.at(2).size());
    made.asked.push_back(
        {"places where cloth goes through cloth, or the belt lies under the tube or has left its place", 0, wrong, 20, ""});
    return made;
}

// A skirt and its lining are sewn to the same edge of a waistband, both wider than it: which one lies inside is settled
// where they start, and has to stay so through the folds the seam draws them into.
Case linedBand(double times,
               double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Skirt and lining in one band",
        .label = words("× %.1f wide", times),
        .name = words("a tube and its lining, %.1f times as wide as the band both are sewn to", times),
        .nextMilestone = true,
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnItself, Property::Seam},
        .added = "2026-12-24 02:30",
        .says =
            "Two tubes of cloth, one inside the other, are sewn to one edge of a held ring, as a skirt and its lining to a waistband. The outer one is " +
            words("%.1f", times) +
            " times as wide as the ring, the inner one 1 cm nearer to the middle all round. The inner one should stay inside."};
    constexpr double ring = 10.5;
    constexpr double height = 4.0;
    constexpr double tall = 30.0;
    constexpr double level = 120.0;
    constexpr double gap = 1.0;
    const double outer = ring * times;
    const double inner = outer - 1.0;
    Setup setup;
    const FabricId fabric = setup.document.add(suiting());
    const FabricId thin = setup.document.add(shirting());
    OpRef<Rect> band;
    OpRef<Rect> lining;
    OpRef<Rect> skirt;
    const PanelId a = setup.sheet(2.0 * pi * ring, height, fabric, particles, {}, &band);
    setup.bent.back() = roundPost(ring, level + height / 2.0);
    const PanelId b = setup.sheet(2.0 * pi * inner, tall, thin, particles, {}, &lining);
    setup.bent.back() = roundPost(inner, level - gap - tall / 2.0);
    const PanelId c = setup.sheet(2.0 * pi * outer, tall, fabric, particles, {}, &skirt);
    setup.bent.back() = roundPost(outer, level - gap - tall / 2.0);
    setup.pinned = {0};
    setup.document.add(Seam::between({a, band.right()}, {a, band.left()}));
    setup.document.add(Seam::between({b, lining.right()}, {b, lining.left()}));
    setup.document.add(Seam::between({c, skirt.right()}, {c, skirt.left()}));
    setup.document.add(Seam::between({a, band.bottom()}, {b, lining.top()}));
    setup.document.add(Seam::between({a, band.bottom()}, {c, skirt.top()}));
    constexpr int steps = 240;
    Bench bench(setup, made, steps);
    askSewnOver(made, bench, gap + 2.0 * pi * (outer - ring) / 4.0, steps);
    askAtRest(made, bench);
    // Seams that shut and cloth that comes to rest are worth nothing to a lining that is through the skirt: shown alone.
    for (Asked& each : made.asked) {
        each.onTheWay = true;
    }
    made.asked.push_back({"places where cloth goes through cloth at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    askCovered(made, bench, "part of the outer tube that is under the lining", {2}, {1}, awayFromPost);
    return made;
}

// A narrow band that starts turned over is drawn to the edge of a wider piece and round a post by its seams at once, as
// the elastic at the top of a strapless dress. All of it lies near a seam.
Case turnedOver(double particles) {
    Case made{
        .test = "over",
        .group = "layers",
        .title = "Narrow band folded over an edge",
        .name = "a narrow band folded over the edge of a tube, both drawn tight by their seams",
        .nextMilestone = true,
        .particles = particles,
        .properties = {Property::OnCloth, Property::OnItself, Property::OnBody, Property::Seam},
        .added = "2026-12-24 04:30",
        .says =
            "A tube and a narrow band along its upper edge, both of two halves, are sewn shut round a post, a fifth tighter than it. The band's particles are half as far apart as the tube's. The band starts turned over, clear of the tube, and the seam between the two has a fold of 180 degrees: the band should lie flat on the outside of the tube, and not go through it."};
    constexpr double post = 10.0;
    constexpr double width = 25.0;
    constexpr double tall = 22.0;
    constexpr double height = 2.0;
    constexpr double level = 100.0;
    constexpr double round = 2.0 * width / pi;
    constexpr double clear = 20.0 - round;
    constexpr double leans = 120.0 * pi / 180.0;
    constexpr double gap = 0.5;
    Setup setup;
    setup.body = tests::limb({0, level - 40, 0}, {0, level + 40, 0}, post, post, 48);
    const FabricId fabric = setup.document.add(shirting());
    // Each half is a quarter of a circle, well clear of the post. `out` is how far a place is off it, `up` how far above the seam.
    const auto half = [&](double panelWide, double panelTall, double apart, bool behind, OpRef<Rect>* rect,
                          const std::function<Vec2(double)>& outAndUp) {
        const PanelId one = setup.sheet(panelWide, panelTall, fabric, apart, {}, rect);
        setup.bent.back() = [=](Vec2 at) {
            const Vec2 off = outAndUp(at.y + panelTall / 2.0);
            const double angle = at.x / round;
            const double z = clear + (round + off.x) * std::cos(angle);
            const double x = (round + off.x) * std::sin(angle);
            return behind ? Vec3{-x, level + off.y, -z} : Vec3{x, level + off.y, z};
        };
        return one;
    };
    const auto hangs = [=](double fromFoot) { return Vec2{0.0, fromFoot - tall}; };
    const auto turned = [=](double fromSeam) { return Vec2{fromSeam * std::sin(leans), gap + fromSeam * std::cos(leans)}; };
    OpRef<Rect> front;
    OpRef<Rect> back;
    OpRef<Rect> bandFront;
    OpRef<Rect> bandBack;
    const PanelId a = half(width, tall, particles, false, &front, hangs);
    const PanelId b = half(width, tall, particles, true, &back, hangs);
    const PanelId c = half(width, height, particles / 2.0, false, &bandFront, turned);
    const PanelId d = half(width, height, particles / 2.0, true, &bandBack, turned);
    setup.document.add(Seam::between({a, front.right()}, {b, back.left()}));
    setup.document.add(Seam::between({b, back.right()}, {a, front.left()}));
    setup.document.add(Seam::between({c, bandFront.right()}, {d, bandBack.left()}));
    setup.document.add(Seam::between({d, bandBack.right()}, {c, bandFront.left()}));
    for (Seam folded : {Seam::between({a, front.top()}, {c, bandFront.bottom()}), Seam::between({b, back.top()}, {d, bandBack.bottom()})}) {
        folded.fold = 180.0;
        setup.document.add(folded);
    }
    constexpr int steps = 180;
    Bench bench(setup, made, steps);
    askSewnOver(made, bench, 2.0 * clear + round, steps);
    askAtRest(made, bench);
    // Shut, at rest and with no crossing is worth nothing to a band that ended under the tube: these are shown alone. As with
    // the belt a band that is gone whole counts as a thousand places; asked is its free half, as at the seam it is on neither side.
    for (Asked& each : made.asked) {
        each.onTheWay = true;
    }
    double gone = 0.0;
    double asked = 0.0;
    for (const uint32_t p : {2U, 3U}) {
        for (std::size_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.flat()[p][i].y < 0.0) {
                continue;
            }
            const Vec3 place = bench.at(p)[i];
            const Vec3 out = awayFromPost(place);
            const bool under = coveredBy(bench, 0, place, out) || coveredBy(bench, 1, place, out);
            const bool over = coveredBy(bench, 0, place, out * -1.0) || coveredBy(bench, 1, place, out * -1.0);
            asked += 1.0, gone += under || !over ? 1.0 : 0.0;
        }
    }
    made.asked.push_back({"part of the band's free half that is not on the outside of the tube", 0, 100.0 * gone / asked, 5, "%", true});
    made.asked.push_back({"places where cloth goes through cloth, or the band has left the outside of the tube", 0,
                          static_cast<double>(bench.crossings()) + 1000.0 * gone / asked, 20, ""});
    return made;
}

// Cloth that starts through cloth, as a hand, a new pattern or a bad start leaves it. The solver has to see which part is on
// the wrong side and bring that back. How long that takes is shown. `wrong` says how much of the cloth is on the wrong side at
// the end: cloth that went through whole crosses nothing.
void untangle(Case& made,
              Bench& bench,
              const std::string& what,
              const std::function<double()>& wrong) {
    constexpr int steps = 240;
    int crossed = 0;  // the last step at which some cloth goes through cloth
    for (int i = 1; i <= steps; ++i) {
        bench.step();
        if (!made.film.back().crossing.empty()) {
            crossed = i;
        }
    }
    made.asked.push_back({what, 0, wrong(), 10, "%", true});
    askCrossings(made, bench);
    made.asked.push_back(
        {"seconds until no cloth goes through cloth any more, 4 if some still does", 0, crossed / 60.0, 1, "s", true, true});
}

// How much of the second panel is not in front of the first where it lies over it: `behind` counts what the first covers.
double partBehind(const Bench& bench) {
    double behind = 0.0;
    for (const Vec3& place : bench.at(1)) {
        behind += coveredBy(bench, 0, place, {0, 0, 1}) ? 100.0 : 0.0;
    }
    return behind / static_cast<double>(bench.at(1).size());
}

// The two hang from their upper edges, the second in front of the first.
Bench hungThrough(Setup& setup,
                  Case& made,
                  double wide,
                  double particles,
                  const std::function<Vec3(Vec3)>& bent) {
    constexpr double side = 24.0;
    constexpr double middle = 100.0;
    constexpr double apart = 0.8;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.sheet(side, side, fabric, particles, {{0, middle, 0}, {1, 0, 0}, {0, 1, 0}});
    setup.sheet(wide, side, fabric, particles, {});
    setup.bent.back() = [=](Vec2 at) { return bent({at.x + 0.37, middle + at.y + 0.23, apart}); };  // no particle right in front of another
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t p = 0; p < 2; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.flat()[p][i].y > side / 2.0 - 0.01) {
                bench.pin(p, i);
            }
        }
    }
    return bench;
}

constexpr const char* tangledSince = "2026-12-24 14:30";

enum class Through : uint8_t { Corner, Middle, LowerPart };
Case hungCrossed(Through what,
                 double particles) {
    Case made{
        .test = "tangled",
        .group = "repairs",
        .title = "Hung sheet starts through another",
        .label = what == Through::Corner   ? "corner"
                 : what == Through::Middle ? "middle"
                                           : "lower part",
        .name = what == Through::Corner   ? "a corner of a hung sheet is through the sheet behind it"
                : what == Through::Middle ? "the middle of a hung sheet bulges through the sheet behind it"
                                          : "the lower part of a hung sheet is through the sheet behind it",
        .particles = particles,
        .properties = {Property::OnCloth},
        .added = tangledSince,
        .says =
            what == Through::LowerPart
                ? "Two sheets hang from their upper edges. The lower third of the front one starts behind the other, from side to side. It should come back and hang in front."
                : "Two sheets hang from their upper edges. A part of the front one starts through the other. It should come back and hang in front."};
    Setup setup;
    Bench bench = hungThrough(setup, made, what == Through::LowerPart ? 18.0 : 24.0, particles, [=](Vec3 at) {
        if (what == Through::Middle) {
            return at - Vec3{0, 0, 2.6 * std::exp(-(at.x * at.x + (at.y - 98.0) * (at.y - 98.0)) / 30.0)};
        }
        // Bent back along a line, level or across the corner.
        const Vec3 on = what == Through::Corner ? Vec3{12, 98, at.z} : Vec3{0, 96, at.z};
        const Vec3 out = what == Through::Corner ? normalized(Vec3{1, -1, 0}) : Vec3{0, -1, 0};
        const double past = dot(at - on, out);
        return past <= 0.0 ? at : at + out * (past * (std::cos(0.7) - 1.0)) - Vec3{0, 0, past * std::sin(0.7)};
    });
    untangle(made, bench, "part of the front sheet that is behind the other", [&] { return partBehind(bench); });
    return made;
}

// Either may end on top: nothing says which one belongs there.
Case crossedOnTheFloor(double particles) {
    Case made{
        .test = "tangled",
        .group = "repairs",
        .title = "Two sheets start through each other",
        .label = "on the floor",
        .name = "two sheets that lie through each other on the floor",
        .particles = particles,
        .properties = {Property::OnCloth},
        .added = tangledSince,
        .says =
            "Two sheets lie on the floor. At the left one is on top, at the right the other. One of them should end on top everywhere, no matter which."};
    constexpr double wide = 24.0;
    constexpr double deep = 18.0;
    constexpr double steep = 0.1;
    Setup setup;
    setup.ground = true;
    const FabricId fabric = setup.document.add(Fabric{});
    for (const double way : {1.0, -1.0}) {
        setup.sheet(wide, deep, fabric, particles, {});
        setup.bent.back() = [=](Vec2 at) {
            return Vec3{at.x + (way < 0.0 ? 0.37 : 0.0), 1.8 + way * steep * at.x, -at.y + (way < 0.0 ? 0.23 : 0.0)};
        };
    }
    Bench bench(setup, made, 240, 2 * framesShown);
    untangle(made, bench, "part of a sheet that is not on the side most of it is on", [&] {
        double over = 0.0;
        double under = 0.0;
        for (const Vec3& place : bench.at(1)) {
            if (coveredBy(bench, 0, place, {0, 1, 0})) {
                under += 1.0;
            } else if (coveredBy(bench, 0, place, {0, -1, 0})) {
                over += 1.0;
            }
        }
        return 100.0 * std::min(over, under) / std::max(over + under, 1.0);
    });
    made.asked.push_back({"distance between the two sheets", Fabric{}.thickness * 10.0,
                          std::abs(bench.middleOf(1).y - bench.middleOf(0).y) * 10.0, 0.25, "mm"});
    return made;
}

Case loopThroughItself(double particles) {
    Case made{
        .test = "tangled",
        .group = "repairs",
        .title = "Lower edge gone through itself",
        .name = "a hung sheet whose lower edge has gone round and through itself",
        .particles = particles,
        .properties = {Property::OnItself},
        .added = tangledSince,
        .says =
            "A sheet hangs from its upper edge. Its lower part goes round in a loop and its last 5 cm stick out through the sheet at the back. They should slip back out and all of it should hang straight."};
    constexpr double wide = 18.0;
    constexpr double tall = 30.0;
    constexpr double top = 115.0;
    constexpr double straight = 14.0;
    constexpr double round = 2.2;
    constexpr double turned = 1.6 * pi;
    Setup setup;
    setup.sheet(wide, tall, setup.document.add(Fabric{}), particles, {});
    setup.bent.back() = [=](Vec2 at) {
        const double down = tall / 2.0 - at.y;
        const double angle = std::clamp((down - straight) / round, 0.0, turned);
        const double past = std::max(0.0, down - straight - turned * round);
        return Vec3{at.x, top - std::min(down, straight) - round * std::sin(angle) - past * std::cos(turned),
                    round - round * std::cos(angle) + past * std::sin(turned)};
    };
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    untangle(made, bench, "how much higher than straight its lower edge hangs, of its length", [&] {
        double highest = 0.0;
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            if (bench.flat()[0][i].y < -tall / 2.0 + 0.01) {
                highest = std::max(highest, bench.at(0)[i].y - (top - tall));
            }
        }
        return 100.0 * highest / tall;
    });
    made.right.push_back(outline({{0, top - tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, wide, tall));
    return made;
}

// The three layers of the pleat lie in their order at the top, and in the opposite one below.
Case pleatCaught(double particles) {
    Case made{
        .test = "tangled",
        .group = "repairs",
        .title = "Pleat caught on the wrong side",
        .name = "a pressed pleat whose lower half is caught on the wrong side",
        .particles = particles,
        .properties = {Property::OnItself, Property::Fold},
        .added = tangledSince,
        .says =
            "A sheet with one pressed knife pleat hangs from its upper edge. In its lower half the layers start in the opposite order, so that they go through each other half way down. They should change places and lie as they are pressed."};
    constexpr double wide = 26.0;
    constexpr double tall = 24.0;
    constexpr double first = 10.0;
    constexpr double second = 16.0;
    constexpr double layer = 0.5;
    Setup setup;
    OpRef<Rect> rect;
    const PanelId sheet = setup.sheet(wide, tall, setup.document.add(Fabric{}), particles, {}, &rect);
    for (const auto& [at, angle] : {std::pair{first, -180.0}, {second, 180.0}}) {
        const OpRef<LineBetween> line = setup.document.add(
            sheet,
            LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
        setup.document.add(sheet, Crease{.line = line.line(), .angle = angle});
    }
    constexpr double pleat = second - first;
    setup.bent.back() = [=](Vec2 at) {
        const double along = at.x + wide / 2.0;
        const double order = layer * std::clamp((at.y + 2.0) / 5.0, -1.0, 1.0);
        const double folded = std::clamp((along - first) / pleat, 0.0, 1.0);
        return Vec3{along - 2.0 * pleat * folded - 7.0, 100.0 + at.y, -2.0 * order * folded};
    };
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    untangle(made, bench, "part of the pleat's lower half that is in front of the cloth it belongs behind", [&] {
        double inFront = 0.0;
        double all = 0.0;
        for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
            const Vec2 at = bench.flat()[0][i];
            const double along = at.x + wide / 2.0;
            if (at.y > -2.0 || along < first + 1.0 || along > second - 1.0) {
                continue;
            }
            const Vec2 over{2.0 * first - along - wide / 2.0, at.y};  // the place it was folded onto
            const auto there = static_cast<std::size_t>(
                std::ranges::min_element(bench.flat()[0], {}, [&](Vec2 each) { return std::hypot(each.x - over.x, each.y - over.y); }) -
                bench.flat()[0].begin());
            all += 1.0, inFront += bench.at(0)[i].z > bench.at(0)[there].z ? 1.0 : 0.0;
        }
        return 100.0 * inFront / all;
    });
    return made;
}

// As a sleeve or a trouser leg is turned up: the tube starts straight, and its crease alone brings the hem up. On its way
// over, the hem has to be nearly twice as long round as it is cut, so cloth that gives little cannot do it at once.
Case hemTurnedUp(double particles) {
    Case made{
        .test = "turned",
        .group = "folds",
        .title = "Tube's hem turned up by a crease",
        .name = "a hanging tube whose hem a crease turns up",
        .nextMilestone = true,
        .particles = particles,
        .properties = {Property::OnItself, Property::Fold, Property::Seam},
        .added = "2026-12-29 15:10",
        .says =
            "A tube hangs straight from its upper edge. A crease of 170 degrees, 6 cm above its lower edge, turns the hem up on the outside. The hem should end lying on the tube all the way round, its edge 6 cm above the fold, and none of it inside."};
    constexpr double around = 40.0;
    constexpr double tall = 30.0;
    constexpr double hem = 6.0;
    constexpr double middle = 100.0;
    constexpr double round = around / (2.0 * pi);
    Setup setup;
    OpRef<Rect> rect;
    const PanelId tube = setup.sheet(around, tall, setup.document.add(Fabric{}), particles, {}, &rect);
    setup.bent.back() = [=](Vec2 at) {
        const double angle = at.x / around * 2.0 * pi;
        return Vec3{round * std::sin(angle), middle + at.y, round * std::cos(angle)};
    };
    const OpRef<LineBetween> line = setup.document.add(
        tube,
        LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, Expr(hem)}, .to = rect.bottomRight(), .toOffset = {0_cm, Expr(hem)}});
    setup.document.add(tube, Crease{.line = line.line(), .angle = 170.0});
    setup.document.add(Seam::between({tube, rect.left()}, {tube, rect.right()}));
    Bench bench(setup, made, 240, 2 * framesShown);
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].y > tall / 2.0 - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(240);
    const double fold = middle + hem - tall / 2.0;
    double edge = 0.0;
    double edges = 0.0;
    double off = 0.0;
    double inside = 0.0;
    double all = 0.0;
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        const double cut = bench.flat()[0][i].y + tall / 2.0;  // above the lower edge, as it was cut
        const Vec3 place = bench.at(0)[i];
        if (cut < 0.01) {
            edge += place.y - fold, edges += 1.0;
        }
        if (cut < hem - 1.0) {
            const Vec3 out = normalized(Vec3{place.x, 0, place.z});
            off = std::max(off, std::abs(std::hypot(place.x, place.z) - round));
            all += 1.0, inside += coveredBy(bench, 0, place + out * 0.02, out) ? 1.0 : 0.0;
        }
    }
    made.asked.push_back({"edge of the hem above the fold", hem, edge / edges, 1, "cm"});
    made.asked.push_back({"furthest the hem stands off the tube", Fabric{}.thickness * 10.0, off * 10.0, 0.5, "mm"});
    made.asked.push_back({"part of the hem that is inside the tube", 0, 100.0 * inside / all, 10, "%"});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, openStitch, "mm"});
    askCrossings(made, bench);
    askAtRest(made, bench);
    return made;
}

// Runs the set-ups, so many at once: whoever has finished one takes the next, so that a long one keeps no other waiting.
// The answers come in the order of the set-ups and do not depend on how many run at once; the time of a step does.
std::vector<Case> run(const std::vector<std::function<Case()>>& setups,
                      unsigned atOnce,
                      bool again) {
    std::vector<Case> cases(setups.size());
    std::vector<std::exception_ptr> failed(setups.size());
    std::atomic<std::size_t> next{0};
    const auto take = [&] {
        for (std::size_t i = next++; i < setups.size(); i = next++) {
            try {
                cases[i] = setups[i]();
                if (again) {
                    askSameAs(cases[i], {setups[i]()});
                }
                if (cases[i].lost) {
                    for (Asked& each : cases[i].asked) {
                        each.got = std::numeric_limits<double>::quiet_NaN();
                    }
                }
            } catch (...) {
                failed[i] = std::current_exception();
            }
        }
    };
    {
        std::vector<std::jthread> others;
        for (unsigned k = 1; k < atOnce; ++k) {
            others.emplace_back(take);
        }
        take();
    }
    for (const std::exception_ptr& each : failed) {
        if (each) {
            std::rethrow_exception(each);
        }
    }
    return cases;
}

void writeJson(std::ostream& out,
               const std::string& name,
               const std::vector<Case>& cases,
               bool timed) {
    const auto points = [&](const std::vector<Vec3>& all) {
        out << '[';
        for (std::size_t i = 0; i < all.size(); ++i) {
            out << (i ? "," : "") << std::lround(all[i].x * kept) << ',' << std::lround(all[i].y * kept) << ','
                << std::lround(all[i].z * kept);
        }
        out << ']';
    };
    // The first frame, and of each other how far it is from the one before: cloth at rest is all noughts.
    const auto film = [&](const std::vector<Moment>& frames) {
        out << '[';
        for (std::size_t f = 0; f < frames.size(); ++f) {
            out << (f ? ",[" : "[");
            for (std::size_t i = 0; i < frames[f].points.size(); ++i) {
                const auto moved = [&](double Vec3::* of) {
                    return std::lround(frames[f].points[i].*of * kept) - (f ? std::lround(frames[f - 1].points[i].*of * kept) : 0);
                };
                out << (i ? "," : "") << moved(&Vec3::x) << ',' << moved(&Vec3::y) << ',' << moved(&Vec3::z);
            }
            out << ']';
        }
        out << ']';
    };
    const auto each = [&](const auto& all, const auto& write) {
        out << '[';
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (i) {
                out << ',';
            }
            write(all[i]);
        }
        out << ']';
    };
    const auto corners = [&](const auto& t) { out << t[0] << ',' << t[1] << ',' << t[2]; };
    out << "{\"name\":\"" << name << "\",\"timed\":" << (timed ? "true" : "false") << ",\"cases\":";
    each(cases, [&](const Case& c) {
        out << "{\"test\":\"" << c.test << "\",\"group\":\"" << c.group << "\",\"title\":\"" << c.title << "\",\"label\":\"" << c.label
            << "\",\"next\":" << (c.nextMilestone ? "true" : "false") << ",\"chance\":" << (c.endsByChance ? "true" : "false")
            << ",\"name\":\"" << c.name << "\",\"particles\":" << c.particles << ",\"properties\":";
        each(c.properties, [&](Property p) { out << '"' << nameOf(p) << '"'; });
        out << ",\"waits\":";
        each(waitsFor(c), [&](const std::string& part) { out << '"' << part << '"'; });
        out << ",\"added\":\"" << c.added << "\",\"says\":\"" << c.says << "\",\"ms\":" << c.milliseconds
            << ",\"stretchIterations\":" << c.lengthIterations << ",\"asked\":";
        each(c.asked, [&](const Asked& a) {
            out << "{\"what\":\"" << a.what << "\",\"right\":" << a.right << ",\"got\":" << (std::isfinite(a.got) ? a.got : -999.0)
                << ",\"half\":" << a.halfAt << ",\"atMost\":" << (a.atMost ? "true" : "false")
                << ",\"onTheWay\":" << (a.onTheWay || !a.shownOnlyBecause.empty() ? "true" : "false") << ",\"why\":\"" << a.shownOnlyBecause
                << '"' << ",\"unit\":\"" << a.unit << "\",\"points\":" << a.points() << '}';
        });
        // Each number of a fabric, and whether the set-up has it other than a new document does.
        out << ",\"fabrics\":", each(c.fabrics, [&](const auto& cut) {
            const Fabric& fabric = cut.first;
            out << "{\"name\":\"" << fabric.name << "\",\"panels\":", each(cut.second, [&](std::size_t p) { out << p; });
            out << ",\"numbers\":";
            each(fabricNumbers, [&](const FabricNumber& of) {
                out << "[\"" << of.name << "\"," << fabric.*of.number << ",\"" << of.unit << "\","
                    << (fabric.*of.number == Fabric{}.*of.number ? "false" : "true") << ']';
            });
            out << '}';
        });
        out << ",\"triangles\":", each(c.triangles, corners);
        out << ",\"panels\":", each(c.panels, [&](std::size_t p) { out << p; });
        out << ",\"thick\":", each(c.thick, [&](double t) { out << t; });
        out << ",\"stitches\":", each(c.stitches, [&](const auto& s) { out << s[0] << ',' << s[1]; });
        out << ",\"kept\":" << kept;
        out << ",\"times\":", each(c.film, [&](const Moment& m) { out << m.time; });
        out << ",\"raised\":", each(c.film, [&](const Moment& m) { out << std::lround(m.raised * kept); });
        out << ",\"hand\":", each(c.film, [&](const Moment& m) { out << m.hand; });
        out << ",\"pinned\":", each(c.pinned, [&](std::size_t p) { out << p; });
        out << ",\"creased\":", each(c.creased, [&](std::size_t p) { out << p; });
        out << ",\"ground\":" << (c.ground ? "true" : "false");
        out << ",\"crossing\":", each(c.film, [&](const Moment& m) { each(m.crossing, [&](std::size_t t) { out << t; }); });
        out << ",\"frames\":", film(c.film);
        out << ",\"right\":", each(c.right, points);
        out << ",\"body\":", points(c.body.points);
        out << ",\"bodyTriangles\":", each(c.body.triangles, corners);
        out << '}';
    });
    out << '}';
}

// The sizes of particles named after --sizes, as in 2,1.
constexpr const char* topologyAdded = "2026-12-30 17:00";

// The mesher scatters a panel's particles by chance, counted from the panel's anchor: with another anchor the same
// sheet gets other triangles. So many meshes of one strip are asked beside each other.
constexpr std::size_t meshesOfAStrip = 4;
void meshAnew(Setup& setup,
              PanelId sheet,
              std::size_t which) {
    Arrangement arrangement = setup.document.get(sheet).arrangement;
    arrangement.anchor = Vec2{37.3, 23.7} * static_cast<double>(which);
    setup.document.arrange(sheet, arrangement);
}

// The answers of one question for each mesh of a strip: each is asked, and how far the meshes lie apart. A set-up is
// as right as its worst answer, so one mesh that is off shows.
void askOfEachMesh(Case& made,
                   const std::string& what,
                   double right,
                   std::span<const double> got,
                   double halfAt,
                   const std::string& unit) {
    for (std::size_t k = 0; k < got.size(); ++k) {
        made.asked.push_back({what + ", mesh " + std::to_string(k + 1), right, got[k], halfAt, unit});
    }
    const auto [least, most] = std::ranges::minmax(got);
    made.asked.push_back({"the meshes apart, in % of the right answer", 0, 100.0 * (most - least) / right, 10, "%"});
}

// Four strips of one fabric hang side by side, each meshed anew. The fabric decides how far they stretch.
Case hungOfEachMesh(HungCut cut,
                    double particles) {
    const std::string way = cut == HungCut::Warp ? "warp" : "bias";
    Case made{.test = "topology",
              .group = "topology",
              .title = "The mesher's strips stretch alike",
              .label = way,
              .name = "four meshes of one strip, hung along their " + way,
              .particles = particles,
              .properties = {Property::Stretch},
              .added = topologyAdded};
    const double right = longerByItsWeight(cut, stretchy, hungWeight);
    made.says = "Four strips of one fabric hang from their upper edge. The mesher made each anew, so no two have the same "
                "triangles. All should get longer by " +
                words("%.2f", right) + " cm, to the dashed lines: the fabric decides that, not the triangles.";
    constexpr double beside = 14.0;
    Setup setup;
    for (std::size_t k = 0; k < meshesOfAStrip; ++k) {
        meshAnew(setup, addHungStrip(setup, cut, stretchy, hungWeight, particles, beside * (static_cast<double>(k) - 1.5)), k);
    }
    Bench bench(setup, made, 300);
    std::vector<std::vector<Vec3>> atTheStart;
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        pinUpperEdge(bench, p);
        atTheStart.push_back(bench.at(p));
    }
    bench.step(300);
    // The middle half is asked, away from the pinned edge, which cannot get narrower: it gets longer by half (see
    // `hanging`). The rows of particles nearest a quarter and three quarters down differ from kind to kind, so each
    // particle near one tells where a particle right at it would be: a strip under its own weight falls by
    // down * (2 - down) of what its lower end does.
    const auto fallsAt = [](double down) { return down * (2.0 - down); };
    std::vector<double> longer;
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        std::array<double, 2> fell{};
        std::array<int, 2> counted{};
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            const double down = (hungTop - atTheStart[p][i].y) / hungTall;
            for (const std::size_t band : {std::size_t{0}, std::size_t{1}}) {
                const double at = band ? 0.75 : 0.25;
                if (std::abs(down - at) < 0.75 * particles / hungTall) {
                    fell[band] += (atTheStart[p][i].y - bench.at(p)[i].y) * fallsAt(at) / fallsAt(down), ++counted[band];
                }
            }
        }
        longer.push_back(counted[0] && counted[1] ? 2.0 * (fell[1] / counted[1] - fell[0] / counted[0]) : 0.0);
        made.right.push_back(
            outline({{beside * (static_cast<double>(p) - 1.5), 100 - right / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, hungWide, hungTall + right));
    }
    askOfEachMesh(made, "longer by, from its middle half", right, longer, std::max(0.2, right * 0.2), "cm");
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// Four strips of one fabric stick out over an edge, each meshed anew: all droop as a beam of their stiffness.
Case droopingOfEachMesh(double stiffness,
                        double particles) {
    Case made{.test = "topology",
              .group = "topology",
              .title = "The mesher's strips bend alike",
              .label = words("stiffness %.0f", stiffness),
              .name = words("four meshes of one strip of stiffness %.0f, 8 cm over an edge", stiffness),
              .particles = particles,
              .properties = {Property::Stiffness},
              .added = topologyAdded,
              .says = "Four strips of one fabric are held flat up to an edge and stick out 8 cm over it. The mesher made each anew, so no "
                      "two have the same triangles. All should droop to their dashed line: the fabric decides that, not the triangles."};
    constexpr double wide = 8.0;
    constexpr double held = 6.0;
    constexpr double length = 8.0;
    constexpr double beside = 11.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "stiff", .stiffnessWarp = stiffness, .stiffnessWeft = stiffness});
    for (std::size_t k = 0; k < meshesOfAStrip; ++k) {
        OpRef<Rect> rect;
        const PanelId sheet =
            setup.sheet(held + length, wide, fabric, particles,
                        {{(length - held) / 2.0, 100, beside * (1.5 - static_cast<double>(k))}, {1, 0, 0}, {0, 0, -1}}, &rect);
        rowOnTheLine(setup, sheet, {rect.bottom(), held / (held + length)}, {rect.top(), length / (held + length)});
        meshAnew(setup, sheet, k);
    }
    Bench bench(setup, made, 360);
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.at(p)[i].x < 0.01) {
                bench.pin(p, i);
            }
        }
    }
    bench.step(360);
    const std::vector<Vec3> bent = bentLine(bendOf(stiffness, Fabric{}.weight), length, 0);
    const double right = -bent.back().y;
    std::vector<double> drooped;
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        double end = 0.0;
        int ends = 0;
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.flat()[p][i].x > (held + length) / 2.0 - 0.01) {
                end += 100.0 - bench.at(p)[i].y, ++ends;
            }
        }
        drooped.push_back(ends ? end / ends : 0.0);
        showLine(made, bent, [&](Vec3 at) { return at + Vec3{0, 100, beside * (1.5 - static_cast<double>(p)) + wide / 2.0}; });
    }
    askOfEachMesh(made, "way its end droops", right, drooped, std::max(0.1, right * 0.2), "cm");
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

// What the mesher is asked to mesh: outlines a pattern has.
enum class Outline : uint8_t { Square, Round, SkirtPiece, NarrowStrip, Pointed };
constexpr const char* nameOf(Outline outline) {
    switch (outline) {
    case Outline::Square: return "a square";
    case Outline::Round: return "a round piece";
    case Outline::SkirtPiece: return "a piece of a round skirt";
    case Outline::NarrowStrip: return "a strip three particles wide";
    case Outline::Pointed: return "a piece with a point of 30 degrees";
    }
    return "";
}

// The mesher's triangles themselves, on an outline: cloth is the same in every direction and at every place only if
// its triangles are. Even triangles have sides as long as the particles' distance, angles of 60 degrees, the same
// area, and six of them round a particle; the mesher lays them in no pattern, so that no direction has more sides
// than another, and so comes near these but not to them. Nothing moves: the mesh is what is asked.
Case trianglesOfTheMesher(Outline outline,
                          double particles) {
    Case made{.test = "mesher",
              .group = "topology",
              .title = "The mesher's triangles are even",
              .label = nameOf(outline),
              .name = std::string("the mesher's triangles on ") + nameOf(outline),
              .particles = particles,
              .added = "2026-12-30 22:30",
              .says = std::string("The mesher makes the triangles of ") + nameOf(outline) +
                      ". Nothing moves. Its triangles should be alike: sides as long as the particles are apart, no narrow or "
                      "flat triangle, six triangles round a particle, the same area everywhere and no direction with more sides "
                      "than another."};
    Setup setup;
    const PanelId piece = setup.document.add(Panel{.name = nameOf(outline), .particleDistance = particles});
    switch (outline) {
    case Outline::Square: setup.document.add(piece, Rect{.width = 30_cm, .height = 30_cm}); break;
    case Outline::Round: setup.document.add(piece, Circle{.radius = 15_cm}); break;
    case Outline::SkirtPiece: setup.document.add(piece, RingSector{.innerLength = 20_cm, .sweep = 90.0, .depth = 25_cm}); break;
    case Outline::NarrowStrip: setup.document.add(piece, Rect{.width = 40_cm, .height = 3.0 * particles}); break;
    case Outline::Pointed: setup.document.add(piece, Circle{.radius = 30_cm, .sweep = 30.0}); break;
    }
    setup.laid.push_back({{0, 100, 0}, {1, 0, 0}, {0, 1, 0}});
    setup.bent.emplace_back();
    setup.pinned = {0};
    Bench bench(setup, made, 1);
    bench.step();
    const PanelMesh& mesh = bench.mesh().panels[0];
    const auto sideOf = [&](uint32_t a, uint32_t b) { return mesh.points[b] - mesh.points[a]; };
    // Each side once, with how many triangles have it: one on the outline, two inside.
    std::map<std::pair<uint32_t, uint32_t>, int> sides;
    std::vector<int> round(mesh.points.size(), 0);
    std::vector<double> areas;
    int badlyShaped = 0;
    for (const auto& t : mesh.triangles) {
        double narrowest = 180.0;
        double widest = 0.0;
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t at = t[k];
            const uint32_t next = t[(k + 1) % 3];
            ++sides[std::minmax(at, next)];
            ++round[at];
            const Vec2 one = sideOf(at, next);
            const Vec2 other = sideOf(at, t[(k + 2) % 3]);
            const double angle = std::atan2(std::abs(one.x * other.y - one.y * other.x), one.x * other.x + one.y * other.y) * 180.0 / pi;
            narrowest = std::min(narrowest, angle), widest = std::max(widest, angle);
        }
        const Vec2 one = sideOf(t[0], t[1]);
        const Vec2 other = sideOf(t[0], t[2]);
        areas.push_back(std::abs(one.x * other.y - one.y * other.x) / 2.0);
        badlyShaped += narrowest < 30.0 || widest > 120.0;
    }
    std::vector<bool> onOutline(mesh.points.size(), false);
    double length = 0.0;
    std::array<int, 6> inDirection{};  // sides inside, by which 30 degrees of the half turn they point in
    int inside = 0;
    for (const auto& [ends, triangles] : sides) {
        const Vec2 side = sideOf(ends.first, ends.second);
        length += std::hypot(side.x, side.y);
        if (triangles == 1) {
            onOutline[ends.first] = onOutline[ends.second] = true;
        } else {
            const double turned = std::fmod(std::atan2(side.y, side.x) * 180.0 / pi + 360.0, 180.0);
            ++inDirection[std::min<std::size_t>(5, static_cast<std::size_t>(turned / 30.0))], ++inside;
        }
    }
    const double average = length / static_cast<double>(sides.size());
    int unlike = 0;
    for (const auto& [ends, triangles] : sides) {
        const Vec2 side = sideOf(ends.first, ends.second);
        unlike += std::abs(std::hypot(side.x, side.y) - average) > 0.25 * average;
    }
    int particlesInside = 0;
    int notSix = 0;
    for (std::size_t i = 0; i < round.size(); ++i) {
        if (!onOutline[i]) {
            ++particlesInside, notSix += round[i] < 5 || round[i] > 7;
        }
    }
    const double area = std::accumulate(areas.begin(), areas.end(), 0.0) / static_cast<double>(areas.size());
    double fromAverage = 0.0;
    for (const double each : areas) {
        fromAverage += std::abs(each - area);
    }
    const auto percent = [](double part, double whole) { return whole > 0.0 ? 100.0 * part / whole : 0.0; };
    made.asked.push_back({"a side's length, on average, in % of the particles' distance", 100, percent(average, particles), 15, "%"});
    made.asked.push_back({"sides more than a quarter longer or shorter than the average, in %", 0,
                          percent(unlike, static_cast<double>(sides.size())), 10, "%"});
    made.asked.push_back({"triangles with an angle under 30 or over 120 degrees, in %", 0,
                          percent(badlyShaped, static_cast<double>(mesh.triangles.size())), 3, "%"});
    made.asked.push_back(
        {"particles inside with fewer than 5 or more than 7 triangles round them, in %", 0, percent(notSix, particlesInside), 3, "%"});
    made.asked.push_back({"how far a triangle's area is from the average, on average, in %", 0,
                          percent(fromAverage, area * static_cast<double>(areas.size())), 20, "%"});
    made.asked.push_back({"sides inside in the fullest sixth of all directions, in % of an even share", 100,
                          percent(6.0 * *std::ranges::max_element(inDirection), inside), 25, "%"});
    return made;
}

// Four strips of card hang from their held ends, each meshed anew, are bent aside and let go: all swing as
// often as their stiffness, their weight and gravity say (see `swinging`).
Case swingingOfEachMesh(double particles) {
    constexpr double stiffness = 1000.0;
    constexpr double held = 4.0;
    constexpr double wide = 6.0;
    constexpr double tall = 12.0;
    constexpr double aside = 3.0;
    constexpr double beside = 9.0;
    const double often = swingsASecond(stiffness, tall, Fabric{}.damping);
    Case made{.test = "topology",
              .group = "topology",
              .title = "The mesher's strips swing alike",
              .name = "four meshes of one strip of card swing",
              .particles = particles,
              .properties = {Property::Stiffness},
              .added = topologyAdded,
              .says =
                  std::string(
                      "Four strips of card are held at their top, bent 3 cm aside and let go. The mesher made each anew, so no two have ") +
                  "the same triangles. All " +
                  words("should swing %.1f times a second, together: the fabric decides that, not the triangles.", often)};
    Setup setup;
    const FabricId card = setup.document.add(asStiffAs(stiffness));
    for (std::size_t k = 0; k < meshesOfAStrip; ++k) {
        OpRef<Rect> rect;
        const PanelId sheet = setup.sheet(wide, held + tall, card, particles, {}, &rect);
        rowOnTheLine(setup, sheet, {rect.left(), held / (held + tall)}, {rect.right(), tall / (held + tall)});
        meshAnew(setup, sheet, k);
        const double behind = beside * (1.5 - static_cast<double>(k));
        setup.bent.back() = [=](Vec2 at) {
            const double down = (tall - held) / 2.0 - at.y;
            const double part = std::max(0.0, down / tall);
            return Vec3{aside * part * part * (6.0 - 4.0 * part + part * part) / 3.0, 100.0 - down, at.x + behind};
        };
    }
    constexpr int steps = 120;
    Bench bench(setup, made, steps, 3 * framesShown);
    std::vector<std::vector<uint32_t>> ends(meshesOfAStrip);
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) {
            if (bench.flat()[p][i].y > (tall - held) / 2.0 - 0.01) {
                bench.pin(p, i);
            }
            if (bench.flat()[p][i].y < -(held + tall) / 2.0 + 0.01) {
                ends[p].push_back(i);
            }
        }
    }
    const auto swung = [&](uint32_t p) {
        double sum = 0.0;
        for (const uint32_t i : ends[p]) {
            sum += bench.at(p)[i].x;
        }
        return sum / static_cast<double>(ends[p].size());
    };
    std::vector<double> before;
    std::vector<std::vector<double>> through(meshesOfAStrip);  // when each strip's end goes through the middle, in s
    for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
        before.push_back(swung(p));
    }
    for (int i = 1; i <= steps; ++i) {
        bench.step();
        for (uint32_t p = 0; p < meshesOfAStrip; ++p) {
            const double now = swung(p);
            if (before[p] * now < 0.0) {
                through[p].push_back((i - 1 + before[p] / (before[p] - now)) / 60.0);
            }
            before[p] = now;
        }
    }
    std::vector<double> swings;
    for (const std::vector<double>& each : through) {
        const std::size_t taken = std::min<std::size_t>(each.size(), 5);
        swings.push_back(taken > 1 ? static_cast<double>(taken - 1) / 2.0 / (each[taken - 1] - each[0]) : 0.0);
    }
    askOfEachMesh(made, "swings a second", often, swings, 0.1 * often, "1/s");
    return made;
}

constexpr const char* floorAdded = "2026-12-30 21:00";
constexpr const char* frictionAdded = "2026-12-30 22:30";
constexpr double lyingAt = 0.3;  // cm over it: where cloth that lies on the floor is (cloth::Ground::clearance)

// A sheet is laid on the floor. The floor carries all of its weight, so nothing of it moves, from the first step on.
Case laidOnTheFloor(double particles) {
    Case made{.test = "floor",
              .group = "floor",
              .title = "Sheet laid on the floor",
              .name = "a sheet laid flat on the floor",
              .particles = particles,
              .properties = {Property::Weight, Property::Rest},
              .added = floorAdded,
              .says = "A sheet is laid flat on the floor. It should lie there and not move at all, from the first moment."};
    Setup setup;
    setup.ground = true;
    setup.sheet(30, 30, setup.document.add(Fabric{}), particles, {{0, lyingAt, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, 120);
    const std::vector<Vec3> laid = bench.at(0);
    double fastest = 0.0;
    for (int i = 0; i < 120; ++i) {
        bench.step();
        fastest = std::max(fastest, bench.fastest());
    }
    double moved = 0.0;
    for (std::size_t i = 0; i < laid.size(); ++i) {
        moved = std::max(moved, length(bench.at(0)[i] - laid[i]));
    }
    made.asked.push_back({"fastest a particle went, in any step", 0, fastest, 1, "cm/s"});
    made.asked.push_back({"furthest a particle is from where it was laid", 0, moved, 0.05, "cm"});
    return made;
}

// A sheet falls on the floor, flat or with one edge first. The floor stops it: no particle goes under the floor, it
// does not jump up again, and it ends lying flat and still.
Case fallsOnTheFloor(double tilted,
                     double particles) {
    Case made{.test = "floor",
              .group = "floor",
              .title = "Sheet falls on the floor",
              .label = tilted > 0.0 ? words("tilted %.0f degrees", tilted) : "flat",
              .name = tilted > 0.0 ? words("a sheet falls on the floor, tilted %.0f degrees", tilted) : "a sheet falls flat on the floor",
              .particles = particles,
              .properties = {Property::Weight, Property::Rest},
              .added = floorAdded,
              .says = std::string("A sheet falls 20 cm on the floor, ") + (tilted > 0.0 ? "one edge first" : "flat") +
                      ". It should stop on the floor, with no part under it, should not jump up again, and should end "
                      "lying flat and still."};
    const double turn = tilted * pi / 180.0;
    Setup setup;
    setup.ground = true;
    setup.sheet(30, 30, setup.document.add(Fabric{}), particles, {{0, 20, 0}, {std::cos(turn), -std::sin(turn), 0}, {0, 0, -1}});
    constexpr int steps = 240;
    Bench bench(setup, made, steps);
    double deepest = 0.0;    // under where cloth lies on the floor
    double roseAgain = 0.0;  // a particle that had reached the floor, over it
    std::vector<bool> landed(bench.at(0).size(), false);
    for (int i = 0; i < steps; ++i) {
        bench.step();
        for (std::size_t k = 0; k < landed.size(); ++k) {
            const double over = bench.at(0)[k].y - lyingAt;
            deepest = std::max(deepest, -over);
            if (landed[k]) {
                roseAgain = std::max(roseAgain, over);
            }
            landed[k] = landed[k] || over < 0.01;
        }
    }
    double highest = 0.0;
    for (const Vec3 at : bench.at(0)) {
        highest = std::max(highest, at.y - lyingAt);
    }
    made.asked.push_back({"deepest a particle went under the floor", 0, deepest, 0.05, "cm"});
    made.asked.push_back({"highest a particle rose again after it had landed", 0, roseAgain, 0.2, "cm"});
    made.asked.push_back({"highest a particle lies over the floor at the end", 0, highest, 0.1, "cm"});
    made.asked.push_back({"longest a triangle's side is stretched at the end, at most", 1, longestSide(bench, 0), 2, "%", true});
    // A sheet whose edge is held where it landed ends shorter than it is, in folds.
    const auto [left, right] = std::ranges::minmax(bench.at(0), {}, &Vec3::x);
    made.asked.push_back({"the sheet is as wide at the end", 30, right.x - left.x, 0.5, "cm"});
    askAtRest(made, bench);
    return made;
}

// A stiff strip lies on the floor, and one end of it is held a little over the floor. The strip leaves the floor where
// its weight and its stiffness say: a beam that lies on a floor and is lifted by `lifted` at its end, where it may turn,
// is in the air for a length of (24 * lifted * stiffness / weight)^(1/4), and x of that length from where it leaves the
// floor it is 24 * lifted * (x^3 / 12 - x^4 / 24) high.
Case liftedFromTheFloor(double particles) {
    constexpr double stiffness = 1000.0;
    constexpr double lifted = 1.0;
    constexpr double longAs = 30.0;
    constexpr double wide = 6.0;
    constexpr double ramp = 10.0;  // at the start it runs straight up to the hand over this much of it
    const double inTheAir = std::pow(24.0 * lifted * bendOf(stiffness, Fabric{}.weight), 0.25);
    Case made{.test = "floor",
              .group = "floor",
              .title = "Stiff strip lifted from the floor",
              .name = "a stiff strip on the floor, one end held 1 cm over it",
              .particles = particles,
              .properties = {Property::Weight, Property::Stiffness},
              .added = floorAdded,
              .says = "A stiff strip lies on the floor, and one end of it is held 1 cm over the floor. The floor carries the "
                      "rest, so the strip should leave the floor " +
                      words("%.1f", inTheAir) +
                      " cm before the held end and rise to it along the dashed line. The strip is as smooth as ice here: "
                      "friction would hold the lying part back and lift the strip a little more."};
    Setup setup;
    setup.ground = true;
    Fabric smooth = asStiffAs(stiffness);
    smooth.friction = 0.0;
    setup.sheet(longAs, wide, setup.document.add(smooth), particles, {});
    const double steep = std::asin(lifted / ramp);
    setup.bent.back() = [=](Vec2 at) {
        const double up = at.x + longAs / 2.0 - (longAs - ramp);  // along the strip, from where the ramp begins
        return up < 0.0 ? Vec3{at.x, lyingAt, at.y}
                        : Vec3{longAs / 2.0 - ramp + up * std::cos(steep), lyingAt + up * std::sin(steep), at.y};
    };
    Bench bench(setup, made, 360);
    double held = 0.0;  // where the held end is, along the floor
    for (uint32_t i = 0; i < bench.at(0).size(); ++i) {
        if (bench.flat()[0][i].x > longAs / 2.0 - 0.01) {
            bench.pin(0, i);
            held = bench.at(0)[i].x;
        }
    }
    bench.step(360);
    const auto rightAt = [&](double before) {  // how high, so far before the held end
        const double x = std::max(0.0, 1.0 - before / inTheAir);
        return 24.0 * lifted * (x * x * x / 12.0 - x * x * x * x / 24.0);
    };
    std::vector<Vec3>& line = made.right.emplace_back();
    for (int i = 0; i <= 40; ++i) {
        const double before = inTheAir * 1.5 * (1.0 - i / 40.0);
        line.push_back({held - before, lyingAt + rightAt(before), wide / 2.0});
    }
    for (const double part : {0.25, 0.5, 0.75}) {
        const double before = inTheAir * part;
        double sum = 0.0;
        int counted = 0;
        for (const Vec3 at : bench.at(0)) {
            if (std::abs(held - at.x - before) < particles) {
                sum += at.y - lyingAt, ++counted;
            }
        }
        made.asked.push_back({words("height over the floor, %.1f cm before the held end", before), rightAt(before),
                              counted ? sum / counted : 0.0, 0.1, "cm"});
    }
    askAtRest(made, bench);
    return made;
}

// A strip hangs from its upper edge, and its lower third lies on the floor. The floor carries what lies on it, so the
// hanging part is pulled by its own weight alone and gets longer as a strip that long does (see `hanging`).
Case hangsOntoTheFloor(double particles) {
    constexpr double lying = 20.0;
    const double right = longerByItsWeight(HungCut::Warp, stretchy, hungWeight);
    Case made{.test = "floor",
              .group = "floor",
              .title = "Strip hangs onto the floor",
              .name = "a strip hangs 40 cm, and 20 cm more of it lie on the floor",
              .particles = particles,
              .properties = {Property::Weight, Property::Stretch},
              .added = floorAdded,
              .says = "A heavy strip hangs 40 cm from its held upper edge, and 20 cm more of it lie on the floor. The floor "
                      "carries what lies on it, so the hanging part should get longer by " +
                      words("%.2f", right) + " cm, by its own weight alone. If the floor carried nothing it would be " +
                      words("%.2f", 2.0 * right) + " cm."};
    Setup setup;
    setup.ground = true;
    const FabricId fabric = setup.document.add(Fabric{
        .name = "strip", .weight = hungWeight, .stretchWarp = stretchy.warp, .stretchWeft = stretchy.weft, .stretchBias = stretchy.bias});
    setup.sheet(hungWide, hungTall + lying, fabric, particles, {});
    const double top = lyingAt + hungTall;
    setup.bent.back() = [=](Vec2 at) {
        const double down = (hungTall + lying) / 2.0 - at.y;  // along the strip, from its upper edge
        return down < hungTall ? Vec3{at.x, top - down, 0} : Vec3{at.x, lyingAt, down - hungTall};
    };
    Bench bench(setup, made, 300);
    const std::vector<Vec3> atTheStart = bench.at(0);
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        if (atTheStart[i].y > top - 0.01) {
            bench.pin(0, i);
        }
    }
    bench.step(300);
    // As in `hungOfEachMesh`: the middle half of the hanging part is asked, and gets longer by half.
    const auto fallsAt = [](double down) { return down * (2.0 - down); };
    std::array<double, 2> fell{};
    std::array<int, 2> counted{};
    double offTheFloor = 0.0;
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        const double down = (top - atTheStart[i].y) / hungTall;
        if (atTheStart[i].z > 6.0) {  // well away from where the strip turns onto the floor
            offTheFloor = std::max(offTheFloor, std::abs(bench.at(0)[i].y - lyingAt));
        }
        for (const std::size_t band : {std::size_t{0}, std::size_t{1}}) {
            const double at = band ? 0.75 : 0.25;
            if (atTheStart[i].z < 0.01 && std::abs(down - at) < 0.75 * particles / hungTall) {
                fell[band] += (atTheStart[i].y - bench.at(0)[i].y) * fallsAt(at) / fallsAt(down), ++counted[band];
            }
        }
    }
    const double longer = counted[0] && counted[1] ? 2.0 * (fell[1] / counted[1] - fell[0] / counted[0]) : 0.0;
    made.asked.push_back({"the hanging part is longer by, from its middle half", right, longer, std::max(0.2, right * 0.2), "cm"});
    made.asked.push_back({"furthest the lying part is from the floor", 0, offTheFloor, 0.1, "cm"});
    askAtRest(made, bench);
    return made;
}

// A sheet slides flat over the floor. Friction takes its speed evenly, by the fabric's friction times gravity, whatever
// the sheet weighs: it stops after speed² / (2 · friction · gravity), and then it lies still.
Case slidesToAStop(double speed,
                   double particles) {
    const double slowing = Fabric{}.friction * gravity;
    const double way = speed * speed / (2.0 * slowing);
    const double takes = speed / slowing;
    Case made{.test = "floor",
              .group = "floor",
              .title = "Sheet slides to a stop",
              .label = words("%.0f cm/s", speed),
              .name = words("a sheet slides over the floor at %.0f cm/s", speed),
              .particles = particles,
              .properties = {Property::Friction, Property::Rest},
              .added = frictionAdded,
              .says = std::format("A sheet lies flat on the floor and slides at {:.0f} cm/s. Friction should slow it evenly, so that it "
                                  "stops after {:.1f} cm and {:.2f} s, in the dashed rectangle, and lies still from then on. It "
                                  "should slide straight and stay flat.",
                                  speed, way, takes)};
    Setup setup;
    setup.ground = true;
    setup.sheet(16, 12, setup.document.add(Fabric{}), particles, {{0, lyingAt, 0}, {1, 0, 0}, {0, 0, -1}});
    const int steps = static_cast<int>(std::ceil(takes * 60.0)) + 60;
    Bench bench(setup, made, steps);
    made.right = {{{0, lyingAt, 0}, {way, lyingAt, 0}}, outline({{way, lyingAt, 0}, {1, 0, 0}, {0, 0, -1}}, 16, 12)};
    const Vec3 from = bench.centreOf(0);
    bench.sendOff({speed, 0, 0});
    const int half = std::max(1, static_cast<int>(std::lround(takes * 30.0)));
    double atHalf = 0.0, highest = 0.0;
    for (int i = 1; i <= steps; ++i) {
        const Vec3 before = bench.centreOf(0);
        bench.step();
        if (i == half) {
            atHalf = (bench.centreOf(0).x - before.x) * 60.0;
        }
        for (const Vec3& at : bench.at(0)) {
            highest = std::max(highest, at.y - lyingAt);
        }
    }
    const Vec3 now = bench.centreOf(0);
    made.asked.push_back({"way it slides until it stops", way, now.x - from.x, std::max(0.5, 0.1 * way), "cm"});
    made.asked.push_back(
        {words("its speed after %.2f s", half / 60.0), speed - slowing * (half - 0.5) / 60.0, atHalf, 0.1 * speed, "cm/s"});
    made.asked.push_back({"way it drifts off to the side", 0, std::abs(now.z - from.z), 0.5, "cm"});
    made.asked.push_back({"highest a particle rose from the floor on the way", 0, highest, 0.2, "cm"});
    askAtRest(made, bench);
    return made;
}

// The part of a strip in the air between the floor and a hand hangs in the curve of a chain, y = a (cosh(z / a) - 1),
// and pulls at the part that lies with the weight of a length `a` of the strip. Friction holds the lying part against
// that with its own weight times the fabric's friction. The two tests below ask each side of that.
const Fabric softStrip{.name = "soft strip", .stiffnessWarp = 0.2, .stiffnessWeft = 0.2, .friction = 0.5};
constexpr double stripHeldUp = 20.0;
constexpr double stripWide = 3.0;

// Where a strip is that lies along z and rises to a hand `stripHeldUp` over (0, 0), at `fromHand` along it.
Vec3 onChain(double fromHand,
             double a,
             double x) {
    const double inAir = std::sqrt(stripHeldUp * stripHeldUp + 2.0 * a * stripHeldUp);
    const double leavesAt = -a * std::acosh(1.0 + stripHeldUp / a);
    const double along = inAir - fromHand;  // from where it leaves the floor
    return along > 0.0 ? Vec3{x, lyingAt + std::sqrt(a * a + along * along) - a, leavesAt + a * std::asinh(along / a)}
                       : Vec3{x, lyingAt, leavesAt + along};
}

// Enough of the strip lies: friction can hold twice what pulls, and nothing moves.
Case heldByFriction(double particles) {
    constexpr double curve = 10.0;  // a
    constexpr double lying = 40.0;
    const double whole = std::sqrt(stripHeldUp * stripHeldUp + 2.0 * curve * stripHeldUp) + lying;
    Case made{.test = "floor",
              .group = "floor",
              .title = "Strip held up at one end stays",
              .name = "a strip held 20 cm up at one end, 40 cm of it lie on the floor",
              .particles = particles,
              .properties = {Property::Friction, Property::Weight, Property::Rest},
              .added = frictionAdded,
              .says = std::format("A soft strip lies on the floor, and its end is held {:.0f} cm up. The part in the air pulls at "
                                  "the lying part with the weight of {:.0f} cm of strip, and friction of {:.1f} holds what lies "
                                  "with the weight of {:.0f} cm. That is enough: nothing should move, and the strip should keep "
                                  "the dashed curve. Without friction the lying part would be drawn in.",
                                  stripHeldUp, curve, softStrip.friction, softStrip.friction * lying)};
    Setup setup;
    setup.ground = true;
    setup.sheet(stripWide, whole, setup.document.add(softStrip), particles, {});
    setup.bent.back() = [=](Vec2 at) { return onChain(whole / 2.0 - at.y, curve, at.x); };
    Bench bench(setup, made, 300);
    std::vector<Vec3>& shown = made.right.emplace_back();
    for (int i = 0; i <= 60; ++i) {
        shown.push_back(onChain(whole * i / 60.0, curve, 0.0));
    }
    const std::vector<Vec3> atTheStart = bench.at(0);
    const double halfWay = onChain(0.0, curve, 0.0).z - onChain(whole, curve, 0.0).z - lying;  // of the part in the air
    uint32_t end = 0, half = 0;
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        if (atTheStart[i].y > lyingAt + stripHeldUp - 0.01) {
            bench.pin(0, i);
        }
        if (atTheStart[i].z < atTheStart[end].z) {
            end = i;
        }
        if (std::abs(atTheStart[i].z + halfWay / 2.0) < std::abs(atTheStart[half].z + halfWay / 2.0)) {
            half = i;
        }
    }
    bench.step(300);
    made.asked.push_back({"way the lying end is drawn towards the hand", 0, std::abs(bench.at(0)[end].z - atTheStart[end].z), 0.3, "cm"});
    made.asked.push_back(
        {"height over the floor, half way to the hand", atTheStart[half].y - lyingAt, bench.at(0)[half].y - lyingAt, 1, "cm"});
    askAtRest(made, bench);
    return made;
}

// A hand lifts the end of a strip that lies on the floor, slowly. The lying part is drawn along as soon as the part in
// the air pulls with more than friction holds, so on the way and at the end the two are equal: a = friction · lying,
// and lying + sqrt(up² + 2 · a · up) is the whole strip.
Case drawnAlongByALift(double particles) {
    constexpr double whole = 40.0;
    constexpr int lifting = 150, resting = 150;  // steps
    const double sum = 2.0 * whole + 2.0 * softStrip.friction * stripHeldUp;
    const double lies = (sum - std::sqrt(sum * sum - 4.0 * (whole * whole - stripHeldUp * stripHeldUp))) / 2.0;
    const double curve = softStrip.friction * lies;
    const double drawn = whole + onChain(whole, curve, 0.0).z;
    Case made{.test = "floor",
              .group = "floor",
              .title = "Strip drawn along by a lift",
              .name = "a hand lifts the end of a strip 20 cm from the floor",
              .particles = particles,
              .properties = {Property::Friction, Property::Weight, Property::Hand},
              .added = frictionAdded,
              .says = std::format("A soft strip of {:.0f} cm lies on the floor. A hand lifts its end straight up to {:.0f} cm in "
                                  "{:.1f} s. The part in the air draws the lying part along against its friction of {:.1f}. At the "
                                  "end {:.1f} cm should still lie, drawn {:.1f} cm towards the hand, and the strip should hang in "
                                  "the dashed curve. Without friction it would be drawn in until it hangs straight down.",
                                  whole, stripHeldUp, lifting / 60.0, softStrip.friction, lies, drawn)};
    Setup setup;
    setup.ground = true;
    setup.sheet(stripWide, whole, setup.document.add(softStrip), particles, {});
    setup.bent.back() = [=](Vec2 at) { return Vec3{at.x, lyingAt, at.y - whole / 2.0}; };
    Bench bench(setup, made, lifting + resting);
    std::vector<Vec3>& shown = made.right.emplace_back();
    for (int i = 0; i <= 60; ++i) {
        shown.push_back(onChain(whole * i / 60.0, curve, 0.0));
    }
    const std::vector<Vec3> atTheStart = bench.at(0);
    const uint32_t hand = bench.nearest(0, {0, lyingAt, 0});
    uint32_t end = 0;
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        if (atTheStart[i].z < atTheStart[end].z) {
            end = i;
        }
    }
    bench.hold(static_cast<int>(hand));
    for (int i = 1; i <= lifting + resting; ++i) {
        bench.lead(0, hand, atTheStart[hand] + Vec3{0, stripHeldUp * std::min(1.0, static_cast<double>(i) / lifting), 0});
        bench.step();
    }
    // The chain leaves the floor flat, so it is still within `onIt` of the floor for sqrt(2 · a · onIt) more.
    constexpr double onIt = 0.05;
    double leaves = bench.at(0)[end].z;
    for (const Vec3& at : bench.at(0)) {
        if (at.y < lyingAt + onIt) {
            leaves = std::max(leaves, at.z);
        }
    }
    made.asked.push_back({"way the far end is drawn towards the hand", drawn, bench.at(0)[end].z - atTheStart[end].z, 0.15 * drawn, "cm"});
    made.asked.push_back({"how much of the strip is within 0.05 cm of the floor at the end", lies + std::sqrt(2.0 * curve * onIt),
                          leaves - bench.at(0)[end].z, 0.15 * lies, "cm"});
    askAtRest(made, bench);
    return made;
}

// A strip lies over a round arm and hangs down on both sides, one side longer than the other. Friction round the arm
// holds the longer side, as a rope round a post is held: the pull in the strip may grow by e^(friction · angle) round
// the arm, and the part that lies on the arm adds its own weight. With the pull T at the angle a from where the
// shorter side leaves the arm, dT/da = friction · (T + w r sin a) + w r cos a, which gives for half round the arm
//   longest side that is held = shorter side · e^(friction · pi) + r · 2 · friction · (1 + e^(friction · pi)) / (1 + friction²).
Case overARoundArm(double longer,
                   double particles) {
    constexpr double shorter = 6.0;
    constexpr double level = 100.0;
    constexpr double radius = 3.0;
    const double round = radius + sim::Body{}.leastClothDistance;
    const double grows = std::exp(softStrip.friction * pi);
    const double held =
        shorter * grows + round * 2.0 * softStrip.friction * (1.0 + grows) / (1.0 + softStrip.friction * softStrip.friction);
    const bool stays = longer < held;
    const double whole = shorter + pi * round + longer;
    Case made{.test = "body",
              .group = "body",
              .title = "Strip over a round arm",
              .label = words("one side %.0f cm", longer),
              .name = words("a strip over a round arm, 6 cm hang on one side and %.0f cm on the other", longer),
              .particles = particles,
              .properties = {Property::Friction, Property::OnBody, Property::Rest},
              .added = "2026-12-31 00:10",
              .says = std::format("A soft strip lies half round an arm. {:.0f} cm hang down on one side and {:.0f} cm on the other. "
                                  "Friction of {:.1f} round the arm holds the longer side up to {:.0f} cm, as a rope round a post "
                                  "is held. ",
                                  shorter, longer, softStrip.friction, held) +
                      (stays ? "So the strip should stay as it is."
                             : "So the longer side should run down, and the strip should fall off the arm.")};
    Setup setup;
    setup.body = tests::limb({0, level, -15}, {0, level, 15}, radius, radius, 32);
    setup.sheet(stripWide, whole, setup.document.add(softStrip), particles, {});
    setup.bent.back() = [=](Vec2 at) {
        const double along = at.y + whole / 2.0;  // from the end of the shorter side
        if (along < shorter) {
            return Vec3{-round, level - (shorter - along), at.x};
        }
        if (const double turned = (along - shorter) / round; turned < pi) {
            return Vec3{-round * std::cos(turned), level + round * std::sin(turned), at.x};
        }
        return Vec3{round, level - (along - shorter - pi * round), at.x};
    };
    constexpr int steps = 240;
    Bench bench(setup, made, steps);
    const std::vector<Vec3> atTheStart = bench.at(0);
    const uint32_t first = bench.nearest(0, {-round, level - shorter, 0});
    uint32_t end = first;  // of the shorter side
    for (uint32_t i = 0; i < atTheStart.size(); ++i) {
        if (atTheStart[i].x < 0.0 && atTheStart[i].y < atTheStart[end].y) {
            end = i;
        }
    }
    bench.step(steps);
    double highest = -1e9;
    for (const Vec3& each : bench.at(0)) {
        highest = std::max(highest, each.y);
    }
    if (stays) {
        made.asked.push_back({"way the end of the shorter side moved", 0, length(bench.at(0)[end] - atTheStart[end]), 0.5, "cm"});
        askAtRest(made, bench);
    } else {
        made.asked.push_back(
            {"highest place of the strip over the middle of the arm after 4 s, at most", -radius, highest - level, radius, "cm", true});
    }
    return made;
}

// A hand pulls at a sheet that lies over an arm, harder than the cloth can follow: straight against the arm, or down by
// an edge that hangs. Cloth does not go through the arm, and is not thrown.
Case pulledOnAnArm(bool against,
                   double particles) {
    constexpr double radius = 4.0;
    const double pulledBy = against ? 3.0 : 5.0;
    const double handSpeed = pulledBy / 0.5;  // cm/s
    Case made{
        .test = "body",
        .group = "body",
        .title = "Sheet on an arm, pulled by a hand",
        .label = against ? "against the arm" : "down by its edge",
        .name = against ? "a sheet on an arm, pulled by a hand against the arm" : "a sheet on an arm, pulled down by a hand at its edge",
        .particles = particles,
        .properties = {Property::OnBody, Property::Hand, Property::Rest},
        .added = "2026-12-31 01:00",
        .says = std::string("A sheet lies over an arm. A hand takes ") +
                (against ? "it where it lies on top of the arm and goes 3 cm straight down, into the arm, where the cloth cannot follow"
                         : "the middle of an edge that hangs down and pulls it 5 cm down, so the sheet runs over the arm") +
                ", in half a second, holds it for half a second and lets go. No cloth should go under the skin, none should move "
                "much faster than the hand, and after the hand let go the sheet should rest on the arm."};
    Setup setup;
    setup.body = tests::limb({-14, 100, 0}, {14, 100, 0}, radius, radius, 32);
    setup.sheet(24, 24, setup.document.add(Fabric{}), particles, {{0.3, 100 + radius + 1.0, 0.2}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, 420);
    double deepest = 0.0;
    double fastest = 0.0;
    const auto look = [&] {
        for (const Vec3& each : bench.at(0)) {
            deepest = std::max(deepest, -sim::distanceTo(bench.body(), each));
        }
        fastest = std::max(fastest, bench.fastest());
    };
    bench.step(180);
    // On top of the arm: beside it, straight down is partly along the skin, and the hand draws the sheet round the arm.
    uint32_t point = bench.nearest(0, {0, 100 + radius, 0});
    for (uint32_t i = 0; i < bench.at(0).size() && !against; ++i) {
        if (length(bench.flat()[0][i] - Vec2{0, 12}) < length(bench.flat()[0][point] - Vec2{0, 12})) {
            point = i;
        }
    }
    const Vec3 from = bench.at(0)[point];
    bench.hold(static_cast<int>(point));
    for (int i = 1; i <= 60; ++i) {
        bench.lead(0, point, from - Vec3{0, pulledBy * std::min(1.0, i / 30.0), 0});
        bench.step(), look();
    }
    bench.letGo();
    bench.hold(-1);
    for (int i = 0; i < 180; ++i) {
        bench.step(), look();
    }
    made.asked.push_back({"deepest under the skin, ever", 0, deepest * 10.0, 1, "mm"});
    made.asked.push_back(
        {"speed of the fastest particle, ever: twice the hand's at most", 2.0 * handSpeed, fastest, handSpeed, "cm/s", true});
    made.asked.push_back({"crossings at the end", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.fastest(), 5, "cm/s"});
    return made;
}

std::vector<double> sizesFrom(const std::string& text) {
    std::vector<double> sizes;
    std::istringstream in(text);
    for (std::string each; std::getline(in, each, ',');) {
        const double size = std::atof(each.c_str());
        if (size < 0.5 || size > 5.0) {
            throw std::invalid_argument("Say the cm between particles, 0.5 to 5 with commas between them, as in --sizes 2,1.");
        }
        sizes.push_back(size);
    }
    if (sizes.empty()) {
        throw std::invalid_argument("Say the cm between particles, as in --sizes 2,1.");
    }
    return sizes;
}

std::string textOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::invalid_argument(file.string() + " cannot be read; name the folder of an earlier run after --beside.");
    }
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

int main(int argc,
         char** argv) {
    try {
        std::string name = "this build";
        std::string out;
        std::string beside;
        std::string only;
        std::string atOnce = "1";
        std::string sizes = usualSizes;
        std::string smallSteps;
        std::string preconditioner;
        std::string mostIterations;
        std::string tolerance;
        std::string clothSeen;
        bool again = false;
        bool chance = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--twice") {
                again = true;
                continue;
            }
            if (arg == "--chance") {
                chance = true;
                continue;
            }
            std::string* const value = arg == "--name"              ? &name
                                       : arg == "--out"             ? &out
                                       : arg == "--beside"          ? &beside
                                       : arg == "--only"            ? &only
                                       : arg == "--at-once"         ? &atOnce
                                       : arg == "--sizes"           ? &sizes
                                       : arg == "--small-steps"     ? &smallSteps
                                       : arg == "--preconditioner"  ? &preconditioner
                                       : arg == "--most-iterations" ? &mostIterations
                                       : arg == "--tolerance"       ? &tolerance
                                       : arg == "--cloth-seen"      ? &clothSeen
                                                                    : nullptr;
            if (!value || i + 1 == argc) {
                throw std::invalid_argument(
                    "Say --out folder, and if you like --name name, --beside folder, --at-once 4 to run four set-ups at a time, --twice to do each two times and see that both are the same, --sizes 2,1 for the cm between particles, --small-steps 4 for the parts the solver takes a step in, --preconditioner particles or multigrid for its solve of the lengths, --most-iterations 100 for where a solve stops, --tolerance 0.001 for how near in cm it comes, --cloth-seen 0.5 for how far beyond its thickness in cm cloth is seen by cloth, --chance for the scored set-ups alone that end by chance, and --only fold, turned, layers, over, slope, seam, sewn, stretch, stiffness, body, several, meeting, band, joined, wrinkles, fast, tangled, rest, or strips for the hung strips of stretch alone.");
            }
            *value = argv[++i];
        }
        if (out.empty()) {
            throw std::invalid_argument("Say where the results go, as in --out out/physics/main.");
        }

        if (!preconditioner.empty()) {
            if (preconditioner != "particles" && preconditioner != "multigrid") {
                throw std::invalid_argument("Say --preconditioner particles or --preconditioner multigrid.");
            }
            solverSettings.lengthPreconditioner =
                preconditioner == "particles" ? cloth::Preconditioner::ParticlesAlone : cloth::Preconditioner::Multigrid;
        }
        if (!clothSeen.empty()) {
            solverSettings.clothSeenBeyondThickness = std::stod(clothSeen);
        }
        if (!mostIterations.empty()) {
            solverSettings.mostLengthIterations = std::atoi(mostIterations.c_str());
            if (solverSettings.mostLengthIterations < 1) {
                throw std::invalid_argument(
                    "Say after how many iterations a solve of the lengths stops, 1 or more, as in --most-iterations 100.");
            }
        }
        if (!tolerance.empty()) {
            solverSettings.lengthTolerance = std::atof(tolerance.c_str());
            if (solverSettings.lengthTolerance <= 0.0) {
                throw std::invalid_argument("Say how near the solve of the lengths comes, in cm, as in --tolerance 0.001.");
            }
        }
        if (!smallSteps.empty()) {
            solverSettings.smallSteps = std::atoi(smallSteps.c_str());
            if (solverSettings.smallSteps < 1) {
                throw std::invalid_argument("Say in how many parts the solver takes a step, 1 or more, as in --small-steps 4.");
            }
        }
        const int together = std::atoi(atOnce.c_str());
        if (together < 1 || together > 64) {
            throw std::invalid_argument("Say how many set-ups run at once, 1 to 64, as in --at-once 4.");
        }

        std::vector<std::function<Case()>> setups;
        // A set-up that ends by chance at one size is asked with true.
        const auto ask = [&](std::function<Case()> setup, bool byChance = false) {
            if (byChance || !chance) {
                setups.push_back([setup = std::move(setup), byChance] {
                    Case made = setup();
                    made.endsByChance = byChance;
                    return made;
                });
            }
        };
        const auto wanted = [&](std::string_view test) { return only.empty() || only == test; };
        for (const double particles : sizesFrom(sizes)) {
            if (wanted("fold")) {
                for (const bool crease : {false, true}) {
                    for (const double angle : {90.0, 170.0}) {
                        ask([=] { return fold(angle, true, crease, particles); });
                    }
                    for (const double angle : {90.0, 170.0}) {
                        ask([=] { return fold(angle, false, crease, particles); });
                    }
                }
                ask([=] { return fold(180, true, false, particles); });
                for (const double back : {60.0, 120.0, 160.0}) {
                    ask([=] { return creaseBentBack(10, back, particles); });
                }
                for (const double back : {60.0, 95.0, 150.0}) {
                    ask([=] { return creaseBentBack(90, back, particles); });
                }
                for (const double angle : {140.0, 180.0}) {
                    ask([=] { return pleated(angle, particles); }, true);
                }
            }
            if (wanted("turned")) {
                ask([=] { return turnedDown(particles); });
                ask([=] { return sewnOnFromBehind(particles); });
                ask([=] { return rolledUp(particles); });
                ask([=] { return hemTurnedUp(particles); });
                ask([=] { return turnedByHand(particles); });
            }
            if (wanted("layers")) {
                ask([=] { return lying(0.1, 0.1, particles); });
                ask([=] { return lying(0.02, 0.3, particles); });
                ask([=] { return lying(0.3, 0.02, particles); });
                ask([=] { return pile(5, particles); });
                ask([=] { return towelOnALine(particles); });
                ask([=] { return shutOnItsSeam(particles); });
                for (const double speed : {100.0, 1000.0}) {
                    ask([=] { return flyingTogether(speed, particles); });
                }
                for (const double speed : {25.0, 100.0, 300.0}) {
                    ask([=] { return pushing(speed, particles); });
                }
                for (const double speed : {25.0, 100.0, 300.0}) {
                    ask([=] { return turnedBack(speed, particles); }, true);
                }
                ask([=] { return drawnAlong(false, 100, particles); });
                for (const double speed : {25.0, 100.0}) {
                    ask([=] { return drawnAlong(true, speed, particles); }, true);
                }
                ask([=] { return flatLoop(particles); });
            }
            if (only == "baseline") {
                for (const Baseline of : {Baseline::Hung, Baseline::OneSheet, Baseline::TwoFarApart, Baseline::TwoTouching, Baseline::PileOfFive,
                                          Baseline::PileOfTen, Baseline::Folded, Baseline::Tube, Baseline::TwoTubes,
                                          Baseline::FlyingTogether}) {
                    ask([=] { return solveCost(of, particles); });
                }
            }
            if (only == "search") {
                for (const Laying laying : {Laying::OneSheet, Laying::TwoFarApart, Laying::TwoTouching, Laying::PileOfFive, Laying::Folded}) {
                    ask([=] { return searchCost(laying, particles); });
                }
            }
            if (wanted("over")) {
                ask([=] { return drawnDownOver(300, 2, particles); });
                for (const double spare : {0.1, 1.0}) {
                    ask([=] { return twoSleeves(spare, particles); });
                }
                for (const bool overSleeve : {false, true}) {
                    ask([=] { return armhole(overSleeve, particles); });
                }
                for (const double spare : {0.1, 1.0}) {
                    ask([=] { return twoBodies(spare, particles); });
                }
                ask([=] { return sleeveOverDraped(3.0, particles); }, true);
                for (const double spare : {1.0, 3.0}) {
                    ask([=] { return bandOver(spare, particles); }, spare > 2.0);
                }
                for (const double times : {1.15, 1.3, 1.5}) {
                    ask([=] { return beltOver(times, particles); });
                }
                for (const double times : {1.3, 1.4}) {
                    ask([=] { return linedBand(times, particles); });
                }
                ask([=] { return turnedOver(particles); });
            }
            if (wanted("slope")) {
                for (const bool onCloth : {false, true}) {
                    for (const double angle : {17.0, 22.0, 45.0}) {
                        ask([=] { return sloping(angle, onCloth, 0.35, particles); });  // friction 0.35 holds up to 19.3
                    }
                }
            }
            if (wanted("slope")) {
                for (const bool onCloth : {false, true}) {
                    ask([=] { return sloping(12, onCloth, 0.15, particles); });  // holds up to 8.5
                    for (const double angle : {27.0, 35.0}) {
                        ask([=] { return sloping(angle, onCloth, 0.6, particles); });  // holds up to 31
                    }
                }
            }
            if (wanted("slope")) {
                for (const bool gently : {true, false}) {
                    ask([=] { return carriedAlong(gently, particles); });
                }
            }
            if (wanted("topology")) {
                for (const HungCut cut : {HungCut::Warp, HungCut::Bias}) {
                    ask([=] { return hungOfEachMesh(cut, particles); });
                }
                for (const double stiffness : {300.0, 1000.0}) {
                    ask([=] { return droopingOfEachMesh(stiffness, particles); });
                }
                ask([=] { return swingingOfEachMesh(particles); });
                for (const Outline outline :
                     {Outline::Square, Outline::Round, Outline::SkirtPiece, Outline::NarrowStrip, Outline::Pointed}) {
                    ask([=] { return trianglesOfTheMesher(outline, particles); });
                }
            }
            if (wanted("floor")) {
                ask([=] { return laidOnTheFloor(particles); });
                for (const double tilted : {0.0, 20.0}) {
                    ask([=] { return fallsOnTheFloor(tilted, particles); });
                }
                ask([=] { return hangsOntoTheFloor(particles); });
                ask([=] { return liftedFromTheFloor(particles); });
                for (const double speed : {50.0, 100.0, 200.0}) {
                    ask([=] { return slidesToAStop(speed, particles); });
                }
                ask([=] { return heldByFriction(particles); });
                ask([=] { return drawnAlongByALift(particles); });
            }
            if (wanted("stiffness")) {
                for (const double stiffness : {300.0, 1000.0}) {
                    ask([=] { return drooping(stiffness, 6, particles); });
                }
                for (const double stiffness : {500.0, 1000.0}) {
                    ask([=] { return drooping(stiffness, 8, particles); });
                }
                ask([=] { return bentFar(60, 2.5, false, particles); });
                ask([=] { return bothWays(particles); });
                for (const double times : {1.6, 2.3, 3.0}) {
                    ask([=] { return standing(times, particles); });
                }
                for (const double damping : {0.0, 30.0}) {
                    ask([=] { return swinging(damping, particles); });
                }
            }
            if (wanted("meeting")) {
                for (const bool mixed : {false, true}) {
                    ask([=] { return fourApart(5, mixed, particles); });
                    if (!mixed) {
                        ask([=] { return seamPulledHard(particles); });
                    }
                }
            }
            if (wanted("meeting")) {
                for (const bool band : {false, true}) {
                    ask([=] { return meeting(band, false, false, 0, particles); });
                    ask([=] { return meeting(band, true, true, 0, particles); });
                    if (band) {
                        for (const double folded : {90.0, 170.0}) {
                            ask([=] { return meeting(true, false, false, folded, particles); });
                        }
                    }
                }
            }
            if (wanted("seam")) {
                ask([=] { return fallingWhileSewing(particles); });
                for (const double weight : {200.0, 800.0}) {
                    ask([=] { return lifting(20, weight, 0, particles); });
                }
                ask([=] { return lifting(20, 200, 90, particles); });
            }
            if (wanted("sewn")) {
                const Sewn gives{"stretchy",
                                 {.name = "stretchy",
                                  .weight = hungWeight,
                                  .stretchWarp = stretchy.warp,
                                  .stretchWeft = stretchy.weft,
                                  .stretchBias = stretchy.bias}};
                const Sewn stays{"stiff", {.name = "stiff", .weight = hungWeight}};
                for (const auto& [above, below] : {std::pair{gives, stays}, std::pair{stays, gives}, std::pair{gives, gives}}) {
                    ask([=] { return sewnHung(above, below, particles); });
                }
                const Sewn card{"card", asStiffAs(1000.0)};
                const Sewn soft{"soft cloth", asStiffAs(100.0)};
                for (const auto& [inner, outer] : {std::pair{card, soft}, std::pair{soft, card}}) {
                    ask([=] { return sewnDroops(inner, outer, 8.0, particles); });
                }
                // Denim of 14 oz: more than twice as heavy as cotton poplin, and eight times as stiff.
                const Sewn cottonPoplin{"cotton", Fabric{}};
                const Sewn denim{"denim", {.name = "denim", .weight = 475.0, .stiffnessWarp = 40.0, .stiffnessWeft = 40.0}};
                for (const auto& [inner, outer] : {std::pair{denim, cottonPoplin}, std::pair{cottonPoplin, denim}}) {
                    ask([=] { return sewnDroops(inner, outer, 5.0, particles); });
                }
                ask([=] { return sewnAsUncut(particles); });
                ask([=] { return meetByWeight(particles); });
                ask([=] { return seamWaits(particles); });
                ask([=] { return seamRoundAnArm(particles); });
            }
            if (wanted("stretch") || only == "strips") {
                for (const HungCut cut : {HungCut::Warp, HungCut::Weft, HungCut::Bias}) {
                    ask([=] { return hanging(cut, stretchy, hungWeight, particles); });
                }
            }
            if (wanted("stretch") || only == "strips") {
                // Cotton as the default fabric is, and ten times as heavy: that hangs ten times as far.
                for (const HungCut cut : {HungCut::Warp, HungCut::Weft, HungCut::Bias}) {
                    ask([=] { return hanging(cut, cotton, Fabric{}.weight, particles); });
                }
                ask([=] { return hanging(HungCut::Warp, cotton, hungWeight, particles); });
            }
            if (wanted("stretch")) {
                ask([=] { return hanging(HungCut::Warp, stretchy, hungWeight / 2.0, particles); });
                for (const Alike what : {Alike::CoarseAndFine, Alike::TrianglesTurned}) {
                    for (const bool stiff : {false, true}) {
                        ask([=] { return hangingAlike(what, stiff, particles); });
                    }
                }
                for (const bool pulled : {true, false}) {
                    ask([=] { return hungAgain(pulled, particles); });
                }
                ask([=] { return hungBouncing(particles); });
                ask([=] { return carrying(800, particles); });
            }
            if (wanted("body")) {
                ask([=] { return onBody(false, 0, particles); }, true);
                ask([=] { return onBody(true, 0, particles); });
                for (const double radius : {1.0, 3.0}) {
                    ask([=] { return overATip(radius, particles); });
                }
                for (const double rises : {1.5, 0.6}) {
                    ask([=] { return onBody(true, rises, particles); });  // 0.6 s: the arm slows by a fifth of what gravity gives
                }
                for (const double room : {0.8, 0.5, 0.3}) {
                    ask([=] { return squeezed(room, particles); });
                }
                for (const double room : {0.8, 0.5}) {
                    ask([=] { return squeezedLayers(room, particles); });
                }
                ask([=] { return armpit(0.6, particles); });
                ask([=] { return onARod(0.5, particles); });
                for (const bool against : {true, false}) {
                    ask([=] { return pulledOnAnArm(against, particles); });
                }
                for (const double longer : {24.0, 72.0}) {
                    ask([=] { return overARoundArm(longer, particles); });  // held up to 44 cm
                }
                for (const double deep : {3.0, 10.0}) {
                    ask([=] { return hungInABall(deep, particles); });
                }
                ask([=] { return edgeInAnArm(particles); });
                ask([=] { return halvesInside(false, 3, particles); });
                for (const double deep : {2.0, 8.0}) {
                    ask([=] { return halvesInside(true, deep, particles); });
                }
            }
            if (wanted("several")) {
                for (const bool allSides : {true, false}) {
                    ask([=] { return square(allSides, particles); });
                }
                ask([=] { return row(particles); });
                ask([=] { return box(true, true, particles); });
                for (const bool flat : {false, true}) {
                    ask([=] { return box(false, flat, particles); });
                }
                ask([=] { return tube(particles); });
            }
            if (wanted("band")) {
                ask([=] { return band(0, 0.95, particles); });
                ask([=] { return band(0, 1.1, particles); });
                ask([=] { return band(10, 0.95, particles); });
                ask([=] { return band(25, 0.95, particles); });
            }
            if (wanted("joined")) {
                ask([=] { return bentFar(300, 2.0, true, particles); }, true);
                for (const int pieces : {1, 2}) {
                    ask([=] { return ringOf(pieces, particles); });
                }
            }
            if (wanted("wrinkles")) {
                ask([=] { return pushedTogether(0.2, particles); });
                for (const double stiffness : {160.0, 1000.0}) {
                    ask([=] { return pulledTight(stiffness, particles); });
                }
                for (const double times : {2.0, 3.0}) {
                    ask([=] { return ruffle(times, particles); }, times > 2.0);
                }
                ask([=] { return pushedUp(particles); });
            }
            if (wanted("fast")) {
                for (const int sheets : {1, 5}) {
                    ask([=] { return fallingFar(sheets, particles); });
                }
                for (const double speed : {50.0, 150.0, 300.0}) {
                    ask([=] { return drawnOver(speed, particles); }, speed < 100.0);
                }
                for (const bool onFloor : {false, true}) {
                    for (const double speed : {100.0, 250.0}) {
                        ask([=] { return letGo(onFloor, speed, particles); }, onFloor && speed < 200.0);
                    }
                }
                ask([=] { return tangledFall(particles); });
            }
            if (wanted("tangled")) {
                for (const Through what : {Through::Corner, Through::Middle, Through::LowerPart}) {
                    ask([=] { return hungCrossed(what, particles); }, what == Through::LowerPart);
                }
                ask([=] { return crossedOnTheFloor(particles); });
                ask([=] { return loopThroughItself(particles); });
                ask([=] { return pleatCaught(particles); });
            }
            if (wanted("rest") || only == "pinned") {
                ask([=] { return pinnedOnTheWay(particles); });
            }
            if (wanted("rest")) {
                for (const Elsewhere what : {Elsewhere::SeamCannotShut, Elsewhere::HandLetsGo}) {
                    ask([=] { return atRest(what, particles); });
                }
                ask([=] { return besideFiner(particles); });
                ask([=] { return curtainLetGo(particles); });
                ask([=] { return sleeveLetGo(particles); });
                for (const bool dropped : {false, true}) {
                    ask([=] { return onTheFloor(dropped, particles); });
                }
                for (const Lies how : {Lies::EdgeFirst, Lies::Flat, Lies::Tilted}) {
                    ask([=] { return fallingWhole(how, particles); });
                }
                ask([=] { return fallingWeights(particles); });
                ask([=] { return fallingLong(particles); });
                ask([=] { return landing(particles); });
                ask([=] { return fallingBent(particles); });
                for (const Beside what : {Beside::Falls, Beside::HandPulls, Beside::SeamShuts}) {
                    ask([=] { return leftAlone(what, particles); });
                }
                ask([=] { return madeAgain([=] { return twoSleeves(1.0, particles); }, false); });
                ask([=] { return madeAgain([=] { return turnedBack(300.0, particles); }, false); });
                ask([=] { return madeAgain([=] { return curtainLetGo(particles); }, false); });
                ask([=] { return madeAgain([=] { return curtainLetGo(particles); }, true); });
                ask([=] { return savedAndLoaded(particles); });
            }
        }

        const std::vector<Case> cases = run(setups, static_cast<unsigned>(together), again);

        const std::filesystem::path folder(out);
        std::filesystem::create_directories(folder);
        {
            std::ofstream json(folder / "run.json", std::ios::binary);
            writeJson(json, name, cases, together == 1);
        }
        std::ofstream csv(folder / "results.csv");
        csv << "group,case,particles cm,question,right,got,off,unit,points,ms a step,particles,iterations a solve,% of solves at the limit,ms of the search for near cloth,pairs measured,pairs near,pairs too near,deepest in the thickness mm\n";
        for (const Case& c : cases) {
            for (const Asked& a : c.asked) {
                csv << c.group << ",\"" << c.name << "\"," << c.particles << ",\"" << a.what << "\"," << a.right << ',' << a.got << ','
                    << a.off() << ',' << a.unit << ',' << a.points() << ',' << c.milliseconds << ',' << c.particleCount << ','
                    << c.iterationsASolve << ',' << c.solvesAtLimit << ',' << c.searchMilliseconds << ',' << c.pairsMeasured << ','
                    << c.pairsNear << ',' << c.pairsTooNear << ',' << c.deepestInThickness << '\n';
                std::printf("%-7s %-46s %g cm  %-58s right %7.2f  got %8.2f %-8s %5.0f points\n", c.group.c_str(), c.name.c_str(),
                            c.particles, a.what.c_str(), a.right, a.got, a.unit.c_str(), a.points());
            }
        }
        std::string page = textOf(TWINTAILOR_PHYSICS_PAGE);
        const std::string_view mark = "/*RUNS*/";
        const std::string runs =
            (beside.empty() ? std::string() : textOf(std::filesystem::path(beside) / "run.json") + ",") + textOf(folder / "run.json");
        const std::size_t at = page.find(mark);
        if (at == std::string::npos) {
            throw std::runtime_error("The page has no place for the runs.");
        }
        page.replace(at, mark.size(), runs);
        std::ofstream html(folder / "index.html", std::ios::binary);
        html << page;
        if (!html || !csv) {
            throw std::invalid_argument(out + " cannot be written to; name a folder you can write to, such as one under out/.");
        }
        std::printf("%s\n", (std::filesystem::absolute(folder) / "index.html").string().c_str());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
