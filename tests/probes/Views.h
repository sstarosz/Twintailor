#pragma once
// Pictures of a draped case drawn as the program's 3D view draws it: the same scene (render::sceneOf) and the
// same renderer, with no window. What only the 3D view shows (the shading at a fold, a sharp crease, the two
// sides of the cloth, cloth through cloth at a seam) is seen in them, and not in the sheet's own picture.
// They need a graphics card: render::Renderer::create says why there is none.
//
//   auto renderer = render::Renderer::create({});
//   auto views = probes::writeViews(**renderer, document, state, probes::usualViews(), folder, "skirt");
//   if (views) sheetCase.views = *views;   // skirt-front.png, skirt-side.png, ...

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Sheet.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/render/Renderer.h"

namespace twintailor::probes {

// From where a case is looked at. The camera turns about the middle of the cloth and stands as far off as
// shows all of the part asked for.
struct Looked {
    std::string name;    // on the page, and in the file's name
    double yaw = 0.0;    // degrees about the up axis; 0 looks at the front
    double pitch = 10.0; // degrees up from level; positive looks down on the cloth
    // The part of the cloth's height that is shown, from its top (0) to its bottom (1).
    double from = 0.0, to = 1.0;
    double closer = 1.0;  // how many times nearer than shows all of that part
};

// What every case is looked at from: the front, the side, the back, and near its top from the front and from
// the back, where a garment is sewn to its band.
std::vector<Looked> usualViews();

// Draws the document with the drape of `state` from each place and writes the pictures to `folder` as
// <stem>-<name>.png. An error says what could not be drawn or written.
std::expected<std::vector<SheetView>, std::string> writeViews(render::Renderer& renderer, Document document, SceneState state, std::span<const Looked> views,
                                                              const std::filesystem::path& folder, const std::string& stem,
                                                              const std::optional<SavedDrape>& around = std::nullopt);

} // namespace twintailor::probes
