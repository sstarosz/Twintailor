// What opens of a damaged file can be worked with: it evaluates and meshes
// without throwing. Reading and evaluating alone are tested beside core
// (FileTests.cpp), which may not mesh.

#include <string>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "Damaged.h"
#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;

TEST_CASE("what opens of the damaged trousers evaluates and meshes",
          "[slow]") {
    const auto trousers = session::samples()[6].build();
    const std::string text = toText(trousers);
    REQUIRE(text.contains("Instance"));  // the trousers, with all they are made of

    std::size_t opened = 0;
    std::size_t meshed = 0;
    testing::forEachDamaged(
        text,
        [&](const std::string& damaged) {
            INFO(damaged);
            const std::variant<SavedScene, FileError> read = fromText(damaged);
            const SavedScene* scene = std::get_if<SavedScene>(&read);
            if (!scene) {
                return;
            }
            ++opened;
            const Result shapes = evaluate(scene->document);
            // Coarse, so that the thousands of them take seconds.
            const sim::ClothMesh cloth = sim::meshOf(scene->document, shapes, {.particleDistance = coarsestParticleDistance});
            for (const sim::PanelMesh& panel : cloth.panels) {
                CHECK((panel.problem.empty() == !panel.triangles.empty()));
                if (!panel.triangles.empty()) {
                    ++meshed;
                }
            }
        },
        5);  // meshing them all takes minutes; 5 goes round all the 22 words a word may turn into
    EXPECT((opened > 100 && meshed > 100), "much of it opens and is cloth still");
}
