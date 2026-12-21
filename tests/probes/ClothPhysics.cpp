// A program that asks the cloth solver questions of physics with a known right answer: the angle a seam's fold turns
// to, how far apart layers lie and whether they pass through each other, on what slope cloth slides, how it falls and
// closes while it is sewn, what shape a piece takes that has several seams, and whether a stretched band holds on a body. Each set-up is as small as the question
// allows and runs with coarse and fine particles: the answer must not change with them. No garment is in it.
//
//   twintailor_cloth_physics --name main --out out/physics/main
//   twintailor_cloth_physics --name mine --out out/physics/mine --beside out/physics/main
//   twintailor_cloth_physics --out out/physics/try --only fold
//
// The folder gets index.html, where each set-up plays in 3D with the right answer drawn in it, results.csv, a line a
// question, and run.json, which a later run shows beside its own. It rates and never fails: a no is for a person to weigh.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "Helpers.h"
#include "Limb.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;

namespace {

constexpr double gravity = 981.0;                       // cm/s²
constexpr double airDrag = sim::Behaviour{}.airDrag;    // what the solver takes of a speed each second
constexpr std::array distances{2.0, 1.0};               // cm between particles
constexpr double drawnIn = 25.0;                        // cm/s: how fast a seam closes at least (seamSpeed in the solver)
constexpr int framesShown = 30;
constexpr double kept = 20.0;                           // places are kept for the page in twentieths of a cm

// One question: the right answer, what the solver gave, and how far off still earns half of the points.
struct Asked {
    std::string what;
    double right = 0.0, got = 0.0, halfAt = 1.0;
    std::string unit;
    bool atMost = false;  // less than the right answer is as good
    double off() const { return atMost ? std::max(0.0, got - right) : std::abs(got - right); }
    double points() const { return std::isfinite(got) ? 100.0 / (1.0 + off() / halfAt) : 0.0; }
};

struct Case {
    std::string test, name;
    double particles = 0.0;
    std::vector<Asked> asked;
    double milliseconds = 0.0;  // a step, on average
    double openAt = 1e9;        // s: the moment the page opens it at; the end, if no moment is worse
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::size_t> panels;        // where each panel's points begin
    std::vector<std::vector<Vec3>> frames;  // of all points
    std::vector<double> times;
    std::vector<int> hand;                  // of each frame, the point a hand holds; -1 if none does
    BodySurface body;
    std::vector<std::vector<Vec3>> right;   // lines drawn where the cloth should be
};

// A flat piece laid in space: where its middle is, and which way its width and its height run.
struct Laid {
    Vec3 middle, across, up;
};

struct Setup {
    Document document;
    std::vector<Laid> laid;                              // by panel
    std::vector<std::function<Vec3(Vec2)>> bent;         // instead, if it is not flat
    std::vector<uint32_t> pinned;                        // panels held still
    BodySurface body;
    bool ground = false;

    PanelId sheet(double width, double height, FabricId fabric, double particles, Laid where, OpRef<Rect>* rect = nullptr) {
        const PanelId panel = document.add(Panel{.name = "sheet " + std::to_string(laid.size() + 1), .particleDistance = particles, .fabric = fabric});
        const OpRef<Rect> made = document.add(panel, Rect{.width = width, .height = height});
        if (rect) *rect = made;
        laid.push_back(where);
        bent.emplace_back();
        return panel;
    }
};

// A set-up as it runs: it is stepped and looked at, and what is seen is kept for the page.
class Bench {
public:
    Bench(const Setup& setup, Case& into, int steps, int frames = framesShown) : into_(into), every_(std::max(1, steps / frames)) {
        mesh = sim::meshOf(setup.document, evaluate(setup.document));
        if (mesh.panels.size() != setup.laid.size()) throw std::runtime_error(into.name + ": a panel has no cloth.");
        sim::Placement start;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            Vec2 low{1e9, 1e9}, high{-1e9, -1e9};
            for (const Vec2 at : mesh.panels[p].points) low = {std::min(low.x, at.x), std::min(low.y, at.y)}, high = {std::max(high.x, at.x), std::max(high.y, at.y)};
            const Vec2 middle = (low + high) * 0.5;
            std::vector<Vec3>& in = start.emplace_back();
            flat.emplace_back();
            for (const Vec2 at : mesh.panels[p].points)
                flat.back().push_back(at - middle), in.push_back(setup.bent[p] ? setup.bent[p](at - middle) : setup.laid[p].middle + setup.laid[p].across * (at.x - middle.x) + setup.laid[p].up * (at.y - middle.y));
        }
        for (const sim::PanelMesh& panel : mesh.panels) {
            const auto first = static_cast<uint32_t>(into.panels.empty() ? 0 : count_);
            into.panels.push_back(first);
            for (const auto& t : panel.triangles) into.triangles.push_back({t[0] + first, t[1] + first, t[2] + first});
            count_ += panel.points.size();
        }
        if (!setup.body.points.empty()) body = sim::bodyFrom(setup.body);
        if (!setup.ground) body.floor = sim::noGround;
        into.body = setup.body;
        cloth = std::make_unique<sim::Cloth>(mesh, start);
        for (const uint32_t p : setup.pinned)
            for (uint32_t i = 0; i < start[p].size(); ++i) cloth->pin(p, i);
        keep();
    }
    void step(int times = 1) {
        for (int i = 0; i < times; ++i) {
            const auto before = std::chrono::steady_clock::now();
            cloth->step(body);
            spent_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();
            if (++taken_ % every_ == 0) keep();
        }
        into_.milliseconds = spent_ / taken_;
    }
    const std::vector<Vec3>& at(uint32_t panel) const { return cloth->positions()[panel]; }
    Vec3 middleOf(uint32_t panel) const {
        Vec3 sum{};
        for (const Vec3& each : at(panel)) sum = sum + each;
        return sum * (1.0 / static_cast<double>(at(panel).size()));
    }
    // The particle nearest to a place now.
    uint32_t nearest(uint32_t panel, Vec3 place) const {
        return static_cast<uint32_t>(std::ranges::min_element(at(panel), {}, [&](const Vec3& each) { return length(each - place); }) - at(panel).begin());
    }
    std::size_t crossings() const { return sim::testing::crossings(mesh, cloth->positions()); }
    double widestStitch() const {
        double widest = 0.0;
        for (const sim::Stitch& s : mesh.stitches) widest = std::max(widest, length(at(static_cast<uint32_t>(s.panelA))[s.pointA] - at(static_cast<uint32_t>(s.panelB))[s.pointB]));
        return widest;
    }

    sim::ClothMesh mesh;
    std::vector<std::vector<Vec2>> flat;  // each panel's particles, from the middle of its pattern
    sim::Body body;
    std::unique_ptr<sim::Cloth> cloth;
    int held = -1;  // the point a hand holds, of all points

private:
    void keep() {
        std::vector<Vec3>& frame = into_.frames.emplace_back();
        for (const std::vector<Vec3>& panel : cloth->positions()) frame.insert(frame.end(), panel.begin(), panel.end());
        into_.times.push_back(cloth->time());
        into_.hand.push_back(held);
    }
    Case& into_;
    int every_ = 1, taken_ = 0;
    double spent_ = 0.0;
    std::size_t count_ = 0;
};

std::string words(const char* how, double value) {
    std::array<char, 64> text{};
    std::snprintf(text.data(), text.size(), how, value);
    return text.data();
}

// How far something goes from rest in `t` seconds with this acceleration, in the solver's air.
double wayOf(double acceleration, double t) { return acceleration / airDrag * (t - (1.0 - std::exp(-airDrag * t)) / airDrag); }

std::vector<Vec3> outline(const Laid& laid, double width, double height) {
    const Vec3 a = laid.across * (width / 2.0), b = laid.up * (height / 2.0);
    return {laid.middle - a - b, laid.middle + a - b, laid.middle + a + b, laid.middle - a + b, laid.middle - a - b};
}

// Two strips sewn edge to edge with a fold; the lower is held still. The upper is as stiff as card, so that all of
// it shows the angle its seam holds, or of cotton, which sags beyond the seam.
Case fold(double angle, bool stiff, double particles) {
    Case made{.test = "fold", .name = words("%.0f degrees", angle) + (stiff ? ", stiff as card" : ", cotton"), .particles = particles};
    constexpr double width = 16.0, tall = 5.0;
    Setup setup;
    const FabricId fabric = setup.document.add(stiff ? Fabric{.name = "card", .stiffnessWarp = 1000.0, .stiffnessWeft = 1000.0} : Fabric{});
    OpRef<Rect> held, free;
    const PanelId lower = setup.sheet(width, tall, fabric, particles, {{0, 100.0 - tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, &held);
    const PanelId upper = setup.sheet(width, tall, fabric, particles, {{0, 100.1 + tall / 2.0, 0}, {1, 0, 0}, {0, 1, 0}}, &free);
    setup.pinned = {0};
    Seam seam = Seam::between({lower, held.top()}, {upper, free.bottom()});
    seam.fold = angle;
    setup.document.add(seam);
    Bench bench(setup, made, 240);
    bench.step(240);
    // Of the triangles with a side on the seam, or of the whole strip.
    std::vector<char> sewn(bench.at(1).size(), 0);
    for (const sim::Stitch& s : bench.mesh.stitches) sewn[s.panelA == 1 ? s.pointA : s.pointB] = 1;
    Vec3 facing{};
    for (const auto& t : bench.mesh.panels[1].triangles)
        if (stiff || sewn[t[0]] + sewn[t[1]] + sewn[t[2]] == 2) facing = facing + cross(bench.at(1)[t[1]] - bench.at(1)[t[0]], bench.at(1)[t[2]] - bench.at(1)[t[0]]);
    facing = normalized(facing);
    double turned = -std::atan2(facing.y, facing.z) * 180.0 / pi;
    if (turned < -90.0) turned += 360.0;
    made.asked.push_back({stiff ? "angle of the strip" : "angle beside the seam", angle, turned, 10.0, "degrees"});
    const double turn = angle * pi / 180.0;
    const Vec3 up{0, std::cos(turn), std::sin(turn)};
    made.right.push_back(outline({Vec3{0, 100, 0} + up * (tall / 2.0), {1, 0, 0}, up}, width, tall));
    return made;
}

// A sheet dropped on one held still: how far apart they come to rest.
Case lying(double thickness, double particles) {
    Case made{.test = "layers", .name = words("lying, %.0f mm thick", thickness * 10.0), .particles = particles};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.name = "layer", .thickness = thickness});
    setup.sheet(26, 26, fabric, particles, {{0, 100, 0}, {1, 0, 0}, {0, 0, -1}});
    setup.sheet(20, 20, fabric, particles, {{0.3, 101.5, 0.2}, {1, 0, 0}, {0, 0, -1}});
    setup.pinned = {0};
    Bench bench(setup, made, 180);
    bench.step(180);
    made.asked.push_back({"distance between the layers", thickness * 10.0, (bench.middleOf(1).y - 100.0) * 10.0, 0.5, "mm"});
    made.asked.push_back({"crossings at rest", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.right.push_back(outline({{0.3, 100 + thickness, 0.2}, {1, 0, 0}, {0, 0, -1}}, 20, 20));
    return made;
}

// A hand leads the middle of an edge, then holds it for half a second and lets go for two.
void lead(Bench& bench, Case& made, uint32_t panel, uint32_t point, double speed, double way, const std::function<Vec3(double)>& path) {
    const int moving = std::max(1, static_cast<int>(std::lround(way / speed * 60.0)));
    std::size_t most = 0;
    bench.held = static_cast<int>(made.panels[panel] + point);
    for (int i = 1; i <= moving + 30; ++i) {
        bench.cloth->hold(panel, point, path(std::min(1.0, static_cast<double>(i) / moving)));
        bench.step();
        if (const std::size_t now = bench.crossings(); now > most) most = now, made.openAt = bench.cloth->time();
    }
    const double behind = length(bench.at(panel)[point] - path(1.0));
    bench.cloth->letGo();
    bench.held = -1;
    bench.step(120);
    made.asked.push_back({"most crossings while led", 0, static_cast<double>(most), 5, ""});
    made.asked.push_back({"crossings 2 s after", 0, static_cast<double>(bench.crossings()), 5, ""});
    made.asked.push_back({"cloth behind the hand", 0, behind, 3, "cm"});
}

int stepsOf(double way, double speed) { return static_cast<int>(std::lround(way / speed * 60.0)) + 150; }

// A hand pushes one hanging curtain into another behind it.
Case pushing(double speed, double particles) {
    Case made{.test = "layers", .name = words("a curtain pushed into another at %.0f cm/s", speed), .particles = particles};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.sheet(30, 30, fabric, particles, {{0, 100, 2}, {1, 0, 0}, {0, 1, 0}});
    setup.sheet(30, 30, fabric, particles, {{0.4, 100.3, 0}, {1, 0, 0}, {0, 1, 0}});
    Bench bench(setup, made, stepsOf(14, speed), 2 * framesShown);
    for (uint32_t p = 0; p < 2; ++p)
        for (uint32_t i = 0; i < bench.at(p).size(); ++i)
            if (bench.at(p)[i].y > 114.5) bench.cloth->pin(p, i);
    const uint32_t point = bench.nearest(0, {0, 95, 2});
    const Vec3 from = bench.at(0)[point];
    lead(bench, made, 0, point, speed, 14, [&](double way) { return from + Vec3{0, 0, -14} * way; });
    return made;
}

// A sheet on the floor turned back over itself and drawn along, as a sleeve is pushed up.
Case turnedBack(double speed, double particles) {
    Case made{.test = "layers", .name = words("a sheet drawn over itself at %.0f cm/s", speed), .particles = particles};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    setup.ground = true;
    setup.sheet(40, 20, fabric, particles, {{0, 0.4, 0}, {1, 0, 0}, {0, 0, -1}});
    Bench bench(setup, made, stepsOf(45, speed), 2 * framesShown);
    const uint32_t point = bench.nearest(0, {20, 0.4, 0});
    const Vec3 from = bench.at(0)[point];
    lead(bench, made, 0, point, speed, 45, [&](double way) { return from + Vec3{-34.0 * way, 5.0 * std::sin(pi * way) + 0.8 * way, 0}; });
    return made;
}

// A flat slab, sloping down towards +x.
BodySurface slab(double slope) {
    const Vec3 down{std::cos(slope), -std::sin(slope), 0}, out{std::sin(slope), std::cos(slope), 0}, side{0, 0, 1}, middle{0, 100, 0};
    BodySurface surface;
    for (const double x : {-70.0, 70.0})
        for (const double y : {-12.0, 0.0})
            for (const double z : {-25.0, 25.0}) surface.points.push_back(middle + down * x + out * y + side * z);
    // Counter-clockwise from outside.
    surface.triangles = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1}, {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
    return surface;
}

// A sheet laid on a slope, of a body or of cloth held still. It slides only where the slope is steeper than its
// friction holds, and then as fast as what is left of its weight pulls it.
Case sloping(double degreesDown, bool onCloth, double particles) {
    Case made{.test = "slope", .name = words("%.0f degrees, ", degreesDown) + (onCloth ? "on cloth" : "on a body"), .particles = particles};
    const double slope = degreesDown * pi / 180.0, friction = Fabric{}.friction, seconds = 1.0;
    const Vec3 down{std::cos(slope), -std::sin(slope), 0}, out{std::sin(slope), std::cos(slope), 0}, side{0, 0, -1}, top = Vec3{0, 100, 0} - down * 45.0;
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    if (onCloth) {
        setup.sheet(130, 24, fabric, particles, {{0, 100, 0}, down, side});
        setup.pinned = {0};
    } else setup.body = slab(slope);
    const uint32_t loose = onCloth ? 1 : 0;
    const Laid start{top + out * (onCloth ? 0.2 : 0.3), down, side};
    setup.sheet(16, 16, fabric, particles, start);
    Bench bench(setup, made, 60);
    const Vec3 from = bench.middleOf(loose);
    bench.step(60);
    const double slid = dot(bench.middleOf(loose) - from, down);
    const double right = wayOf(std::max(0.0, gravity * (std::sin(slope) - friction * std::cos(slope))), seconds);
    made.asked.push_back({"way slid in 1 s", right, slid, std::max(1.0, right * 0.2), "cm"});
    made.right.push_back(outline({start.middle + down * right, down, side}, 16, 16));
    return made;
}

// A loose sheet falls while a seam elsewhere is being drawn shut: it falls as any sheet does.
Case fallingWhileSewing(double particles) {
    Case made{.test = "seam", .name = "a loose sheet falls while a seam closes", .particles = particles};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> left, right;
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
    made.asked.push_back({"way fallen in 0.4 s", way, from - bench.middleOf(2).y, way * 0.2, "cm"});
    made.right.push_back(outline({start.middle - Vec3{0, way, 0}, start.across, start.up}, 12, 12));
    return made;
}

// A seam lifts a hanging sheet to one held still: as a thread drawn in at the speed the solver names, whatever hangs on it.
Case lifting(double gap, double weight, double turned, double particles) {
    Case made{.test = "seam", .name = words("a gap of %.0f cm, ", gap) + words("%.0f g/m2", weight) + (turned != 0.0 ? words(", fold %.0f degrees", turned) : std::string()), .particles = particles};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{.weight = weight});
    OpRef<Rect> held, hung;
    const PanelId a = setup.sheet(16, 6, fabric, particles, {{0, 153, 0}, {1, 0, 0}, {0, 1, 0}}, &held);
    const Laid start{{0, 150 - gap - 10, 0}, {1, 0, 0}, {0, 1, 0}};
    const PanelId b = setup.sheet(16, 20, fabric, particles, start, &hung);
    setup.pinned = {0};
    Seam seam = Seam::between({a, held.bottom()}, {b, hung.top()});
    seam.fold = turned;
    setup.document.add(seam);
    Bench bench(setup, made, 180);
    double shutAt = 3.0;
    for (int i = 0; i < 180; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) shutAt = 3.0;
        else if (shutAt == 3.0) shutAt = bench.cloth->time();
    }
    made.asked.push_back({"seconds until it is shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"widest stitch with the weight on it", 0, bench.widestStitch() * 10.0, 1, "mm"});
    if (turned == 0.0) made.right.push_back(outline({{0, 140, 0}, start.across, start.up}, 16, 20));
    return made;
}

// Pieces that are held by several seams at once. `shape` says where each panel should end, as `bent` says where it
// begins: every seam is to be shut in the time its gap needs alone, and the cloth to lie in that shape and rest.
void sewnTogether(const Setup& setup, Case& made, double gap, const std::vector<std::function<Vec3(Vec2)>>& shape, int steps = 240) {
    Bench bench(setup, made, steps);
    double shutAt = steps / 60.0;
    std::size_t most = 0;
    for (int i = 0; i < steps; ++i) {
        bench.step();
        if (bench.widestStitch() > 0.2) shutAt = steps / 60.0;
        else if (shutAt == steps / 60.0) shutAt = bench.cloth->time();
        most = std::max(most, bench.crossings());
    }
    double farthest = 0.0;
    for (uint32_t p = 0; p < shape.size(); ++p)
        for (uint32_t i = 0; i < bench.at(p).size(); ++i) farthest = std::max(farthest, length(bench.at(p)[i] - shape[p](bench.flat[p][i])));
    made.asked.push_back({"farthest from its right place", 0, farthest, 1, "cm"});
    made.asked.push_back({"seconds until all seams are shut, at most", gap / drawnIn, shutAt, 0.3, "s", true});
    made.asked.push_back({"widest stitch at the end", 0, bench.widestStitch() * 10.0, 1, "mm"});
    made.asked.push_back({"most crossings on the way", 0, static_cast<double>(most), 5, ""});
    made.asked.push_back({"speed of the fastest particle at the end", 0, bench.cloth->fastest(), 5, "cm/s"});
}

std::function<Vec3(Vec2)> flatAt(const Laid& laid) {
    return [laid](Vec2 at) { return laid.middle + laid.across * at.x + laid.up * at.y; };
}

// A square is drawn in from 10 cm in front of its place between held pieces: by all four sides, or by two that stand
// a little too far apart, so that it is stretched between them.
Case square(bool allSides, double particles) {
    Case made{.test = "several", .name = allSides ? "a square sewn on four sides" : "a square pulled tight between two seams", .particles = particles};
    constexpr double side = 16.0, strip = 5.0, gap = 10.0;
    const double wide = allSides ? side : side * 1.04, off = (side + strip) / 2.0, aside = (wide + strip) / 2.0;
    const Vec3 x{1, 0, 0}, y{0, 1, 0}, place{0, 100, 0};
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> middle, left, right, above, below;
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
    Case made{.test = "several", .name = "three pieces in a row, hanging", .particles = particles};
    constexpr double wide = 16.0, tall = 8.0, gap = 5.0;
    const Vec3 x{1, 0, 0}, y{0, 1, 0};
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
Case box(bool standing, bool turned, bool flat, double particles) {
    Case made{.test = "several", .name = std::string(standing ? "a standing box of card" : "a hanging box of cotton") + (turned ? ", fold 90" : ", no fold") + (flat ? ", from flat" : ", from half way"), .particles = particles};
    constexpr double side = 12.0, tall = 6.0, gap = 2.0;
    const Vec3 y{0, standing ? 1.0 : -1.0, 0}, base{0, 100, 0};
    Setup setup;
    const FabricId fabric = setup.document.add(standing ? Fabric{.name = "card", .stiffnessWarp = 1000.0, .stiffnessWeft = 1000.0} : Fabric{});
    OpRef<Rect> floor;
    const PanelId held = setup.sheet(side, side, fabric, particles, {base, {1, 0, 0}, {0, 0, -1}}, &floor);
    setup.pinned = {0};
    std::vector<std::function<Vec3(Vec2)>> shape{flatAt(setup.laid[0])};
    // The way out and the way along of each side of the base, one after the other as its outline runs backwards.
    const std::array<std::array<Vec3, 2>, 4> sides{{{Vec3{0, 0, -1}, Vec3{1, 0, 0}}, {Vec3{1, 0, 0}, Vec3{0, 0, 1}}, {Vec3{0, 0, 1}, Vec3{-1, 0, 0}}, {Vec3{-1, 0, 0}, Vec3{0, 0, -1}}}};
    std::array<PanelId, 4> walls;
    std::array<OpRef<Rect>, 4> rects;
    for (int i = 0; i < 4; ++i) {
        const auto [outward, along] = sides[i];
        const Vec3 leaning = flat ? outward : normalized(outward + y);
        walls[i] = setup.sheet(side, tall, fabric, particles, {base + outward * (side / 2.0 + gap) + leaning * (tall / 2.0), along, leaning}, &rects[i]);
        const Laid ends{base + outward * (side / 2.0) + y * (tall / 2.0), along, y};
        shape.push_back(flatAt(ends));
        made.right.push_back(outline(ends, side, tall));
        Seam seam = Seam::between({held, i == 0 ? floor.top() : i == 1 ? floor.right() : i == 2 ? floor.bottom() : floor.left()}, {walls[i], rects[i].bottom()});
        if (turned) seam.fold = standing ? 90.0 : -90.0;
        setup.document.add(seam);
    }
    for (int i = 0; i < 4; ++i) setup.document.add(Seam::between({walls[i], rects[i].right()}, {walls[(i + 1) % 4], rects[(i + 1) % 4].left()}));
    // The upper corners of two walls are farthest apart.
    sewnTogether(setup, made, std::sqrt(2.0) * (gap + tall), shape);
    return made;
}

// A sleeve: a tube sewn to itself while its upper end is sewn to a ring that is held.
Case tube(double particles) {
    Case made{.test = "several", .name = "a tube sewn to itself and to a ring", .particles = particles};
    constexpr double radius = 8.0, ring = 4.0, tall = 18.0, gap = 6.0, around = 2.0 * pi * radius;
    // Bent round, with the seam at the back, `open` of the way left open and the middle at this height.
    const auto round = [](double level, double open, double out) {
        return [=](Vec2 at) {
            const double angle = at.x / around * 2.0 * pi * (1.0 - open);
            return Vec3{(radius + out) * std::sin(angle), level + at.y, (radius + out) * std::cos(angle)};
        };
    };
    Setup setup;
    const FabricId fabric = setup.document.add(Fabric{});
    OpRef<Rect> armhole, sleeve;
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
        for (int i = 0; i <= 48; ++i) line.push_back(round(level, 0, 0)({around * (i / 48.0 - 0.5), end}));
    }
    return made;
}

// A band sewn round a post, as a waistband round a waist. Stretched it presses on the post, and holds unless the post
// narrows downwards by more than its friction holds; looser than the post it falls.
Case band(double narrowing, double size, double particles) {
    Case made{.test = "band", .name = (narrowing == 0.0 ? std::string("straight post, ") : words("narrowing by %.0f degrees, ", narrowing)) + (size < 1.0 ? "band 5 % tight" : "band 10 % loose"), .particles = particles};
    constexpr double height = 5.0, radius = 14.0, level = 100.0, half = 20.0;
    const double steep = narrowing * pi / 180.0, wider = half * std::tan(steep);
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
    for (int i = 0; i < 180 && level - bench.middleOf(0).y < 40.0; ++i) {
        bench.step();
        if (made.openAt > 1e8 && level - bench.middleOf(0).y > 10.0) made.openAt = bench.cloth->time();
    }
    const bool holds = size < 1.0 && std::tan(steep) <= Fabric{}.friction;
    const double fell = level - bench.middleOf(0).y;
    // A band that should slip has only to be seen going: 10 cm of the way is all that is asked.
    made.asked.push_back({holds ? "way slipped down in 3 s, or till it has fallen off: it should hold" : "way slipped down in 3 s, of the first 10 cm: it should slip", holds ? 0.0 : 10.0, holds ? fell : std::min(fell, 10.0), 1, "cm"});
    std::vector<Vec3> ring;
    for (int i = 0; i <= 48; ++i) ring.push_back({(round + 0.3) * std::sin(i * pi / 24.0), level - (holds ? 0.0 : 10.0), (round + 0.3) * std::cos(i * pi / 24.0)});
    made.right.push_back(std::move(ring));
    return made;
}

void writeJson(std::ostream& out, const std::string& name, const std::vector<Case>& cases) {
    const auto points = [&](const std::vector<Vec3>& all) {
        out << '[';
        for (std::size_t i = 0; i < all.size(); ++i)
            out << (i ? "," : "") << std::lround(all[i].x * kept) << ',' << std::lround(all[i].y * kept) << ',' << std::lround(all[i].z * kept);
        out << ']';
    };
    // The first frame, and of each other how far it is from the one before: cloth at rest is all noughts.
    const auto film = [&](const std::vector<std::vector<Vec3>>& frames) {
        out << '[';
        for (std::size_t f = 0; f < frames.size(); ++f) {
            out << (f ? ",[" : "[");
            for (std::size_t i = 0; i < frames[f].size(); ++i) {
                const auto moved = [&](double Vec3::* of) { return std::lround(frames[f][i].*of * kept) - (f ? std::lround(frames[f - 1][i].*of * kept) : 0); };
                out << (i ? "," : "") << moved(&Vec3::x) << ',' << moved(&Vec3::y) << ',' << moved(&Vec3::z);
            }
            out << ']';
        }
        out << ']';
    };
    const auto each = [&](const auto& all, const auto& write) {
        out << '[';
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (i) out << ',';
            write(all[i]);
        }
        out << ']';
    };
    const auto corners = [&](const auto& t) { out << t[0] << ',' << t[1] << ',' << t[2]; };
    out << "{\"name\":\"" << name << "\",\"cases\":";
    each(cases, [&](const Case& c) {
        out << "{\"test\":\"" << c.test << "\",\"name\":\"" << c.name << "\",\"particles\":" << c.particles << ",\"ms\":" << c.milliseconds << ",\"openAt\":" << c.openAt << ",\"asked\":";
        each(c.asked, [&](const Asked& a) {
            out << "{\"what\":\"" << a.what << "\",\"right\":" << a.right << ",\"got\":" << (std::isfinite(a.got) ? a.got : -999.0) << ",\"atMost\":" << (a.atMost ? "true" : "false") << ",\"unit\":\"" << a.unit << "\",\"points\":" << a.points() << '}';
        });
        out << ",\"triangles\":", each(c.triangles, corners);
        out << ",\"panels\":", each(c.panels, [&](std::size_t p) { out << p; });
        out << ",\"times\":", each(c.times, [&](double t) { out << t; });
        out << ",\"hand\":", each(c.hand, [&](int point) { out << point; });
        out << ",\"frames\":", film(c.frames);
        out << ",\"right\":", each(c.right, points);
        out << ",\"body\":", points(c.body.points);
        out << ",\"bodyTriangles\":", each(c.body.triangles, corners);
        out << '}';
    });
    out << '}';
}

std::string textOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::invalid_argument(file.string() + " cannot be read; name the folder of an earlier run after --beside.");
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::string name = "this build", out, beside, only;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            std::string* const value = arg == "--name" ? &name : arg == "--out" ? &out : arg == "--beside" ? &beside : arg == "--only" ? &only : nullptr;
            if (!value || i + 1 == argc) throw std::invalid_argument("Say --out folder, and if you like --name name, --beside folder and --only fold, layers, slope, seam, several or band.");
            *value = argv[++i];
        }
        if (out.empty()) throw std::invalid_argument("Say where the results go, as in --out out/physics/main.");

        std::vector<Case> cases;
        const auto wanted = [&](std::string_view test) { return only.empty() || only == test; };
        for (const double particles : distances) {
            if (wanted("fold")) {
                for (const double angle : {45.0, 90.0, 135.0, 170.0, 180.0}) cases.push_back(fold(angle, true, particles));
                for (const double angle : {90.0, 170.0}) cases.push_back(fold(angle, false, particles));
            }
            if (wanted("layers")) {
                for (const double thickness : {0.1, 0.3}) cases.push_back(lying(thickness, particles));
                for (const double speed : {25.0, 100.0, 300.0}) cases.push_back(pushing(speed, particles));
                for (const double speed : {25.0, 100.0, 300.0}) cases.push_back(turnedBack(speed, particles));
            }
            if (wanted("slope"))
                for (const bool onCloth : {false, true})
                    for (const double angle : {10.0, 17.0, 22.0, 35.0, 45.0}) cases.push_back(sloping(angle, onCloth, particles));  // friction 0.35 holds up to 19.3
            if (wanted("seam")) {
                cases.push_back(fallingWhileSewing(particles));
                for (const double gap : {5.0, 20.0})
                    for (const double weight : {200.0, 800.0}) cases.push_back(lifting(gap, weight, 0, particles));
                cases.push_back(lifting(20, 200, 90, particles));
            }
            if (wanted("several")) {
                for (const bool allSides : {true, false}) cases.push_back(square(allSides, particles));
                cases.push_back(row(particles));
                for (const bool standing : {true, false}) {
                    cases.push_back(box(standing, false, false, particles));
                    for (const bool flat : {false, true}) cases.push_back(box(standing, true, flat, particles));
                }
                cases.push_back(tube(particles));
            }
            if (wanted("band")) {
                cases.push_back(band(0, 0.95, particles));
                cases.push_back(band(0, 1.1, particles));
                cases.push_back(band(10, 0.95, particles));
                cases.push_back(band(25, 0.95, particles));
            }
        }

        const std::filesystem::path folder(out);
        std::filesystem::create_directories(folder);
        {
            std::ofstream json(folder / "run.json", std::ios::binary);
            writeJson(json, name, cases);
        }
        std::ofstream csv(folder / "results.csv");
        csv << "test,case,particles cm,question,right,got,off,unit,points,ms a step\n";
        for (const Case& c : cases)
            for (const Asked& a : c.asked) {
                csv << c.test << ",\"" << c.name << "\"," << c.particles << ",\"" << a.what << "\"," << a.right << ',' << a.got << ',' << a.off() << ',' << a.unit << ',' << a.points() << ',' << c.milliseconds << '\n';
                std::printf("%-7s %-46s %.0f cm  %-58s right %7.2f  got %8.2f %-8s %5.0f points\n", c.test.c_str(), c.name.c_str(), c.particles, a.what.c_str(), a.right, a.got, a.unit.c_str(), a.points());
            }
        std::string page = textOf(TWINTAILOR_PHYSICS_PAGE);
        const std::string_view mark = "/*RUNS*/";
        const std::string runs = (beside.empty() ? std::string() : textOf(std::filesystem::path(beside) / "run.json") + ",") + textOf(folder / "run.json");
        const std::size_t at = page.find(mark);
        if (at == std::string::npos) throw std::runtime_error("The page has no place for the runs.");
        page.replace(at, mark.size(), runs);
        std::ofstream html(folder / "index.html", std::ios::binary);
        html << page;
        if (!html || !csv) throw std::invalid_argument(out + " cannot be written to; name a folder you can write to, such as one under out/.");
        std::printf("%s\n", (std::filesystem::absolute(folder) / "index.html").string().c_str());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
