# 0095. A seam's fold opens and holds as a crease's does

**Date:** 12 December 2026, with the owner
**Issues/PRs:** #74, follows [0094](0094-a-pleats-folds-are-lines-a-crease-can-take.md) and [0072](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md)

## Context

The owner's case: the flared pleated skirt, its folds pressed 180 degrees at the waist and opening 180
degrees to the hem. Its two side seams did not hang as the folds do. A front and a back start flat on each
other, so each side seam starts as a fold right back, and nothing in the cloth opens a seam again: it
stayed a ridge down to the hem. A seam's fold was one angle for the whole seam, held firmly, so it could
make the ridge a clean corner (-90) but not let it open towards the hem. In the owner's words: the pleats
have a crease of 180 that opens 180, and the seam must have the same to look like one cloth.

## Decision

- **A seam has `opens` and `hold` beside its `fold`**, with a Crease's meaning: `fold` at the seam's upper
  end on the table, `opens` degrees less at its lower end, never past 0; `hold` from 0 to 1. They are on
  the seam's card under the fold, and the table writes "opens" with the angle by a seam that opens.
- **Each stitch has its own fold and hold** (`sim::Stitch`), worked out when the mesh is made, as a
  crease's angle is at each place of its line. A fold fades out under 30 degrees as a crease does.
- **Where a seam's fold has faded, the cloth resists folding across the seam** as it does inside a panel:
  the far corners of the two triangles on either side of the seam are kept apart, by as much as the fold
  has faded. So a fold that opens to nothing is folded at the waist and plain, round cloth at the hem.
- **A seam with no fold is left as it was**: it folds as the cloth pleases.

## Why not the other ways

- **Every seam resists folding (#74 as written).** Tried on 12 December: it opens the ridge of a sewn tube
  from 76 to 105 degrees, but the trousers sample stretches 26 % in place of 23 % and the pleated skirt
  with a slanted hem stays restless (11 cm/s in place of 7). Until that is understood it is not the
  default. #74 stays open.
- **A firmer hinge that holds every seam flat.** Rounder (135 degrees) and the same two drapes get worse.
- **Lighting only.** The seam is lit round since PR #403; the ridge is in the cloth, not in the light.

## Limits

In `docs/known-limits.md`: the fold opens from the upper end to the lower only; a seam of several stretches
on different panels opens by the count of its stitches; a seam cut in two opens over each piece anew.
