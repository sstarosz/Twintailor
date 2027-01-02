// The smoke test: a few samples draped from many starts, and none may show a fault that is seen at a glance more often than on main.
//
//   ctest --preset x64-win-msvc2026-release -L smoke
//   twintailor_smoke_test out/smoke/mine --beside out/smoke/main
//
// The folder gets index.html, with each sample as it opens and its worst start. Beside the folder of another version's run
// the page has both, and the program says how much of the cloth lies elsewhere, which passes or fails nothing.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "Avatar.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

namespace {

using namespace twintailor;
using namespace twintailor::sim;

// ---- What is draped ----

// A hand takes the end of a panel, carries it and lets go, as an artist does who sets a sleeve right.
struct Pull {
    std::string_view panel;
    Vec3 by;  // cm
};
constexpr double carried = 0.5;    // seconds
constexpr double afterPull = 1.0;  // from letting go to the look

// The most a garment may show: the share of its starts with a seam folded over, and places at a start, on average.
// Main of 28 December 2026 shows this much, with room for chance: five times 64 or 8 starts. A solver that does better lowers it.
struct Limits {
    double foldedOver = 0.0, throughCloth = 0.0, throughLap = 0.0, skinShows = 0.0;
};
struct Garment {
    std::size_t sample = 0;
    double seconds = 2.0;  // of cloth, as it opens
    unsigned starts = 4;
    double others = 2.0;  // seconds, from the starts with other particles
    Limits limits{};
    std::optional<Pull> pull{};
    Limits pulledLimits{};
};

// The first so many starts have the sample's own particles, each but the first moved by a hair: the drapes of two versions are compared by them.
constexpr unsigned alike = 4;

const std::vector<Garment> garments{
    // Its waistband folds over at a few starts of a hundred, within half a second: many short ones.
    {.sample = 11,
     .seconds = 2.0,
     .starts = 64,
     .others = 0.5,
     .limits = {.foldedOver = 0.08, .throughCloth = 8.0, .throughLap = 150.0, .skinShows = 1.0}},
    {.sample = 9, .seconds = 2.0, .starts = 8, .limits = {.throughCloth = 80.0, .throughLap = 1.0, .skinShows = 2.0}},
    {.sample = 12,
     .seconds = 1.5,
     .starts = 8,
     .others = 1.5,
     .limits = {.throughCloth = 5.0, .throughLap = 1.0, .skinShows = 18.0},
     .pull = Pull{.panel = "left cuff", .by = {-6.0, 22.0, 6.0}},
     .pulledLimits = {.throughCloth = 190.0, .throughLap = 1.0, .skinShows = 10.0}},
};

// ---- What is seen ----

enum class Fault : std::uint8_t {
    TurnedOver,
    ThroughCloth,
    ThroughLap,  // a layer through the one that a seam holds over it, as a skirt's top through its waistband
    SkinShows,
};
struct Mark {
    Vec3 from{}, to{};
    Fault fault = Fault::TurnedOver;
};
struct Piece {
    std::vector<Vec3> at;
    std::vector<std::array<uint32_t, 3>> triangles;
    bool thin = false;
};
struct Seen {
    std::vector<Piece> pieces;
    std::vector<Mark> marks;
    std::string turnedSeam;                                        // the seam turned over along most of its length
    double turned = 0.0;                                           // and that share of it
    double throughCloth = 0.0, throughLap = 0.0, skinShows = 0.0;  // places
    bool sewn = false;
    double size = 1.0;  // of its particles, beside the sample's own
    bool whole = true;  // no particle was lost
};

// A narrow piece, such as a waistband, a collar or a cuff, looks folded over where its seam is turned this far, in degrees, from
// the way it is sewn. Wide pieces are left out: a sleeve lies folded on its bodice under every arm.
constexpr double turnedOver = 100.0;
// A collar is sewn to be folded back by 170 degrees. Turned by half of that at a few places it still lies down, so it counts only
// where it stands up.
constexpr double standsUp = 125.0;
constexpr double shareThatShows = 0.15;
constexpr double narrow = 10.0;  // cm, on average across its longest edge

double lengthOf(const PanelMesh& panel,
                const EdgeParticles& edge) {
    double length = 0.0;
    for (std::size_t k = 0; k + 1 < edge.points.size(); ++k) {
        length += std::hypot(panel.points[edge.points[k + 1]].x - panel.points[edge.points[k]].x,
                             panel.points[edge.points[k + 1]].y - panel.points[edge.points[k]].y);
    }
    return length;
}
double widthOf(const PanelMesh& panel) {
    double longest = 0.0;
    for (const EdgeParticles& edge : panel.edges) {
        longest = std::max(longest, lengthOf(panel, edge));
    }
    return longest > 0.0 ? panel.area() / longest : 0.0;
}
bool isNarrow(const PanelMesh& panel) { return widthOf(panel) > 0.0 && widthOf(panel) < narrow; }
// Whether the point lies on a side of a narrow piece, not on its end or a corner: two waistbands joined end to end turn sharply
// round a waist.
bool isOnSideOfNarrow(const PanelMesh& panel,
                      uint32_t point) {
    return isNarrow(panel) && std::ranges::none_of(panel.edges, [&](const EdgeParticles& edge) {
               return std::ranges::contains(edge.points, point) && lengthOf(panel, edge) < 1.5 * widthOf(panel);
           });
}

// From a point on a panel's edge into the panel, in space, and the panel's front there. None at a corner.
struct Inward {
    Vec3 along, in, front;
};
std::optional<Inward> inwardAt(const PanelMesh& panel,
                               const std::vector<Vec3>& at,
                               uint32_t point) {
    for (const EdgeParticles& edge : panel.edges) {
        const auto found = std::ranges::find(edge.points, point);
        if (found == edge.points.end() || edge.points.size() < 3) {
            continue;
        }
        const std::size_t k = std::clamp<std::size_t>(static_cast<std::size_t>(found - edge.points.begin()), 1, edge.points.size() - 2);
        const uint32_t a = edge.points[k - 1];
        const uint32_t b = edge.points[k + 1];
        const Vec2 flatAlong = panel.points[b] - panel.points[a];
        const double span = std::hypot(flatAlong.x, flatAlong.y);
        if (span < 1e-9) {
            continue;
        }
        const double reach = std::max(2.0, 1.2 * panel.particleDistance);
        double nearest = 0.6 * reach;
        std::optional<Inward> inward;
        for (const double side : {1.0, -1.0}) {
            const Vec2 aim{panel.points[point].x - side * flatAlong.y / span * reach,
                           panel.points[point].y + side * flatAlong.x / span * reach};
            for (uint32_t i = 0; i < panel.points.size(); ++i) {
                const double off = std::hypot(panel.points[i].x - aim.x, panel.points[i].y - aim.y);
                if (off >= nearest) {
                    continue;
                }
                const Vec3 along = normalized(at[b] - at[a]);
                Vec3 in = at[i] - at[point];
                in = normalized(in - along * dot(in, along));
                nearest = off, inward = Inward{.along = along, .in = in, .front = cross(along, in) * side};
            }
        }
        if (inward) {
            return inward;
        }
    }
    return std::nullopt;
}

void findTurnedSeams(const Document& doc,
                     const ClothMesh& mesh,
                     const Placement& at,
                     Seen& seen) {
    struct Along {
        std::size_t turned = 0, all = 0;
        std::vector<Vec3> places;
    };
    std::map<std::pair<uint32_t, uint32_t>, Along> seams;
    for (const Stitch& stitch : mesh.stitches) {
        if ((stitch.under != 0.0 && stitch.lap == 0.0) || stitch.panelA == stitch.panelB) {
            continue;
        }
        if (!isOnSideOfNarrow(mesh.panels[stitch.panelA], stitch.pointA) && !isOnSideOfNarrow(mesh.panels[stitch.panelB], stitch.pointB)) {
            continue;
        }
        const std::optional<Inward> a = inwardAt(mesh.panels[stitch.panelA], at[stitch.panelA], stitch.pointA);
        const std::optional<Inward> b = inwardAt(mesh.panels[stitch.panelB], at[stitch.panelB], stitch.pointB);
        if (!a || !b) {
            continue;
        }
        Along& along = seams[{stitch.panelA, stitch.panelB}];
        ++along.all;
        const double turn = std::atan2(dot(b->in, a->front), -dot(b->in, a->in)) * 180.0 / std::numbers::pi;
        if (std::abs(std::remainder(turn - stitch.fold, 360.0)) > (std::abs(stitch.fold) > 90.0 ? standsUp : turnedOver)) {
            ++along.turned, along.places.push_back(at[stitch.panelA][stitch.pointA]);
        }
    }
    for (const auto& [panels, along] : seams) {
        const double share = static_cast<double>(along.turned) / static_cast<double>(std::max<std::size_t>(along.all, 1));
        if (along.turned < 3 || share < shareThatShows) {
            continue;
        }
        for (const Vec3& place : along.places) {
            seen.marks.push_back({.from = place, .to = place, .fault = Fault::TurnedOver});
        }
        if (share > seen.turned) {
            seen.turned = share;
            seen.turnedSeam = std::string(doc.get(mesh.panels[panels.first].panel).name) + " to " +
                              std::string(doc.get(mesh.panels[panels.second].panel).name);
        }
    }
}

// Where two triangles that pass through each other meet.
Mark whereTheyMeet(const std::array<Vec3, 3>& one,
                   const std::array<Vec3, 3>& other,
                   Fault fault) {
    std::vector<Vec3> met;
    for (const auto& [sides, face] : {std::pair{&one, &other}, std::pair{&other, &one}}) {
        for (std::size_t k = 0; k < 3; ++k) {
            const Vec3 p = (*sides)[k];
            const Vec3 q = (*sides)[(k + 1) % 3];
            const Vec3 a = (*face)[0];
            const Vec3 ab = (*face)[1] - a;
            const Vec3 ac = (*face)[2] - a;
            const Vec3 normal = cross(ab, ac);
            const double dp = dot(p - a, normal);
            const double dq = dot(q - a, normal);
            const double whole = dot(normal, normal);
            if (dp * dq >= 0.0 || whole < 1e-18) {
                continue;
            }
            const Vec3 x = p + (q - p) * (dp / (dp - dq)) - a;
            const double v = dot(cross(x, ac), normal) / whole;
            const double w = dot(cross(ab, x), normal) / whole;
            if (v >= 0.0 && w >= 0.0 && v + w <= 1.0) {
                met.push_back(a + x);
            }
        }
    }
    const Vec3 middle = (one[0] + one[1] + one[2] + other[0] + other[1] + other[2]) * (1.0 / 6.0);
    return {.from = met.empty() ? middle : met.front(), .to = met.empty() ? middle : met.back(), .fault = fault};
}

void findCrossings(ClothMesh mesh,
                   Placement at,
                   const BodySurface& skin,
                   Seen& seen) {
    const std::size_t body = mesh.panels.size();
    const auto cornersOf = [&](const testing::TriangleOf& of) {
        const auto& t = mesh.panels[of.panel].triangles[of.triangle];
        return std::array{at[of.panel][t[0]], at[of.panel][t[1]], at[of.panel][t[2]]};
    };
    const auto mark = [&](const auto& pair, Fault fault) {
        seen.marks.push_back(whereTheyMeet(cornersOf(pair.first), cornersOf(pair.second), fault));
    };
    for (const auto& pair : testing::crossingPairs(mesh, at, testing::CrossingAt::Lap)) {
        mark(pair, Fault::ThroughLap), ++seen.throughLap;
    }
    mesh.panels.emplace_back().triangles = skin.triangles;
    at.push_back(skin.points);
    std::set<std::pair<std::size_t, std::size_t>> shown;
    for (const auto& pair : testing::crossingPairs(mesh, at)) {
        const bool one = pair.first.panel == body;
        const bool other = pair.second.panel == body;
        if (one && other) {
            continue;
        }
        if (!one && !other) {
            mark(pair, Fault::ThroughCloth), ++seen.throughCloth;
        } else {
            const testing::TriangleOf& cloth = one ? pair.second : pair.first;
            if (shown.emplace(cloth.panel, cloth.triangle).second) {
                mark(pair, Fault::SkinShows), ++seen.skinShows;
            }
        }
    }
}

Seen lookAt(const Document& doc,
            const ClothMesh& mesh,
            const Simulator& cloth,
            const BodySurface& skin,
            double size,
            bool pulled) {
    Seen seen;
    seen.sewn = !cloth.sewing(), seen.size = size, seen.whole = cloth.sound();
    const Placement& at = cloth.positions();
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        seen.pieces.push_back({.at = at[p], .triangles = mesh.panels[p].triangles, .thin = isNarrow(mesh.panels[p])});
    }
    if (!seen.whole) {
        return seen;
    }
    if (!pulled) {
        findTurnedSeams(doc, mesh, at, seen);  // a hand may well turn a cuff over
    }
    findCrossings(mesh, at, skin, seen);
    return seen;
}

// ---- Draping ----

struct Played {
    std::vector<Seen> looks;  // where it hangs, and after the pull if there is one
    Placement at;             // where it hangs
};

// Start 0 is the garment as it opens. Those after `alike` have their particles nearer together or further apart, by up to a fifth:
// another mesh, so that a fault that hangs on where particles happen to lie shows at some of them.
double sizeOf(unsigned start) {
    double whole = 0.0;
    return 0.8 + 0.4 * std::modf(start * 0.6180339887498949, &whole);
}

Played play(const Garment& garment,
            Document doc,
            const Body& body,
            const BodySurface& skin,
            unsigned start,
            unsigned from) {
    const double size = start < alike ? 1.0 : sizeOf(from + start);
    for (const PanelId panel : doc.panels()) {
        doc.setParticleDistance(panel, size * doc.get(panel).particleDistance.value_or(defaultParticleDistance));
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    Placement opened = arranged(doc, mesh);
    if (start > 0) {
        std::mt19937_64 numbers(from + start);
        const auto aHair = [&] { return 0.003 * (static_cast<double>(numbers() >> 11) * 0x1p-52 - 1.0); };  // cm, up to
        for (Vec3& at : opened | std::views::join) {
            at = at + Vec3{aHair(), aHair(), aHair()};
        }
    }
    Simulator cloth(mesh, opened);
    const auto run = [&](double seconds, auto&& before) {
        for (const double until = cloth.time() + seconds - 1e-6; cloth.time() < until && cloth.sound();) {
            before();
            cloth.step(body);
        }
    };
    run(start < alike ? garment.seconds : garment.others, [] {});
    Played played{.looks = {lookAt(doc, mesh, cloth, skin, size, false)}, .at = cloth.positions()};
    if (garment.pull) {
        const auto pulled =
            std::ranges::find_if(mesh.panels, [&](const PanelMesh& panel) { return doc.get(panel.panel).name == garment.pull->panel; });
        const auto panel = static_cast<uint32_t>(pulled - mesh.panels.begin());
        const std::vector<Vec3>& at = cloth.positions().at(panel);
        const auto point = static_cast<uint32_t>(std::ranges::min_element(at, {}, &Vec3::y) - at.begin());
        const Vec3 taken = at[point];
        const double began = cloth.time();
        run(carried, [&] { cloth.hold(panel, point, taken + garment.pull->by * std::min(1.0, (cloth.time() - began) / carried)); });
        cloth.letGo();
        run(afterPull, [] {});
        played.looks.push_back(lookAt(doc, mesh, cloth, skin, size, true));
    }
    return played;
}

// Side by side, a core each.
std::vector<Played> playAll(const Garment& garment,
                            const Document& doc,
                            const Body& body,
                            const BodySurface& skin,
                            unsigned from) {
    std::vector<Played> all(garment.starts);
    std::atomic<unsigned> next{0};
    const auto take = [&] {
        for (unsigned start = next++; start < garment.starts; start = next++) {
            all[start] = play(garment, doc, body, skin, start, from);
        }
    };
    std::vector<std::jthread> others;
    for (unsigned k = 1; k < std::min(garment.starts, std::thread::hardware_concurrency()); ++k) {
        others.emplace_back(take);
    }
    take();
    others.clear();  // waits for them
    return all;
}

// A band laid folded over the sheet it is sewn to: what finds that in a garment has to find it here.
bool seesAFoldedBand() {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = 4_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 98, 0.4}, .tilt = 180});
    const PanelId sheet = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> sheetRect = doc.add(sheet, Rect{.width = 30_cm, .height = 20_cm});
    doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 90, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {sheet, sheetRect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const Simulator cloth(mesh, arranged(doc, mesh));
    return lookAt(doc, mesh, cloth, {}, 1.0, false).turnedSeam == "band to sheet";
}

// ---- Drawing ----

uint32_t crcOf(const std::string& bytes) {
    uint32_t crc = 0xFFFFFFFFU;
    for (const char c : bytes) {
        crc ^= static_cast<uint8_t>(c);
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
        }
    }
    return ~crc;
}

void fourBytes(std::string& to,
               uint32_t value) {
    for (const int shift : {24, 16, 8, 0}) {
        to.push_back(static_cast<char>((value >> shift) & 0xFFU));
    }
}

void chunk(std::string& file,
           const char* kind,
           const std::string& data) {
    fourBytes(file, static_cast<uint32_t>(data.size()));
    const std::string checked = kind + data;
    file += checked;
    fourBytes(file, crcOf(checked));
}

// Four bytes a pixel, red, green, blue and one that is left out. False if the file cannot be written.
bool writePng(const std::filesystem::path& file,
              int width,
              int height,
              std::span<const uint8_t> pixels) {
    std::string out("\x89PNG\r\n\x1a\n", 8);
    std::string header;
    fourBytes(header, static_cast<uint32_t>(width));
    fourBytes(header, static_cast<uint32_t>(height));
    header += std::string("\x08\x02\0\0\0", 5);  // eight bits each of red, green and blue
    chunk(out, "IHDR", header);
    // The rows, each after a byte that says it is as it is, kept as they are: zlib's "stored" blocks.
    std::string rows;
    for (std::size_t k = 0; k + 3 < pixels.size(); k += 4) {
        if (k % (static_cast<std::size_t>(width) * 4) == 0) {
            rows.push_back('\0');
        }
        rows.append(reinterpret_cast<const char*>(pixels.data()) + k, 3);
    }
    std::string packed("\x78\x01", 2);
    uint32_t a = 1;
    uint32_t b = 0;
    for (const char c : rows) {
        a = (a + static_cast<uint8_t>(c)) % 65521U, b = (b + a) % 65521U;
    }
    for (std::size_t from = 0; from < rows.size() || from == 0; from += 65535) {
        const std::size_t count = std::min<std::size_t>(65535, rows.size() - from);
        packed.push_back(from + count >= rows.size() ? '\x01' : '\x00');
        packed.push_back(static_cast<char>(count & 0xFFU)), packed.push_back(static_cast<char>(count >> 8));
        packed.push_back(static_cast<char>(~count & 0xFFU)), packed.push_back(static_cast<char>((~count >> 8) & 0xFFU));
        packed.append(rows, from, count);
    }
    fourBytes(packed, (b << 16) | a);
    chunk(out, "IDAT", packed);
    chunk(out, "IEND", {});
    std::ofstream to(file, std::ios::binary);
    to.write(out.data(), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(to);
}

struct Rgb {
    double red = 0.0, green = 0.0, blue = 0.0;
};
constexpr Rgb behind{24, 27, 34}, bodyColour{118, 120, 132}, clothFront{214, 216, 222}, narrowFront{240, 196, 92}, clothBack{84, 98, 176};
Rgb colourOf(Fault fault) {
    switch (fault) {
    case Fault::TurnedOver: return {255, 60, 230};
    case Fault::ThroughCloth: return {255, 45, 35};
    case Fault::ThroughLap: return {170, 95, 40};
    case Fault::SkinShows: break;
    }
    return {40, 225, 215};
}

// Looked at along a level line, or a little from above, with no perspective.
struct Eye {
    Vec3 to;             // what is in the middle
    double yaw = 0.0;    // degrees round the up axis; 0 looks at the front
    double wide = 60.0;  // cm across the picture
};
constexpr int tileWide = 480, tileHigh = 500;
constexpr int finer = 2;  // each pixel is the mean of so many by so many

struct Seeing {
    std::vector<double> depth;
    std::vector<Rgb> colour;
    Vec3 right, up, toEye;
    double scale = 1.0;
    Vec3 middle;

    explicit Seeing(const Eye& eye)
        : depth(static_cast<std::size_t>(tileWide) * tileHigh * finer * finer, -1e18),
          colour(depth.size(), behind),
          scale(finer * tileWide / eye.wide),
          middle(eye.to) {
        const double yaw = eye.yaw * std::numbers::pi / 180.0;
        const double pitch = 8.0 * std::numbers::pi / 180.0;
        right = {std::cos(yaw), 0.0, -std::sin(yaw)};
        toEye = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
        up = cross(toEye, right);
    }
    // x and y in the fine picture, z towards the eye.
    Vec3 seen(Vec3 at) const {
        return {finer * tileWide / 2.0 + dot(at - middle, right) * scale, finer * tileHigh / 2.0 - dot(at - middle, up) * scale,
                dot(at - middle, toEye)};
    }

    void draw(const std::vector<Vec3>& at,
              const std::vector<std::array<uint32_t, 3>>& triangles,
              Rgb front,
              Rgb back) {
        std::vector<Vec3> normals(at.size());
        std::vector<Vec3> places;
        for (const auto& t : triangles) {
            const Vec3 normal = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
            for (const uint32_t corner : t) {
                normals[corner] = normals[corner] + normal;
            }
        }
        for (const Vec3& p : at) {
            places.push_back(seen(p));
        }
        const Vec3 light = normalized(toEye + up * 0.55 + right * 0.45);
        for (const auto& t : triangles) {
            const Vec3 a = places[t[0]];
            const Vec3 b = places[t[1]];
            const Vec3 c = places[t[2]];
            const double area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
            if (!(std::abs(area) > 1e-9)) {
                continue;
            }
            const bool isFront = area < 0.0;  // counter-clockwise, with y downwards
            const int left = std::max(0, static_cast<int>(std::min({a.x, b.x, c.x})));
            const int last = std::min(finer * tileWide - 1, static_cast<int>(std::max({a.x, b.x, c.x})) + 1);
            const int top = std::max(0, static_cast<int>(std::min({a.y, b.y, c.y})));
            const int lowest = std::min(finer * tileHigh - 1, static_cast<int>(std::max({a.y, b.y, c.y})) + 1);
            for (int y = top; y <= lowest; ++y) {
                for (int x = left; x <= last; ++x) {
                    const double px = x + 0.5 - a.x;
                    const double py = y + 0.5 - a.y;
                    const double v = (px * (c.y - a.y) - (c.x - a.x) * py) / area;
                    const double w = ((b.x - a.x) * py - px * (b.y - a.y)) / area;
                    if (v < 0.0 || w < 0.0 || v + w > 1.0) {
                        continue;
                    }
                    const double z = a.z + v * (b.z - a.z) + w * (c.z - a.z);
                    const std::size_t pixel = static_cast<std::size_t>(y) * finer * tileWide + static_cast<std::size_t>(x);
                    if (z <= depth[pixel]) {
                        continue;
                    }
                    depth[pixel] = z;
                    const Vec3 normal =
                        normalized(normals[t[0]] * (1.0 - v - w) + normals[t[1]] * v + normals[t[2]] * w) * (isFront ? 1.0 : -1.0);
                    const double lit = 0.30 + 0.70 * std::max(0.0, dot(normal, light));
                    const Rgb& of = isFront ? front : back;
                    colour[pixel] = {of.red * lit, of.green * lit, of.blue * lit};
                }
            }
        }
    }
    bool inFront(Vec3 place) const {
        const int x = static_cast<int>(place.x);
        const int y = static_cast<int>(place.y);
        if (x < 0 || y < 0 || x >= finer * tileWide || y >= finer * tileHigh) {
            return false;
        }
        return place.z > depth[static_cast<std::size_t>(y) * finer * tileWide + static_cast<std::size_t>(x)] - 0.6;  // cm
    }
    // A dot, dimmed where cloth or the body lies in front of it.
    void dot3(Vec3 place,
              Rgb with,
              double radius) {
        const double share = inFront(place) ? 1.0 : 0.35;
        for (int y = static_cast<int>(place.y - radius); y <= static_cast<int>(place.y + radius); ++y) {
            for (int x = static_cast<int>(place.x - radius); x <= static_cast<int>(place.x + radius); ++x) {
                if (x < 0 || y < 0 || x >= finer * tileWide || y >= finer * tileHigh || std::hypot(x - place.x, y - place.y) > radius) {
                    continue;
                }
                Rgb& at = colour[static_cast<std::size_t>(y) * finer * tileWide + static_cast<std::size_t>(x)];
                at = {at.red + share * (with.red - at.red), at.green + share * (with.green - at.green),
                      at.blue + share * (with.blue - at.blue)};
            }
        }
    }
};

Seeing seeingOf(const Seen& seen,
                const BodySurface& skin,
                const Eye& eye) {
    Seeing seeing(eye);
    seeing.draw(skin.points, skin.triangles, bodyColour, bodyColour);
    for (const Piece& piece : seen.pieces) {
        seeing.draw(piece.at, piece.triangles, piece.thin ? narrowFront : clothFront, clothBack);
    }
    return seeing;
}

// False if the file cannot be written.
bool paint(const std::filesystem::path& file,
           const Seen& seen,
           const BodySurface& skin,
           const Eye& eye) {
    Seeing seeing = seeingOf(seen, skin, eye);
    const double radius = finer * (eye.wide < 45.0 ? 2.6 : 1.5);
    std::vector<std::pair<Vec3, Fault>> dots;
    for (const Mark& mark : seen.marks) {
        const Vec3 from = seeing.seen(mark.from);
        const Vec3 to = seeing.seen(mark.to);
        const int steps = 1 + static_cast<int>(length(to - from) / radius);
        for (int k = 0; k <= steps; ++k) {
            dots.emplace_back(from + (to - from) * (static_cast<double>(k) / steps), mark.fault);
        }
    }
    for (const auto& [place, fault] : dots) {
        seeing.dot3(place, colourOf(fault), fault == Fault::TurnedOver ? 1.6 * radius : fault == Fault::ThroughLap ? 0.5 * radius : radius);
    }
    std::vector<uint8_t> pixels;
    for (int y = 0; y < tileHigh; ++y) {
        for (int x = 0; x < tileWide; ++x) {
            Rgb mean;
            for (int k = 0; k < finer * finer; ++k) {
                const Rgb& one = seeing.colour[static_cast<std::size_t>(y * finer + k / finer) * finer * tileWide +
                                               static_cast<std::size_t>(x * finer + k % finer)];
                mean = {mean.red + one.red / (finer * finer), mean.green + one.green / (finer * finer),
                        mean.blue + one.blue / (finer * finer)};
            }
            for (const double part : {mean.red, mean.green, mean.blue, 255.0}) {
                pixels.push_back(static_cast<uint8_t>(part));
            }
        }
    }
    return writePng(file, tileWide, tileHigh, pixels);
}

// Where most marks lie close together, seen from the side that shows most of them.
std::optional<Eye> closeUp(const Seen& seen,
                           const BodySurface& skin) {
    constexpr double wide = 32.0;
    const auto weight = [](const Mark& mark) {
        return mark.fault == Fault::TurnedOver ? 5.0 : mark.fault == Fault::ThroughLap ? 0.1 : 1.0;
    };
    std::optional<Vec3> middle;
    double most = 0.0;
    for (const Mark& mark : seen.marks) {
        double near = 0.0;
        Vec3 sum;
        for (const Mark& other : seen.marks) {
            if (length(other.from - mark.from) < wide / 3.0) {
                near += weight(other), sum = sum + other.from * weight(other);
            }
        }
        if (near > most) {
            most = near, middle = sum * (1.0 / near);
        }
    }
    if (!middle) {
        return std::nullopt;
    }
    Eye best{.to = *middle, .yaw = 0.0, .wide = wide};
    double shown = -1.0;
    for (int k = 0; k < 12; ++k) {
        Eye eye = best;
        eye.yaw = 30.0 * k;
        const Seeing seeing = seeingOf(seen, skin, eye);
        // Those far from the middle count for more: a seam is seen along its length, not end on.
        double here = 0.0;
        for (const Mark& mark : seen.marks) {
            if (const Vec3 at = seeing.seen(mark.from); seeing.inFront(at)) {
                here += weight(mark) * (1.0 + 2.0 * std::abs(at.x / (finer * tileWide) - 0.5));
            }
        }
        if (here > shown) {
            shown = here, best.yaw = eye.yaw;
        }
    }
    return best;
}

// ---- The verdict ----

double badness(const Seen& seen) { return (seen.whole ? 0.0 : 1e6) + 1000.0 * seen.turned + seen.throughCloth + seen.skinShows; }

// What is wrong is told and gives false.
bool isFine(const std::vector<Seen>& starts,
            const Limits& limits) {
    bool fine = true;
    const auto ask = [&](const std::string& fault, double most, auto what) {
        double sum = 0.0;
        for (const Seen& seen : starts) {
            sum += what(seen);
        }
        const double here = sum / static_cast<double>(starts.size());
        const bool passes = here <= most;
        std::printf("  %s %-44s %7.2f, at most %.2f\n", passes ? "ok  " : "FAIL", fault.c_str(), here, most);
        fine = fine && passes;
    };
    const Seen& mostTurned = *std::ranges::max_element(starts, {}, &Seen::turned);
    ask("cloth is lost, share of starts", 0.0, [](const Seen& seen) { return seen.whole ? 0.0 : 1.0; });
    ask("seams are open as it opens", 0.0, [&](const Seen& seen) { return &seen == starts.data() && !seen.sewn ? 1.0 : 0.0; });
    ask("a seam is folded over, share of starts", limits.foldedOver, [](const Seen& seen) { return seen.turned > 0.0 ? 1.0 : 0.0; });
    if (mostTurned.turned > 0.0) {
        std::printf("       %s\n", mostTurned.turnedSeam.c_str());
    }
    ask("cloth goes through cloth, places", limits.throughCloth, [](const Seen& seen) { return seen.throughCloth; });
    ask("through the layer sewn over it, places", limits.throughLap, [](const Seen& seen) { return seen.throughLap; });
    ask("the skin shows, places", limits.skinShows, [](const Seen& seen) { return seen.skinShows; });
    return fine;
}

// ---- Beside another version ----

using Drapes = std::vector<Placement>;

void write(const std::filesystem::path& path,
           const Drapes& drapes) {
    std::ofstream out(path, std::ios::binary);
    for (const Placement& at : drapes) {
        for (const std::vector<Vec3>& panel : at) {
            out.write(reinterpret_cast<const char*>(panel.data()), static_cast<std::streamsize>(panel.size() * sizeof(Vec3)));
        }
    }
}
// As many particles as in `like`. None if the file has more or fewer.
std::optional<Drapes> read(const std::filesystem::path& path,
                           Drapes like) {
    std::ifstream in(path, std::ios::binary);
    for (std::vector<Vec3>& panel : like | std::views::join) {
        in.read(reinterpret_cast<char*>(panel.data()), static_cast<std::streamsize>(panel.size() * sizeof(Vec3)));
    }
    return in && in.peek() == std::ifstream::traits_type::eof() ? std::optional(like) : std::nullopt;
}

// Of the cloth in two drapes, one of each version, the share that lies more than 5 mm elsewhere, on average, in %. Never two from the same start:
// they go alike for a while.
double elsewhere(const Drapes& some,
                 const Drapes& others) {
    std::size_t far = 0;
    std::size_t all = 0;
    for (std::size_t s = 0; s < some.size(); ++s) {
        for (std::size_t t = 0; t < others.size(); ++t) {
            for (std::size_t p = 0; s != t && p < some[s].size(); ++p) {
                for (std::size_t i = 0; i < some[s][p].size(); ++i, ++all) {
                    far += static_cast<std::size_t>(length(some[s][p][i] - others[t][p][i]) > 0.5);
                }
            }
        }
    }
    return 100.0 * static_cast<double>(far) / static_cast<double>(all);
}

}  // namespace

int main(int argc,
         char** argv) {
    const std::vector<std::string> words(argv + 1, argv + argc);
    const auto after = [&](std::string_view word) {
        const auto found = std::ranges::find(words, word);
        return found != words.end() && found + 1 != words.end() ? *(found + 1) : std::string();
    };
    if (words.empty() || words[0].starts_with("--")) {
        return std::fprintf(stderr, "Name a folder for the pictures: twintailor_smoke_test out/smoke/mine\n"), 1;
    }
    const std::filesystem::path folder = words[0];
    const std::filesystem::path beside = after("--beside");
    const std::string from = after("--from");  // other starts, to see how much is chance
    std::filesystem::create_directories(folder);
    bool fine = seesAFoldedBand();
    if (!fine) {
        std::printf("FAIL: a band that is laid folded over is not seen\n");
    }
    std::ofstream page(folder / "index.html");
    page << R"(<!DOCTYPE html><meta charset="utf-8"><title>Smoke test</title>
<style>body{background:#1b1e25;color:#eee;font:16px system-ui}div{display:flex;gap:8px;margin:4px 0 8px}figure{margin:0}img{display:block}</style>
<p>Marked: <b style="color:#ff3ce6">a seam folded over</b>, <b style="color:#ff2d23">cloth through cloth</b>,
<b style="color:#aa5f28">through the layer sewn over it</b>, <b style="color:#28e1d7">the skin shows</b>. Dim: hidden behind something. Simulator is blue on its back, narrow pieces are yellow.</p>
)";
    const BodySurface skin = loadObj(project::avatarPath()).value();
    for (const Garment& garment : garments) {
        const session::Sample& sample = session::samples()[garment.sample - 1];
        const std::vector<Played> all =
            playAll(garment, sample.build(), project::avatar(), skin, from.empty() ? 0 : static_cast<unsigned>(std::stoul(from)));
        for (std::size_t look = 0; look < all[0].looks.size(); ++look) {
            const std::string title =
                std::string(sample.name) + (look == 0 ? "" : std::format(", after its {} was pulled up and let go", garment.pull->panel));
            std::vector<Seen> starts;
            for (const Played& one : all) {
                starts.push_back(one.looks[look]);
            }
            std::printf("%s\n", title.c_str());
            fine = isFine(starts, look == 0 ? garment.limits : garment.pulledLimits) && fine;

            Vec3 low{1e9, 1e9, 1e9};
            Vec3 high{-1e9, -1e9, -1e9};
            for (const Piece& piece : starts[0].pieces) {
                for (const Vec3& p : piece.at) {
                    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                }
            }
            const Eye front{.to = (low + high) * 0.5,
                            .wide = 1.08 * std::max({high.x - low.x, high.z - low.z, (high.y - low.y) * tileWide / tileHigh})};
            Eye back = front;
            back.yaw = 180.0;
            const Seen& worst = *std::ranges::max_element(starts, {}, badness);
            struct Shown {
                std::string name, says;
                const Seen* seen;
                Eye eye;
            };
            std::vector<Shown> shown{{"front", "as it opens, front", starts.data(), front},
                                     {"back", "as it opens, back", starts.data(), back}};
            if (const std::optional<Eye> close = closeUp(worst, skin)) {
                Eye whole = front;
                whole.yaw = close->yaw;
                const std::string says = std::format("worst start, particles {:.2f} times as far apart", worst.size);
                shown.push_back({"worst", says, &worst, whole}), shown.push_back({"close", says + ", close up", &worst, *close});
            }
            page << "<h2>" << title << "</h2>";
            const std::string file = std::format("{}{}", garment.sample, look == 0 ? "" : "-pulled");
            for (const auto& [run, says] :
                 {std::pair{beside, "Before: "}, std::pair{std::filesystem::path(), beside.empty() ? "" : "After: "}}) {
                if (*says == 'B' && beside.empty()) {
                    continue;
                }
                page << "<div>";
                for (const Shown& one : shown) {
                    const std::string name = file + "-" + one.name + ".png";
                    page << "<figure>" << says << one.says << "<img src=\""
                         << (run.empty() ? name : std::filesystem::relative(run / name, folder).generic_string()) << "\"></figure>";
                }
                page << "</div>\n";
            }
            for (const Shown& one : shown) {
                if (!paint(folder / (file + "-" + one.name + ".png"), *one.seen, skin, one.eye)) {
                    return std::fprintf(stderr, "No picture can be written to %s.\n", folder.string().c_str()), 1;
                }
            }
        }
        Drapes mine;
        for (unsigned start = 0; start < alike; ++start) {
            mine.push_back(all[start].at);
        }
        const std::string file = std::format("{}.drapes", garment.sample);
        write(folder / file, mine);
        if (!beside.empty()) {
            if (const std::optional<Drapes> theirs = read(beside / file, mine)) {
                std::printf("  %.1f %% of the cloth lies more than 5 mm elsewhere than before. Chance alone: %.1f %%\n",
                            elsewhere(mine, *theirs), 0.5 * (elsewhere(mine, mine) + elsewhere(*theirs, *theirs)));
            } else {
                std::printf("  %s is not there, or is of another mesh\n", (beside / file).string().c_str());
            }
        }
        std::fflush(stdout);
    }
    std::printf("%s. Pictures: %s\n", fine ? "No fault more often than on main" : "FAILED", (folder / "index.html").string().c_str());
    return fine ? 0 : 1;
}
