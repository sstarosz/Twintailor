// What a step of the cloth costs on one core, and how much of it more cores can share: for comparing two versions of the
// solver, also on a machine that is busy or has other cores than the one the program is meant for.
//
//   twintailor_step_cost out/cost --name main             (of main)
//   twintailor_step_cost out/cost --name mine             (of the branch; then both again, in turn, as often as wanted)
//   twintailor_step_cost out/cost --name mine --beside main --runs 0
//   twintailor_step_cost out/cost 9 --particles 1 --moment worn --cores 8 --parts
//
// Without numbers of samples it takes 9, 11, 15 and 0, which is four plain sheets. --parts names each part of the step.
//
// The same steps are made from the same places again and again. They give the same cloth, by the same pieces of work in the
// same order, so each piece can be timed by itself and the least time of each kept: what else runs on the machine then falls
// out piece by piece, where whole steps would each have been disturbed somewhere. Every run of the program adds to what its
// name has in the folder.
//
// The pieces are run one after another on one core, cut as they would be for a machine of so many cores. How long the step
// takes there is worked out by dealing them out as the workers do. That leaves out what cores do to each other: waking up,
// and waiting for memory. For this machine's own cores the step is timed as it is too, so that one sees how much that is.
//
// --counted only makes the steps, on one thread, for a program that counts what they do (docs/benchmarks.md).

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "Avatar.h"
#include "Kept.h"
#include "Spread.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace {

using Clock = std::chrono::steady_clock;
float microseconds(Clock::duration time) { return std::chrono::duration<float, std::micro>(time).count(); }

unsigned coresToActFor = 0;  // 0: this machine's own

}  // namespace

// The library asks the standard library how many cores there are. Where that answer can be replaced, as in GCC's, the pieces
// are cut for any number of them.
#if defined(__GLIBCXX__) && defined(__linux__)
#include <unistd.h>
constexpr bool actsForOthers = true;
unsigned std::thread::hardware_concurrency() noexcept {
    return coresToActFor != 0 ? coresToActFor : static_cast<unsigned>(sysconf(_SC_NPROCESSORS_ONLN));
}
#else
constexpr bool actsForOthers = false;
#endif

namespace twintailor::sim {

// The library's own spreadOverWorkers, which CMakeLists.txt compiles into this program by this name.
void spreadOverTheLibrarysWorkers(std::size_t count,
                                  void (*call)(const void*, std::size_t),
                                  const void* work,
                                  WhenBusy whenBusy);

namespace {

using PartTimes = std::array<double, stepParts>;

// One call of spread(), and what came before it on the one core since the call before.
struct Round {
    float before = 0.0F;  // microseconds
    float whole = 0.0F;   // as it took, on however many cores
    uint32_t pieces = 0;
};
// Some steps, timed piece by piece. The last round is what came after the last call, and has no pieces.
struct Timed {
    std::vector<Round> rounds;
    std::vector<float> pieces;     // microseconds, of all rounds
    std::vector<PartTimes> parts;  // milliseconds: what the step put down to each part between this round and the one before
    void empty() { rounds.clear(), pieces.clear(), parts.clear(); }
};

struct Recorder {
    Timed* to = nullptr;  // none: nothing is timed
    const Cloth* cloth = nullptr;
    bool oneAfterAnother = false;
    bool lastFirst = false;
    Clock::time_point since{};
    std::thread::id caller{};
    PartTimes before{};

    void endRound(Clock::time_point began,
                  uint32_t pieces) {
        const Clock::time_point now = Clock::now();
        PartTimes& by = to->parts.emplace_back(cloth->lastStep().milliseconds);  // nothing is put down during a round
        for (std::size_t k = 0; k < stepParts; ++k) {
            by[k] -= std::exchange(before[k], by[k]);
        }
        to->rounds.push_back({.before = microseconds(began - since), .whole = microseconds(now - began), .pieces = pieces});
        since = Clock::now();
    }
} recorder;

struct TimedWork {
    void (*call)(const void*,
                 std::size_t);
    const void* work;
    float* times;
    static void one(const void* given,
                    std::size_t i) {
        const auto& self = *static_cast<const TimedWork*>(given);
        const Clock::time_point from = Clock::now();
        self.call(self.work, i);
        self.times[i] = microseconds(Clock::now() - from);
    }
};

}  // namespace

// Takes the library's place: every spread() comes here.
void spreadOverWorkers(std::size_t count,
                       void (*call)(const void*, std::size_t),
                       const void* work,
                       WhenBusy whenBusy) {
    const bool timed = recorder.to != nullptr && std::this_thread::get_id() == recorder.caller;
    if (!timed) {
        if (recorder.lastFirst) {
            for (std::size_t i = count; i-- > 0;) {
                call(work, i);
            }
        } else if (recorder.oneAfterAnother) {
            for (std::size_t i = 0; i < count; ++i) {
                call(work, i);
            }
        } else {
            spreadOverTheLibrarysWorkers(count, call, work, whenBusy);
        }
        return;
    }
    const Clock::time_point began = Clock::now();
    Timed* const to = std::exchange(recorder.to, nullptr);  // a spread() inside a piece is part of the piece
    const std::size_t first = to->pieces.size();
    to->pieces.resize(first + count);
    const TimedWork one{.call = call, .work = work, .times = to->pieces.data() + first};
    if (recorder.oneAfterAnother) {
        for (std::size_t i = 0; i < count; ++i) {
            TimedWork::one(&one, i);
        }
    } else {
        spreadOverTheLibrarysWorkers(count, &TimedWork::one, &one, whenBusy);
    }
    recorder.to = to;
    recorder.endRound(began, static_cast<uint32_t>(count));
}

}  // namespace twintailor::sim

namespace {

using namespace twintailor;
using namespace twintailor::sim;

struct Scene {
    std::string name;
    Document doc;
    bool onAvatar = true;
};

// Four sheets that fall flat onto each other and the floor: plain, loose, fast cloth, which no garment is.
Scene fallingSheets() {
    Scene scene{.name = "Four sheets falling", .doc = {}, .onAvatar = false};
    for (int k = 0; k < 4; ++k) {
        const PanelId sheet = scene.doc.add(Panel{.name = "sheet"});
        scene.doc.add(sheet, Rect{.width = 50_cm, .height = 50_cm});
        scene.doc.arrange(sheet, Arrangement{.placed = true, .at = {2.0 * k, 10.0 + 4.0 * k, 0.0}, .turn = 10.0 * k, .tilt = 90});
    }
    return scene;
}

// A moment to time the steps after, `steps` after Play. What the solver keeps from step to step is not in the folder, so
// that every version starts from the same places: `warmUp` steps, which are not timed, bring it back.
struct Moment {
    std::string_view name;
    int steps;
    int warmUp;
    int timed;
};
constexpr std::array moments{Moment{"first step after Play", 0, 0, 1}, Moment{"being sewn", 30, 2, 3}, Moment{"worn", 240, 2, 3}};

// Where the cloth is at a moment, for the versions that come after.
struct Places {
    Placement at;
    double time = 0.0;
    bool sewing = false;
    std::vector<uint32_t> draped;
};
void write(const std::filesystem::path& path,
           const ClothMesh& mesh,
           const Cloth& cloth) {
    std::ofstream out(path, std::ios::binary);
    keeping::write(out, cloth.time());
    keeping::write(out, cloth.sewing());
    keeping::writeAll(out, cloth.draped());
    keeping::writePlaces(out, mesh, cloth.positions());
}
std::optional<Places> read(const std::filesystem::path& path,
                           const ClothMesh& mesh) {
    std::ifstream in(path, std::ios::binary);
    Places places;
    if (!keeping::read(in, places.time) || !keeping::read(in, places.sewing) || !keeping::readAll(in, places.draped)) {
        return std::nullopt;
    }
    std::optional<Placement> at = keeping::readPlaces(in, mesh);
    if (!at) {
        return std::nullopt;
    }
    places.at = std::move(*at);
    return places;
}

// The least each round and piece took so far, and how long the steps took as a whole.
struct Kept {
    Timed least;
    std::vector<double> wholes;  // ms a step, one for each run
    std::uint64_t where = 0;     // where the cloth is afterwards, in one number
    std::uint64_t pairs = 0;     // of near cloth, and
    std::uint64_t substeps = 0;  // both of the last step
};

// False if the run was not of the same pieces: then the least of each means nothing.
bool keep(Kept& kept,
          const Timed& run,
          double whole) {
    kept.wholes.push_back(whole);
    if (kept.wholes.size() == 1) {
        kept.least = run;
        return true;
    }
    if (!std::ranges::equal(kept.least.rounds, run.rounds, {}, &Round::pieces, &Round::pieces)) {
        return false;
    }
    for (std::size_t r = 0; r < run.rounds.size(); ++r) {
        kept.least.rounds[r].before = std::min(kept.least.rounds[r].before, run.rounds[r].before);
        kept.least.rounds[r].whole = std::min(kept.least.rounds[r].whole, run.rounds[r].whole);
        for (std::size_t k = 0; k < stepParts; ++k) {
            kept.least.parts[r][k] = std::min(kept.least.parts[r][k], run.parts[r][k]);
        }
    }
    for (std::size_t i = 0; i < run.pieces.size(); ++i) {
        kept.least.pieces[i] = std::min(kept.least.pieces[i], run.pieces[i]);
    }
    return true;
}

std::uint64_t whereIs(const Cloth& cloth) {
    std::uint64_t all = 14695981039346656037ULL;
    for (const std::vector<Vec3>& panel : cloth.positions()) {
        for (const Vec3& at : panel) {
            for (const double x : {at.x, at.y, at.z}) {
                all = (all ^ std::bit_cast<std::uint64_t>(x)) * 1099511628211ULL;
            }
        }
    }
    return all;
}

// `run` is given only to keep its memory from run to run: growing would be timed.
bool time(Kept& kept,
          Timed& run,
          const Cloth& start,
          const Moment& moment,
          const Body& body,
          bool oneAfterAnother) {
    Cloth cloth = start;
    recorder = {.cloth = &cloth, .oneAfterAnother = oneAfterAnother, .caller = std::this_thread::get_id()};
    for (int k = 0; k < moment.warmUp; ++k) {
        cloth.step(body);
    }
    run.empty();
    const Clock::time_point from = Clock::now();
    for (int k = 0; k < moment.timed; ++k) {
        recorder.to = &run;
        recorder.before = {};
        recorder.since = Clock::now();
        cloth.step(body);
        recorder.endRound(Clock::now(), 0);
        recorder.to = nullptr;
    }
    const double whole = microseconds(Clock::now() - from) / 1000.0 / moment.timed;
    recorder = {};
    const std::uint64_t where = whereIs(cloth);
    if (kept.wholes.empty()) {
        kept.where = where, kept.pairs = cloth.lastStep().pairsLookedAt,
        kept.substeps = static_cast<std::uint64_t>(cloth.lastStep().substeps);
    }
    return keep(kept, run, whole) && where == kept.where;
}

// Where the cloth is after the same steps with the pieces worked on in the other order. Pieces that share nothing give the
// same cloth in any order; two that do would, on two cores, give another cloth now and then.
std::uint64_t backwards(const Cloth& start,
                        const Moment& moment,
                        const Body& body) {
    Cloth cloth = start;
    recorder = {.lastFirst = true};
    for (int k = 0; k < moment.warmUp + moment.timed; ++k) {
        cloth.step(body);
    }
    recorder = {};
    return whereIs(cloth);
}

std::size_t threadsOf(unsigned cores) { return cores > 2 ? cores - 1 : 1; }  // as threadsToUse()

// How long the pieces take on so many threads, each taking the next piece as it finishes one.
double dealtOut(std::span<const float> pieces,
                std::size_t threads) {
    if (threads <= 1 || pieces.size() <= 1) {
        return std::accumulate(pieces.begin(), pieces.end(), 0.0);
    }
    std::priority_queue<double, std::vector<double>, std::greater<>> free;
    for (std::size_t k = 0; k < threads; ++k) {
        free.push(0.0);
    }
    double end = 0.0;
    for (const float piece : pieces) {
        const double done = free.top() + piece;
        free.pop();
        free.push(done);
        end = std::max(end, done);
    }
    return end;
}

// Milliseconds a step, by part.
struct Cost {
    PartTimes parts{};
    double alone = 0.0;   // of it, what only one core works on
    double pieces = 0.0;  // the pieces' work, on all cores together
    double rounds = 0.0;  // how many a step
    double whole() const { return std::accumulate(parts.begin(), parts.end(), 0.0); }
};

// The parts of a step that Solver::onEach shares out by pieces of the cloth, several in one round.
constexpr bool byPieces(std::size_t part) {
    constexpr std::array those{StepPart::Move,     StepPart::Bends, StepPart::Edges,      StepPart::Folds,
                               StepPart::Friction, StepPart::Speed, StepPart::SlowBending};
    return std::ranges::contains(those, static_cast<StepPart>(part));
}

// Adds up the rounds. The solver puts its time down to its parts now and then, between rounds: what has passed until then is
// divided as it says, and what has passed since its last word waits for the next.
Cost costOf(const Kept& kept,
            int steps,
            std::size_t threads,
            bool asItTook) {
    Cost cost;
    double shared = 0.0;
    double sharedHere = 0.0;
    double alone = 0.0;  // ms that wait: rounds, as they are dealt out and as they were timed, and one core's work
    std::size_t first = 0;
    for (std::size_t r = 0; r < kept.least.rounds.size(); ++r) {
        const Round& round = kept.least.rounds[r];
        const PartTimes& said = kept.least.parts[r];
        alone += round.before / 1000.0;
        cost.alone += round.before / 1000.0 / steps;
        double all = 0.0;
        double ofPieces = 0.0;
        for (std::size_t k = 0; k < stepParts; ++k) {
            all += said[k], ofPieces += byPieces(k) ? said[k] : 0.0;
        }
        if (all > 0.0) {
            const double later = std::clamp(sharedHere + alone - all, 0.0, static_cast<double>(round.before) / 1000.0);
            const double now = alone - later;
            const bool apart = ofPieces > 0.0 && ofPieces < all;
            for (std::size_t k = 0; k < stepParts; ++k) {
                cost.parts[k] += (apart ? (byPieces(k) ? shared * said[k] / ofPieces : now * said[k] / (all - ofPieces))
                                        : (shared + now) * said[k] / all) /
                                 steps;
            }
            shared = sharedHere = 0.0;
            alone = later;
        }
        const std::span<const float> pieces(kept.least.pieces.data() + first, round.pieces);
        first += round.pieces;
        if (round.pieces == 0) {
            continue;
        }
        cost.pieces += std::accumulate(pieces.begin(), pieces.end(), 0.0) / 1000.0 / steps;
        cost.rounds += 1.0 / steps;
        shared += (asItTook ? static_cast<double>(round.whole) : dealtOut(pieces, threads)) / 1000.0;
        sharedHere += round.whole / 1000.0;
    }
    cost.parts[static_cast<std::size_t>(StepPart::Seams)] += (shared + alone) / steps;
    return cost;
}

// By "scene, moment" and then the cores the pieces were cut for; 0: as it took on this machine.
using Costs = std::map<std::string, std::map<unsigned, Kept>>;
struct File {
    unsigned cores = 0;  // of the machine
    Costs costs;
};

constexpr std::uint64_t format = 1;
void write(const std::filesystem::path& path,
           const File& file) {
    std::ofstream out(path, std::ios::binary);
    keeping::write(out, format);
    keeping::write(out, file.cores);
    for (const auto& [name, ofCores] : file.costs) {
        for (const auto& [cores, kept] : ofCores) {
            keeping::writeAll(out, std::vector<char>(name.begin(), name.end()));
            keeping::write(out, cores), keeping::write(out, kept.where), keeping::write(out, kept.pairs),
                keeping::write(out, kept.substeps);
            keeping::writeAll(out, kept.wholes), keeping::writeAll(out, kept.least.rounds), keeping::writeAll(out, kept.least.pieces),
                keeping::writeAll(out, kept.least.parts);
        }
    }
}
std::optional<File> readCosts(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    File file;
    std::uint64_t written = 0;
    if (!keeping::read(in, written) || written != format || !keeping::read(in, file.cores)) {
        return std::nullopt;
    }
    for (std::vector<char> name; keeping::readAll(in, name);) {
        unsigned cores = 0;
        Kept kept;
        if (!keeping::read(in, cores) || !keeping::read(in, kept.where) || !keeping::read(in, kept.pairs) ||
            !keeping::read(in, kept.substeps) || !keeping::readAll(in, kept.wholes) || !keeping::readAll(in, kept.least.rounds) ||
            !keeping::readAll(in, kept.least.pieces) || !keeping::readAll(in, kept.least.parts)) {
            return std::nullopt;
        }
        file.costs[std::string(name.begin(), name.end())][cores] = std::move(kept);
    }
    return file;
}

double middleOf(std::vector<double> values) {
    std::ranges::sort(values);
    return values[values.size() / 2];
}

std::string against(double now,
                    double before) {
    return before > 0.0 ? std::format("{:+6.1f}%", 100.0 * (now / before - 1.0)) : std::string(7, ' ');
}

void print(const std::string& name,
           unsigned machine,
           const std::map<unsigned, Kept>& now,
           const std::map<unsigned, Kept>* before,
           int steps,
           bool byPart) {
    const Kept& any = now.begin()->second;
    std::printf("\n%s: %llu sub-steps, %llu pairs of near cloth%s\n", name.c_str(), static_cast<unsigned long long>(any.substeps),
                static_cast<unsigned long long>(any.pairs),
                !before                                      ? ""
                : before->begin()->second.where == any.where ? "; the cloth goes the same way in both"
                                                             : "; the cloth goes ANOTHER way than before");
    std::vector<std::pair<Cost, std::optional<Cost>>> columns;
    std::string head = std::format("  {:<24}", "ms a step");
    for (const auto& [cores, kept] : now) {
        const std::size_t threads = threadsOf(cores == 0 ? machine : cores);
        const bool asItTook = cores == 0;
        const Kept* const old = before && before->contains(cores) ? &before->at(cores) : nullptr;
        columns.emplace_back(costOf(kept, steps, threads, asItTook),
                             old ? std::optional(costOf(*old, steps, threads, asItTook)) : std::nullopt);
        head += std::format("{:>9}{}",
                            asItTook     ? "measured"
                            : cores == 1 ? "1 core"
                                         : std::format("{} cores", cores),
                            old ? "  change" : "");
    }
    std::printf("%s\n", head.c_str());
    const auto row = [&](std::string_view of, const auto& value) {
        std::string line = std::format("  {:<24}", of);
        for (const auto& [cost, old] : columns) {
            line += std::format("{:9.2f}{}", value(cost), old ? " " + against(value(cost), value(*old)) : "");
        }
        std::printf("%s\n", line.c_str());
    };
    if (!byPart) {
        for (const StepGroup& group : stepGroups) {
            row(group.name, [&](const Cost& cost) {
                double all = 0.0;
                for (std::size_t k = 0; k < stepParts; ++k) {
                    all += group.has(static_cast<StepPart>(k)) ? cost.parts[k] : 0.0;
                }
                return all;
            });
        }
        row("Start and end", [](const Cost& cost) {
            double all = 0.0;
            for (std::size_t k = 0; k < stepParts; ++k) {
                all += groupOf(static_cast<StepPart>(k)) ? 0.0 : cost.parts[k];
            }
            return all;
        });
    } else {
        for (std::size_t k = 0; k < stepParts; ++k) {
            const auto part = [&](const Cost& cost) { return cost.parts[k]; };
            if (std::ranges::any_of(columns, [&](const auto& column) { return part(column.first) >= 0.005; })) {
                row(nameOf(static_cast<StepPart>(k)), part);
            }
        }
    }
    row("the whole step", [](const Cost& cost) { return cost.whole(); });
    row("  of it on one core alone", [](const Cost& cost) { return cost.alone; });
    row("  pieces, all together", [](const Cost& cost) { return cost.pieces; });
    row("  times work is dealt out", [](const Cost& cost) { return cost.rounds; });
    if (const auto real = now.find(0); real != now.end()) {
        const auto modelled = now.find(machine);
        std::printf("  Whole steps here, %u cores: middle %.2f, least %.2f of %zu runs", machine, middleOf(real->second.wholes),
                    std::ranges::min(real->second.wholes), real->second.wholes.size());
        if (modelled != now.end()) {
            const Cost took = costOf(real->second, steps, threadsOf(machine), true);
            const Cost dealt = costOf(modelled->second, steps, threadsOf(machine), false);
            std::printf(". The pieces take %.2f times as long side by side as one after another", took.pieces / dealt.pieces);
        }
        std::printf(".\n");
    }
}

std::optional<unsigned> numberIn(std::string_view text) {
    unsigned number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

}  // namespace

int main(int argc,
         char** argv) {
    const unsigned machine = std::thread::hardware_concurrency();
    std::filesystem::path folder;
    std::string name = "now";
    std::string beside;
    std::vector<unsigned> samples;
    std::vector<unsigned> cores;
    unsigned runs = 5;
    std::optional<double> distance;
    bool byPart = false;
    bool counted = false;
    std::string only;
    for (int i = 1; i < argc; ++i) {
        const std::string_view word = argv[i];
        const bool more = i + 1 < argc;
        if (word == "--name" && more) {
            name = argv[++i];
        } else if (word == "--beside" && more) {
            beside = argv[++i];
        } else if (word == "--runs" && more && numberIn(argv[i + 1])) {
            runs = *numberIn(argv[++i]);
        } else if (word == "--parts") {
            byPart = true;
        } else if (word == "--counted") {
            counted = true;
        } else if (word == "--moment" && more) {
            only = argv[++i];
        } else if (word == "--particles" && more) {
            distance = std::atof(argv[++i]);
        } else if (word == "--cores" && more && numberIn(argv[i + 1]) && *numberIn(argv[i + 1]) > 0) {
            cores.push_back(*numberIn(argv[++i]));
        } else if (folder.empty() && !word.starts_with("--")) {
            folder = word;
        } else if (const std::optional<unsigned> n = numberIn(word); n && *n <= session::samples().size()) {
            samples.push_back(*n);
        } else {
            return std::fprintf(stderr, "%s is not understood. The first lines of StepCost.cpp say how to run it.\n", argv[i]), 1;
        }
    }
    if (folder.empty()) {
        return std::fprintf(stderr, "Name a folder to keep the times in: twintailor_step_cost out/cost\n"), 1;
    }
    if (samples.empty()) {
        samples = {0, 9, 11, 15};
    }
    if (cores.empty()) {
        cores = actsForOthers ? std::vector<unsigned>{1, 4, 8, 16} : std::vector<unsigned>{machine};
    }
    if (!std::ranges::contains(cores, machine)) {
        cores.push_back(machine);
    }
    if (!actsForOthers && cores.size() > 1) {
        return std::fprintf(stderr, "This build can only cut the work for the %u cores of this machine.\n", machine), 1;
    }
    std::filesystem::create_directories(folder);
    Timed run;

    const std::filesystem::path path = folder / (name + ".cost");
    File file = readCosts(path).value_or(File{});
    if (!file.costs.empty() && file.cores != machine) {
        return std::fprintf(stderr, "%s is of another machine. Give another --name.\n", path.string().c_str()), 1;
    }
    file.cores = machine;
    std::optional<File> before;
    if (!beside.empty()) {
        before = readCosts(folder / (beside + ".cost"));
        if (!before) {
            return std::fprintf(stderr, "There are no times of %s in the folder.\n", beside.c_str()), 1;
        }
    }

    for (const unsigned sample : samples) {
        Scene scene = sample == 0 ? fallingSheets()
                                  : Scene{.name = session::samples()[sample - 1].name, .doc = session::samples()[sample - 1].build()};
        if (distance) {
            for (const PanelId panel : scene.doc.panels()) {
                scene.doc.setParticleDistance(panel, distance);
            }
            scene.name += std::format(", {:g} cm", *distance);
        }
        const Body plain;
        const Body& body = scene.onAvatar ? project::avatar() : plain;
        const ClothMesh mesh = meshOf(scene.doc, evaluate(scene.doc));
        const Cloth fresh(mesh, arranged(scene.doc, mesh));
        std::optional<Cloth> draped;  // made only if a moment is not in the folder
        int steps = 0;
        for (const Moment& moment : moments) {
            if (!moment.name.contains(only)) {
                continue;
            }
            const std::string of = std::format("{}, {}", scene.name, moment.name);
            std::map<unsigned, Kept>& kept = file.costs[of];
            if (runs > 0) {
                Cloth start = fresh;
                if (moment.steps > 0) {
                    const std::filesystem::path at =
                        folder / std::format("{}{}-{}.places", sample, distance ? std::format("-{:g}cm", *distance) : "", moment.steps);
                    if (!std::filesystem::exists(at)) {
                        if (!draped) {
                            draped = fresh;
                        }
                        for (; steps < moment.steps; ++steps) {
                            draped->step(body);
                        }
                        write(at, mesh, *draped);
                    }
                    const std::optional<Places> places = read(at, mesh);
                    if (!places) {
                        return std::fprintf(stderr, "%s is of another cloth. Name another folder.\n", at.string().c_str()), 1;
                    }
                    start = Cloth::resumed(mesh, places->at, places->time, !places->sewing, places->draped);
                }
                if (counted) {  // by a program this one runs in: only the steps, all on this thread
                    coresToActFor = cores.front();
                    Kept once;
                    time(once, run, start, moment, body, true);
                    coresToActFor = 0;
                    std::printf("%s: %d steps made, their work cut for %u cores\n", of.c_str(), moment.warmUp + moment.timed,
                                cores.front());
                    continue;
                }
                for (unsigned again = 0; again < runs; ++again) {
                    // In turn, so that what the machine does for a while disturbs all alike.
                    bool same = time(kept[0], run, start, moment, body, false);
                    for (const unsigned n : cores) {
                        coresToActFor = n;
                        same = time(kept[n], run, start, moment, body, true) && same;
                        coresToActFor = 0;
                    }
                    // However many cores there are, and whoever does the work, the cloth goes the same way.
                    if (!std::ranges::all_of(kept, [&](const auto& one) { return one.second.where == kept.at(0).where; })) {
                        return std::fprintf(stderr, "%s: the cloth goes another way with other numbers of cores.\n", of.c_str()), 1;
                    }
                    if (!same) {
                        return std::fprintf(
                                   stderr,
                                   "%s: two runs were not the same work, or not the same cloth. If the program was built anew, give another --name.\n",
                                   of.c_str()),
                               1;
                    }
                }
                if (!counted && backwards(start, moment, body) != kept.at(0).where) {
                    return std::fprintf(stderr,
                                        "%s: the cloth goes another way when the pieces of a round are worked on in the other order.\n",
                                        of.c_str()),
                           1;
                }
                write(path, file);
            }
            if (kept.empty()) {
                return std::fprintf(stderr, "There are no times of %s yet.\n", of.c_str()), 1;
            }
            const auto old = before ? before->costs.find(of) : Costs::iterator{};
            print(of, machine, kept, before && old != before->costs.end() ? &old->second : nullptr, moment.timed, byPart);
        }
    }
    return 0;
}
