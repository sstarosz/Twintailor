#include "twintailor/cloth/BuildScene.h"

#include <algorithm>
#include <exception>
#include <format>
#include <memory>
#include <utility>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::cloth {

namespace {

Mobility mobilityOf(SimulationMode mode) {
    switch (mode) {
    case SimulationMode::Frozen: return Mobility::Frozen;
    case SimulationMode::Deactivated: return Mobility::Excluded;
    case SimulationMode::Active: break;
    }
    return Mobility::Dynamic;
}

bool sameSurface(const Shared<Avatar>& a,
                 const Shared<Avatar>& b) {
    return a == b || (a && b && a->surface == b->surface);
}

// Null: it was stopped.
Shared<sim::DistanceField> buildCollider(const Avatar& avatar,
                                         const std::stop_token& stop,
                                         BuildProgress& progress) {
    progress.collider.done = 0.0F;
    progress.collider.stop = false;
    progress.buildingCollider = true;
    const std::stop_callback onStop(stop, [&] { progress.collider.stop = true; });
    struct Ended {
        BuildProgress& progress;
        ~Ended() { progress.buildingCollider = false; }
    } ended{progress};
    auto geometry = std::make_shared<const sim::DistanceField>(avatar.surface, &progress.collider);
    return progress.collider.stop ? nullptr : geometry;
}

// The meshes of the frozen panels as they were: a frozen panel keeps the particles its cloth is made of.
ClothMesh frozenBefore(const Document& document,
                       const ClothModel& previous) {
    ClothMesh frozen;
    for (const Panel& panel : previous.panels) {
        if (document.contains(panel.id) && document.get(panel.id).simulationMode == SimulationMode::Frozen) {
            frozen.panels.push_back(*panel.mesh);
        }
    }
    return frozen;
}

void meshInto(ClothModel& model,
              const SceneSource& next,
              const ClothModel& previous) {
    const Document& document = *next.document;
    const ClothMesh frozen = frozenBefore(document, previous);
    ClothMesh made = sim::meshOf(document, *next.shapes, {.before = &frozen, .kept = document.panels(SimulationMode::Frozen)});
    for (PanelMesh& mesh : made.panels) {
        const Panel* const was = previous.find(mesh.panel);
        const PanelId id = mesh.panel;
        model.panels.push_back(
            {.id = id, .mesh = was && *was->mesh == mesh ? was->mesh : std::make_shared<const PanelMesh>(std::move(mesh))});
    }
    model.stitches = std::move(made.stitches);
}

}  // namespace

Panel panelOf(const Document& document,
              Shared<PanelMesh> mesh) {
    const twintailor::Panel& drawn = document.get(mesh->panel);
    // The table places a panel that has no place in space of its own yet.
    Arrangement arrangement = sim::arrangementOf(document, *mesh);
    arrangement.anchor.reset();
    arrangement.placed = true;
    return {.id = mesh->panel,
            .mesh = std::move(mesh),
            .arrangement = arrangement,
            .wearOrder = drawn.wearOrder,
            .mobility = mobilityOf(drawn.simulationMode)};
}

BuildResult buildScene(const SceneSource& next,
                       const SceneSource& previousSource,
                       const Scene& previous,
                       const std::stop_token& stop,
                       BuildProgress& progress) try {
    const Document& document = *next.document;
    Scene scene{.environment = previous.environment};
    scene.environment.ground = {
        .enabled = document.ground().on, .height = document.ground().height, .clearance = document.ground().leastClothDistance};

    std::vector<Collider>& colliders = scene.environment.colliders;
    const Shared<Avatar>& avatar = document.avatar();
    if (!avatar) {
        colliders.clear();
    } else if (colliders.empty() || !previousSource.document || !sameSurface(avatar, previousSource.document->avatar())) {
        Shared<sim::DistanceField> geometry = buildCollider(*avatar, stop, progress);
        if (!geometry) {
            return BuildStopped{};
        }
        colliders.assign(1, Collider{.geometry = std::move(geometry)});
    }
    for (Collider& collider : colliders) {
        collider.enabled = !document.bodyHidden();
    }

    ClothModel model;
    if (previousSource.document && next.meshVersion == previousSource.meshVersion) {
        model = *previous.model;
    } else {
        meshInto(model, next, *previous.model);
    }
    for (Panel& panel : model.panels) {
        panel = panelOf(document, std::move(panel.mesh));
    }
    scene.model = model == *previous.model ? previous.model : std::make_shared<const ClothModel>(std::move(model));
    return scene;
} catch (const std::exception& problem) {
    return BuildProblem{std::format(
        "The cloth could not be made ready ({}), so the one before is shown. Undo the last change, or save your work and start Twintailor again.",
        problem.what())};
}

}  // namespace twintailor::cloth
