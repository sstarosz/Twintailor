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
- **Only in one panel** (changed by [0082](0082-a-pleat-a-split-goes-through-is-stitched-across-its-pieces.md)). A pleat a split goes through has its layers in two panels, and no seam is sewn
  through them. Sewing them was tried four ways and each left more cloth through cloth: the pieces of a split
  are laid one by one, so the two halves of the pleat do not start folded into each other.
- **The layers are sewn as far as their panel goes.** A pleat near the side of its panel has its layers
  under the next panel too. Following the cloth that shows over the seam between the two was tried: over the
  sample's range of pleats it left as much cloth through cloth, and a skirt with a slanted hem no longer
  came to rest.
- **A stretch between two cuts that one side of a seam cannot take is left unsewn.** An edge takes no cut
  nearer than a quarter of the particle distance to one it has. The layers of a pleat end where no other cut
  is, so one side of a seam can have a cut there that the other has not; the few millimetres between it and
  the next cut are then sewn to nothing, instead of one particle to two places.

## Consequences

- On the Pleated skirt sample the cloth inside the pleats lies under the skirt at the band, and about a
  quarter as much cloth passes through cloth (25 pairs of triangles where there were 105).
- The corner of a panel that lies inside a pleat is held two thicknesses under the cloth that shows: a side
  seam that ends there is that far open at the band.
- With no hip line the pleats are sewn flat only at the band and want to open just under it.
- See [known-limits](../known-limits.md#pleats).

## Added 10 December 2026: beside the stitches the layers keep their order

The owner saw the back of the cloth show through its front under the band of the Pleated skirt sample, a
patch at every pleat. The stitches held each layer's particles in their order, but beside them nothing
did: particles beside a stitch are left out of what keeps cloth from cloth, and two layers a millimetre
apart, of triangles that do not match, cross between their particles.

- **A stitch through layers says an order for the cloth beside it.** A particle beside the stitch's
  second particle stays on its side of the triangles round the first (two triangles from it, not past a
  crease), and a side at the one stays on its side of a side at the other: the diagonals of two layers
  cross while every particle is on its side. They are held half a millimetre apart, or half of what the
  stitch holds, and moved back three quarters of the way at a time; all at once, the cloth does not rest.
- **A fold that is stitched down is a stitch through layers too** (`Stitch::under`, negative): from the
  line it is laid on, the fold is held two layers in front, at most 2 mm. Sewn to that line at no
  distance, the fold's two layers and the cloth under it met in one place and had no order there.
- **The fold is held off its cloth only once the seams are shut.** A stitch that pulls sideways at a
  particle standing off the cloth turns the cloth round, and every fold of knife pleats turns it the same
  way: with the fold held off from the start the skirt went half way round the waist while it was sewn.
- Tried and dropped: the order on every second or third sub-step (the cloth did not rest), the order of
  the cloth that shows against the triangles of the layers under it as well (it did not rest), and a
  fold held off its cloth by the whole of two thick layers (a 5 mm fabric did not rest).
