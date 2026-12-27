#pragma once
// Private to the library: a symmetric panel, one with mirrors applied last. What
// stands in a mirror's image stands for something on the drawn side, and is
// worked on there. A panel may have more than one such mirror, as a quarter of
// a pattern does.

#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// The panel's mirrors that are applied last and switched on, in the order they
// are applied; none: the panel is not symmetric.
std::vector<OpId> mirrorsOf(const Document& doc,
                            PanelId panel);

struct DrawnCorner {
    CornerRef corner;
    std::vector<OpId> through;  // the mirrors whose image the name was, the last applied first; none: it is drawn
};
struct DrawnEdge {
    EdgeRef edge;
    std::vector<OpId> through;
    // Through an odd number of mirrors the edge runs the other way: its start is the image's end.
    constexpr bool reversed() const { return through.size() % 2 == 1; }
};
DrawnCorner drawnSide(const Document& doc,
                      PanelId panel,
                      const CornerRef& corner);
DrawnEdge drawnSide(const Document& doc,
                    PanelId panel,
                    const EdgeRef& edge);

// A movement in the panel's own coordinates, as it comes to the drawn side: made
// where the image of the mirrors `through` is, it is mirrored back by each. With
// `position`, where the drawn point is, a point on a mirror's axis only slides
// along it, and a point beside the axis stops 0.1 cm before its line, which goes on
// past the axis both ways.
Vec2 acrossTheMirrors(const Document& doc,
                      const Result& shapes,
                      PanelId panel,
                      Vec2 moved,
                      const std::vector<OpId>& through,
                      std::optional<Vec2> position);

}  // namespace twintailor::session
