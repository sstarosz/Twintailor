#pragma once

#include <vector>

namespace twintailor::render {

struct Label;
struct Marker;
struct Surface;
struct View;

// `pixel`: picture pixels in one pixel of the screen's own scale, as for the gizmo.
void addLabels(std::vector<Surface>& overlay,
               const std::vector<Label>& labels,
               const View& view,
               double pixel);
void addMarkers(std::vector<Surface>& overlay,
                const std::vector<Marker>& markers,
                const View& view,
                double pixel);

}  // namespace twintailor::render
