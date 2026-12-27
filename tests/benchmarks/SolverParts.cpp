// How long each part of one step of the cloth takes, each run by itself from the same moment of a drape, so that a
// change of one part is measured in seconds. The moments (a garment while it is sewn, and worn) are draped once and
// kept in a folder, with the times and what each part did to the cloth: the next run says what has changed.
//
//   twintailor_solver_parts out/parts                    samples 8, 11 and 13
//   twintailor_solver_parts out/parts 11 --only stitches
//   twintailor_solver_parts out/parts --keep             from now on compare with this run
//
// "memory" is how often a part asks for memory in a step, after it has run once.
//
// The parts are the functions Solver::step calls. Run one after another they must be a step to the last bit: the
// program looks at that too, and fails if they are not.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Avatar.h"
#include "Memory.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "Spread.h"
#include "xpbd/Solver.h"

namespace {

// How often memory is asked for, by any thread: a step should not.
std::atomic<long> asked = 0;

}  // namespace
void* operator new(std::size_t size) {
    ++asked;
    if (void* at = std::malloc(size == 0 ? 1 : size)) {
        return at;
    }
    throw std::bad_alloc();
}
// NOLINTBEGIN(readability-inconsistent-declaration-parameter-name): what is freed is named _Block by Windows
void operator delete(void* at) noexcept { giveBack(at); }
void operator delete(void* at,
                     std::size_t) noexcept {
    giveBack(at);
}
// NOLINTEND(readability-inconsistent-declaration-parameter-name)

namespace twintailor::sim::xpbd {

struct SolverParts {
    using Now = Solver::Now;
    using Work = std::function<void(Solver&, const Now&)>;
    enum class Changes : uint8_t { Places, Speeds, Room, Nothing };  // what of the cloth a part changes
    struct Part {
        std::string name;
        Work work;
        Changes changes = Changes::Places;
        std::function<bool(const Solver&, const Now&, int sub)> when = [](const Solver&, const Now&, int) { return true; };
    };

    using OnPiece = std::function<void(Solver&, std::size_t piece, const Now&)>;
    static Work onStrips(OnPiece work) {
        return [work = std::move(work)](Solver& s, const Now& now) {
            s.onEach(s.m_strips, [&](std::size_t piece, auto&) { work(s, piece, now); });
        };
    }
    static Work onBorders(OnPiece work) {
        return [work = std::move(work)](Solver& s, const Now& now) {
            s.onEach(s.m_borders, [&](std::size_t piece, auto&) { work(s, piece, now); });
        };
    }

    // In the order of Solver::step.
    static std::vector<Part> all() {
        const Work body = onStrips(
            [](Solver& s, std::size_t p, const Now& now) { s.restOnBody(s.m_pieces[p].particles, now.field, now.nearing, now.standing); });
        const OnPiece flat = [](Solver& s, std::size_t p, const Now&) { s.keepFlat(p); };
        const OnPiece lengths = [](Solver& s, std::size_t p, const Now&) { s.keepShape(p); };
        const OnPiece folds = [](Solver& s, std::size_t p, const Now&) { s.keepFolds(p); };
        const auto isOld = std::make_shared<bool>(false);  // asked once: the first part of a search changes the answer
        const auto old = [isOld](const Solver&, const Now&, int sub) { return sub % 3 == 0 && *isOld; };
        const auto third = [](const Solver&, const Now&, int sub) { return sub % 3 == 0; };
        const Work stay = [](Solver& s, const Now&) {
            s.joinPlaces();
            s.m_contact.keepInRoom(s.m_cloth, s.m_joined, s.m_joinedEnds);
        };
        const Work hold = [](Solver& s, const Now& now) { s.pullStitches(Solver::Pull::Hold, now); };
        const Work last = [](Solver& s, const Now& now) { s.pullStitches(Solver::Pull::HoldWhatMet, now); };
        const Work apart = [](Solver& s, const Now&) { s.pushApart(); };
        const Work right = [](Solver& s, const Now&) { s.putOnRightSides(); };
        const Work skin = [](Solver& s, const Now&) { s.keepToPlanes(); };
        const auto planes = [](const Solver&, const Now& now, int) { return now.field != nullptr; };
        const auto isLifted = std::make_shared<bool>(false);
        const Work leaders = [](Solver& s, const Now&) { s.lookAtLeaders(); };
        const Work lift = [isLifted](Solver& s, const Now&) { *isLifted = s.liftOffSkin(); };
        const Work back = [](Solver& s, const Now&) { s.putBack(); };
        const auto lifted = [isLifted](const Solver&, const Now& now, int) { return now.field != nullptr && *isLifted; };
        return {
            {"wrong sides of garments", [](Solver& s, const Now&) { s.markWrongSides(); }, Changes::Nothing, third},
            {"held up for seams",
             [](Solver& s, const Now&) {
                 for (uint32_t panel = 0; panel < s.m_cloth.heldUp.size(); ++panel) {
                     s.m_cloth.heldUp[panel] = s.isHeldUp(panel) ? 1 : 0;
                 }
             },
             Changes::Nothing, third},
            {"search: is it old",
             [isOld](Solver& s, const Now& now) { *isOld = s.m_contact.isOld(s.m_cloth, now.touching, now.untilNext); }, Changes::Nothing,
             third},
            {"search: boxes", [](Solver& s, const Now&) { s.m_contact.enclose(s.m_cloth); }, Changes::Nothing, old},
            {"search: pairs", [](Solver& s, const Now& now) { s.m_contact.find(s.m_cloth, now.reach, now.touching); }, Changes::Nothing,
             old},
            {"search: order", [](Solver& s, const Now& now) { s.m_contact.list(s.m_cloth, now.reach); }, Changes::Nothing, old},
            {"untangle",
             [](Solver& s, const Now& now) {
                 s.m_contact.findCrossings(s.m_cloth);
                 s.m_contact.moveOut(s.m_cloth, now.field, s.fromBody());
             },
             Changes::Places, third},
            {"near what is through, anew", [](Solver& s, const Now&) { s.findNearThrough(true); }, Changes::Nothing,
             [](const Solver&, const Now&, int sub) { return sub == 0; }},
            {"near what is through", [](Solver& s, const Now&) { s.findNearThrough(false); }, Changes::Nothing,
             [](const Solver&, const Now&, int sub) { return sub > 0 && sub % 3 == 0; }},
            {"search: room", [](Solver& s, const Now& now) { s.m_contact.measureRoom(s.m_cloth, now.touching); }, Changes::Room, third},
            {"planes on the skin", [](Solver& s, const Now& now) { s.findPlanes(now); }, Changes::Nothing,
             [](const Solver&, const Now& now, int sub) { return sub % 3 == 0 && now.field; }},
            {"speed near cloth that is through", [](Solver& s, const Now&) { s.noteSpeedNearThrough(); }, Changes::Nothing},
            {"move", onStrips([](Solver& s, std::size_t p, const Now& now) { s.moveFreely(p, now); })},
            {"bends", onStrips(flat)},
            {"lengths", onStrips(lengths)},
            {"folds", onStrips(folds)},
            {"bends, borders", onBorders(flat)},
            {"lengths, borders", onBorders(lengths)},
            {"folds, borders", onBorders(folds)},
            {"folds of seams", [](Solver& s, const Now&) { s.keepFoldsOfSeams(); }},
            {"stitches: front", [](Solver& s, const Now&) { s.findFront(); }},
            {"stitches", [](Solver& s, const Now& now) { s.pullStitches(Solver::Pull::DrawIn, now); }},
            {"layers in order", [](Solver& s, const Now&) { s.keepLayersInOrder(false); }, Changes::Places,
             [](const Solver&, const Now&, int sub) { return sub > 0; }},
            {"layers in order, all", [](Solver& s, const Now&) { s.keepLayersInOrder(true); }, Changes::Places,
             [](const Solver&, const Now&, int sub) { return sub == 0; }},
            {"stay in room", stay},
            {"lifted off the skin", lift, Changes::Places, planes},
            {"cloth off cloth", apart},
            {"right sides of garments", right},
            {"put back", back, Changes::Places, lifted},
            {"off the skin", skin, Changes::Places, planes},
            {"stitches after that", last},
            {"led through the body", leaders, Changes::Nothing},
            {"body", body},
            {"lengths again", onStrips(lengths)},
            {"lengths again, borders", onBorders(lengths)},
            {"stitches again", hold},
            {"stay in room again", stay},
            {"lifted off the skin again", lift, Changes::Places, planes},
            {"cloth off cloth again", apart},
            {"right sides of garments again", right},
            {"put back again", back, Changes::Places, lifted},
            {"off the skin again", skin, Changes::Places, planes},
            {"stitches again after that", last},
            {"led through the body again", leaders, Changes::Nothing},
            {"body again", body},
            {"friction", onStrips([](Solver& s, std::size_t p, const Now&) { s.holdBack(s.m_pieces[p].particles); })},
            {"speed", onStrips([](Solver& s, std::size_t p, const Now& now) { s.takeSpeed(p, now); }), Changes::Speeds},
            {"no speed from putting layers in order", [](Solver& s, const Now& now) { s.takeSpeedOfOrder(now.h); }, Changes::Speeds},
            {"bounce", [](Solver& s, const Now& now) { s.m_contact.takeBounce(s.m_cloth, now.h); }, Changes::Speeds},
            {"tangles as one", [](Solver& s, const Now&) { s.m_contact.moveTanglesAsOne(s.m_cloth); }, Changes::Speeds},
            {"loose cloth goes on",
             [](Solver& s, const Now& now) { s.m_contact.keepGoing(s.m_cloth, std::max(0.0, 1.0 - s.m_behaviour.airDrag * now.h)); },
             Changes::Speeds},
            {"slow bending", onStrips([](Solver& s, std::size_t p, const Now&) {
                 if (!s.isSewn(p)) {
                     s.slowBending(p);
                 }
             }),
             Changes::Speeds},
            {"slow bending, borders", onBorders([](Solver& s, std::size_t p, const Now&) {
                 if (!s.isSewn(p)) {
                     s.slowBending(p);
                 }
             }),
             Changes::Speeds},
            {"no speed from moving cloth out", [](Solver& s, const Now& now) { s.gainNoSpeedNearThrough(now); }, Changes::Speeds},
            {"joined seams", [](Solver& s, const Now&) { s.joinPlaces(); }},
            {"joined seams, speed", [](Solver& s, const Now&) { s.joinSpeeds(); }, Changes::Speeds},
            {"keep from turning", [](Solver& s, const Now&) { s.keepFromTurning(); }, Changes::Speeds,
             [](const Solver& s, const Now&, int) { return s.sewing(); }},
        };
    }

    static std::vector<double> resultOf(const Solver& s,
                                        Changes changes) {
        if (changes == Changes::Nothing) {
            return {};
        }
        if (changes == Changes::Room) {
            return s.m_contact.m_room;
        }
        std::vector<double> numbers;
        for (const Vec3& v : changes == Changes::Speeds ? s.m_cloth.speed : s.m_cloth.at) {
            numbers.insert(numbers.end(), {v.x, v.y, v.z});
        }
        return numbers;
    }

    struct Measured {
        std::string name;
        double once = 0.0;  // ms
        int times = 0;      // a step
        int sub = 0;        // the sub-step it was timed in
        long asks = 0;      // for memory, once it has run before
        std::vector<double> result{};
    };

    static void time(Measured& here,
                     const Solver& moment,
                     const Now& now,
                     const Work& work,
                     int runs) {
        Solver scratch = moment;
        const CoresAwake awake;  // as in a step
        double least = 1e300;
        for (int run = 0; run < runs; ++run) {
            scratch = moment;
            const long before = asked;
            const auto from = std::chrono::steady_clock::now();
            work(scratch, now);
            least = std::min(least, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
            here.asks = asked - before;
        }
        here.once = least;
    }

    // How often a whole step asks for memory, once the cloth runs.
    static long asksOf(Solver solver,
                       const Body& body) {
        for (int step = 0; step < 5; ++step) {
            solver.step(body);
        }
        const long before = asked;
        solver.step(body);
        return asked - before;
    }

    // Goes through a step part by part, and times each where it comes halfway through the sub-steps, or the first time
    // after that (a search), or, if it comes only before, at the start. Empty if the parts are not what a step does.
    static std::optional<std::vector<Measured>> measure(Solver solver,
                                                        const Body& body,
                                                        std::string_view only,
                                                        int runs) {
        Solver whole = solver;
        whole.step(body);
        const std::vector<Part> parts = all();
        std::vector<Measured> found(parts.size());
        const Now now = solver.startStep(body);
        const int halfway = solver.m_substeps / 6 * 3;
        for (int sub = 0; sub < solver.m_substeps; ++sub) {
            for (std::size_t p = 0; p < parts.size(); ++p) {
                const Part& part = parts[p];
                if (!part.when(solver, now, sub)) {
                    continue;
                }
                Measured& here = found[p];
                here.name = part.name;
                ++here.times;
                const bool timed = (here.times == 1 || sub == halfway || (sub > halfway && here.sub < halfway)) &&
                                   (only.empty() || part.name.contains(only));
                if (timed) {
                    here.sub = sub;
                    time(here, solver, now, part.work, runs);
                }
                part.work(solver, now);
                if (timed) {
                    here.result = resultOf(solver, part.changes);
                }
            }
        }
        if (resultOf(whole, Changes::Places) != resultOf(solver, Changes::Places) ||
            resultOf(whole, Changes::Speeds) != resultOf(solver, Changes::Speeds)) {
            return std::nullopt;
        }
        std::erase_if(found, [](const Measured& m) { return m.once == 0.0; });
        return found;
    }

    // A moment of a drape: what a solver made anew does not know.
    static void write(std::ofstream& out,
                      const Solver& s) {
        const auto put = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof value); };
        for (std::size_t i = 0; i < s.m_cloth.at.size(); ++i) {
            put(s.m_cloth.at[i]), put(s.m_cloth.speed[i]), put(s.m_cloth.draped[i]);
        }
        for (const Solver::Thread& thread : s.m_threads) {
            put(thread.left);
        }
        for (std::size_t p = 0; p < s.m_drawnInAt.size(); ++p) {
            put(s.m_cloth.beingSewn[p]), put(s.m_nearlyShut[p]), put(s.m_drawnInAt[p]);
        }
        put(s.m_time);
        put(s.m_cloth.worn.size());
        for (const signed char way : s.m_cloth.worn) {
            put(way);
        }
        for (const double way : s.m_cloth.facesOut) {
            put(way);
        }
    }
    static bool read(std::ifstream& in,
                     Solver& s) {
        const auto get = [&](auto& value) { in.read(reinterpret_cast<char*>(&value), sizeof value); };
        for (std::size_t i = 0; i < s.m_cloth.at.size(); ++i) {
            get(s.m_cloth.at[i]), get(s.m_cloth.speed[i]), get(s.m_cloth.draped[i]);
        }
        for (Solver::Thread& thread : s.m_threads) {
            get(thread.left);
        }
        for (std::size_t p = 0; p < s.m_drawnInAt.size(); ++p) {
            get(s.m_cloth.beingSewn[p]), get(s.m_nearlyShut[p]), get(s.m_drawnInAt[p]);
        }
        get(s.m_time);
        std::size_t worn = 0;
        get(worn);
        const std::size_t panels = s.m_firstOf.size();
        if (worn != 0 && worn != panels * panels) {
            return false;
        }
        s.m_cloth.worn.resize(worn);
        s.m_cloth.facesOut.resize(panels);
        for (signed char& way : s.m_cloth.worn) {
            get(way);
        }
        for (double& way : s.m_cloth.facesOut) {
            get(way);
        }
        s.show();
        return in.good() && in.peek() == std::ifstream::traits_type::eof();
    }
};

}  // namespace twintailor::sim::xpbd

namespace {

using namespace twintailor;
using sim::xpbd::Solver;
using sim::xpbd::SolverParts;
using Measured = SolverParts::Measured;

void save(const std::filesystem::path& path,
          const std::vector<Measured>& parts) {
    std::ofstream out(path, std::ios::binary);
    for (const Measured& part : parts) {
        out << part.name << '\n' << std::format("{} {} {}\n", part.once, part.times, part.result.size());
        out.write(reinterpret_cast<const char*>(part.result.data()), static_cast<std::streamsize>(part.result.size() * sizeof(double)));
        out << '\n';
    }
}

std::vector<Measured> load(const std::filesystem::path& path) {
    std::vector<Measured> parts;
    std::ifstream in(path, std::ios::binary);
    for (std::string name; std::getline(in, name);) {
        Measured part{.name = name};
        std::size_t count = 0;
        if (!(in >> part.once >> part.times >> count)) {
            break;
        }
        in.get();
        part.result.resize(count);
        in.read(reinterpret_cast<char*>(part.result.data()), static_cast<std::streamsize>(count * sizeof(double)));
        in.get();
        parts.push_back(std::move(part));
    }
    return parts;
}

void print(const std::vector<Measured>& parts,
           const std::vector<Measured>& before) {
    std::printf("  %-24s %9s %6s %7s %10s %10s %7s  %s\n", "part", "once, us", "times", "memory", "ms a step", "before", "", "what it did");
    double all = 0.0;
    double allBefore = 0.0;
    double search = 0.0;
    double searchBefore = 0.0;
    long asks = 0;
    for (const Measured& part : parts) {
        const double now = part.once * part.times;
        all += now;
        if (part.name.starts_with("search: ")) {
            search += now;
        }
        asks += part.asks * part.times;
        const auto old = std::ranges::find(before, part.name, &Measured::name);
        std::string against;
        if (old != before.end()) {
            const double then = old->once * old->times;
            allBefore += then;
            if (part.name.starts_with("search: ")) {
                searchBefore += then;
            }
            double furthest = 0.0;
            if (old->result.size() == part.result.size()) {
                for (std::size_t i = 0; i < part.result.size(); ++i) {
                    furthest = std::max(furthest, std::abs(part.result[i] - old->result[i]));
                }
            }
            against = std::format("{:10.2f} {:6.0f}%  {}", then, then > 0.0 ? 100.0 * now / then : 100.0,
                                  part.result.empty()                        ? ""
                                  : old->result.size() != part.result.size() ? "another cloth"
                                  : furthest == 0.0                          ? "the same"
                                                                             : std::format("differs by up to {:.2g}", furthest));
        }
        std::printf("  %-24s %9.1f %6d %7ld %10.2f %s\n", part.name.c_str(), part.once * 1000.0, part.times, part.asks * part.times, now,
                    against.c_str());
    }
    std::printf("  %-24s %9s %6s %7s %10.2f %s\n", "search, all its parts", "", "", "", search,
                searchBefore > 0.0 ? std::format("{:10.2f} {:6.0f}%", searchBefore, 100.0 * search / searchBefore).c_str() : "");
    std::printf("  %-24s %9s %6s %7ld %10.2f %s\n\n", "together", "", "", asks, all,
                before.empty() ? "" : std::format("{:10.2f} {:6.0f}%", allBefore, 100.0 * all / allBefore).c_str());
}

}  // namespace

int main(int argc,
         char** argv) {
    std::filesystem::path folder;
    std::vector<int> samples;
    std::string only;
    bool keep = false;
    int runs = 100;
    for (int i = 1; i < argc; ++i) {
        const std::string_view word = argv[i];
        if (word == "--keep") {
            keep = true;
        } else if (word == "--only" && i + 1 < argc) {
            only = argv[++i];
        } else if (word == "--runs" && i + 1 < argc) {
            runs = std::max(1, std::atoi(argv[++i]));
        } else if (folder.empty()) {
            folder = word;
        } else if (const int n = std::atoi(argv[i]); n >= 1 && std::cmp_less_equal(n, session::samples().size())) {
            samples.push_back(n);
        } else {
            return std::fprintf(stderr, "There is no sample %s.\n", argv[i]), 1;
        }
    }
    if (folder.empty()) {
        return std::fprintf(stderr, "Name a folder to keep the moments in: twintailor_solver_parts out/parts\n"), 1;
    }
    if (samples.empty()) {
        samples = {8, 11, 13};
    }
    std::filesystem::create_directories(folder);
    struct Moment {
        const char* name;
        int steps;
    };
    for (const int sample : samples) {
        const Document doc = session::samples()[static_cast<std::size_t>(sample - 1)].build();
        const sim::ClothMesh mesh = sim::meshOf(doc, evaluate(doc));
        const sim::Placement arranged = sim::arranged(doc, mesh);
        auto lap = [from = std::chrono::steady_clock::now()]() mutable {
            const auto now = std::chrono::steady_clock::now();
            return std::chrono::duration<double, std::milli>(now - std::exchange(from, now)).count();
        };
        (void)project::avatar();  // read once, and not counted
        lap();
        const Solver fresh(mesh, sim::Drape{.at = arranged}, {});
        const double made = lap();
        Solver first = fresh;
        lap();
        first.step(project::avatar());
        const double step = lap();
        first.step(project::avatar());
        std::printf("%s: made in %.0f ms, its first step %.0f ms, its second %.0f ms\n",
                    std::string(session::samples()[static_cast<std::size_t>(sample - 1)].name).c_str(), made, step, lap());
        std::optional<Solver> draped;  // made only if a moment is not in the folder
        int steps = 0;
        for (const Moment& moment : {Moment{"being sewn", 30}, Moment{"worn", 240}}) {
            const std::string name = std::format("{}-{}", sample, moment.steps);
            Solver solver = fresh;
            std::ifstream in(folder / (name + ".moment"), std::ios::binary);
            if (!in.is_open()) {
                if (!draped) {
                    draped = fresh;
                }
                for (; steps < moment.steps; ++steps) {
                    draped->step(project::avatar());
                }
                std::ofstream out(folder / (name + ".moment"), std::ios::binary);
                SolverParts::write(out, *draped);
                out.close();
                in.open(folder / (name + ".moment"), std::ios::binary);
            }
            if (!SolverParts::read(in, solver)) {
                return std::fprintf(stderr, "%s.moment is of another cloth. Name another folder.\n", name.c_str()), 1;
            }
            solver.step(project::avatar());  // what the search keeps is there from the step before
            const std::optional<std::vector<Measured>> parts = SolverParts::measure(solver, project::avatar(), only, runs);
            if (!parts) {
                return std::fprintf(stderr, "The parts are not what Solver::step does: bring SolverParts::all up to date.\n"), 1;
            }
            const std::vector<Measured> before = load(folder / (name + ".parts"));
            std::printf("%s, %s after %.1f s, %zu particles; a step asks for memory %ld times\n",
                        std::string(session::samples()[static_cast<std::size_t>(sample - 1)].name).c_str(), moment.name,
                        moment.steps / 60.0, solver.lastStep().particles, SolverParts::asksOf(solver, project::avatar()));
            print(*parts, before);
            // Known only once a part has run before: the first time its lists may grow.
            if (runs > 1) {
                for (const Measured& part : *parts) {
                    if (part.asks > 0) {
                        return std::fprintf(stderr, "\"%s\" asks for memory each time. It runs in every step: let it keep what it needs.\n",
                                            part.name.c_str()),
                               1;
                    }
                }
            }
            if (only.empty() && (keep || before.empty())) {
                save(folder / (name + ".parts"), *parts);
            }
        }
    }
    return 0;
}
