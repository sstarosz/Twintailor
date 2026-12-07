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
  less the folds turn at the side across than at the pleated edge, whichever edge of the panel that is.
- **It goes with no hip line.** Pleats with a hip line are pressed shut below it; asking for both is refused and
  says what to set.
- **The simulation moves only the cloth that shows.** Each pleat's visible fold and the line where the cloth comes
  out are joined as if they were next to each other, as far apart as the pleat has opened at that height. The
  hidden cloth is placed as an exact Z between them after every step.
- **So every layer is held by the seam on the pleated edge**, which sews only what shows.
- **The pleats open quickly below the pleated edge** (a quarter of a sine wave), so that a skirt has room for the
  hips.
- **A panel with such pleats, and one sewn to it, has particles 1.2 cm apart** unless it has a number of its own.
- **Folds have a colour of their own on the table**, for pleats and creases alike.
- **With 0 degrees nothing changes** from pleats without a hip line.

## Options that were tried

- **Folding them as two creases each**, so that the solver holds them as it holds any crease. Tried in the window:
  the folds were soft and crumpled instead of Z-shaped, and the two layers under each fold hung loose at the
  waistband, since a seam takes only what shows.
- **Rows of extra particles beside each fold**, for a smoother edge. The drape got rougher, with spikes.

## Consequences

- A 72 x 45 cm rectangle with 24 pleats 3 cm deep that open 80 degrees, sewn to a band of 72 cm and wrapped round
  the avatar, hangs as a knife-pleated skirt with sharp folds.
- The hidden cloth is a picture, not simulated cloth. See [known-limits](../known-limits.md#pleats).
