# 0075. Pleats that open are made by the Pleats layer

**Date:** 7 December 2026
**Issues/PRs:** #304 (follows [0074](0074-a-crease-can-open-along-its-line.md))

## Context

With creases that open, a plain rectangle hangs as a pleated skirt, but a school skirt of 24 knife pleats is
48 lines and 48 creases made one at a time. The owner was asked how one action should make them: a number on the
Pleats layer, the same with the hip line removed, or a crease repeated along the panel. The owner chose the
number on the Pleats layer, keeping the hip line.

## Decision

- **The Pleats layer has one more number, `opens`**, on its card and in the Attribute Editor: how many degrees
  less the folds turn at the side across than at the pleated edge. It is the crease's number, measured from the
  pleated edge whichever edge of the panel that is.
- **The pattern keeps them as pleats.** The table draws them as pleats, and Mirror, Cut and Split treat them as
  pleats.
- **The cloth folds them as creases.** The mesher turns each knife pleat into its two folds, so the solver and
  the layout have one way of holding a fold that opens.
- **A seam asks how far they are turned where they meet it:** at the pleated edge only what shows is sewn, at
  the side across the whole width once they have opened past 20 degrees.
- **It goes with no hip line.** Pleats with a hip line are pressed shut below it; asking for both is refused and
  says what to set.
- **With 0 degrees nothing changes** from pleats without a hip line as they were.

## Consequences

- A 72 x 45 cm rectangle with 24 pleats 3 cm deep that open 80 degrees, sewn to a band of 72 cm, hangs on the
  avatar as a pleated skirt.
- There are two ways a pleat is held in 3D: pressed (with a hip line) and creased (opening). See
  [known-limits](../known-limits.md#pleats).
