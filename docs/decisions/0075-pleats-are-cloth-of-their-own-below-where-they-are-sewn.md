# 0075. Pleats are cloth of their own below where they are sewn

**Date:** 7 December 2026
**Issues/PRs:** #304 (follows [0064](0064-pleats-widen-a-panel-along-a-straight-edge.md) and
[0074](0074-a-crease-can-open-along-its-line.md))

## Context

Pleats with a hip line were glued shut all the way to the hem, and pleats without one fell open. A first try
added an **Opens** number whose hidden cloth was only drawn between the folds: the owner saw W shapes and
overlaps at the waistband. In a sewn skirt the layers of each pleat are stitched together under the face at the
waist, pressed, and often stitched down to the hips; below the stitching they are cloth that moves.

## Decision

- **A pleat is sewn shut from the pleated edge to its hip line**, or 3 cm with none. There its hidden cloth
  follows the face over it.
- **Below that every layer is simulated cloth**, kept in the order of the pattern: a layer never comes in front
  of the one over it.
- **A pressed pleat remembers being shut.** Where its cloth comes out it is drawn back under the fold, a little
  at a time, so that it hangs shut and still opens over what is wider. A pleat with no hip line is drawn back a
  tenth as firmly, since the hips have to open it.
- **The Pleats layer has `hold`** in place of `opens`: **Sharp** (100 %), **Soft** (0 %) or a share between.
- **Every pleat is laid pressed** before it is simulated.

## Options that were tried

- **Drawing the hidden cloth between the folds** (the Opens number): W shapes, and layers loose at the waist.
- **Folding each pleat with two creases and nothing else:** the extra particles that round each turn leave the
  crease almost no leverage, so Sharp and Soft looked alike and hanging pleats fell open.
- **Drawing pleats shut as firmly with no hip line:** the skirt could not open over the hips and rode up.
- **A skirt that narrows at the waist on the table.** A one-piece skirt cannot have slanted sides and a straight
  waist; what the hip line does to the cloth is [0076](0076-a-hip-line-adds-cloth-for-the-hips.md).

## Consequences

- Pleats fitted to the hips can hang clean on the avatar, depending on where the skirt starts. Without a hip line
  they open over the hips and the drape is rougher.
- A pleated skirt has about twice the particles.
- The limits are in [known-limits](../known-limits.md#pleats).
