#pragma once

#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor {
struct Bezier;
struct Curve;
class Document;
struct Edge;
struct Offset;
struct Pattern;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

struct PanelCorner;

// `was` moved on by `by`. One set by a formula stays as it is.
Offset movedOn(const Offset& was,
               Vec2 by);

struct MovingCorner {
    PanelId panel;
    CornerRef corner;  // the drawn original that moves
    Vec2 by;           // in the panel's own coordinates
};

// The corners that move when `corners` are dragged by `onTable`: their drawn
// originals, each once, without those a formula places and without an
// instance's that its source moves. With none left, why (empty if there was no
// such corner).
std::expected<std::vector<MovingCorner>, std::string> movableCorners(const Document& doc,
                                                                     const Result& shapes,
                                                                     const std::vector<PanelCorner>& corners,
                                                                     Vec2 onTable);

// The free-curve operation in `panel` whose handles shape `edge`, if one is
// switched on. A curve that comes from another panel (through an instance) or
// from the other side of a mirror has none here.
std::optional<OpRef<Bezier>> curveOf(const Document& doc,
                                     PanelId panel,
                                     const EdgeRef& edge);

// The arc operation in `panel` that bends `edge` last, if one is switched on and no free curve comes
// after it. As for curveOf, one from another panel or the other side of a mirror is not here.
std::optional<OpRef<Curve>> arcOf(const Document& doc,
                                  PanelId panel,
                                  const EdgeRef& edge);

// The handles a new free curve on `edge` of `shape` starts with, from the edge's start and its end: a third of the
// way along a straight edge, so that it stays straight and its handles can be seen and taken apart from its
// corners; along an arc, where they keep the arc as it is. Rounded to a millimetre. A whole circle has no ends.
std::expected<std::pair<Vec2, Vec2>, std::string> startingHandles(const Pattern& shape,
                                                                  const Edge& edge);

}  // namespace twintailor::session
