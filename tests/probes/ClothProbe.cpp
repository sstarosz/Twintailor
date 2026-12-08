// A program that drapes garments on the avatar without a window and prints how
// the cloth gets on, second by second: how long a step takes, how fast the
// cloth still moves, whether cloth has gone through cloth or into the body,
// whether the seams have closed and where the hem hangs. It is for looking at
// a change of the solver over many cases in one go: every sample, a saved
// file, and the same garment at other particle distances and thicknesses. It
// checks nothing and fails nothing: the tests do that.
//
//   twintailor_cloth_probe 8                         the T-shirt and trousers sample, 6 s of cloth
//   twintailor_cloth_probe all --seconds 3           every sample
//   twintailor_cloth_probe skirt.twintail            a saved file, on its own avatar
//   twintailor_cloth_probe 11 --particles 1,2,3 --thickness 1,3,5 --csv sweep.csv
//   twintailor_cloth_probe all --seconds 4 --quiet   only the table of how each case ended
//
// The table at the end has one line a case, the same in every build: built
// from another branch too (its own checkout and build folder), two builds'
// tables lie side by side. Run it from an optimised build: a Debug step is
// many times slower.

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <expected>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "Avatar.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Normals.h"

using namespace twintailor;

namespace {

using Clock = std::chrono::steady_clock;

double millisecondsSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

// What the command line asks for.
struct Request {
    std::vector<std::string> garments;          // sample numbers, from 1, or paths of saved files
    double seconds = 6.0;                       // of cloth, for each case
    double every = 1.0;                         // a line every so many seconds of cloth
    double budget = 120.0;                      // seconds of the clock a case may take before it is stopped
    std::vector<std::optional<double>> particles{std::nullopt};  // cm; none: as the garment has them
    std::vector<std::optional<double>> thickness{std::nullopt};  // mm; none: as the garment has it
    bool crossings = true;
    bool quiet = false;  // only the table at the end
    std::string csv;  // a file the lines are also written to, if named
    std::optional<double> round;  // cm: the round of the folds every Pleats of the garment is given; none: as it has them
    std::string obj;  // a folder each case's last drape is written to, if named
    std::size_t movers = 0;  // how many of the particles that moved most in the last step are listed
    bool where = false;     // say where the cloth is through cloth at the end
    std::string parameter;  // a parameter of the garment, by the name the window shows, given each of `values` in turn
    std::vector<std::optional<double>> values{std::nullopt};
};

// A garment to drape: its document, the body it is draped on and the panels its scene leaves out.
struct Garment {
    std::string name;
    Document document;
    std::shared_ptr<const sim::Body> body;
    std::vector<PanelId> frozen;
};

std::vector<double> numbersIn(std::string_view text) {
    std::vector<double> numbers;
    while (!text.empty()) {
        const std::size_t comma = text.find(',');
        numbers.push_back(std::stod(std::string(text.substr(0, comma))));
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
    }
    return numbers;
}

std::vector<std::optional<double>> optionalsOf(const std::vector<double>& numbers) { return {numbers.begin(), numbers.end()}; }

void printUse() {
    std::printf(
        "Drapes garments on the avatar without a window and prints how the cloth gets on.\n\n"
        "  twintailor_cloth_probe <garment>... [options]\n\n"
        "A garment is a sample's number (1 to %zu), \"all\" for every sample, or a saved .twintail file.\n\n"
        "  --seconds S         seconds of cloth for each case (6)\n"
        "  --every S           a line every S seconds of cloth (1)\n"
        "  --budget S          stop a case after S seconds of the clock (120)\n"
        "  --particles a,b     particle distances in cm, one case each\n"
        "  --thickness a,b     fabric thicknesses in mm, one case each\n"
        "  --no-crossings      do not count cloth through cloth (it takes a while on fine cloth)\n"
        "  --quiet             print only the table of how each case ended\n"
        "  --csv file          also write every line to a CSV file\n"
        "  --obj folder        write each case's last drape as an OBJ file\n"
        "  --round cm          give every Pleats of the garment folds this round (Pleats::foldRound)\n"
        "  --set name=a,b      give the garment's parameter of that name each value, one case each\n"
        "  --where             say where the cloth is through cloth at the end: by panels, and in pleated cloth\n"
        "                      by how far from a pleat's lines and how far down from the pleated edge\n"
        "  --movers N          list the N particles that moved most in the last step, and where they are\n",
        session::samples().size());
}

std::optional<Request> requestFrom(int argc, char** argv) {
    Request request;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto value = [&]() -> std::string_view {
            if (i + 1 >= argc) throw std::invalid_argument(std::string(arg) + " needs a value after it.");
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") return std::nullopt;
        if (arg == "--seconds") request.seconds = std::stod(std::string(value()));
        else if (arg == "--every") request.every = std::stod(std::string(value()));
        else if (arg == "--budget") request.budget = std::stod(std::string(value()));
        else if (arg == "--particles") request.particles = optionalsOf(numbersIn(value()));
        else if (arg == "--thickness") request.thickness = optionalsOf(numbersIn(value()));
        else if (arg == "--no-crossings") request.crossings = false;
        else if (arg == "--quiet") request.quiet = true;
        else if (arg == "--csv") request.csv = value();
        else if (arg == "--obj") request.obj = value();
        else if (arg == "--round") request.round = std::stod(std::string(value()));
        else if (arg == "--where") request.where = true;
        else if (arg == "--set") {
            const std::string_view named = value();
            const std::size_t equals = named.find('=');
            if (equals == std::string_view::npos) throw std::invalid_argument("--set needs name=value, as in --set hip_line=0,14.");
            request.parameter = named.substr(0, equals);
            request.values = optionalsOf(numbersIn(named.substr(equals + 1)));
        } else if (arg == "--movers") request.movers = static_cast<std::size_t>(std::stoul(std::string(value())));
        else if (arg.starts_with("--")) throw std::invalid_argument("There is no option " + std::string(arg) + "; --help lists them.");
        else if (arg == "all")
            for (std::size_t n = 1; n <= session::samples().size(); ++n) request.garments.push_back(std::to_string(n));
        else request.garments.emplace_back(arg);
    }
    if (request.garments.empty()) return std::nullopt;
    return request;
}

std::shared_ptr<const sim::Body> theProjectsAvatar() {
    static const auto body = std::make_shared<const sim::Body>(project::avatar());
    return body;
}

std::expected<Garment, std::string> garmentFrom(const std::string& named) {
    const bool number = !named.empty() && std::ranges::all_of(named, [](char c) { return c >= '0' && c <= '9'; });
    if (number) {
        const std::size_t n = std::stoul(named);
        if (n < 1 || n > session::samples().size()) return std::unexpected("There is no sample " + named + "; they are 1 to " + std::to_string(session::samples().size()) + ".");
        const session::Sample& sample = session::samples()[n - 1];
        return Garment{.name = sample.name, .document = sample.build(), .body = theProjectsAvatar(), .frozen = {}};
    }
    auto opened = open(named);
    if (const FileError* error = std::get_if<FileError>(&opened))
        return std::unexpected(named + (error->line ? " line " + std::to_string(error->line) : std::string()) + ": " + error->message);
    SavedScene& scene = std::get<SavedScene>(opened);
    std::shared_ptr<const sim::Body> body;
    if (scene.state.bodyHidden) body = std::make_shared<const sim::Body>();
    else if (scene.document.avatar()) body = std::make_shared<const sim::Body>(sim::bodyFrom(scene.document.avatar()->surface));
    else body = theProjectsAvatar();
    if (scene.state.groundOff) {
        sim::Body withoutGround = *body;
        withoutGround.floor = sim::noGround;
        body = std::make_shared<const sim::Body>(withoutGround);
    }
    return Garment{.name = std::filesystem::path(named).filename().string(), .document = std::move(scene.document), .body = body, .frozen = scene.state.frozen};
}

// How the cloth is at one moment.
struct Look {
    std::size_t crossings = 0;
    std::size_t inBody = 0;     // particles inside the body
    double deepest = 1e9;       // the nearest a particle is to the body's surface, cm; negative inside
    double widestStitch = 0.0;  // cm
    double lowest = 1e9, highest = -1e9;
    double stretch = 0.0;  // the most stretched triangle side, as a part of its flat length
    double lookedFor = 0.0;  // ms the crossings took to count
};

Look lookAt(const sim::Cloth& cloth, const sim::ClothMesh& mesh, const sim::Body& body, bool countCrossings) {
    Look look;
    const sim::Placement& at = cloth.positions();
    for (const sim::Stitch& stitch : mesh.stitches)
        look.widestStitch = std::max(look.widestStitch, length(at[stitch.panelA][stitch.pointA] - at[stitch.panelB][stitch.pointB]));
    for (const auto& panel : at)
        for (const Vec3& p : panel) {
            const double from = sim::distanceTo(body, p);
            look.deepest = std::min(look.deepest, from);
            if (from < 0.0) ++look.inBody;
            look.lowest = std::min(look.lowest, p.y);
            look.highest = std::max(look.highest, p.y);
        }
    look.stretch = sim::testing::worstStretch(mesh, at);
    if (countCrossings) {
        const Clock::time_point start = Clock::now();
        look.crossings = sim::testing::crossings(mesh, at);
        look.lookedFor = millisecondsSince(start);
    }
    return look;
}

std::string stateOf(const sim::Cloth& cloth) {
    if (!cloth.sound()) return "broken";
    if (cloth.sewing()) return "sewing";
    return cloth.openSeams().empty() ? "sewn" : std::to_string(cloth.openSeams().size()) + " open";
}

// With the normals the 3D view shades each corner of a triangle with: a particle's own, or, where the triangle
// lies on the other side of a fold right back there, the folded-back one. Those follow all the others.
void writeObj(const std::filesystem::path& file, const sim::ClothMesh& mesh, const sim::Placement& at) {
    std::ofstream out(file);
    const std::vector<std::vector<Vec3>> normals = sim::clothNormals(mesh, at);
    const std::vector<std::vector<Vec3>> foldedBack = sim::foldedBackNormals(mesh, at, normals);
    std::size_t all = 0;
    for (const auto& panel : at) all += panel.size();
    std::size_t first = 1;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        out << "o panel" << p << '\n';
        for (const Vec3& v : at[p]) out << "v " << v.x << ' ' << v.y << ' ' << v.z << '\n';
        for (const Vec3& n : normals[p]) out << "vn " << n.x << ' ' << n.y << ' ' << n.z << '\n';
        for (const auto& t : mesh.panels[p].triangles) {
            const Vec3 face = cross(at[p][t[1]] - at[p][t[0]], at[p][t[2]] - at[p][t[0]]);
            out << 'f';
            for (const std::uint32_t corner : t)
                out << ' ' << first + corner << "//" << first + corner + (dot(face, normals[p][corner]) < 0.0 ? all : 0);
            out << '\n';
        }
        first += at[p].size();
    }
    for (const auto& panel : foldedBack)
        for (const Vec3& n : panel) out << "vn " << n.x << ' ' << n.y << ' ' << n.z << '\n';
}

// The particles that moved most over the last step, each with where it is in the pattern and on the body: cloth
// that does not come to rest shows here whether it is a few points or all of it, and where to look.
void printMovers(const sim::ClothMesh& mesh, const sim::Placement& before, const sim::Placement& at, std::size_t most) {
    struct Mover {
        std::size_t panel;
        uint32_t point;
        double speed;  // cm a second
    };
    constexpr double atRest = 5.0;  // cm a second: slower than this is cloth settling
    std::vector<Mover> movers;
    for (std::size_t p = 0; p < at.size(); ++p)
        for (uint32_t i = 0; i < at[p].size(); ++i) movers.push_back({p, i, 60.0 * length(at[p][i] - before[p][i])});
    const auto moving = static_cast<std::size_t>(std::ranges::count_if(movers, [](const Mover& mover) { return mover.speed > atRest; }));
    std::printf("  %zu of %zu particles moved faster than %.0f cm/s over the last step; the fastest:\n", moving, movers.size(), atRest);
    most = std::min(most, movers.size());
    std::ranges::partial_sort(movers, movers.begin() + static_cast<std::ptrdiff_t>(most), std::ranges::greater{}, &Mover::speed);
    std::printf("    panel  point    cm/s   in the pattern (cm)       on the body (cm)\n");
    for (std::size_t k = 0; k < most; ++k) {
        const Mover& mover = movers[k];
        const Vec2 flat = mesh.panels[mover.panel].points[mover.point];
        const Vec3 here = at[mover.panel][mover.point];
        std::printf("    %5zu  %5u  %6.1f   %8.2f, %8.2f   %8.2f, %8.2f, %8.2f\n", mover.panel, mover.point, mover.speed, flat.x, flat.y, here.x, here.y, here.z);
    }
}

// How far a flat point is from the stretch from `a` to `b`.
double fromStretch(Vec2 point, Vec2 a, Vec2 b) {
    const Vec2 along = b - a;
    const double whole = dot(along, along);
    const double share = whole > 0.0 ? std::clamp(dot(point - a, along) / whole, 0.0, 1.0) : 0.0;
    return length(point - (a + along * share));
}

// Where the cloth is through cloth: how many pairs of triangles between each two panels, and for pairs within a
// pleated panel how far the nearer of the two is from a line of a pleat (its two folds and where it is laid on)
// and how far down from the pleated edge, so that crossings at the folds, between the layers and at the sewn
// edge can be told apart.
void printWhere(const sim::ClothMesh& mesh, const sim::Placement& at, bool atACorner) {
    const auto pairs = sim::testing::crossingPairs(mesh, at, atACorner);
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> byPanels;
    constexpr std::array<double, 4> nearness{0.5, 1.5, 3.0, 1e9};  // cm from a pleat's line, up to
    constexpr std::array<double, 5> depths{2.0, 6.0, 15.0, 30.0, 1e9};  // cm down from the pleated edge, up to
    std::array<std::array<std::size_t, 5>, 4> table{};
    std::size_t pleated = 0;
    const auto middleOf = [&](const sim::testing::TriangleOf& of) {
        const auto& t = mesh.panels[of.panel].triangles[of.triangle];
        const auto& points = mesh.panels[of.panel].points;
        return (points[t[0]] + points[t[1]] + points[t[2]]) * (1.0 / 3.0);
    };
    for (const auto& [one, other] : pairs) {
        ++byPanels[std::minmax(one.panel, other.panel)];
        if (one.panel != other.panel || mesh.panels[one.panel].pleats.empty()) continue;
        ++pleated;
        double nearest = 1e9, down = 1e9;
        for (const sim::testing::TriangleOf& of : {one, other}) {
            const Vec2 middle = middleOf(of);
            for (const Pleat& pleat : mesh.panels[of.panel].pleats) {
                const Vec2 halfway = (pleat.start + pleat.end) * 0.5, hipHalfway = (pleat.hipStart + pleat.hipEnd) * 0.5;
                nearest = std::min({nearest, fromStretch(middle, pleat.start, pleat.hipStart), fromStretch(middle, pleat.hipStart, pleat.farStart),
                                    fromStretch(middle, pleat.end, pleat.hipEnd), fromStretch(middle, pleat.hipEnd, pleat.farEnd),
                                    fromStretch(middle, halfway, hipHalfway), fromStretch(middle, hipHalfway, pleat.farMiddle)});
                const Vec2 edge = pleat.end - pleat.start;
                if (length(edge) > 1e-9) down = std::min(down, std::abs(cross(edge, middle - pleat.start)) / length(edge));
            }
        }
        const auto row = static_cast<std::size_t>(std::ranges::find_if(nearness, [&](double upTo) { return nearest <= upTo; }) - nearness.begin());
        const auto column = static_cast<std::size_t>(std::ranges::find_if(depths, [&](double upTo) { return down <= upTo; }) - depths.begin());
        ++table[row][column];
    }
    std::printf("  cloth through cloth, %zu pairs of triangles that share %s:\n", pairs.size(), atACorner ? "one corner" : "no corner");
    for (const auto& [panels, count] : byPanels) std::printf("    panel %zu with panel %zu: %zu\n", panels.first, panels.second, count);
    if (pleated == 0) return;
    std::printf("    within pleated panels, by cm from a pleat's line (down) and cm below the pleated edge (across):\n");
    std::printf("                 0-2    2-6   6-15  15-30    30+\n");
    constexpr std::array<const char*, 4> rows{"0-0.5", "0.5-1.5", "1.5-3", "3+"};
    for (std::size_t row = 0; row < table.size(); ++row)
        std::printf("    %8s  %5zu  %5zu  %5zu  %5zu  %5zu\n", rows[row], table[row][0], table[row][1], table[row][2], table[row][3], table[row][4]);
}

// How the cloth is turned along the folds of its pleats: for every side of two triangles that lies on a pleat's
// visible fold or inner fold, the angle between the two, in eight bands from a half turn one way to a half turn
// the other. A fold is turned one way all along; sides turned the other way round are where the cloth has gone
// through itself at the fold, which the count of crossings leaves out, as the two triangles share the side.
void printFolds(const sim::ClothMesh& mesh, const sim::Placement& at) {
    std::array<std::array<std::size_t, 8>, 2> bands{};  // the visible folds, the inner folds
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const sim::PanelMesh& panel = mesh.panels[p];
        if (panel.pleats.empty()) continue;
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> farCorners;
        for (const auto& t : panel.triangles)
            for (int k = 0; k < 3; ++k) farCorners[std::minmax(t[k], t[(k + 1) % 3])].push_back(t[(k + 2) % 3]);
        for (const auto& [side, far] : farCorners) {
            if (far.size() != 2) continue;
            const Vec2 a = panel.points[side.first], b = panel.points[side.second];
            for (const Pleat& pleat : panel.pleats) {
                const Vec2 halfway = (pleat.start + pleat.end) * 0.5, hipHalfway = (pleat.hipStart + pleat.hipEnd) * 0.5;
                const Vec2 fold = pleat.foldAtStart ? pleat.start : pleat.end, hipFold = pleat.foldAtStart ? pleat.hipStart : pleat.hipEnd, farFold = pleat.foldAtStart ? pleat.farStart : pleat.farEnd;
                const auto on = [&](Vec2 from, Vec2 hip, Vec2 farEnd) {
                    constexpr double near = 1e-3;
                    return std::min(fromStretch(a, from, hip), fromStretch(a, hip, farEnd)) < near && std::min(fromStretch(b, from, hip), fromStretch(b, hip, farEnd)) < near;
                };
                const bool visible = on(fold, hipFold, farFold), inner = !visible && on(halfway, hipHalfway, pleat.farMiddle);
                if (!visible && !inner) continue;
                // Looking along the side away from the pleated edge, the corner on the left and the one on the right.
                const Vec2 edge = pleat.end - pleat.start;
                const bool down = std::abs(cross(edge, b - pleat.start)) > std::abs(cross(edge, a - pleat.start));
                const uint32_t from = down ? side.first : side.second, to = down ? side.second : side.first;
                const bool firstOnLeft = cross(panel.points[to] - panel.points[from], panel.points[far[0]] - panel.points[from]) > 0.0;
                const Vec3 p1 = at[p][from], p2 = at[p][to], left = at[p][far[firstOnLeft ? 0 : 1]], right = at[p][far[firstOnLeft ? 1 : 0]];
                const Vec3 along = p2 - p1;
                const Vec3 l = cross(along, left - p1), r = cross(p1 - p2, right - p2);
                if (length(along) < 1e-9 || length(l) < 1e-12 || length(r) < 1e-12) continue;
                const Vec3 ln = l * (1.0 / length(l)), rn = r * (1.0 / length(r));
                double turned = std::atan2(dot(cross(rn, ln), along) / length(along), dot(rn, ln)) * 180.0 / 3.14159265358979323846;
                if (!pleat.foldAtStart) turned = -turned;
                ++bands[visible ? 0 : 1][std::min<std::size_t>(7, static_cast<std::size_t>((turned + 180.0) / 45.0))];
                break;
            }
        }
    }
    std::printf("  the folds of the pleats, sides by how far the cloth is turned at them (degrees):\n");
    std::printf("             -180..-135  ..-90  ..-45   ..0   ..45  ..90  ..135  ..180\n");
    constexpr std::array<const char*, 2> rows{"visible", "inner"};
    for (std::size_t row = 0; row < 2; ++row) {
        std::printf("    %7s", rows[row]);
        for (const std::size_t count : bands[row]) std::printf("  %6zu", count);
        std::printf("\n");
    }
}

// The sides of triangles that are stretched most, each with where it is in the pattern.
void printStretched(const sim::ClothMesh& mesh, const sim::Placement& at) {
    struct Side {
        std::size_t panel;
        Vec2 from, to;
        double stretch;
    };
    std::vector<Side> sides;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        for (const auto& t : mesh.panels[p].triangles)
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = t[k], b = t[(k + 1) % 3];
                if (a > b) continue;
                const Vec2 from = mesh.panels[p].points[a], to = mesh.panels[p].points[b];
                sides.push_back({p, from, to, length(at[p][b] - at[p][a]) / std::max(length(to - from), 1e-9) - 1.0});
            }
    const std::size_t most = std::min<std::size_t>(6, sides.size());
    std::ranges::partial_sort(sides, sides.begin() + static_cast<std::ptrdiff_t>(most), std::ranges::greater{}, &Side::stretch);
    std::printf("  the sides stretched most:\n    panel  stretch   from, in the pattern (cm)   to\n");
    for (std::size_t k = 0; k < most; ++k)
        std::printf("    %5zu  %6.1f%%   %8.2f, %8.2f   %8.2f, %8.2f\n", sides[k].panel, 100.0 * sides[k].stretch, sides[k].from.x, sides[k].from.y, sides[k].to.x, sides[k].to.y);
}

struct Csv {
    std::ofstream out;
    void line(const std::string& label, double t, double average, double worst, const sim::Cloth& cloth, const Look& look, bool crossings) {
        if (!out.is_open()) return;
        out << '"' << label << "\"," << t << ',' << average << ',' << worst << ',' << cloth.fastest() << ',';
        if (crossings) out << look.crossings;
        out << ',' << look.inBody << ',' << look.deepest << ',' << look.widestStitch << ',' << look.lowest << ',' << look.highest << ',' << 100.0 * look.stretch << ','
            << stateOf(cloth) << '\n';
    }
};

// How a case ended, for the table after all of them.
struct Ending {
    std::string label;
    double average = 0.0, slowest = 0.0;  // ms a step
    double fastest = 0.0;
    Look look;
    std::size_t arrangedCrossings = 0;  // as it was arranged, before it moved
    std::string state;
    bool stopped = false;
};

// One garment at one particle distance, thickness and value of the parameter that is set, for as long as asked or the budget allows.
Ending drape(const Request& request, Garment garment, std::optional<double> particles, std::optional<double> thickness, std::optional<double> value, Csv& csv) {
    std::string label = garment.name;
    if (value) {
        const std::vector<Param> all = garment.document.parameters();
        const auto named = std::ranges::find_if(all, [&](Param parameter) { return garment.document.get(parameter).name == request.parameter; });
        if (named == all.end()) {
            std::string names;
            for (const Param parameter : all) names += " " + garment.document.get(parameter).name;
            throw std::invalid_argument(garment.name + " has no parameter " + request.parameter + ". It has:" + names);
        }
        garment.document.set(*named, Expr(*value));
        std::array<char, 32> number{};
        std::snprintf(number.data(), number.size(), "%g", *value);
        label += ", " + request.parameter + " " + number.data();
    }
    if (particles) {
        for (const PanelId panel : garment.document.panels()) garment.document.setParticleDistance(panel, *particles);
        label += ", particles " + std::to_string(*particles).substr(0, 4) + " cm";
    }
    if (thickness) {
        garment.document.set(Fabric{.thickness = *thickness / 10.0});
        label += ", " + std::to_string(*thickness).substr(0, 4) + " mm thick";
    }
    if (request.round) {
        for (const PanelId panel : garment.document.panels())
            for (const OpId op : garment.document.operations(panel))
                if (std::holds_alternative<Pleats>(garment.document.get(op))) garment.document.set(OpRef<Pleats>(op), &Pleats::foldRound, Expr(*request.round));
        label += ", folds " + std::to_string(*request.round).substr(0, 4) + " cm round";
    }
    const Clock::time_point began = Clock::now();
    const Result shapes = evaluate(garment.document);
    const sim::ClothMesh mesh = sim::meshOf(garment.document, shapes);
    sim::Cloth cloth(mesh, sim::arranged(garment.document, mesh));
    std::vector<uint32_t> leftOut;
    for (uint32_t p = 0; p < mesh.panels.size(); ++p)
        if (std::ranges::contains(garment.frozen, mesh.panels[p].panel)) leftOut.push_back(p);
    if (!leftOut.empty()) cloth.leaveOut(leftOut);
    std::size_t particleCount = 0, triangleCount = 0;
    for (const sim::PanelMesh& panel : mesh.panels) particleCount += panel.points.size(), triangleCount += panel.triangles.size();
    if (!request.quiet) std::printf("\n%s: %zu panels, %zu particles, %zu triangles, %zu stitches (made in %.0f ms)\n", label.c_str(), mesh.panels.size(), particleCount, triangleCount,
                mesh.stitches.size(), millisecondsSince(began));
    if (!request.quiet) std::printf("  cloth s   ms/step  worst ms  fastest cm/s  crossings  in body  deepest cm  widest stitch  lowest  highest  stretch  state\n");

    const int steps = static_cast<int>(std::lround(request.seconds * 60.0));
    const int stepsALine = std::max(1, static_cast<int>(std::lround(request.every * 60.0)));
    const Clock::time_point drapeBegan = Clock::now();
    double stepping = 0.0, slowest = 0.0, lineTime = 0.0, lineWorst = 0.0;
    int stepsTaken = 0;
    bool stopped = false;
    const auto report = [&](double average, double worst) {
        const Look look = lookAt(cloth, mesh, *garment.body, request.crossings);
        const std::string crossings = request.crossings ? std::to_string(look.crossings) : std::string("-");
        // Far from the body its distance is a large number that says only "not near".
        std::array<char, 32> deepest{"-"};
        if (look.deepest < 1e6) std::snprintf(deepest.data(), deepest.size(), "%.2f", look.deepest);
        if (!request.quiet)
            std::printf("  %7.2f  %8.1f  %8.1f  %12.2f  %9s  %7zu  %10s  %13.2f  %6.1f  %7.1f  %6.1f%%  %s\n", cloth.time(), average, worst, cloth.fastest(), crossings.c_str(),
                        look.inBody, deepest.data(), look.widestStitch, look.lowest, look.highest, 100.0 * look.stretch, stateOf(cloth).c_str());
        csv.line(label, cloth.time(), average, worst, cloth, look, request.crossings);
        return look;
    };
    // As it is arranged, before it moves: cloth laid through cloth, or into the body, is the arrangement's.
    const Look arranged = report(0.0, 0.0);
    Look look = arranged;
    sim::Placement before;  // where the cloth was a step ago
    for (int step = 1; step <= steps; ++step) {
        if (request.movers > 0) before = cloth.positions();
        const Clock::time_point start = Clock::now();
        cloth.step(*garment.body);
        const double took = millisecondsSince(start);
        stepping += took, lineTime += took, ++stepsTaken;
        slowest = std::max(slowest, took), lineWorst = std::max(lineWorst, took);
        stopped = millisecondsSince(drapeBegan) > 1000.0 * request.budget;
        if (step % stepsALine == 0 || step == steps || stopped || !cloth.sound()) {
            const int inLine = (step - 1) % stepsALine + 1;
            look = report(lineTime / inLine, lineWorst);
            lineTime = lineWorst = 0.0;
        }
        if (stopped || !cloth.sound()) break;
    }
    const double average = stepping / std::max(stepsTaken, 1);
    if (!request.quiet) std::printf("  %s: %.2f s of cloth in %.1f s, %.1f ms a step on average (%.0f steps a second; the screen wants 60), slowest %.1f ms%s\n", label.c_str(), cloth.time(),
                millisecondsSince(drapeBegan) / 1000.0, average, 1000.0 / std::max(average, 1e-9), slowest, stopped ? "; stopped: over the budget" : "");
    if (request.crossings && look.lookedFor > 1000.0) std::printf("  (counting the crossings took %.1f s a line; --no-crossings leaves it out)\n", look.lookedFor / 1000.0);
    if (request.where) printWhere(mesh, cloth.positions(), false);
    if (request.where) printWhere(mesh, cloth.positions(), true);
    if (request.where) printFolds(mesh, cloth.positions());
    if (request.where) printStretched(mesh, cloth.positions());
    if (request.movers > 0 && stepsTaken > 0) printMovers(mesh, before, cloth.positions(), request.movers);
    if (!request.obj.empty()) {
        std::string file = label;
        std::ranges::replace_if(file, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); }, '-');
        const std::filesystem::path path = std::filesystem::path(request.obj) / (file + ".obj");
        std::filesystem::create_directories(request.obj);
        writeObj(path, mesh, cloth.positions());
        std::printf("  its last drape: %s\n", path.string().c_str());
    }
    return {.label = label, .average = average, .slowest = slowest, .fastest = cloth.fastest(), .look = look, .arrangedCrossings = arranged.crossings, .state = stateOf(cloth), .stopped = stopped};
}

// One line a case, the same in every build, so that two builds' tables can be laid side by side.
void printEndings(const std::vector<Ending>& endings, bool crossings) {
    std::size_t widest = 4;
    for (const Ending& ending : endings) widest = std::max(widest, ending.label.size());
    std::printf("\n%-*s  ms/step  worst ms  fastest cm/s  crossings  at start  in body  widest stitch  stretch  state\n", static_cast<int>(widest), "case");
    for (const Ending& ending : endings) {
        const std::string crossed = crossings ? std::to_string(ending.look.crossings) : std::string("-");
        const std::string atStart = crossings ? std::to_string(ending.arrangedCrossings) : std::string("-");
        std::printf("%-*s  %7.1f  %8.1f  %12.2f  %9s  %8s  %7zu  %13.2f  %6.1f%%  %s%s\n", static_cast<int>(widest), ending.label.c_str(), ending.average, ending.slowest,
                    ending.fastest, crossed.c_str(), atStart.c_str(), ending.look.inBody, ending.look.widestStitch, 100.0 * ending.look.stretch, ending.state.c_str(),
                    ending.stopped ? ", stopped: over the budget" : "");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::optional<Request> request = requestFrom(argc, argv);
        if (!request) {
            printUse();
            return argc > 1 ? 0 : 2;
        }
        Csv csv;
        if (!request->csv.empty()) {
            csv.out.open(request->csv);
            if (!csv.out) {
                std::fprintf(stderr, "%s cannot be written; name a file in a folder you can write to.\n", request->csv.c_str());
                return 2;
            }
            csv.out << "case,cloth seconds,ms a step,worst ms,fastest cm/s,crossings,in body,deepest cm,widest stitch cm,lowest cm,highest cm,stretch %,state\n";
        }
        std::vector<Ending> endings;
        for (const std::string& named : request->garments) {
            const std::expected<Garment, std::string> garment = garmentFrom(named);
            if (!garment) {
                std::fprintf(stderr, "%s\n", garment.error().c_str());
                return 2;
            }
            for (const std::optional<double> particles : request->particles)
                for (const std::optional<double> thickness : request->thickness)
                    for (const std::optional<double> value : request->values) endings.push_back(drape(*request, *garment, particles, thickness, value, csv));
        }
        printEndings(endings, request->crossings);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
