# 0078. A seam on a pleated edge is sewn through the pleats

**Date:** 9 December 2026, with the owner
**Issues/PRs:** follows [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md)

## Context

A seam on a pleated edge sews only what shows: the cloth a pleat folds away meets one place of the other side.
In 3D that left the two layers of cloth inside every pleat loose at the waistband. Their upper edges hung free
behind the seam, poked out in front of the skirt as triangles that showed the cloth's back, and passed through
the cloth that shows. A real waistband is sewn through every layer of a pleat.

Sewn to the same place, the layers would lie in one another: the cloth keeps sewn particles together, not a
thickness apart, and what is drawn then shows now one layer, now the other.

## Decision

- **A seam along an edge that pleats meet is sewn through the layers of each pleat.** The layer folded back
  under the cloth that shows, and the one under that, are sewn to that cloth particle to particle, from the
  visible fold as far as the pleat is deep. These stitches belong to the seam: they close with it, are off
  when it is off, and an open one marks the seam open.
- **A stitch may hold its second particle under the first** (`sim::Stitch::under`): behind the back of the
  cloth at the first, by its triangles there. The layer next to the cloth that shows is held one thickness
  of the fabric under it, the next one two. On a fold, where the cloth faces both ways, the two meet.
- **This is the seam's doing, not the pleat's.** A pleated edge that no seam is sewn to has no such stitch,
  and the pattern is as it was: what a seam on a pleated edge is sewn to, and its length, do not change.
- **Only in one panel.** A pleat a split goes through has its layers in two panels, and no seam is sewn
  through them.

## Consequences

- On the Pleated skirt sample the cloth inside the pleats lies under the skirt at the band, and about a
  quarter as much cloth passes through cloth (25 pairs of triangles where there were 105).
- The corner of a panel that lies inside a pleat is held two thicknesses under the cloth that shows: a side
  seam that ends there is that far open at the band.
- With no hip line the pleats are sewn flat only at the band and want to open just under it: there the sample
  has more cloth through cloth than before, at the pleat its split goes through.
- See [known-limits](../known-limits.md#pleats).
