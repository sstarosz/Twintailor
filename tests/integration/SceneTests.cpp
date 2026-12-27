// The scenes kept in tests/scenes, each played as the window plays it. This
// says that they still open and run, not that the cloth is right: that is what
// the solver's tests and the physics rating are for.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/Simulation.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;

namespace {

std::vector<std::filesystem::path> scenes() {
    std::vector<std::filesystem::path> found;
    for (const auto& entry : std::filesystem::directory_iterator(filePath(TWINTAILOR_SCENES_DIR))) {
        if (entry.path().extension() == ".twintail") {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
}

// The furthest any of the cloth is from where it was, in cm; infinite once a place is no number.
double furthestMoved(const sim::Placement& from,
                     const sim::Placement& to) {
    double furthest = 0.0;
    for (std::size_t panel = 0; panel < from.size(); ++panel) {
        for (std::size_t point = 0; point < from[panel].size(); ++point) {
            const double moved = length(to[panel][point] - from[panel][point]);
            if (!std::isfinite(moved)) {
                return std::numeric_limits<double>::infinity();
            }
            furthest = std::max(furthest, moved);
        }
    }
    return furthest;
}

}  // namespace

TEST_CASE("every scene kept in tests/scenes opens and plays") {
    const std::vector<std::filesystem::path> files = scenes();
    REQUIRE(!files.empty());
    for (const std::filesystem::path& file : files) {
        const std::u8string name = file.filename().u8string();
        DYNAMIC_SECTION(std::string(name.begin(), name.end())) {
            const std::u8string path = file.generic_u8string();
            std::variant<SavedScene, FileError> read = open({path.begin(), path.end()});
            if (const FileError* error = std::get_if<FileError>(&read)) {
                FAIL("line " << error->line << ": " << error->message);
            }
            SavedScene& scene = std::get<SavedScene>(read);
            EXPECT(!scene.document.avatar(), "a scene is cloth alone: the avatar is the user's, and makes the file large");
            EXPECT(evaluate(scene.document).ok(), "its pattern has no errors");
            const bool draped = scene.state.drape.has_value();

            session::Session session({}, session::Threading::OneStepPerAdvance);
            REQUIRE(session.open(std::move(scene.document), std::move(scene.state)));
            session.update();
            EXPECT(session.clothShown() == draped, "cloth that was saved hangs again");
            REQUIRE(session.mesh());
            REQUIRE(!session.mesh()->panels.empty());
            for (const sim::PanelMesh& panel : session.mesh()->panels) {
                EXPECT(panel.problem.empty(), panel.problem);
            }

            const sim::Placement start = session.shownPositions();
            const double before = session.cloth().time;
            session.simulate(true);
            for (int step = 0; step < 60; ++step) {
                const auto problem = session.update();
                EXPECT(!problem, problem.value_or(""));
            }
            REQUIRE(session.clothShown());  // cloth that breaks down is dropped
            EXPECT(session.cloth().time > before, "it was simulated");
            const sim::Placement& end = session.shownPositions();
            REQUIRE(end.size() == start.size());
            // Cloth that only falls for a second falls 490 cm.
            EXPECT(furthestMoved(start, end) < 500.0, "no cloth is thrown away");
        }
    }
}
