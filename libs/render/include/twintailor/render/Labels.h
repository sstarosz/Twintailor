#pragma once
// The words of a scene (render/Scene, Label) as surfaces to draw in front of it: the
// numbers and the unit of a tape's length, in small strokes of their own, flat to the
// screen on a dark plate, as big on the screen near and far. A label is written at the
// one of its places nearest the eye, and not at all where its surface turns away from the
// eye or the place is behind it. Only digits, the point and "cm" have a shape; any other
// character is left blank.
//
//   std::vector<render::Surface> overlay;
//   render::addLabels(overlay, scene.labels, view, pixelScale);

#include <vector>

#include "twintailor/render/Camera.h"
#include "twintailor/render/Scene.h"

namespace twintailor::render {

// `pixel`: picture pixels in one pixel of the screen's own scale, as for the gizmo.
void addLabels(std::vector<Surface>& overlay, const std::vector<Label>& labels, const View& view, double pixel);

} // namespace twintailor::render
