// How differently two versions of the solver, or two machines, drape the same garment: beside how differently one of them
// drapes it by chance.
//
//   twintailor_drape_difference out/drapes 9 11 --name main                 (the program of main)
//   twintailor_drape_difference out/drapes 9 11 --name mine --beside main   (the program of the branch)
//   twintailor_drape_difference out/drapes 9 11 --name again --beside main --from 100   (main once more, from other starts: a check
//                                                                                        that no difference is found where there is none)
//
// Cloth that touches cloth is chaotic: started a hair's breadth to the side, its folds come to lie elsewhere, and so they do
// after any change of the solver, a good or a bad one or none. So each garment is draped from several starts, each particle
// moved by up to 0.03 mm, and two drapes are compared by the share of the cloth that lies more than 5 mm (--apart) from where
// it lies in the other. What counts is how much more two versions differ than two starts of one version do.
//
// --kept compares what the folder has, and drapes nothing.
//
// Whether that could still be chance is asked of the drapes themselves: were they dealt out to the two versions at random, how
// often would these differ as much?

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "Avatar.h"
#include "Helpers.h"
#include "Kept.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace {

using namespace twintailor;
using namespace twintailor::sim;

struct Draped {
    Placement at;
    double fastest = 0.0;  // cm/s, at the end
    std::uint64_t crossings = 0;
};

// The same on every machine and with every library: the standard library's distributions are not.
double upTo(double most,
            std::mt19937_64& numbers) {
    return most * (static_cast<double>(numbers() >> 11) * 0x1p-52 - 1.0);
}

// Start 0 is where the garment is arranged; the others are beside it.
Draped drape(const ClothMesh& mesh,
             Placement start,
             const Body& body,
             double seconds,
             unsigned which) {
    std::mt19937_64 numbers(which);
    if (which > 0) {
        for (std::size_t p = 0; p < start.size(); ++p) {
            for (const uint32_t i : keeping::byPlace(mesh.panels[p])) {
                start[p][i] = start[p][i] + Vec3{upTo(0.003, numbers), upTo(0.003, numbers), upTo(0.003, numbers)};
            }
        }
    }
    Cloth cloth(mesh, start);
    while (cloth.time() < seconds) {
        cloth.step(body);
    }
    return {.at = cloth.positions(), .fastest = cloth.fastest(), .crossings = testing::crossings(mesh, cloth.positions())};
}

std::vector<Draped> drapeAll(const ClothMesh& mesh,
                             const Placement& start,
                             const Body& body,
                             double seconds,
                             unsigned from,
                             unsigned starts) {
    std::vector<Draped> all(starts);
    std::atomic<unsigned> next{0};
    const auto take = [&] {
        for (unsigned which = next++; which < starts; which = next++) {
            all[which] = drape(mesh, start, body, seconds, from + which);
        }
    };
    std::vector<std::jthread> others;
    for (unsigned k = 1; k < std::min(starts, std::thread::hardware_concurrency()); ++k) {
        others.emplace_back(take);
    }
    take();
    others.clear();  // waits for them
    return all;
}

void write(const std::filesystem::path& path,
           const ClothMesh& mesh,
           double seconds,
           const std::vector<Draped>& all) {
    std::ofstream out(path, std::ios::binary);
    keeping::write(out, seconds);
    keeping::write(out, all.size());
    for (const Draped& one : all) {
        keeping::write(out, one.fastest), keeping::write(out, one.crossings), keeping::writePlaces(out, mesh, one.at);
    }
}
std::optional<std::vector<Draped>> read(const std::filesystem::path& path,
                                        const ClothMesh& mesh,
                                        double seconds) {
    std::ifstream in(path, std::ios::binary);
    double ran = 0.0;
    std::size_t count = 0;
    if (!keeping::read(in, ran) || ran != seconds || !keeping::read(in, count) || count > 1000) {
        return std::nullopt;
    }
    std::vector<Draped> all(count);
    for (Draped& one : all) {
        if (!keeping::read(in, one.fastest) || !keeping::read(in, one.crossings)) {
            return std::nullopt;
        }
        std::optional<Placement> at = keeping::readPlaces(in, mesh);
        if (!at) {
            return std::nullopt;
        }
        one.at = std::move(*at);
    }
    return all;
}

constexpr std::size_t allPanels = static_cast<std::size_t>(-1);

// The share of the particles, of one panel or of all, that lie further apart than that in the two.
double differing(const Placement& a,
                 const Placement& b,
                 double apart,
                 std::size_t only) {
    std::size_t far = 0;
    std::size_t all = 0;
    for (std::size_t p = 0; p < a.size(); ++p) {
        if (only != allPanels && only != p) {
            continue;
        }
        for (std::size_t i = 0; i < a[p].size(); ++i, ++all) {
            if (!(length(a[p][i] - b[p][i]) <= apart)) {
                ++far;  // lost cloth, whose places are no numbers, differs
            }
        }
    }
    return all == 0 ? 0.0 : static_cast<double>(far) / static_cast<double>(all);
}

struct Difference {
    double first = 0.0, second = 0.0;  // how much two starts of one version differ, on average
    double between = 0.0;              // and one start of each, not the same one
    double more() const { return between - 0.5 * (first + second); }
};
// apart[i][k]: drapes i and k, the first half of them of one version and the other half of the other, from the same starts in the
// same order. Where `dealt` says so, the two drapes of a start change places. Two drapes from the same start are not compared:
// they go alike for a while, which two starts do not.
Difference differenceOf(const std::vector<std::vector<double>>& apart,
                        const std::vector<char>& dealt) {
    const std::size_t starts = dealt.size();
    Difference sum;
    for (std::size_t s = 0; s < starts; ++s) {
        for (std::size_t t = 0; t < starts; ++t) {
            if (s == t) {
                continue;
            }
            const std::size_t first = dealt[s] ? s + starts : s;
            const std::size_t second = dealt[s] ? s : s + starts;
            const std::size_t otherFirst = dealt[t] ? t + starts : t;
            const std::size_t otherSecond = dealt[t] ? t : t + starts;
            sum.first += apart[first][otherFirst], sum.second += apart[second][otherSecond], sum.between += apart[first][otherSecond];
        }
    }
    const auto pairs = static_cast<double>(starts * (starts - 1));
    return {.first = sum.first / pairs, .second = sum.second / pairs, .between = sum.between / pairs};
}

double mean(const std::vector<Draped>& all,
            auto what) {
    return std::accumulate(all.begin(), all.end(), 0.0,
                           [&](double sum, const Draped& one) { return sum + static_cast<double>(what(one)); }) /
           static_cast<double>(all.size());
}

struct Found {
    Difference difference;
    double sameStart = 0.0;  // how much the two drapes from the first start differ, which is the one a user sees
    double byChance = 0.0;   // of what chance alone gives, 95 % is below this
    double chance = 0.0;     // the share of random deals that differ as much
};
Found find(const std::vector<Draped>& before,
           const std::vector<Draped>& now,
           double apartBy,
           std::size_t panel) {
    std::vector<const Draped*> all;
    for (const Draped& one : before) {
        all.push_back(&one);
    }
    for (const Draped& one : now) {
        all.push_back(&one);
    }
    std::vector<std::vector<double>> apart(all.size(), std::vector<double>(all.size()));
    for (std::size_t i = 0; i < all.size(); ++i) {
        for (std::size_t k = i + 1; k < all.size(); ++k) {
            apart[i][k] = apart[k][i] = differing(all[i]->at, all[k]->at, apartBy, panel);
        }
    }
    std::vector<char> dealt(before.size(), 0);
    Found found{.difference = differenceOf(apart, dealt), .sameStart = apart[0][before.size()]};

    constexpr int deals = 9999;
    std::mt19937_64 numbers(1);
    std::vector<double> byChance;
    for (int deal = 0; deal < deals; ++deal) {
        for (char& changed : dealt) {
            changed = static_cast<char>(numbers() >> 63);
        }
        byChance.push_back(differenceOf(apart, dealt).more());
    }
    std::ranges::sort(byChance);
    found.byChance = byChance[static_cast<std::size_t>(0.95 * deals)];
    found.chance =
        static_cast<double>(1 + std::ranges::count_if(byChance, [&](double more) { return more >= found.difference.more() - 1e-12; })) /
        (deals + 1);
    return found;
}

double alike(const Found& found) { return 100.0 * (1.0 - std::max(0.0, found.difference.more())); }

void compare(const Document& doc,
             const ClothMesh& mesh,
             const std::vector<Draped>& before,
             const std::vector<Draped>& now,
             double apartBy,
             const std::string& other,
             const std::string& name) {
    const Found whole = find(before, now, apartBy, allPanels);
    std::printf("  cloth more than %.0f mm apart, in two drapes:\n", apartBy * 10.0);
    std::printf(
        "    two starts of %-20s %5.1f %%\n    two starts of %-20s %5.1f %%\n    two starts, one of each            %5.1f %%\n    the same start in both             %5.1f %%\n",
        other.c_str(), 100.0 * whole.difference.first, name.c_str(), 100.0 * whole.difference.second, 100.0 * whole.difference.between,
        100.0 * whole.sameStart);
    std::printf("  ALIKE %.1f %%: %s differs from %s by %.1f %% of the cloth more than by chance", alike(whole), name.c_str(),
                other.c_str(), 100.0 - alike(whole));
    if (whole.chance <= 0.05) {
        std::printf(". That is a real difference: chance alone gives up to %.1f %%.\n", 100.0 * whole.byChance);
    } else {
        std::printf(", which chance alone gives too (up to %.1f %%).\n", 100.0 * whole.byChance);
    }

    // A small panel that lies quite otherwise is lost in the whole. Of many panels one is soon odd by chance, so each must be
    // the less likely the more there are.
    std::vector<std::pair<std::size_t, Found>> panels;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (!mesh.panels[p].points.empty()) {
            panels.emplace_back(p, find(before, now, apartBy, p));
        }
    }
    std::ranges::stable_sort(panels, {}, [](const auto& panel) { return alike(panel.second); });
    std::printf("  by panel, the least alike first:\n    %-28s %8s %14s %14s %12s\n", "", "alike", "two starts of", "one of each",
                "same start");
    for (const auto& [p, found] : panels) {
        std::printf("    %-28s %6.1f %% %12.1f %% %12.1f %% %10.1f %%%s\n", std::string(doc.get(mesh.panels[p].panel).name).c_str(),
                    alike(found), 100.0 * found.difference.first, 100.0 * found.difference.between, 100.0 * found.sameStart,
                    found.chance <= 0.05 / static_cast<double>(panels.size()) ? "   a real difference" : "");
    }

    const auto crossed = [](const Draped& one) { return one.crossings; };
    const auto fast = [](const Draped& one) { return one.fastest; };
    std::printf("  cloth through cloth: %.1f places on average, before %.1f; fastest at the end: %.1f cm/s, before %.1f\n",
                mean(now, crossed), mean(before, crossed), mean(now, fast), mean(before, fast));
    for (const auto& [of, drapes] : {std::pair{&other, &before}, std::pair{&name, &now}}) {
        std::printf("    by start, %-24s", of->c_str());
        for (const Draped& one : *drapes) {
            std::printf(" %llu", static_cast<unsigned long long>(one.crossings));
        }
        std::printf("\n");
    }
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
    std::vector<std::string> scenes;
    double seconds = 6.0;
    double from = 0.0;
    double starts = 12.0;
    double apart = 0.5;
    std::optional<double> distance;
    bool onlyKept = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view word = argv[i];
        const std::optional<double> number = i + 1 < argc ? numberIn(argv[i + 1]) : std::nullopt;
        if (word == "--name" && i + 1 < argc) {
            name = argv[++i];
        } else if (word == "--beside" && i + 1 < argc) {
            beside = argv[++i];
        } else if (word == "--seconds" && number) {
            seconds = *number, ++i;
        } else if (word == "--kept") {
            onlyKept = true;
        } else if (word == "--starts" && number && *number >= 2.0 && *number <= 1000.0) {
            starts = *number, ++i;
        } else if (word == "--from" && number) {
            from = *number, ++i;
        } else if (word == "--apart" && number) {
            apart = *number / 10.0, ++i;
        } else if (word == "--particles" && number) {
            distance = number, ++i;
        } else if (word.starts_with("--")) {
            return std::fprintf(stderr, "%s is not understood. The first lines of DrapeDifference.cpp say how to run it.\n", argv[i]), 1;
        } else if (folder.empty()) {
            folder = word;
        } else {
            scenes.emplace_back(word);
        }
    }
    if (folder.empty() || scenes.empty()) {
        return std::fprintf(
                   stderr,
                   "Name a folder to keep the drapes in, and samples by number or .twintail files: twintailor_drape_difference out/drapes 9 11\n"),
               1;
    }
    std::filesystem::create_directories(folder);

    for (const std::string& scene : scenes) {
        Document doc;
        std::string title = scene;
        std::string file = std::filesystem::path(scene).stem().string();
        if (const std::optional<double> sample = numberIn(scene.c_str());
            sample && *sample <= static_cast<double>(session::samples().size())) {
            const session::Sample& found = session::samples()[static_cast<std::size_t>(*sample) - 1];
            doc = found.build();
            title = found.name;
        } else {
            const std::variant<SavedScene, FileError> opened = twintailor::open(scene);
            if (const FileError* const wrong = std::get_if<FileError>(&opened)) {
                return std::fprintf(stderr, "%s: %s\n", scene.c_str(), wrong->message.c_str()), 1;
            }
            doc = std::get<SavedScene>(opened).document;
        }
        if (distance) {
            for (const PanelId panel : doc.panels()) {
                doc.setParticleDistance(panel, distance);
            }
            title += std::format(", {:g} cm", *distance), file += std::format("-{:g}cm", *distance);
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        const auto pathOf = [&](const std::string& of) { return folder / std::format("{}.{}.drapes", file, of); };
        std::printf("%s, %.1f s\n", title.c_str(), seconds);
        std::fflush(stdout);
        if (!onlyKept) {
            write(pathOf(name), mesh, seconds,
                  drapeAll(mesh, arranged(doc, mesh), project::avatar(), seconds, static_cast<unsigned>(from),
                           static_cast<unsigned>(starts)));
        }
        if (beside.empty()) {
            continue;
        }
        const std::optional<std::vector<Draped>> before = read(pathOf(beside), mesh, seconds);
        const std::optional<std::vector<Draped>> now = read(pathOf(name), mesh, seconds);
        for (const auto& [drapes, of] : {std::pair{&before, &beside}, std::pair{&now, &name}}) {
            if (!*drapes) {
                return std::fprintf(stderr, "%s is not there, or is of another mesh or another time.\n", pathOf(*of).string().c_str()), 1;
            }
        }
        if (before->size() != now->size() || now->size() < 2) {
            return std::fprintf(stderr, "%s and %s are not of as many starts.\n", beside.c_str(), name.c_str()), 1;
        }
        compare(doc, mesh, *before, *now, apart, beside, name);
        std::fflush(stdout);
    }
    return 0;
}
