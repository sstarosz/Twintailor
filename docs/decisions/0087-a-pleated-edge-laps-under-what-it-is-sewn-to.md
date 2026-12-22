# 0087. A pleated edge laps under what it is sewn to

**Date:** 10 December 2026
**Issues/PRs:** follows #381 and [0078](0078-a-seam-on-a-pleated-edge-is-sewn-through-the-pleats.md), [0082](0082-a-pleat-a-split-goes-through-is-stitched-across-its-pieces.md)

## Context

The owner saw small holes in the seam between the waistband and the pleated skirt, one at each pleat,
through which the inside of the cloth showed.

A seam along a pleated edge was sewn edge to edge: each particle of the cloth that shows to a particle of
the band's edge, and the pleat's layers under the cloth that shows. Where one pleat ends and the next
begins, the end of one visible face, the fold of the next and the layers between them all end at one
place of the band. Cloth has thickness, so they cannot: measured on the Pleated skirt sample after eight
seconds, at 54 to 57 of 123 such places a particle ended more than 0.8 mm off the band's edge, the worst
1.6 mm, with either solver. Under the band the skirt leaves it almost like a shelf (72 cm at the waist,
110 at the hips), so a layer "under" another is lower, below the band's edge, and shows.

Tried and taken back: sewing the cloth a fold lies on only under the fold, sewing the fold only over it,
no stitch holding one off the other at the band, and stacking the layers behind the band's plane (fewer
holes, the worst larger: 2.2 mm).

The owner chose what a real waistband does: both cloths sewn to the same band, one under the other by a
few millimetres.

## Decision

- Where a seam is sewn through pleats, the pleated side's edge lies 0.3 cm in from the other side's
  edge, one thickness of the fabric under it (`Stitch::lap`, with `Stitch::under`). The whole seam
  between those two pieces is lapped, also where no pleat is, so that the edge is under the other whole.
- Which side lies under is told by the pleats, not by the seam's order. With pleats on both sides the
  seam stays edge to edge.
- The layers of a pleat are sewn to the cloth that shows as before.
- The 0.3 cm is fixed, in `sim`: no number of the seam, nothing to set or to draw. A seam allowance the
  artist sets, for any seam, is a feature of its own.
- In from the edge is straight in from the seam, also at the seam's end. Before 22 December 2026 it slanted in at a corner:
  where the side seams of a skirt met those of its waistband the skirt was pulled open and the band's ends past each other,
  and the School uniform counted as being sewn for 3 seconds more.

## Consequences

- On the Pleated skirt sample all 74 particles of the skirt's top lie inside the band, 2.0 to 3.7 mm in
  from its edge, with either solver.
- A pleated piece sits 3 mm higher on what it is sewn to.
- A stitch that laps is longer than nothing when it is closed: what measures a seam's stitches from
  particle to particle reads about 0.3 cm on it.
- The table shows nothing of the lap, nor of the sewing through the layers (known limits).
