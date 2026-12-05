#pragma once
// The words and dots of a scene (render/Scene, Label and Marker) as surfaces to draw in front
// of it. The words are the numbers and the unit of a tape's length, lettered in strokes of
// their own with round ends, flat to the screen, as big on the screen near and far, with a soft
// dark outline so that they read on cloth, body and background alike; no plate behind them. A
// label is written at the one of its places nearest the eye, beside it, and not at all where its
// surface turns away from the eye or the place is behind it. Only digits, the point and "cm" have
// a shape; any other character is left blank. A marker is a round dot, with a pale rim unless it says not.
//
//   std::vector<render::Surface> overlay;
//   render::addLabels(overlay, scene.labels, view, pixelScale);
//   render::addMarkers(overlay, scene.markers, view, pixelScale);

#include <vector>

#include "twintailor/render/Camera.h"
#include "twintailor/render/Scene.h"

namespace twintailor::render {

// `pixel`: picture pixels in one pixel of the screen's own scale, as for the gizmo.
void addLabels(std::vector<Surface>& overlay, const std::vector<Label>& labels, const View& view, double pixel);
void addMarkers(std::vector<Surface>& overlay, const std::vector<Marker>& markers, const View& view, double pixel);

} // namespace twintailor::render
