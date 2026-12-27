#include "Views.h"

#include <memory>
#include <optional>
#include <utility>

#include "twintailor/core/Math.h"
#include "twintailor/render/Camera.h"
#include "twintailor/render/Scene.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/Threading.h"

namespace twintailor::probes {

namespace {

constexpr render::ViewSize pictureSize{.width = 900, .height = 900};

// The box around the cloth of a drape; none for a drape of no cloth.
std::optional<Bounds3> boxOf(const SavedDrape& drape) {
    std::optional<Bounds3> box;
    for (const DrapedPanel& panel : drape.panels) {
        for (const Vec3& at : panel.at) {
            if (!box) {
                box = Bounds3{at, at};
            }
            box->include(at);
        }
    }
    return box;
}

}  // namespace

std::vector<Looked> usualViews() {
    return {{.name = "front"},
            {.name = "side", .yaw = 90.0},
            {.name = "back", .yaw = 180.0},
            {.name = "top-front", .yaw = 20.0, .pitch = 25.0, .from = 0.0, .to = 0.3, .closer = 1.5},
            {.name = "top-back", .yaw = 200.0, .pitch = 25.0, .from = 0.0, .to = 0.3, .closer = 1.5}};
}

std::expected<std::vector<SheetView>, std::string> writeViews(render::Renderer& renderer,
                                                              Document document,
                                                              SceneState state,
                                                              std::span<const Looked> views,
                                                              const std::filesystem::path& folder,
                                                              const std::string& stem) {
    const std::optional<Bounds3> cloth = state.drape ? boxOf(*state.drape) : std::nullopt;
    if (!cloth) {
        return std::unexpected("There is no draped cloth to draw.");
    }
    const bool ground = !state.groundOff;
    // A session that holds the drape and never steps it: what the 3D view would show of the file just opened.
    session::Session session({}, session::Threading::OneStepPerAdvance);
    if (!session.open(std::move(document), std::move(state))) {
        return std::unexpected("There is not enough memory to draw the case.");
    }
    if (const std::optional<std::string> problem = session.update()) {
        return std::unexpected(*problem);
    }
    const auto scene = std::make_shared<const render::Scene>(render::sceneOf(session, {.floorGrid = ground}));

    std::vector<SheetView> written;
    for (const Looked& looked : views) {
        Bounds3 part = *cloth;
        const double height = cloth->max.y - cloth->min.y;
        part.max.y = cloth->max.y - looked.from * height;
        part.min.y = cloth->max.y - looked.to * height;
        render::OrbitCamera camera;
        camera.yaw = looked.yaw, camera.pitch = looked.pitch;
        camera.frame(part, pictureSize);
        camera.dolly(1.0 / looked.closer);
        const std::expected<render::Picture, std::string> picture = renderer.draw(scene, camera.view(pictureSize));
        if (!picture) {
            return std::unexpected("The 3D view could not be drawn: " + picture.error());
        }
        const std::string file = stem + "-" + looked.name + ".png";
        if (!writePng(folder / file, picture->width, picture->height, picture->pixels)) {
            return std::unexpected(folder.string() + " cannot be written to; name a folder you can write to, such as one under out/.");
        }
        written.push_back({.name = looked.name, .file = file});
    }
    return written;
}

}  // namespace twintailor::probes
