# 0074. A crease can open along its line

**Date:** 7 December 2026
**Issues/PRs:** #304 (follows [0072](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md) and
[0073](0073-a-seam-over-creased-cloth-is-as-long-as-the-cloth-shows.md))

## Context

The owner wants a pleated skirt drafted the way it is made: a plain rectangle with parallel folds. With creases
that go the whole height, pressed shut, the skirt is as narrow at the hem as at the waist. On the avatar a 72 cm
tube does not hang on the hips whatever the hold, and ends between the thighs. A real skirt's pleats are shut
where they are sewn to the band and fall open below.

Three ways were put to the owner: a crease that opens along its line; keeping the Pleats layer and only starting
it from the rectangle; and creases that end part of the way down. The owner chose the first.

## Decision

- **A crease has one more number, `opens`:** how many degrees less the cloth turns at the line's lower end on
  the panel than at its upper end, evenly between. A level line's left end counts as the upper. One signed
  number serves both creases of a pleat, which fold opposite ways, and it does not matter which end of a line
  was drawn first.
- **It is a field of the crease, not a new layer or tool.** The angle at a point is one function
  (`foldAngleAt`) that the mesh, the solver, the layout, the seams and the table all use.
- **A seam asks how far the cloth is turned where the crease meets the edge.** A skirt's top, where the folds
  are shut, is sewn at what shows; its hem, where they are open, at its length.
- **The layout starts it as it will hang:** laid shut all along, which keeps the layers in order, then each
  height widened about its middle to what its folds leave it there. Every height goes round one upright axis,
  as with a pleated panel.
- **A file saved before this opens by nothing**, with no new format version.

## Consequences

- A rectangle of 216 x 45 cm with 24 knife pleats 3 cm deep, opening by 80 degrees, sewn to a band of 72 cm,
  hangs on the avatar as a pleated skirt with a hem wider than its waist.
- The rectangle stays a rectangle, and its outline is cut as drawn. The Pleats layer instead shapes the
  outline after the hips.
- The 48 lines of such a skirt are made by hand. A layer that makes them from a count, a depth and an opening is
  the next step.
- The opening is even over the whole line; there is no hip line. See
  [known-limits](../known-limits.md#creases).
