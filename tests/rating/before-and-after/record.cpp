// Records the real solver for the before-and-after page. The same file is built against the solver of before and of now.
// record <scene> <before|after> <folder>   or   record list
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include "Sheets.h"
#include "twintailor/core/Operations.h"
#ifdef BEFORE
constexpr bool now = false;
#else
constexpr bool now = true;
#endif
using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

struct Coloured { const char* name; const char* colour; };
struct Made {
    ClothRestShape rest;
    Environment air;
    ClothMotion start{.panels = {}, .seconds = 1.0_s};
    std::vector<Coloured> panels;
    std::vector<Pin> pins;
    std::vector<double> weights;              // g/cm² of each panel
    std::vector<std::pair<uint32_t, uint32_t>> ties;  // first stitch and count, of the seam whose length is told
    double wanted = 0;                        // cm, that length as cut (of its first panel)
    int steps = 180;
};
constexpr const char *teal = "#39c5bb", *coral = "#ff7a66", *gold = "#f2b33d", *violet = "#8f7ae5", *blue = "#4f93e0", *grey = "#b9c0c8", *green = "#63b35c", *pink = "#ea6fa8";

// ---- panels of the program's own mesher
struct Piece { double wide, high, spacing; Fabric fabric; std::function<Vec3(Vec2)> lies; Coloured look; Vec3 speed{}; Mobility mobility = Mobility::Dynamic; };
struct Sewn { int a; int edgeA; int b; int edgeB; double fold = 0; };  // edge 0 bottom, 1 right, 2 top, 3 left
Made pieces(const std::vector<Piece>& all, const std::vector<Sewn>& seams = {}) {
    Document d; Made m; std::vector<PanelId> ids; std::vector<OpRef<Rect>> rects;
    for (const Piece& p : all) {
        ids.push_back(d.add(Panel{.name = p.look.name, .particleDistance = p.spacing, .fabric = d.add(p.fabric)}));
        rects.push_back(d.add(ids.back(), Rect{.width = Expr(p.wide), .height = Expr(p.high)}));
    }
    const auto edge = [&](int p, int e) { return e == 0 ? rects[p].bottom() : e == 1 ? rects[p].right() : e == 2 ? rects[p].top() : rects[p].left(); };
    for (const Sewn& s : seams) { Seam seam = Seam::between({ids[s.a], edge(s.a, s.edgeA)}, {ids[s.b], edge(s.b, s.edgeB)}); seam.fold = s.fold; d.add(seam); }
    ClothMesh mesh = sim::meshOf(d, evaluate(d));
    for (std::size_t i = 0; i < mesh.panels.size(); ++i) {
        PanelMesh& panel = mesh.panels[i]; const Piece& p = all[i];
        PanelMotion& motion = m.start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
        const double left = std::ranges::min(panel.points, {}, &Vec2::x).x, low = std::ranges::min(panel.points, {}, &Vec2::y).y;
        for (const Vec2 q : panel.points) motion.positions.push_back(p.lies({q.x - left, q.y - low}));
        motion.velocities.assign(motion.positions.size(), p.speed);
        m.rest.panels.push_back({.id = panel.panel, .mesh = std::make_shared<const PanelMesh>(std::move(panel)), .arrangement = {}, .mobility = p.mobility});
        m.panels.push_back(p.look); m.weights.push_back(p.fabric.weight * 1e-4);
    }
    m.rest.stitches = mesh.stitches;
    m.air.ground.enabled = false;
    return m;
}
void pinWhere(Made& m, std::size_t panel, std::function<bool(Vec3)> held) {
    for (uint32_t k = 0; k < m.start.panels[panel].positions.size(); ++k) if (held(m.start.panels[panel].positions[k])) m.pins.push_back({m.rest.panels[panel].id, k});
}
Made fromSheets(Sheets&& s, std::vector<Coloured> looks, std::vector<double> weights) {
    Made m; m.rest = s.restShape; m.air = s.environment; m.start = s.start; m.panels = looks; for (double w : weights) m.weights.push_back(w * 1e-4); return m;
}

// ---- the scenes
Made tuck(double weight, double stiffness, double spacing = 1.0, bool shiftFromCut = false) {
    Sheet s{.height = 0, .side = 12.0_cm, .particleDistance = spacing, .lies = Lies::Upright, .meshed = Meshed::InRows};
    (void)shiftFromCut; s.weight = weight; s.stiffness = stiffness;
    Sheets sheets({s}, Laid::Exactly); const uint32_t per = std::lround(1 / spacing), row = 12 * per + 1;
    for (uint32_t c = 3 * per; c <= 8 * per; ++c) sheets.restShape.stitches.push_back({.panelA = 0, .pointA = 4 * per * row + c, .panelB = 0, .pointB = 10 * per * row + c, .seam = {}});
    Made m = fromSheets(std::move(sheets), {{"hanging cloth", teal}}, {weight}); m.air.ground.enabled = false;
    for (uint32_t c = 0; c < row; ++c) m.pins.push_back({m.rest.panels[0].id, 12 * per * row + c});
    m.steps = 300; return m;
}
Made gathers(double strip, bool stiff, double spacing = 1.0, double high = 14.0, bool pinned = true) {
    Fabric band{}; if (stiff) { band.stretchWarp = 0.01; band.stretchWeft = 0.02; band.stretchBias = 0.012; band.stiffnessWarp = band.stiffnessWeft = 100; }
    Made m = pieces({{12, 3, spacing, band, [](Vec2 q) { return Vec3{q.x - 6, q.y + 1, 0.01 * std::sin(1.3 * (q.x - 6))}; }, {"waistband", coral}},
                     {strip, high, spacing, Fabric{.weight = 120, .stiffnessWarp = 2, .stiffnessWeft = 2}, [=](Vec2 q) { return Vec3{q.x - strip / 2, q.y - high, 0.01 * std::sin(1.3 * (q.x - strip / 2))}; }, {"strip", teal}}}, {{0, 0, 1, 2}});
    if (pinned) pinWhere(m, 0, [](Vec3 p) { return p.y > 3.99; }); else m.air.gravity = {};
    m.ties = {{0, static_cast<uint32_t>(m.rest.stitches.size())}}; m.wanted = 12; m.steps = 240; return m;
}
Made seamFold(double stiffness, double fold) {
    Sheet one{.height = 50.0_cm, .side = 12.0_cm, .particleDistance = 1.0_cm, .meshed = Meshed::InRows}, other = one; other.moved = {0, 12.0_cm}; other.stiffness = stiffness;
    Sheets s({one, other}, Laid::Exactly); s.environment.ground.enabled = false; s.environment.gravity = {};
    for (uint32_t c = 0; c < 13; ++c) s.restShape.stitches.push_back({.panelA = 0, .pointA = 12 * 13 + c, .panelB = 1, .pointB = c, .seam = {}, .fold = fold});
    for (uint32_t c = 3; c <= 8; ++c) s.restShape.stitches.push_back({.panelA = 0, .pointA = 9 * 13 + c, .panelB = 1, .pointB = 3 * 13 + c, .seam = {}});
    for (auto& panel : s.start.panels) for (Vec3& at : panel.positions) at.y += (fold > 0 ? -0.3 : fold < 0 ? 0.3 : 0.0) * std::max(0.0, 1.0 - std::abs(at.z - 12.0) / 3.0);
    Made m = fromSheets(std::move(s), {{"first panel", teal}, {"second panel", coral}}, {200, 200}); m.steps = 120; return m;
}
Fabric soft(double weight = 150, double stiffness = 3, double thickness = 0.1, double friction = 0.35) { return Fabric{.thickness = thickness, .weight = weight, .stiffnessWarp = stiffness, .stiffnessWeft = stiffness, .friction = friction}; }
std::function<Vec3(Vec2)> flatAt(double y, double x0, double z0, double turned = 0) {
    return [=](Vec2 q) { const double a = turned * std::numbers::pi / 180, c = std::cos(a), s = std::sin(a); return Vec3{x0 + q.x * c - q.y * s, y, z0 + q.x * s + q.y * c}; };
}
Made collide() {
    Made m = pieces({{24, 24, 1, soft(), [](Vec2 q) { return Vec3{q.x - 12, q.y - 12, -5}; }, {"from behind", teal}, {3, 0, 60}},
                     {18, 18, 1, soft(), [](Vec2 q) { return Vec3{q.x - 6, q.y - 8, 5}; }, {"from the front", coral}, {-3, 0, -60}}});
    m.air.gravity = {}; m.steps = 150; return m;
}
Made slide() {
    Made m = pieces({{30, 20, 1, soft(200, 20, 0.1, 0.35), [](Vec2 q) { return Vec3{q.x - 15, 2 + 0.0, q.y - 10}; }, {"below", teal}},
                     {12, 12, 1, soft(), flatAt(4, -14, -5.5, 4), {"above", coral}, {45, 0, 0}}});
    m.air.ground.enabled = true; m.steps = 150; return m;
}
Made pile(bool thicknesses) {
    std::vector<Piece> all; const char* looks[] = {teal, coral, gold, violet, blue};
    const double thick[] = {0.1, 0.3, 0.05, 0.2, 0.1};
    for (int i = 0; i < 5; ++i) {
        const double t = thicknesses ? thick[i] : 0.1;
        all.push_back({16, 16, 1, soft(thicknesses ? 1500 * t : 150, thicknesses ? 3000 * t * t : 3, t), flatAt(3.0 + 5 * i, -8 + 2.0 * (i % 3) - 2, -8 + 2.5 * (i % 2), 17.0 * i), {"sheet", looks[i]}});
    }
    Made m = pieces(all); m.air.ground.enabled = true; m.steps = 300; return m;
}
Made overABar() {  // two cloths over a frozen narrow strip, the lower one hanging, and falling in folds on the floor
    Made m = pieces({{24, 3, 1, soft(), flatAt(22, -12, -1.5), {"fixed bar", grey}, {}, Mobility::Frozen},
                     {18, 40, 1, soft(150, 3), flatAt(24, -9, -18), {"lower cloth", teal}},
                     {14, 30, 1, soft(150, 3), flatAt(27, -7, -14, 6), {"upper cloth", coral}}});
    m.air.ground.enabled = true; m.steps = 300; return m;
}
Made carried(double friction) {
    Made m = pieces({{26, 26, 1, soft(300, 30, 0.1, friction), flatAt(1.0, -25, -13), {"moving cloth", teal}, {40, 0, 0}},
                     {12, 12, 1, soft(150, 3, 0.1, friction), flatAt(1.1, -18, -6, 3), {"carried cloth", coral}}});
    m.air.ground.enabled = false; m.air.gravity = {}; m.steps = 150; return m;
}
Made slope(double degrees) {  // a sheet on a sheet that leans and does not move
    const double a = degrees * std::numbers::pi / 180; const auto leans = [a](Vec3 q) { return Vec3{q.x * std::cos(a) + q.y * std::sin(a), 12 - q.x * std::sin(a) + q.y * std::cos(a), q.z}; };
    Made m = pieces({{34, 16, 1, soft(200, 20), [=](Vec2 q) { return leans({q.x - 17, 0, q.y - 8}); }, {"slope", grey}, {}, Mobility::Frozen},
                     {10, 10, 1, soft(), [=](Vec2 q) { return leans({q.x - 14.3, 0.1, q.y - 5.2}); }, {"sheet", coral}}});
    m.steps = 120; return m;
}
Made overAPost(double longer) {  // a strip that hangs over a round bar, on one side much longer
    const double bar = 4, on = 4.1, half = std::numbers::pi; const auto around = [](double s, double r, double z) { return Vec3{r * std::sin(s / r), 30 + r * std::cos(s / r), z}; };
    Made m = pieces({{1.96 * half * bar, 8, 0.5, soft(), [=](Vec2 q) { return around(q.x - 0.98 * half * bar, bar, q.y - 4); }, {"fixed bar", grey}, {}, Mobility::Frozen},
                     {5 + half * on + longer, 4, 1, soft(), [=](Vec2 q) { const double s = q.x - 5 - half * on / 2; return std::abs(s) < half * on / 2 ? around(s, on, q.y - 2) : Vec3{std::copysign(on, s), 30 - std::abs(s) + half * on / 2, q.y - 2}; }, {"strip", coral}}});
    m.steps = 120; return m;
}
Made band() {  // a tight ring of jersey on a post, which nothing but friction holds
    const double post = 4, on = 4.1, wide = 2 * std::numbers::pi * on / 1.03;
    const auto around = [](double turn, double r, double y) { return Vec3{r * std::sin(turn), y, r * std::cos(turn)}; };
    Fabric jersey{.weight = 2000, .stretchWarp = 50, .stretchWeft = 50, .stretchBias = 10};
    Made m = pieces({{1.99 * std::numbers::pi * post, 20, 0.5, soft(), [=](Vec2 q) { return around(q.x / post, post, q.y); }, {"fixed post", grey}, {}, Mobility::Frozen},
                     {wide, 4, 0.5, jersey, [=](Vec2 q) { return around(2 * std::numbers::pi * q.x / wide + 0.3, on, 13 + q.y); }, {"waistband", coral}}}, {{1, 3, 1, 1}});
    m.steps = 90; return m;
}
Made skirt() {  // a tube: a waistband ring with a gathered skirt ring of two layers
    const double round = 24, outer = 40, inner = 30; 
    const auto ring = [](double around, double wide, double r, double top) { return [=](Vec2 q) { const double a = 2 * std::numbers::pi * q.x / wide; (void)around; return Vec3{r * std::cos(a), top + q.y, -r * std::sin(a)}; }; };
    Made m = pieces({{round, 3, 1, Fabric{.stiffnessWarp = 20, .stiffnessWeft = 20}, ring(round, round, 24 / (2 * std::numbers::pi), 30), {"waistband", coral}},
                     {outer, 16, 1, soft(120, 2), ring(outer, outer, 40 / (2 * std::numbers::pi), 13.5), {"skirt", teal}},
                     {inner, 20, 1, soft(120, 2), ring(inner, inner, 30 / (2 * std::numbers::pi), 9), {"under layer", gold}}},
                    {{0, 1, 0, 3}, {1, 1, 1, 3}, {2, 1, 2, 3}, {0, 0, 1, 2}});
    // The under layer hangs from its own top edge, inside.
    pinWhere(m, 0, [](Vec3 p) { return p.y > 32.9; }); pinWhere(m, 2, [](Vec3 p) { return p.y > 28.9; });
    m.steps = 300; return m;
}
const std::map<std::string, std::function<Made()>> scenes{
    {"tuck-usual", [] { return tuck(200, 5); }}, {"tuck-heavy", [] { return tuck(2000, 5); }}, {"tuck-limp", [] { return tuck(200, 0.01); }}, {"tuck-heavy-limp", [] { return tuck(1000, 0.01); }},
    {"gather-18-cotton", [] { return gathers(18, false); }}, {"gather-24-cotton", [] { return gathers(24, false); }}, {"gather-18-stiff", [] { return gathers(18, true); }}, {"gather-24-stiff", [] { return gathers(24, true); }},
    {"gather-18-fine", [] { return gathers(18, false, 0.5); }}, {"gather-free", [] { return gathers(18, false, 1, 8, false); }},
    {"seam-fold", [] { return seamFold(5, 0); }}, {"seam-fold-front", [] { return seamFold(5, -60); }}, {"seam-fold-back", [] { return seamFold(5, 60); }}, {"seam-fold-stiffer", [] { return seamFold(50, 0); }}, {"seam-fold-500", [] { return seamFold(500, 0); }},
    {"collide", collide}, {"slide", slide}, {"pile", [] { return pile(false); }}, {"pile-thick", [] { return pile(true); }}, {"over-a-bar", overABar},
    {"carried", [] { return carried(0.35); }}, {"skirt", skirt},
    {"gather-24-fine", [] { return gathers(24, false, 0.5); }}, {"slope-hold", [] { return slope(17); }}, {"slope-slide", [] { return slope(28); }}, {"over-a-post", [] { return overAPost(20); }}, {"band-on-a-post", band}};

// ---- what is told of a frame, worked out here from where the particles are, with no code of the solver
struct Flat { std::vector<Vec3> at; std::vector<std::array<uint32_t, 3>> triangles; std::vector<uint32_t> first; };
bool cuts(Vec3 p, Vec3 q, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 n = cross(b - a, c - a); const double hp = dot(n, p - a), hq = dot(n, q - a);
    if (!(hp * hq < 0)) return false;
    const Vec3 x = p + (q - p) * (hp / (hp - hq));
    return dot(cross(b - a, x - a), n) > 0 && dot(cross(c - b, x - b), n) > 0 && dot(cross(a - c, x - c), n) > 0;
}
std::string base64(const void* data, std::size_t bytes) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; const auto* d = static_cast<const unsigned char*>(data); std::string out; out.reserve(bytes * 4 / 3 + 4);
    for (std::size_t i = 0; i < bytes; i += 3) { const uint32_t v = d[i] << 16 | (i + 1 < bytes ? d[i + 1] << 8 : 0) | (i + 2 < bytes ? d[i + 2] : 0);
        out += t[v >> 18]; out += t[v >> 12 & 63]; out += i + 1 < bytes ? t[v >> 6 & 63] : '='; out += i + 2 < bytes ? t[v & 63] : '='; }
    return out;
}
int main(int argc, char** argv) {
    if (argc < 4) { for (const auto& [name, make] : scenes) std::printf("%s\n", name.c_str()); return 0; }
    const std::string name = argv[1], which = argv[2]; Made m = scenes.at(name)();
    SimulationWorld world; Scene scene{std::make_shared<const ClothRestShape>(m.rest), m.air};
    const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, m.start); world.restore(scene, from);
    for (const Pin& p : m.pins) world.pin(p);
    Flat f; std::vector<double> masses; for (std::size_t i = 0; i < m.rest.panels.size(); ++i) { const PanelMesh& mesh = *m.rest.panels[i].mesh; const auto first = static_cast<uint32_t>(masses.size()); f.first.push_back(first); masses.resize(first + mesh.points.size());
        for (auto t : mesh.triangles) { const Vec2 ab = mesh.points[t[1]] - mesh.points[t[0]], ac = mesh.points[t[2]] - mesh.points[t[0]]; for (uint32_t& k : t) { k += first; masses[k] += std::abs(ab.x * ac.y - ab.y * ac.x) / 6 * m.weights[i]; } f.triangles.push_back(t); } }
    std::vector<int16_t> places; std::vector<uint8_t> touching; std::string frames = "["; double ms = 0; int count = 0; std::size_t worst = 0; constexpr double unit = 0.002;
    Vec3 middleAtStart{}; double lastLength = 0; Diagnostics d; std::size_t cut = 0, most = 0; std::size_t open = 0, blocked = 0, crossings = 0; double drift = 0, extraStretch = 0;
    for (int step = 0; step <= m.steps; ++step) {
        if (step) { const auto t = std::chrono::steady_clock::now(); d = world.step({}); ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); cut += d.shortened.particlesShortened; }
        if (step % 2) continue;
        const auto snap = step ? world.snapshot() : from; f.at.clear(); for (const PanelMotion& p : snap->motion.panels) { f.at.insert(f.at.end(), p.positions.begin(), p.positions.end());
            for (std::size_t k = 0; k < p.positions.size(); ++k) touching.push_back(k < p.roomToCloth.size() && p.roomToCloth[k] < 0.003 ? 1 : 0); }
        for (const Vec3& p : f.at) for (double v : {p.x, p.y, p.z}) places.push_back(static_cast<int16_t>(std::clamp(v / unit, -32767.0, 32767.0)));
        // particles in exactly one place are one
        std::vector<uint32_t> one(f.at.size()); { std::vector<uint32_t> o(f.at.size()); for (uint32_t i = 0; i < o.size(); ++i) o[i] = i; const auto key = [&](uint32_t i) { return std::tuple(f.at[i].x, f.at[i].y, f.at[i].z); }; std::ranges::sort(o, {}, key); for (std::size_t i = 0; i < o.size(); ++i) one[o[i]] = i && key(o[i]) == key(o[i - 1]) ? one[o[i - 1]] : o[i]; }
        struct Box { double lx, hx, ly, hy, lz, hz; uint32_t t; }; std::vector<Box> boxes; for (uint32_t t = 0; t < f.triangles.size(); ++t) { const Vec3 a = f.at[f.triangles[t][0]], b = f.at[f.triangles[t][1]], c = f.at[f.triangles[t][2]];
            boxes.push_back({std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}), std::min({a.z, b.z, c.z}), std::max({a.z, b.z, c.z}), t}); }
        std::ranges::sort(boxes, {}, &Box::lx); std::set<std::array<uint32_t, 3>> crossed;
        const auto shares = [&](uint32_t s, uint32_t t) { for (uint32_t a : f.triangles[s]) for (uint32_t b : f.triangles[t]) if (one[a] == one[b]) return true; return false; };
        for (std::size_t i = 0; i < boxes.size(); ++i) for (std::size_t j = i + 1; j < boxes.size() && boxes[j].lx <= boxes[i].hx; ++j) { const Box &a = boxes[i], &b = boxes[j]; if (a.ly > b.hy || b.ly > a.hy || a.lz > b.hz || b.lz > a.hz || shares(a.t, b.t)) continue;
            for (auto [s, t] : {std::pair{a.t, b.t}, std::pair{b.t, a.t}}) for (int e = 0; e < 3; ++e) { const uint32_t p = f.triangles[s][e], q = f.triangles[s][(e + 1) % 3]; const auto& T = f.triangles[t]; if (cuts(f.at[p], f.at[q], f.at[T[0]], f.at[T[1]], f.at[T[2]])) crossed.insert({std::min(one[p], one[q]), std::max(one[p], one[q]), t}); } }
        open = blocked = 0; std::string states;
        for (const Stitch& s : m.rest.stitches) { const uint32_t a = f.first[s.panelA] + s.pointA, b = f.first[s.panelB] + s.pointB; if (one[a] == one[b]) { states += '0'; continue; } ++open; bool in = false;
            for (const auto& T : f.triangles) { bool own = false; for (uint32_t k : T) own = own || one[k] == one[a] || one[k] == one[b]; if (!own && cuts(f.at[a], f.at[b], f.at[T[0]], f.at[T[1]], f.at[T[2]])) { in = true; break; } } blocked += in; states += in ? '2' : '1'; }
        crossings = crossed.size(); worst = std::max(worst, crossings); most = std::max(most, cut);
        double sewn = 0; if (!m.ties.empty()) for (uint32_t i = 1; i < m.ties[0].second; ++i) { const Stitch &p = m.rest.stitches[m.ties[0].first + i - 1], &q = m.rest.stitches[m.ties[0].first + i]; if (p.seam == q.seam) sewn += length(f.at[f.first[q.panelA] + q.pointA] - f.at[f.first[p.panelA] + p.pointA]); } lastLength = sewn;
        Vec3 middle{}; double mass = 0; for (std::size_t k = 0; k < f.at.size(); ++k) { middle = middle + f.at[k] * masses[k]; mass += masses[k]; } middle = middle * (1 / mass); if (!step) middleAtStart = middle; drift = length(middle - middleAtStart);
        // the most that a side is longer or shorter than it was cut
        double stretch = 0; for (std::size_t i = 0; i < m.rest.panels.size(); ++i) { const PanelMesh& mesh = *m.rest.panels[i].mesh; for (const auto& t : mesh.triangles) for (int e = 0; e < 3; ++e) { const double rest = length(mesh.points[t[e]] - mesh.points[t[(e + 1) % 3]]), is = length(f.at[f.first[i] + t[e]] - f.at[f.first[i] + t[(e + 1) % 3]]); stretch = std::max(stretch, std::abs(is / rest - 1)); } } extraStretch = stretch;
        char line[400]; std::snprintf(line, sizeof line, "%s[%.3f,%zu,%zu,%zu,%zu,%.2f,%.2f,%.2f,%.1f,\"%s\"]", step ? "," : "", step / 60.0, open, blocked, crossings, cut, sewn, drift, ms / std::max(1, step), stretch * 100, states.size() < 250 ? states.c_str() : ""); frames += line; cut = 0; ++count;
    }
    frames += "]";
    std::string panels = "["; for (std::size_t i = 0; i < m.rest.panels.size(); ++i) { const PanelMesh& mesh = *m.rest.panels[i].mesh; std::string tri; for (const auto& t : mesh.triangles) for (uint32_t k : t) tri += (tri.empty() ? "" : ",") + std::to_string(k); panels += (i ? "," : "") + std::string("{\"name\":\"") + m.panels[i].name + "\",\"colour\":\"" + m.panels[i].colour + "\",\"first\":" + std::to_string(f.first[i]) + ",\"points\":" + std::to_string(mesh.points.size()) + ",\"triangles\":[" + tri + "]}"; } panels += "]";
    std::string stitches; for (const Stitch& s : m.rest.stitches) stitches += (stitches.empty() ? "" : ",") + std::to_string(f.first[s.panelA] + s.pointA) + "," + std::to_string(f.first[s.panelB] + s.pointB);
    std::string held; for (const Pin& p : m.pins) for (std::size_t i = 0; i < m.rest.panels.size(); ++i) if (m.rest.panels[i].id == p.panel) held += (held.empty() ? "" : ",") + std::to_string(f.first[i] + p.particle);
    std::ofstream out(std::string(argv[3]) + "/" + name + "-" + which + ".js", std::ios::binary);
    out << "RECORDED(\"" << name << "\",\"" << which << "\",{\"unit\":" << unit << ",\"count\":" << count << ",\"particles\":" << f.at.size() << ",\"wanted\":" << m.wanted << ",\"ground\":" << (m.air.ground.enabled ? "true" : "false") << ",\"panels\":" << panels << ",\"stitches\":[" << stitches << "],\"pins\":[" << held << "],\"frames\":" << frames << ",\"touching\":\"" << base64(touching.data(), touching.size()) << "\",\"places\":\"" << base64(places.data(), places.size() * 2) << "\"});\n";
    std::printf("%-18s %-6s open %3zu/%zu blocked %zu crossings %zu (worst %zu) | sewn %.2f of %.0f | middle moved %.2f | stretch %.0f%% | cut/2 steps at end %zu most %zu | %.2f ms a step, %zu particles, finite %d\n", name.c_str(), which.c_str(), open, m.rest.stitches.size(), blocked, crossings, worst, lastLength, m.wanted, drift, extraStretch * 100, cut, most, ms / m.steps, f.at.size(), d.finite);
    return out ? 0 : 1;
}
