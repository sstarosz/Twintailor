// The check of a minute before a program is handed to its owner: does the cloth show a fault that is seen at a glance?
//
//   twintailor_quick_check out/check --name main                 (the program of main; once, then kept)
//   twintailor_quick_check out/check --name mine --beside main   (the program of the branch)
//
// A few samples are draped from several starts. For each, out/check has a picture of the two versions one above the other, as
// the sample opens and close up where the fault is, with the places marked. The verdict says where to look first.
//
//   twintailor_quick_check out/check 15 --name mine --beside main   (the School uniform, for 8 seconds: does it come to rest?)
//   twintailor_quick_check out/check 13 skirt.twintail --starts 4 --seconds 3 --name mine --beside main   (other garments)
//   twintailor_quick_check out/check --name again --beside main --from 100   (main once more, from other starts: how much is chance)

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "Avatar.h"
#include "Helpers.h"
#include "Kept.h"
#include "Labels.h"
#include "Sheet.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

namespace {

using namespace twintailor;
using namespace twintailor::sim;
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }

// ---- What is draped ----

// A hand takes the end of a panel, carries it and lets go, as an artist does who sets a sleeve right.
struct Pull {
    const char* panel;
    Vec3 by;               // cm
    double carried = 0.5;  // seconds
    double after = 1.0;    // seconds from letting go to the look
};
struct Garment {
    std::string scene;                          // a sample's number, or a file
    std::vector<PanelId> inactive{}, frozen{};  // as the file has them
    double seconds = 2.0;                       // of cloth, as it opens
    unsigned starts = 4;
    double others = 0.0;  // seconds of cloth from the other starts, where a fault shows sooner; 0: as many
    std::optional<Pull> pull{};
    unsigned nearby = 1;     // the first so many starts have the sample's own particles, each but the first moved by a hair
    bool untilCalm = false;  // it is played long enough to hang still
};

// The Pleated skirt's waistband folds over at a few starts of a hundred, within half a second: many short ones.
const std::vector<Garment> usual{
    {.scene = "11", .seconds = 2.0, .starts = 64, .others = 0.5},
    {.scene = "9", .seconds = 2.0, .starts = 6},
    {.scene = "12", .seconds = 1.5, .starts = 4, .pull = Pull{.panel = "left cuff", .by = {-6.0, 22.0, 6.0}}},
};
// Garments worn over each other, until they hang still: minutes, so it is played only when it is asked for.
const Garment uniform{.scene = "15", .seconds = 8.0, .starts = 8, .nearby = 4, .untilCalm = true};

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
    double fastest = 0.0;                                          // cm/s
    double sewnAfter = 0.0;                                        // seconds; as long as it was played, if it was not sewn by then
    double stillMoves = 0.0;  // cm/s: the fastest particle, on average over the last quarter of the time
    double top = 0.0;         // cm above the floor
    double size = 1.0;        // of its particles, beside the sample's own
    bool whole = true;        // no particle was lost
};

// A narrow piece, such as a waistband, a collar or a cuff, looks folded over where its seam is turned this far, in degrees, from
// the way it is sewn. Wide pieces are left out: a sleeve lies folded on its bodice under every arm.
constexpr double turnedOver = 100.0;
// A collar is sewn to be folded back by 170 degrees. Turned by half of that at a few places it still lies down, so it counts only
// where it stands up.
constexpr double standsUp = 125.0;
constexpr double shareThatShows = 0.15;
constexpr double calm = 2.0;     // cm/s: slower than that a garment looks still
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
            const Cloth& cloth,
            const BodySurface& skin,
            double sewnAfter,
            double stillMoves,
            double size,
            bool pulled) {
    Seen seen;
    seen.fastest = cloth.fastest(), seen.sewnAfter = sewnAfter, seen.stillMoves = stillMoves, seen.size = size, seen.whole = cloth.sound();
    const Placement& at = cloth.positions();
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        seen.pieces.push_back({.at = at[p], .triangles = mesh.panels[p].triangles, .thin = isNarrow(mesh.panels[p])});
        for (const Vec3& point : at[p]) {
            seen.top = std::max(seen.top, point.y);
        }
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
    double step = 0.0;        // ms, on average
};

// Start 0 is the garment as it opens. The others have their particles nearer together or further apart, by up to a fifth:
// another mesh, so that a fault that hangs on where particles happen to lie shows at some of them.
double sizeOf(unsigned start,
              unsigned nearby) {
    double whole = 0.0;
    return start < nearby ? 1.0 : 0.8 + 0.4 * std::modf(start * 0.6180339887498949, &whole);
}

Played play(const Garment& garment,
            Document doc,
            const Body& body,
            const BodySurface& skin,
            unsigned start) {
    const double size = sizeOf(start, garment.nearby);
    if (size != 1.0) {
        for (const PanelId panel : doc.panels()) {
            doc.setParticleDistance(panel, size * doc.get(panel).particleDistance.value_or(defaultParticleDistance));
        }
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    Placement opened = arranged(doc, mesh);
    if (start > 0 && size == 1.0) {
        std::mt19937_64 numbers(start);
        const auto aHair = [&] { return 0.003 * (static_cast<double>(numbers() >> 11) * 0x1p-52 - 1.0); };  // cm, up to
        for (std::vector<Vec3>& panel : opened) {
            for (Vec3& at : panel) {
                at = at + Vec3{aHair(), aHair(), aHair()};
            }
        }
    }
    Cloth cloth(mesh, opened);
    std::vector<uint32_t> leftOut;
    std::vector<uint32_t> frozen;
    for (uint32_t p = 0; p < mesh.panels.size(); ++p) {
        if (std::ranges::contains(garment.inactive, mesh.panels[p].panel)) {
            leftOut.push_back(p);
        } else if (std::ranges::contains(garment.frozen, mesh.panels[p].panel)) {
            frozen.push_back(p);
        }
    }
    cloth.leaveOut(leftOut, frozen);
    Played played;
    double stepping = 0.0;  // seconds of the clock
    int steps = 0;
    double sewnAfter = -1.0;
    double lately = 0.0;
    int stepsLately = 0;
    const auto run = [&](double until, auto&& before) {
        const double late = until - 0.25 * (until - cloth.time());
        lately = 0.0, stepsLately = 0;
        while (cloth.time() < until - 1e-6 && cloth.sound()) {
            before();
            const Clock::time_point began = Clock::now();
            cloth.step(body);
            stepping += secondsSince(began), ++steps;
            if (sewnAfter < 0.0 && !cloth.sewing()) {
                sewnAfter = cloth.time();
            }
            if (cloth.time() > late) {
                lately += cloth.fastest(), ++stepsLately;
            }
        }
    };
    const auto look = [&](bool pulled) {
        played.looks.push_back(
            lookAt(doc, mesh, cloth, skin, sewnAfter < 0.0 ? cloth.time() : sewnAfter, lately / std::max(stepsLately, 1), size, pulled));
    };
    run(start == 0 || garment.others == 0.0 ? garment.seconds : garment.others, [] {});
    look(false);
    if (garment.pull) {
        const auto pulled =
            std::ranges::find_if(mesh.panels, [&](const PanelMesh& panel) { return doc.get(panel.panel).name == garment.pull->panel; });
        if (pulled != mesh.panels.end() && !pulled->points.empty()) {
            const auto panel = static_cast<uint32_t>(pulled - mesh.panels.begin());
            const auto& at = cloth.positions()[panel];
            const auto point = static_cast<uint32_t>(std::ranges::min_element(at, {}, &Vec3::y) - at.begin());
            const Vec3 from = at[point];
            const double began = cloth.time();
            run(began + garment.pull->carried,
                [&] { cloth.hold(panel, point, from + garment.pull->by * std::min(1.0, (cloth.time() - began) / garment.pull->carried)); });
            cloth.letGo();
            run(cloth.time() + garment.pull->after, [] {});
            look(true);
        }
    }
    played.step = 1000.0 * stepping / std::max(steps, 1);
    return played;
}

// The other starts go side by side, a core each. The first goes alone, so that its steps can be timed.
std::vector<Played> playAll(const Garment& garment,
                            const Document& doc,
                            const Body& body,
                            const BodySurface& skin,
                            unsigned from) {
    std::vector<Played> all(garment.starts);
    all[0] = play(garment, doc, body, skin, 0);
    std::atomic<unsigned> next{1};
    const auto take = [&] {
        for (unsigned start = next++; start < garment.starts; start = next++) {
            all[start] = play(garment, doc, body, skin, from + start);
        }
    };
    std::vector<std::jthread> others;
    for (unsigned k = 1; k < std::min(garment.starts - 1, std::max(1U, std::thread::hardware_concurrency())); ++k) {
        others.emplace_back(take);
    }
    take();
    return all;
}

// ---- Kept from one version to the other ----

struct Look {
    std::vector<Seen> starts;
    double step = 0.0;
};

void write(const std::filesystem::path& path,
           const Look& look) {
    std::ofstream out(path, std::ios::binary);
    keeping::write(out, look.step), keeping::write(out, look.starts.size());
    for (const Seen& seen : look.starts) {
        keeping::write(out, seen.pieces.size());
        for (const Piece& piece : seen.pieces) {
            keeping::writeAll(out, piece.at), keeping::writeAll(out, piece.triangles), keeping::write(out, piece.thin);
        }
        keeping::writeAll(out, seen.marks);
        keeping::writeAll(out, std::vector<char>(seen.turnedSeam.begin(), seen.turnedSeam.end()));
        for (const double number : {seen.turned, seen.throughCloth, seen.throughLap, seen.skinShows, seen.fastest, seen.sewnAfter,
                                    seen.stillMoves, seen.top, seen.size, seen.whole ? 1.0 : 0.0}) {
            keeping::write(out, number);
        }
    }
}
std::optional<Look> read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    Look look;
    std::size_t starts = 0;
    if (!keeping::read(in, look.step) || !keeping::read(in, starts) || starts == 0 || starts > 10000) {
        return std::nullopt;
    }
    look.starts.resize(starts);
    for (Seen& seen : look.starts) {
        std::size_t pieces = 0;
        if (!keeping::read(in, pieces) || pieces > 10000) {
            return std::nullopt;
        }
        seen.pieces.resize(pieces);
        for (Piece& piece : seen.pieces) {
            if (!keeping::readAll(in, piece.at) || !keeping::readAll(in, piece.triangles) || !keeping::read(in, piece.thin)) {
                return std::nullopt;
            }
        }
        std::vector<char> seam;
        double whole = 0.0;
        if (!keeping::readAll(in, seen.marks) || !keeping::readAll(in, seam)) {
            return std::nullopt;
        }
        seen.turnedSeam.assign(seam.begin(), seam.end());
        for (double* const number : {&seen.turned, &seen.throughCloth, &seen.throughLap, &seen.skinShows, &seen.fastest, &seen.sewnAfter,
                                     &seen.stillMoves, &seen.top, &seen.size, &whole}) {
            if (!keeping::read(in, *number)) {
                return std::nullopt;
            }
        }
        seen.whole = whole != 0.0;
    }
    return look;
}

// ---- Drawing ----

struct Rgb {
    double red = 0.0, green = 0.0, blue = 0.0;
};
constexpr Rgb behind{24, 27, 34}, words{235, 235, 235}, bodyColour{118, 120, 132}, clothFront{214, 216, 222}, narrowFront{240, 196, 92},
    clothBack{84, 98, 176};
Rgb colourOf(Fault fault) {
    switch (fault) {
    case Fault::TurnedOver: return {255, 60, 230};
    case Fault::ThroughCloth: return {255, 45, 35};
    case Fault::ThroughLap: return {170, 95, 40};
    case Fault::SkinShows: break;
    }
    return {40, 225, 215};
}

struct Canvas {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;
    Canvas(int wide,
           int high)
        : width(wide), height(high), pixels(static_cast<std::size_t>(wide) * static_cast<std::size_t>(high) * 4, 255) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                set(x, y, behind);
            }
        }
    }
    void set(int x,
             int y,
             Rgb colour) {
        if (x < 0 || y < 0 || x >= width || y >= height) {
            return;
        }
        uint8_t* const at = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
        at[0] = static_cast<uint8_t>(colour.red), at[1] = static_cast<uint8_t>(colour.green), at[2] = static_cast<uint8_t>(colour.blue);
    }
    void write(std::string_view text,
               int left,
               int top,
               int large,
               Rgb colour = words) {
        probes::writeWords(text, left, top, large, [&](int x, int y) { set(x, y, colour); });
    }
};

// Looked at along a level line, or a little from above, with no perspective.
struct Eye {
    Vec3 to;             // what is in the middle
    double yaw = 0.0;    // degrees round the up axis; 0 looks at the front
    double wide = 60.0;  // cm across the picture
};
constexpr int tileWide = 380, tileHigh = 400;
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

void paint(Canvas& canvas,
           int left,
           int top,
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
    for (int y = 0; y < tileHigh; ++y) {
        for (int x = 0; x < tileWide; ++x) {
            Rgb mean;
            for (int k = 0; k < finer * finer; ++k) {
                const Rgb& one = seeing.colour[static_cast<std::size_t>(y * finer + k / finer) * finer * tileWide +
                                               static_cast<std::size_t>(x * finer + k % finer)];
                mean = {mean.red + one.red / (finer * finer), mean.green + one.green / (finer * finer),
                        mean.blue + one.blue / (finer * finer)};
            }
            canvas.set(left + x, top + y, mean);
        }
    }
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
std::size_t worstOf(const Look& look) {
    return static_cast<std::size_t>(std::ranges::max_element(look.starts, {}, badness) - look.starts.begin());
}

// How often as large a difference of the means comes about when the starts are dealt out to the two versions at random.
double chanceOf(const std::vector<double>& before,
                const std::vector<double>& now) {
    std::vector<double> all(before);
    all.insert(all.end(), now.begin(), now.end());
    const auto more = [&] {
        double first = 0.0;
        double second = 0.0;
        for (std::size_t k = 0; k < all.size(); ++k) {
            (k < before.size() ? first : second) += all[k];
        }
        return second / static_cast<double>(now.size()) - first / static_cast<double>(before.size());
    };
    const double found = more();
    std::mt19937_64 numbers(1);
    constexpr int deals = 4000;
    int asMuch = 1;
    for (int deal = 0; deal < deals; ++deal) {
        for (std::size_t k = all.size(); k > 1; --k) {
            std::swap(all[k - 1], all[numbers() % k]);
        }
        asMuch += static_cast<int>(more() >= found - 1e-9);
    }
    return static_cast<double>(asMuch) / (deals + 1);
}

// Four starts beside four can come out one to seventy at the best.
constexpr double worse = 0.02;

struct Finding {
    int rank = 0;  // 2: worse than before; 1: look, this may be chance; 0: to know
    std::string text;
};

std::vector<Finding> judge(const Look& now,
                           const std::optional<Look>& before,
                           const std::string& other,
                           bool untilCalm) {
    std::vector<Finding> findings;
    const auto valuesOf = [](const Look& look, auto what) {
        std::vector<double> values;
        for (const Seen& seen : look.starts) {
            values.push_back(what(seen));
        }
        return values;
    };
    const auto mean = [](const std::vector<double>& values) {
        return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
    };
    // At how many starts a fault is there.
    const auto count = [&](const std::string& fault, auto what) {
        const std::vector<double> mine = valuesOf(now, what);
        const double here = std::accumulate(mine.begin(), mine.end(), 0.0);
        std::string text = std::format("{} at {:.0f} of {} starts", fault, here, mine.size());
        int rank = here > 0.0 && !before ? 1 : 0;
        if (mine[0] > 0.0) {
            text += ", also as it opens";
        }
        if (before) {
            const std::vector<double> theirs = valuesOf(*before, what);
            const double there = std::accumulate(theirs.begin(), theirs.end(), 0.0);
            if (here == 0.0 && there == 0.0) {
                return;
            }
            text += std::format("; {}: {:.0f} of {}", other, there, theirs.size());
            const double chance = mean(mine) > mean(theirs) ? chanceOf(theirs, mine) : 1.0;
            rank = chance < worse ? 2 : chance < 0.2 || (here > 0.0 && there == 0.0) ? 1 : 0;
        } else if (here == 0.0) {
            return;
        }
        findings.push_back({rank, text});
    };
    const auto places = [&](const std::string& fault, auto what) {
        const std::vector<double> mine = valuesOf(now, what);
        std::string text = std::format("{} at {:.0f} places on average, {:.0f} as it opens", fault, mean(mine), mine[0]);
        int rank = 0;
        if (before) {
            const std::vector<double> theirs = valuesOf(*before, what);
            if (std::max(mean(mine), mean(theirs)) < 0.5) {
                return;
            }
            text += std::format("; {}: {:.0f} and {:.0f}", other, mean(theirs), theirs[0]);
            if (mean(mine) > 1.3 * mean(theirs) + 5.0) {
                rank = chanceOf(theirs, mine) < worse ? 2 : 1;
            } else if (mine[0] > 1.5 * theirs[0] + 15.0) {
                rank = 1;
            }
        } else if (mean(mine) < 0.5) {
            return;
        }
        findings.push_back({rank, text});
    };
    count("THE CLOTH IS LOST", [](const Seen& seen) { return seen.whole ? 0.0 : 1.0; });
    std::string seam;
    double most = 0.0;
    for (const Look* const look : {&now, before ? &*before : nullptr}) {
        if (look) {
            for (const Seen& seen : look->starts) {
                if (seen.turned > most && (seam.empty() || look == &now)) {
                    most = seen.turned, seam = seen.turnedSeam;
                }
            }
        }
    }
    count("a seam is folded over (" + seam + ")", [](const Seen& seen) { return seen.turned > 0.0 ? 1.0 : 0.0; });
    places("cloth goes through cloth", [](const Seen& seen) { return seen.throughCloth; });
    places("a layer goes through the one sewn over it", [](const Seen& seen) { return seen.throughLap; });
    places("the skin shows", [](const Seen& seen) { return seen.skinShows; });
    if (untilCalm) {
        const auto says = [&](const Look& look) {
            std::string speeds;
            for (const Seen& seen : look.starts) {
                speeds += std::format("{}{:.0f}", speeds.empty() ? "" : " ", seen.stillMoves);
            }
            return std::format("{} of {} starts ({} cm/s)",
                               std::ranges::count_if(look.starts, [](const Seen& seen) { return seen.stillMoves > calm; }),
                               look.starts.size(), speeds);
        };
        // By how many times faster, not by how much: one start that shakes would outweigh all others.
        const auto times = [](const Seen& seen) { return std::log(0.1 + seen.stillMoves); };
        std::string text = "does not come to rest at " + says(now);
        int rank = 0;
        if (before) {
            text += "; " + other + ": " + says(*before);
            const double chance = chanceOf(valuesOf(*before, times), valuesOf(now, times));
            rank = chance < worse ? 2 : chance < 0.2 ? 1 : 0;
        }
        findings.push_back({rank, text});
    }
    const Seen& opens = now.starts[0];
    const Seen* const opened = before ? before->starts.data() : nullptr;
    if (!untilCalm && opens.fastest > 10.0 && (!opened || opens.fastest > 2.0 * opened->fastest)) {
        findings.push_back({1, std::format("some cloth still moves at {:.0f} cm/s as it opens{}", opens.fastest,
                                           opened ? std::format("; {}: {:.0f}", other, opened->fastest) : "")});
    }
    if (opened) {
        if (std::abs(opens.top - opened->top) > 2.0) {
            findings.push_back({1, std::format("its top is at {:.0f} cm above the floor; {}: {:.0f}", opens.top, other, opened->top)});
        }
        if (opens.sewnAfter > 1.5 * opened->sewnAfter + 0.2) {
            findings.push_back({1, std::format("its seams take {:.1f} s of cloth or more to close; {}: {:.1f}", opens.sewnAfter, other,
                                               opened->sewnAfter)});
        }
        if (now.step > 1.4 * before->step) {
            findings.push_back({1, std::format("a step takes {:.0f} ms; {}: {:.0f}. Time it on a machine that does nothing else", now.step,
                                               other, before->step)});
        }
    }
    std::ranges::stable_sort(findings, std::ranges::greater{}, &Finding::rank);
    return findings;
}

// ---- The picture ----

Canvas pictureOf(const std::string& title,
                 const Look& now,
                 const std::string& name,
                 const std::optional<Look>& before,
                 const std::string& other,
                 const std::vector<Finding>& findings,
                 const BodySurface& skin,
                 const std::string& first) {
    constexpr int gap = 8;
    constexpr int columns = 5;
    constexpr int titleHigh = 26;
    constexpr int line = 20;
    constexpr int headHigh = 38;
    constexpr int legendHigh = 24;
    const int rows = before ? 2 : 1;
    const int top = titleHigh + static_cast<int>(findings.size()) * line + 10;
    Canvas canvas(columns * (tileWide + gap) + gap, top + rows * (headHigh + tileHigh + gap) + legendHigh);
    canvas.write(title, gap, 6, 2);
    for (std::size_t k = 0; k < findings.size(); ++k) {
        canvas.write((findings[k].rank == 2   ? "WORSE  "
                      : findings[k].rank == 1 ? "LOOK   "
                                              : "seen   ") +
                         findings[k].text,
                     gap, titleHigh + 4 + static_cast<int>(k) * line, 2,
                     findings[k].rank == 2   ? Rgb{255, 110, 100}
                     : findings[k].rank == 1 ? Rgb{255, 215, 120}
                                             : Rgb{170, 174, 184});
    }

    Vec3 low{1e9, 1e9, 1e9};
    Vec3 high{-1e9, -1e9, -1e9};
    for (const Look* const look : {&now, before ? &*before : &now}) {
        for (const Piece& piece : look->starts[0].pieces) {
            for (const Vec3& p : piece.at) {
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)},
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
        }
    }
    const Eye front{.to = (low + high) * 0.5,
                    .yaw = 0.0,
                    .wide = 1.08 * std::max({high.x - low.x, high.z - low.z, (high.y - low.y) * tileWide / tileHigh})};
    Eye back = front;
    back.yaw = 180.0;

    struct Column {
        std::string says;
        std::array<std::size_t, 2> start{};  // of the other version, and of this one
        Eye eye;
    };
    const auto whichOf = [&](const Look& look, std::size_t start) {
        return start == 0 ? "the sample's own particles" : std::format("start {}, particles x{:.2f}", start, look.starts[start].size);
    };
    const std::size_t worst = worstOf(now);
    const std::size_t theirs = before ? std::min(worst, before->starts.size() - 1) : 0;
    std::vector<Column> shown{{.says = first + ", front", .start = {0, 0}, .eye = front},
                              {.says = first + ", back", .start = {0, 0}, .eye = back}};
    const std::optional<Eye> close = closeUp(now.starts[worst], skin);
    if (close) {
        Eye whole = front;
        whole.yaw = close->yaw;
        if (worst == 0 && std::fmod(whole.yaw, 180.0) == 0.0) {
            whole.yaw = 90.0;  // the front and the back are there already
        }
        shown.push_back({.says = "worst of " + name, .start = {theirs, worst}, .eye = whole});
        shown.push_back({.says = "the same, close up", .start = {theirs, worst}, .eye = *close});
    }
    if (before) {
        const std::size_t worstBefore = worstOf(*before);
        if (const std::optional<Eye> there = closeUp(before->starts[worstBefore], skin)) {
            shown.push_back({.says = "worst of " + other + ", close up",
                             .start = {worstBefore, std::min(worstBefore, now.starts.size() - 1)},
                             .eye = *there});
        }
    }
    for (int row = 0; row < rows; ++row) {
        const bool mine = row == rows - 1;
        const Look& look = mine ? now : *before;
        for (std::size_t k = 0; k < shown.size(); ++k) {
            const std::size_t start = shown[k].start[mine ? 1 : 0];
            const int left = gap + static_cast<int>(k) * (tileWide + gap);
            const int at = top + row * (headHigh + tileHigh + gap);
            canvas.write(((mine ? name : other) + ": " + shown[k].says).substr(0, tileWide / 12), left, at, 2,
                         mine ? Rgb{140, 220, 255} : words);
            const Seen& seen = look.starts[start];
            canvas.write(std::format("{}; cloth {:.0f}, skin {:.0f}{}", whichOf(look, start), seen.throughCloth, seen.skinShows,
                                     seen.turned > 0.0 ? ", folded over" : ""),
                         left, at + 20, 1, Rgb{170, 174, 184});
            paint(canvas, left, at + headHigh, seen, skin, shown[k].eye);
        }
    }
    int left = gap;
    for (const auto& [text, colour] :
         {std::pair{"seam folded over", colourOf(Fault::TurnedOver)}, std::pair{"cloth through cloth", colourOf(Fault::ThroughCloth)},
          std::pair{"through its lap", colourOf(Fault::ThroughLap)}, std::pair{"skin shows", colourOf(Fault::SkinShows)},
          std::pair{"(dim: hidden)", Rgb{170, 174, 184}}, std::pair{"cloth's back", clothBack}, std::pair{"narrow pieces", narrowFront}}) {
        canvas.write(text, left, canvas.height - legendHigh + 4, 2, colour);
        left += probes::widthOf(text, 2) + 30;
    }
    return canvas;
}

std::optional<double> numberIn(const char* text) {
    char* end = nullptr;
    const double number = std::strtod(text, &end);
    return end != text && *end == '\0' && number > 0.0 ? std::optional(number) : std::nullopt;
}

}  // namespace

int main(int argc,
         char** argv) {
    std::filesystem::path folder;
    std::string name = "now";
    std::string beside;
    std::vector<Garment> garments;
    std::optional<double> seconds;
    std::optional<double> starts;
    double from = 0.0;
    bool onlyKept = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view word = argv[i];
        const std::optional<double> number = i + 1 < argc ? numberIn(argv[i + 1]) : std::nullopt;
        if (word == "--name" && i + 1 < argc) {
            name = argv[++i];
        } else if (word == "--beside" && i + 1 < argc) {
            beside = argv[++i];
        } else if (word == "--seconds" && number) {
            seconds = number, ++i;
        } else if (word == "--starts" && number && *number <= 1000.0) {
            starts = number, ++i;
        } else if (word == "--from" && number) {
            from = *number, ++i;
        } else if (word == "--kept") {
            onlyKept = true;
        } else if (word.starts_with("--")) {
            return std::fprintf(stderr, "%s is not understood. The first lines of QuickCheck.cpp say how to run it.\n", argv[i]), 1;
        } else if (folder.empty()) {
            folder = word;
        } else if (const auto known = std::ranges::find(usual, word, &Garment::scene); known != usual.end()) {
            garments.push_back(*known);
        } else if (word == uniform.scene) {
            garments.push_back(uniform);
        } else {
            garments.push_back({.scene = std::string(word)});
        }
    }
    if (folder.empty()) {
        return std::fprintf(stderr, "Name a folder for the pictures: twintailor_quick_check out/check --name main\n"), 1;
    }
    if (garments.empty()) {
        garments = usual;
    }
    std::filesystem::create_directories(folder);

    const Clock::time_point began = Clock::now();
    const BodySurface avatar = loadObj(project::avatarPath()).value();
    for (Garment& garment : garments) {
        if (seconds) {
            garment.seconds = *seconds, garment.others = 0.0;
        }
        if (starts) {
            garment.starts = std::max(1U, static_cast<unsigned>(*starts));
        }
        Document doc;
        const std::string file = std::filesystem::path(garment.scene).stem().string();
        std::string title = file;
        BodySurface skin = avatar;
        Body body = project::avatar();
        if (const std::optional<double> sample = numberIn(garment.scene.c_str());
            sample && *sample <= static_cast<double>(session::samples().size())) {
            const session::Sample& found = session::samples()[static_cast<std::size_t>(*sample) - 1];
            doc = found.build(), title = found.name;
        } else {
            const std::variant<SavedScene, FileError> opened = twintailor::open(garment.scene);
            if (const FileError* const wrong = std::get_if<FileError>(&opened)) {
                return std::fprintf(stderr, "%s: %s\n", garment.scene.c_str(), wrong->message.c_str()), 1;
            }
            const auto& scene = std::get<SavedScene>(opened);
            doc = scene.document;
            garment.inactive = scene.state.inactive, garment.frozen = scene.state.frozen;
            if (scene.state.bodyHidden || !doc.avatar()) {
                skin = {}, body = {};
            } else {
                skin = doc.avatar()->surface, body = bodyFrom(skin);
            }
            if (scene.state.groundOff) {
                body.floor = noGround;
            }
        }
        std::vector<Played> all;
        if (!onlyKept) {
            all = playAll(garment, doc, body, skin, static_cast<unsigned>(from));
        }
        for (std::size_t which = 0; std::cmp_less(which, (garment.pull ? 2 : 1)); ++which) {
            const std::string of = file + (which == 0 ? "" : "-pulled");
            const auto pathOf = [&](const std::string& version) { return folder / std::format("{}.{}.looks", of, version); };
            if (!onlyKept) {
                Look look{.starts = {}, .step = all[0].step};
                for (Played& one : all) {
                    look.starts.push_back(std::move(one.looks[std::min(which, one.looks.size() - 1)]));
                }
                write(pathOf(name), look);
            }
            const std::optional<Look> now = read(pathOf(name));
            std::optional<Look> before;
            if (!beside.empty()) {
                before = read(pathOf(beside));
            }
            for (const auto& [there, version] :
                 {std::pair{now.has_value(), &name}, std::pair{beside.empty() || before.has_value(), &beside}}) {
                if (!there) {
                    return std::fprintf(stderr, "%s is not there: run the program of %s first.\n", pathOf(*version).string().c_str(),
                                        version->c_str()),
                           1;
                }
            }
            const std::vector<Finding> findings = judge(*now, before, beside, garment.untilCalm);
            const std::string what =
                title +
                (which == 0 ? "" : std::format(", {} s after its {} was pulled up and let go", garment.pull->after, garment.pull->panel));
            const std::filesystem::path picture = folder / std::format("{}.{}.png", of, name);
            const Canvas canvas =
                pictureOf(what, *now, name, before, beside, findings, skin, which == 0 ? "as it opens" : "after the pull");
            if (!probes::writePng(picture, canvas.width, canvas.height, canvas.pixels)) {
                return std::fprintf(stderr, "%s cannot be written.\n", picture.string().c_str()), 1;
            }
            std::printf("%s\n", what.c_str());
            for (const Finding& line : findings) {
                std::printf("  %s %s\n", line.rank == 2 ? "WORSE" : line.rank == 1 ? "LOOK " : "seen ", line.text.c_str());
            }
            if (findings.empty()) {
                std::printf("        no fault found\n");
            }
            std::printf("        %s\n", picture.string().c_str());
            std::fflush(stdout);
        }
    }
    std::printf("%.0f seconds. The numbers do not see everything: look at each picture before the program is handed over.\n",
                secondsSince(began));
    return 0;
}
