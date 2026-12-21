// A program that drapes garments on the avatar without a window and prints how
// the cloth gets on, second by second: how long a step takes (and, at the end,
// each part of a step: sim::StepPart), how fast the cloth still moves, whether cloth has gone through cloth or into the body,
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
//   twintailor_cloth_probe drape --fabrics 2,4       a round cloth over a round plate, in wool and in denim
//   twintailor_cloth_probe strips                    pleated strips hanging from a band held still, no body
//   twintailor_cloth_probe strips --sheet out/sheets/main --name main
//   twintailor_cloth_probe strips --sheet out/sheets/mine --name "my change" --beside out/sheets/main
//
//   twintailor_cloth_probe 11 --sheet out/sheets/mine --view 30,20,0,0.3,2   also from 30 degrees round, the top 30 % of the cloth, twice as near
//
// A sheet is a folder with a picture of every case and a page, sheet.html, that shows them with their
// numbers; with --beside, next to those of an earlier run, so that two builds are compared by eye (Sheet.h).
// On a machine with a graphics card the sheet also has each case as the program's 3D view draws it, from the
// front, the side and the back and near its top (Views.h); without one it says so and leaves them out.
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
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "Avatar.h"
#include "Helpers.h"
#include "Limb.h"
#include "Sheet.h"
#include "Views.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/render/Renderer.h"
#include "twintailor/session/ReadyFabrics.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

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
    std::optional<double> grain;  // of every panel, in degrees; none: as the garment has it
    std::vector<std::optional<std::size_t>> fabrics{std::nullopt};  // which of the ready fabrics all panels are cut from; none: as the garment has them
    bool crossings = true;
    bool quiet = false;  // only the table at the end
    std::string csv;  // a file the lines are also written to, if named
    std::string obj;  // a folder each case's last drape is written to, if named
    std::array<double, 4> pull{30.0, 1.0, 0.5, 1.0};  // the look's hand: cm up the sleeve, cm out from it, seconds it takes, times round the arm
    std::string look;   // a folder the pictures of a hand and an eye go to (the function look), if named
    std::string sheet;  // a folder the pictures and the page of this run are written to, if named
    std::string name = "this build";  // what the sheet calls this run
    std::string beside;  // the sheet's folder of an earlier run, shown next to this one, if named
    std::vector<probes::Looked> views = probes::usualViews();  // from where the sheet's pictures of the 3D view are taken
    std::size_t movers = 0;  // how many of the particles that moved most in the last step are listed
    std::string parameter;  // a parameter of the garment, by the name the window shows, given each of `values` in turn
    std::vector<std::optional<double>> values{std::nullopt};
};

// A garment to drape: its document, the body it is draped on, the panels its scene leaves out and those held
// still where they are arranged, every particle pinned. The document's avatar is the body the 3D view's pictures
// show, if `bodyShown`.
struct Garment {
    std::string name;
    Document document;
    std::shared_ptr<const sim::Body> body;
    std::vector<PanelId> frozen;
    std::vector<PanelId> pinned;
    bool bodyShown = true;
    int rolls = 0;  // of a sleeve: how many times a hand rolls its hem up, once it hangs from its top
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

// A pleated strip: how its folds are made and which way they are laid.
struct Strip {
    enum class Made : uint8_t { ByPleats, ByCreases };
    std::string_view name;
    Made made = Made::ByPleats;
    bool box = false;
    bool inverted = false;  // a box pleat's two folds laid towards each other
};

// Pleated cloth with nothing else in the way: a strip 36 cm wide when pleated and 40 cm long, of six knife pleats
// 3 cm deep, six box pleats 2 cm deep or six inverted box pleats 1 cm deep (their folds laid towards each other, 4 cm of cloth in front between two), sewn to a band that is held still in the air, with no body and no ground. A fold that goes wrong here is
// the fold's own fault. `ByPleats` is the Pleats layer; `ByCreases` is a plain rectangle as wide as the cloth of
// the pleats makes it, with a Crease of 180 degrees along every fold line.
constexpr std::array strips{
    Strip{.name = "strip-pleats-knife", .made = Strip::Made::ByPleats, .box = false},
    Strip{.name = "strip-pleats-box", .made = Strip::Made::ByPleats, .box = true},
    Strip{.name = "strip-pleats-inverted-box", .made = Strip::Made::ByPleats, .box = true, .inverted = true},
    Strip{.name = "strip-creases-knife", .made = Strip::Made::ByCreases, .box = false},
    Strip{.name = "strip-creases-box", .made = Strip::Made::ByCreases, .box = true},
};

// A round piece of cloth 60 cm across over a round plate 24 cm across that is held still, as laboratories measure how
// a fabric drapes: its folds are free, so they show how it bends along its warp and its weft.
constexpr std::string_view roundCloth = "drape";
// "sleeve1", "sleeve2": a sleeve on an upright arm, its hem rolled up by hand once, twice, and held there.
constexpr std::string_view sleeveOnAnArm = "sleeve";

void printUse() {
    std::printf(
        "Drapes garments on the avatar without a window and prints how the cloth gets on.\n\n"
        "  twintailor_cloth_probe <garment>... [options]\n\n"
        "A garment is a sample's number (1 to %zu), \"all\" for every sample, a saved .twintail file, or\n"
        "\"drape\" for a round cloth over a round plate, or\n"
        "\"strips\" for the pleated strips that hang from a band with no body (each also by its name, as\n"
        "the table shows it).\n\n"
        "  --seconds S         seconds of cloth for each case (6)\n"
        "  --every S           a line every S seconds of cloth (1)\n"
        "  --budget S          stop a case after S seconds of the clock (120)\n"
        "  --particles a,b     particle distances in cm, one case each\n"
        "  --thickness a,b     fabric thicknesses in mm, one case each\n"
        "  --fabrics a,b       cut all panels from a ready fabric, by its place in their list from 1, one case each\n"
        "  --grain degrees     turn the grain of all panels: 45 cuts them on the bias\n"
        "  --no-crossings      do not count cloth through cloth (it takes a while on fine cloth)\n"
        "  --quiet             print only the table of how each case ended\n"
        "  --csv file          also write every line to a CSV file\n"
        "  --obj folder        write each case's last drape as an OBJ file\n"
        "  --sheet folder      write a picture of each case's last drape and a page, sheet.html, that shows them\n"
        "  --name text         what the sheet calls this run (this build)\n"
        "  --beside folder     the sheet of an earlier run, shown on the page next to this one\n"
        "  --view yaw,pitch[,from,to[,closer]]  one more picture of the 3D view in the sheet: degrees round the\n"
        "                      cloth and down on it, the part of its height shown, from its top (0) to its\n"
        "                      bottom (1), and how many times nearer the camera stands than shows all of it\n"
        "  --set name=a,b      give the garment's parameter of that name each value, one case each\n"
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
        else if (arg == "--fabrics") {
            request.fabrics.clear();
            for (const double number : numbersIn(value())) {
                if (number < 1.0 || number > static_cast<double>(session::readyFabrics().size())) throw std::invalid_argument("--fabrics needs numbers from 1 to " + std::to_string(session::readyFabrics().size()) + ".");
                request.fabrics.emplace_back(static_cast<std::size_t>(number) - 1);
            }
        } else if (arg == "--grain") request.grain = std::stod(std::string(value()));
        else if (arg == "--no-crossings") request.crossings = false;
        else if (arg == "--quiet") request.quiet = true;
        else if (arg == "--csv") request.csv = value();
        else if (arg == "--obj") request.obj = value();
        else if (arg == "--sheet") request.sheet = value();
        else if (arg == "--look") request.look = value();
        else if (arg == "--pull") {
            const std::vector<double> numbers = numbersIn(value());
            if (numbers.size() != 4) throw std::invalid_argument("--pull needs up,out,seconds,times, as in --pull 15,1,0.5,1.");
            std::ranges::copy(numbers, request.pull.begin());
        }
        else if (arg == "--name") request.name = value();
        else if (arg == "--beside") request.beside = value();
        else if (arg == "--view") {
            const std::vector<double> numbers = numbersIn(value());
            if (numbers.size() != 2 && numbers.size() != 4 && numbers.size() != 5) throw std::invalid_argument("--view needs yaw,pitch or yaw,pitch,from,to or yaw,pitch,from,to,closer, as in --view 30,20,0,0.3,2.");
            probes::Looked looked{.name = "view-" + std::to_string(request.views.size() - probes::usualViews().size() + 1), .yaw = numbers[0], .pitch = numbers[1]};
            if (numbers.size() >= 4) looked.from = numbers[2], looked.to = numbers[3];
            if (numbers.size() == 5) looked.closer = numbers[4];
            if (looked.closer <= 0.0) throw std::invalid_argument("--view's last number is how many times nearer the camera stands: more than 0, as in --view 30,20,0,0.3,2.");
            if (looked.from < 0.0 || looked.to > 1.0 || looked.from >= looked.to) throw std::invalid_argument("--view shows a part of the cloth's height from its top (0) to its bottom (1), as in --view 30,20,0,0.3.");
            request.views.push_back(std::move(looked));
        } else if (arg == "--set") {
            const std::string_view named = value();
            const std::size_t equals = named.find('=');
            if (equals == std::string_view::npos) throw std::invalid_argument("--set needs name=value, as in --set hip_line=0,14.");
            request.parameter = named.substr(0, equals);
            request.values = optionalsOf(numbersIn(named.substr(equals + 1)));
        } else if (arg == "--movers") request.movers = static_cast<std::size_t>(std::stoul(std::string(value())));
        else if (arg.starts_with("--")) throw std::invalid_argument("There is no option " + std::string(arg) + "; --help lists them.");
        else if (arg == "all")
            for (std::size_t n = 1; n <= session::samples().size(); ++n) request.garments.push_back(std::to_string(n));
        else if (arg == "strips")
            for (const Strip& strip : strips) request.garments.emplace_back(strip.name);
        else request.garments.emplace_back(arg);
    }
    if (request.garments.empty()) return std::nullopt;
    if (!request.beside.empty() && request.sheet.empty()) throw std::invalid_argument("--beside needs --sheet: the folder this run's page is written to.");
    return request;
}

Document documentOf(const Strip& strip, PanelId& band) {
    constexpr double pleated = 36.0, length = 40.0, bandHeight = 3.0, hangsAt = 150.0;
    const double depth = strip.inverted ? 1.0 : strip.box ? 2.0 : 3.0;
    constexpr int count = 6;
    Document doc;
    band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = Expr(pleated), .height = Expr(bandHeight)});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, hangsAt, 0}});
    const PanelId cloth = doc.add(Panel{.name = "strip"});
    const double taken = (strip.box ? 4.0 : 2.0) * depth;  // the cloth one pleat takes
    const bool creased = strip.made == Strip::Made::ByCreases;
    const OpRef<Rect> rect = doc.add(cloth, Rect{.width = Expr(creased ? pleated + count * taken : pleated), .height = Expr(length)});
    if (creased) {
        const double face = pleated / count;
        const auto fold = [&](double along, double degrees) {
            const OpRef<LineBetween> line = doc.add(cloth, LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(along), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(along), 0_cm}});
            doc.add(cloth, Crease{.line = line.line(), .angle = Expr(degrees)});
        };
        for (int k = 0; k < count; ++k) {
            // A fold that shows turns the cloth towards its back, the inner fold under it towards its front. A box is
            // two knife pleats laid away from each other, the box between their visible folds twice the depth wide.
            if (strip.box) {
                const double from = (face - 2.0 * depth) / 2.0 + k * (face + taken);
                fold(from + depth, 180.0), fold(from + 2.0 * depth, -180.0), fold(from + 4.0 * depth, -180.0), fold(from + 5.0 * depth, 180.0);
            } else {
                const double from = face / 2.0 + k * (face + taken);
                fold(from, -180.0), fold(from + depth, 180.0);
            }
        }
    } else {
        doc.add(cloth, Pleats{.edge = rect.top(), .count = Expr(count), .depth = Expr(depth), .kind = strip.inverted ? Pleats::Kind::InvertedBox : strip.box ? Pleats::Kind::Box : Pleats::Kind::TowardsEnd});
    }
    doc.arrange(cloth, Arrangement{.placed = true, .at = {0, hangsAt - bandHeight / 2.0 - length / 2.0, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {cloth, rect.top()}));
    return doc;
}

// The project's avatar as a document holds it, read once.
std::shared_ptr<const Avatar> theProjectsAvatar() {
    static const auto avatar = std::make_shared<const Avatar>(Avatar{.name = "avatarV1.obj", .surface = sim::loadObj(project::avatarPath()).value()});
    return avatar;
}

std::shared_ptr<const sim::Body> theProjectsBody() {
    static const auto body = std::make_shared<const sim::Body>(sim::bodyFrom(theProjectsAvatar()->surface));
    return body;
}

std::expected<Garment, std::string> garmentFrom(const std::string& named) {
    if (named == roundCloth) {
        Document document;
        const auto round = [&](const char* name, const Expr& radius, double height) {
            const PanelId panel = document.add(Panel{.name = name});
            document.add(panel, Circle{.radius = radius});
            document.arrange(panel, Arrangement{.placed = true, .at = {0, height, 0}, .tilt = -90});
            return panel;
        };
        const PanelId plate = round("plate", 12_cm, 100.0);
        round("cloth", 30_cm, 100.5);
        sim::Body nothing;
        nothing.floor = sim::noGround;
        return Garment{.name = named, .document = std::move(document), .body = std::make_shared<const sim::Body>(nothing), .frozen = {}, .pinned = {plate}, .bodyShown = false};
    }
    if (const auto strip = std::ranges::find(strips, named, &Strip::name); strip != strips.end()) {
        PanelId band;
        Document document = documentOf(*strip, band);
        sim::Body nothing;
        nothing.floor = sim::noGround;
        return Garment{.name = std::string(strip->name), .document = std::move(document), .body = std::make_shared<const sim::Body>(nothing), .frozen = {}, .pinned = {band}, .bodyShown = false};
    }
    if (named.starts_with(sleeveOnAnArm)) {
        Document document;
        const auto half = [&](const char* name, double z, double turn) {
            const PanelId panel = document.add(Panel{.name = name});
            const OpRef<Rect> rect = document.add(panel, Rect{.width = 18_cm, .height = 40_cm});
            document.arrange(panel, Arrangement{.placed = true, .at = {0, 100, z}, .turn = turn});
            return std::pair{panel, rect};
        };
        const auto [front, frontRect] = half("front", 7, 0);
        const auto [back, backRect] = half("back", -7, 180);
        document.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
        document.add(Seam::between({back, backRect.right()}, {front, frontRect.left()}));
        const BodySurface arm = tests::limb({0, 50, 0}, {0, 135, 0}, 5, 5, 48);
        document.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "arm", .surface = arm}));
        auto body = std::make_shared<sim::Body>(sim::bodyFrom(arm));
        body->floor = sim::noGround;
        const std::string rounds = named.substr(sleeveOnAnArm.size());
        if (rounds != "1" && rounds != "2" && rounds != "3") return std::unexpected("a sleeve is rolled 1, 2 or 3 times: sleeve1");
        return Garment{.name = named, .document = std::move(document), .body = body, .frozen = {}, .pinned = {}, .bodyShown = true, .rolls = std::stoi(rounds)};
    }
    const bool number = !named.empty() && std::ranges::all_of(named, [](char c) { return c >= '0' && c <= '9'; });
    if (number) {
        const std::size_t n = std::stoul(named);
        if (n < 1 || n > session::samples().size()) return std::unexpected("There is no sample " + named + "; they are 1 to " + std::to_string(session::samples().size()) + ".");
        const session::Sample& sample = session::samples()[n - 1];
        Document document = sample.build();
        if (!document.avatar()) document.setAvatar(theProjectsAvatar());
        return Garment{.name = sample.name, .document = std::move(document), .body = theProjectsBody(), .frozen = {}, .pinned = {}, .bodyShown = true};
    }
    auto opened = open(named);
    if (const FileError* error = std::get_if<FileError>(&opened))
        return std::unexpected(named + (error->line ? " line " + std::to_string(error->line) : std::string()) + ": " + error->message);
    SavedScene& scene = std::get<SavedScene>(opened);
    std::shared_ptr<const sim::Body> body;
    if (scene.state.bodyHidden) body = std::make_shared<const sim::Body>();
    else if (scene.document.avatar()) body = std::make_shared<const sim::Body>(sim::bodyFrom(scene.document.avatar()->surface));
    else {
        body = theProjectsBody();
        scene.document.setAvatar(theProjectsAvatar());
    }
    if (scene.state.groundOff) {
        sim::Body withoutGround = *body;
        withoutGround.floor = sim::noGround;
        body = std::make_shared<const sim::Body>(withoutGround);
    }
    return Garment{.name = std::filesystem::path(named).filename().string(), .document = std::move(scene.document), .body = body, .frozen = scene.state.frozen, .pinned = {}, .bodyShown = !scene.state.bodyHidden};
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
    // How far the cloth is turned at its creases, as a part of what each asks, on average over the third of the
    // panel's height nearest its top, the middle one and the lowest. None where no crease is.
    std::array<std::optional<double>, 3> folded;
};

// How far each third of the creases is turned (Look::folded).
std::array<std::optional<double>, 3> foldedOf(const sim::ClothMesh& mesh, const sim::Placement& at) {
    std::array<double, 3> turned{}, asked{};
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const sim::PanelMesh& panel = mesh.panels[p];
        if (panel.hinges.empty()) continue;
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> across;  // a side's far corners
        for (const auto& t : panel.triangles)
            for (int k = 0; k < 3; ++k) across[std::minmax(t[k], t[(k + 1) % 3])].push_back(t[(k + 2) % 3]);
        const auto [lowest, highest] = std::ranges::minmax(panel.points, {}, &Vec2::y);
        for (const sim::Hinge& hinge : panel.hinges) {
            const auto side = across.find(std::minmax(hinge.a, hinge.b));
            if (side == across.end() || side->second.size() != 2) continue;
            const Vec3 a = at[p][hinge.a], along = at[p][hinge.b] - a;
            const Vec3 one = cross(along, at[p][side->second[0]] - a), other = cross(at[p][side->second[1]] - a, along);
            if (length(one) < 1e-12 || length(other) < 1e-12) continue;
            const Vec2 middle = (panel.points[hinge.a] + panel.points[hinge.b]) * 0.5;
            const double degrees = std::acos(std::clamp(dot(one, other) / (length(one) * length(other)), -1.0, 1.0)) * 180.0 / std::numbers::pi;
            const double share = highest.y > lowest.y ? (highest.y - middle.y) / (highest.y - lowest.y) : 0.0;
            const std::size_t third = std::min<std::size_t>(2, static_cast<std::size_t>(share * 3.0));
            turned[third] += degrees, asked[third] += std::abs(panel.creases[hinge.crease].angleAt(middle));
        }
    }
    std::array<std::optional<double>, 3> folded;
    for (std::size_t k = 0; k < 3; ++k)
        if (asked[k] > 0.0) folded[k] = turned[k] / asked[k];
    return folded;
}

std::string inWords(const std::array<std::optional<double>, 3>& folded) {
    if (!folded[0] && !folded[1] && !folded[2]) return "-";
    std::string words;
    for (const std::optional<double>& third : folded) words += (words.empty() ? "" : "/") + (third ? std::to_string(static_cast<int>(std::lround(100.0 * *third))) : std::string("-"));
    return words;
}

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
    look.folded = foldedOf(mesh, at);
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

void writeObj(const std::filesystem::path& file, const sim::ClothMesh& mesh, const sim::Placement& at) {
    std::ofstream out(file);
    std::size_t first = 1;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        out << "o panel" << p << '\n';
        for (const Vec3& v : at[p]) out << "v " << v.x << ' ' << v.y << ' ' << v.z << '\n';
        for (const auto& t : mesh.panels[p].triangles) out << "f " << first + t[0] << ' ' << first + t[1] << ' ' << first + t[2] << '\n';
        first += at[p].size();
    }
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
    std::string picture;  // its file in the sheet's folder, if a sheet is written
    std::vector<probes::SheetView> views;  // the 3D view's pictures of it there, if they could be drawn
};

// The cloth as it hangs, as a file would keep it: what a session opens to show it.
SavedDrape savedDrapeOf(const sim::ClothMesh& mesh, const sim::Cloth& cloth) {
    SavedDrape drape{.time = cloth.time(), .sewing = false, .panels = {}};
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const sim::PanelMesh& panel = mesh.panels[p];
        drape.panels.push_back({.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = cloth.positions()[p], .triangles = panel.triangles, .draped = true});
    }
    return drape;
}

// What an eye sees in seconds: the collar and a sleeve once the cloth hangs, the sleeve pushed up by hand from its
// outside, its front and its back, just let go and 4 seconds later, and what a step took meanwhile.
void lookAtIt(const Garment& garment, const sim::ClothMesh& mesh, sim::Cloth& cloth, render::Renderer& renderer, const std::string& folder, const std::string& name, const std::array<double, 4>& pull) {
    std::filesystem::create_directories(folder);
    const auto named = [&](std::string_view part) {
        std::vector<uint32_t> found;
        for (uint32_t p = 0; p < mesh.panels.size(); ++p)
            if (garment.document.get(mesh.panels[p].panel).name.find(part) != std::string::npos) found.push_back(p);
        return found;
    };
    const auto shoot = [&](const std::vector<uint32_t>& parts, const char* moment, const std::vector<probes::Looked>& from) {
        SceneState state{.frozen = garment.frozen, .hidden = {}, .hiddenSeams = {}, .bodyHidden = false, .bodySeeThrough = false, .groundOff = true, .drape = savedDrapeOf(mesh, cloth)};
        for (uint32_t p = 0; p < mesh.panels.size(); ++p)
            if (!std::ranges::contains(parts, p)) state.hidden.push_back(mesh.panels[p].panel);
        SavedDrape only = *state.drape;
        only.panels.clear();
        for (const uint32_t p : parts) only.panels.push_back(state.drape->panels[p]);
        const auto drawn = probes::writeViews(renderer, garment.document, std::move(state), from, folder, name + "-" + moment, only);
        if (!drawn) std::printf("%s\n", drawn.error().c_str());
    };
    std::array<double, sim::stepParts> parts{};
    int taken = 0;
    const auto step = [&](int times) {
        for (int i = 0; i < times; ++i) {
            cloth.step(*garment.body);
            for (std::size_t part = 0; part < sim::stepParts; ++part) parts[part] += cloth.lastStep().milliseconds[part];
            ++taken;
        }
    };
    const auto tell = [&](const char* when) {
        std::array<double, sim::stepParts> each = parts;
        for (double& part : each) part /= std::max(taken, 1);
        const sim::StepTimes times{.milliseconds = each};
        std::printf("%s %s: %.1f ms a step (", name.c_str(), when, times.whole());
        for (const sim::StepGroup& group : sim::stepGroups) std::printf("%s %.1f, ", std::string(group.name).c_str(), times.of(group));
        std::printf("), %zu crossings\n", sim::testing::crossings(mesh, cloth.positions()));
        parts = {}, taken = 0;
    };
    std::vector<uint32_t> collar = named("collar");
    const std::vector<probes::Looked> neck{{.name = "front"}, {.name = "side", .yaw = 60.0}};
    if (!collar.empty()) shoot(collar, "collar", neck);
    std::vector<uint32_t> sleeve = named("left sleeve");
    for (const uint32_t cuff : named("left cuff")) sleeve.push_back(cuff);
    if (sleeve.empty()) return;
    const std::vector<probes::Looked> arm{{.name = "front"}, {.name = "back", .yaw = 180.0}};
    shoot(sleeve, "sleeve", arm);
    step(1);
    tell("at rest");
    // Along the arm, from the hem to the shoulder.
    Vec3 low{0, 1e9, 0}, high{0, -1e9, 0};
    for (const uint32_t p : sleeve)
        for (const Vec3& at : cloth.positions()[p]) {
            if (at.y < low.y) low = at;
            if (at.y > high.y) high = at;
        }
    const Vec3 up = normalized(high - low);
    int pulls = 0;
    for (int time = 0; time < static_cast<int>(pull[3]); ++time)
    for (const Vec3 side : {Vec3{low.x > 0 ? 1.0 : -1.0, 0, 0}, Vec3{0, 0, 1}, Vec3{0, 0, -1}}) {
        // The hem on that side: furthest that way among what is within 3 cm of the lowest along the arm.
        double lowest = 1e9, most = -1e9;
        std::pair<uint32_t, uint32_t> hem{};
        for (const uint32_t p : sleeve)
            for (const Vec3& at : cloth.positions()[p]) lowest = std::min(lowest, dot(at, up));
        for (const uint32_t p : sleeve)
            for (uint32_t i = 0; i < cloth.positions()[p].size(); ++i)
                if (const Vec3 at = cloth.positions()[p][i]; dot(at, up) < lowest + 3.0 && dot(at, side) > most) most = dot(at, side), hem = {p, i};
        const Vec3 from = cloth.positions()[hem.first][hem.second];
        const int moving = std::max(1, static_cast<int>(std::lround(60.0 * pull[2])));
        for (int i = 1; i <= moving + 10; ++i) {
            cloth.hold(hem.first, hem.second, from + (up * pull[0] + side * pull[1]) * std::min(1.0, static_cast<double>(i) / moving));
            step(1);
        }
        const std::size_t held = sim::testing::crossings(mesh, cloth.positions());
        cloth.letGo();
        step(10);
        std::printf("%s pull %d: %zu crossings while held, %zu just after\n", name.c_str(), ++pulls, held, sim::testing::crossings(mesh, cloth.positions()));
    }
    tell("while pulled");
    shoot(sleeve, "pulled", arm);
    for (const char* when : {"1 s after", "2 s after", "3 s after", "4 s after"}) {
        step(60);
        tell(when);
    }
    shoot(sleeve, "after", arm);
    if (!collar.empty()) shoot(collar, "collar-end", neck);
}

// One garment at one particle distance, thickness and value of the parameter that is set, for as long as asked or the budget allows.
// With a renderer, the sheet also gets the case as the 3D view draws it.
Ending drape(const Request& request, Garment garment, std::optional<double> particles, std::optional<std::size_t> ready, std::optional<double> thickness, std::optional<double> value, Csv& csv, render::Renderer* renderer) {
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
    if (ready) {
        for (const FabricId each : garment.document.fabrics()) garment.document.set(each, session::readyFabrics()[*ready]);
        label += ", " + session::readyFabrics()[*ready].name;
    }
    if (request.grain) {
        for (const PanelId panel : garment.document.panels()) garment.document.setGrain(panel, garment.document.cutAs(panel) ? std::nullopt : request.grain);
        label += ", grain " + std::to_string(*request.grain).substr(0, 4);
    }
    if (thickness) {
        Fabric fabric = garment.document.get(garment.document.fabrics().front());
        fabric.thickness = *thickness / 10.0;
        garment.document.set(garment.document.fabrics().front(), std::move(fabric));
        label += ", " + std::to_string(*thickness).substr(0, 4) + " mm thick";
    }
    const Clock::time_point began = Clock::now();
    const Result shapes = evaluate(garment.document);
    // A layer that is refused leaves its panel as it was before it: said, so that such a case is not taken for a drape of what was asked.
    for (const Error& error : shapes.errors) std::printf("%s: the pattern has a problem: %s\n", label.c_str(), error.message.c_str());
    const sim::ClothMesh mesh = sim::meshOf(garment.document, shapes);
    const sim::Placement asArranged = sim::arranged(garment.document, mesh);
    sim::Cloth cloth(mesh, asArranged);
    std::vector<uint32_t> leftOut;
    for (uint32_t p = 0; p < mesh.panels.size(); ++p)
        if (std::ranges::contains(garment.frozen, mesh.panels[p].panel)) leftOut.push_back(p);
    if (!leftOut.empty()) cloth.leaveOut(leftOut);
    for (uint32_t p = 0; p < mesh.panels.size(); ++p)
        if (std::ranges::contains(garment.pinned, mesh.panels[p].panel))
            for (uint32_t point = 0; point < mesh.panels[p].points.size(); ++point) cloth.pin(p, point);
    // Only the middle of each top while the seams close, all of it once they have.
    const auto pinTheTop = [&](double within) {
        if (garment.rolls == 0) return;
        for (uint32_t p = 0; p < mesh.panels.size(); ++p)
            for (uint32_t point = 0; point < mesh.panels[p].points.size(); ++point)
                if (mesh.panels[p].points[point].y > 39.9 && std::abs(mesh.panels[p].points[point].x - 9.0) < within) cloth.pin(p, point);
    };
    pinTheTop(3.0);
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
    std::array<double, sim::stepParts> parts{};  // ms, each part over all the steps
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
        for (std::size_t part = 0; part < sim::stepParts; ++part) parts[part] += cloth.lastStep().milliseconds[part];
        slowest = std::max(slowest, took), lineWorst = std::max(lineWorst, took);
        stopped = millisecondsSince(drapeBegan) > 1000.0 * request.budget;
        if (step % stepsALine == 0 || step == steps || stopped || !cloth.sound()) {
            const int inLine = (step - 1) % stepsALine + 1;
            look = report(lineTime / inLine, lineWorst);
            lineTime = lineWorst = 0.0;
        }
        if (stopped || !cloth.sound()) break;
    }
    pinTheTop(1e9);
    if (!request.look.empty() && renderer) {
        lookAtIt(garment, mesh, cloth, *renderer, request.look, request.name, request.pull);
        return {.label = label, .average = stepping / std::max(stepsTaken, 1), .slowest = slowest, .fastest = cloth.fastest(), .look = look, .arrangedCrossings = arranged.crossings, .state = stateOf(cloth), .stopped = stopped, .picture = {}, .views = {}};
    }
    // The hem led up the outside, a quarter of the way round at a time, as fingers roll up a sleeve: out from the arm,
    // up along it, and back to it.
    const auto stepNow = [&] {
        const Clock::time_point start = Clock::now();
        cloth.step(*garment.body);
        const double took = millisecondsSince(start);
        stepping += took, ++stepsTaken, slowest = std::max(slowest, took);
    };
    for (int round = 0; round < garment.rolls; ++round)
        for (int quarter = 0; quarter < 4; ++quarter) {
            const double angle = quarter * std::numbers::pi / 2.0;
            const Vec3 out{std::sin(angle), 0.0, std::cos(angle)};
            // The lowest of the cloth on that side.
            std::pair<uint32_t, uint32_t> taken{};
            double lowest = 1e9;
            for (uint32_t p = 0; p < cloth.positions().size(); ++p)
                for (uint32_t i = 0; i < cloth.positions()[p].size(); ++i) {
                    const Vec3 at = cloth.positions()[p][i];
                    if (dot(at, out) > 0.95 * std::hypot(at.x, at.z) && at.y < lowest) lowest = at.y, taken = {p, i};
                }
            const Vec3 from = cloth.positions()[taken.first][taken.second];
            constexpr int moving = 48;
            for (int i = 1; i <= moving + 12; ++i) {
                const double way = std::min(1.0, static_cast<double>(i) / moving);
                cloth.hold(taken.first, taken.second, from + out * (4.0 * std::sin(std::numbers::pi * way)) + Vec3{0, 12.0 * way, 0});
                stepNow();
            }
            const std::size_t held = sim::testing::crossings(mesh, cloth.positions());
            // Each quarter stays where the hand brought it, as fingers hold a sleeve while the next is rolled.
            cloth.pin(taken.first, taken.second);
            cloth.letGo();
            for (int i = 0; i < 20; ++i) stepNow();
            std::printf("  roll %d, quarter %d: %zu crossings while held, %zu after%s\n", round + 1, quarter + 1, held, sim::testing::crossings(mesh, cloth.positions()), cloth.sound() ? "" : "; the cloth is broken");
        }
    if (garment.rolls > 0) {
        for (int i = 0; i < 120; ++i) stepNow();
        look = report(0.0, 0.0);
    }
    const double average = stepping / std::max(stepsTaken, 1);
    if (!request.quiet) std::printf("  %s: %.2f s of cloth in %.1f s, %.1f ms a step on average (%.0f steps a second; the screen wants 60), slowest %.1f ms%s\n", label.c_str(), cloth.time(),
                millisecondsSince(drapeBegan) / 1000.0, average, 1000.0 / std::max(average, 1e-9), slowest, stopped ? "; stopped: over the budget" : "");
    if (!request.quiet && stepsTaken > 0) {
        // The slowest part first: that is where to look.
        std::array<std::size_t, sim::stepParts> order{};
        for (std::size_t part = 0; part < sim::stepParts; ++part) order[part] = part;
        std::ranges::sort(order, [&](std::size_t a, std::size_t b) { return parts[a] > parts[b]; });
        std::printf("  a step on average, part by part:");
        for (const std::size_t part : order)
            if (parts[part] > 0.0)
                std::printf(" %s %.2f ms (%.0f %%),", std::string(sim::nameOf(static_cast<sim::StepPart>(part))).c_str(), parts[part] / stepsTaken,
                            100.0 * parts[part] / std::max(stepping, 1e-9));
        std::printf("\n");
    }
    if (request.crossings && look.lookedFor > 1000.0) std::printf("  (counting the crossings took %.1f s a line; --no-crossings leaves it out)\n", look.lookedFor / 1000.0);
    if (request.movers > 0 && stepsTaken > 0) printMovers(mesh, before, cloth.positions(), request.movers);
    std::string file = label;
    std::ranges::replace_if(file, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); }, '-');
    if (!request.obj.empty()) {
        const std::filesystem::path path = std::filesystem::path(request.obj) / (file + ".obj");
        std::filesystem::create_directories(request.obj);
        writeObj(path, mesh, cloth.positions());
        std::printf("  its last drape: %s\n", path.string().c_str());
    }
    std::string picture;
    if (!request.sheet.empty()) {
        picture = file + ".png";
        std::filesystem::create_directories(request.sheet);
        if (!probes::writePng(std::filesystem::path(request.sheet) / picture, probes::pictureOf(mesh, asArranged, cloth.positions())))
            throw std::invalid_argument(request.sheet + " cannot be written to; name a folder you can write to, such as one under out/.");
    }
    std::vector<probes::SheetView> views;
    if (!request.sheet.empty() && renderer) {
        SceneState state{.frozen = garment.frozen, .hidden = {}, .hiddenSeams = {}, .bodyHidden = !garment.bodyShown, .bodySeeThrough = false, .groundOff = garment.body->floor == sim::noGround,
                         .drape = savedDrapeOf(mesh, cloth)};
        std::expected<std::vector<probes::SheetView>, std::string> drawn = probes::writeViews(*renderer, garment.document, std::move(state), request.views, request.sheet, file);
        if (drawn) views = std::move(*drawn);
        else std::printf("%s: %s\n", label.c_str(), drawn.error().c_str());
    }
    return {.label = label, .average = average, .slowest = slowest, .fastest = cloth.fastest(), .look = look, .arrangedCrossings = arranged.crossings, .state = stateOf(cloth), .stopped = stopped,
            .picture = picture, .views = std::move(views)};
}

// One line a case, the same in every build, so that two builds' tables can be laid side by side. "folded %" is
// how far the cloth is turned at its creases, of what they ask: near the top, in the middle, near the bottom.
void printEndings(const std::vector<Ending>& endings, bool crossings) {
    std::size_t widest = 4;
    for (const Ending& ending : endings) widest = std::max(widest, ending.label.size());
    std::printf("\n%-*s  ms/step  worst ms  fastest cm/s  crossings  at start  in body  widest stitch  stretch  folded %%  state\n", static_cast<int>(widest), "case");
    for (const Ending& ending : endings) {
        const std::string crossed = crossings ? std::to_string(ending.look.crossings) : std::string("-");
        const std::string atStart = crossings ? std::to_string(ending.arrangedCrossings) : std::string("-");
        std::printf("%-*s  %7.1f  %8.1f  %12.2f  %9s  %8s  %7zu  %13.2f  %6.1f%%  %8s  %s%s\n", static_cast<int>(widest), ending.label.c_str(), ending.average, ending.slowest,
                    ending.fastest, crossed.c_str(), atStart.c_str(), ending.look.inBody, ending.look.widestStitch, 100.0 * ending.look.stretch, inWords(ending.look.folded).c_str(), ending.state.c_str(),
                    ending.stopped ? ", stopped: over the budget" : "");
    }
}

// The run as its sheet has it: the numbers of the table at the end, as text.
probes::Sheet sheetOf(const Request& request, const std::vector<Ending>& endings) {
    probes::Sheet sheet{.name = request.name, .columns = {"ms/step", "fastest cm/s", "crossings", "at start", "in body", "widest stitch cm", "stretch", "folded %", "state"}, .cases = {}};
    const auto number = [](const char* how, double value) {
        std::array<char, 32> text{};
        std::snprintf(text.data(), text.size(), how, value);
        return std::string(text.data());
    };
    for (const Ending& ending : endings)
        sheet.cases.push_back({.label = ending.label,
                               .picture = ending.picture,
                               .views = ending.views,
                               .numbers = {number("%.1f", ending.average), number("%.2f", ending.fastest), request.crossings ? std::to_string(ending.look.crossings) : "-",
                                           request.crossings ? std::to_string(ending.arrangedCrossings) : "-", std::to_string(ending.look.inBody), number("%.2f", ending.look.widestStitch),
                                           number("%.1f%%", 100.0 * ending.look.stretch), inWords(ending.look.folded), ending.state + (ending.stopped ? ", stopped: over the budget" : "")}});
    return sheet;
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
        // The 3D view's pictures need a graphics card; a sheet without them is still a sheet.
        std::unique_ptr<render::Renderer> renderer;
        if (!request->sheet.empty() || !request->look.empty()) {
            std::expected<std::unique_ptr<render::Renderer>, std::string> made = render::Renderer::create({});
            if (made) renderer = std::move(*made);
            else std::printf("The 3D view's pictures are left out of the sheet: %s\n", made.error().c_str());
        }
        std::vector<Ending> endings;
        for (const std::string& named : request->garments) {
            const std::expected<Garment, std::string> garment = garmentFrom(named);
            if (!garment) {
                std::fprintf(stderr, "%s\n", garment.error().c_str());
                return 2;
            }
            for (const std::optional<double> particles : request->particles)
                for (const std::optional<std::size_t> ready : request->fabrics)
                    for (const std::optional<double> thickness : request->thickness)
                        for (const std::optional<double> value : request->values) endings.push_back(drape(*request, *garment, particles, ready, thickness, value, csv, renderer.get()));
        }
        printEndings(endings, request->crossings);
        if (!request->sheet.empty()) {
            const std::optional<std::filesystem::path> beside = request->beside.empty() ? std::nullopt : std::optional<std::filesystem::path>(request->beside);
            if (const std::optional<std::string> problem = probes::write(sheetOf(*request, endings), request->sheet, beside)) {
                std::fprintf(stderr, "%s\n", problem->c_str());
                return 2;
            }
            std::printf("\nThe sheet: %s\n", (std::filesystem::absolute(request->sheet) / "sheet.html").string().c_str());
            if (renderer) std::printf("The 3D view's pictures of each case are in it and beside it, %zu a case.\n", request->views.size());
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 2;
    }
}
