# 0073. A seam over creased cloth is as long as the cloth shows

**Date:** 7 December 2026
**Issues/PRs:** #304 (the follow-up of [0072](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md)); [0070](0070-a-line-divides-a-seam-once-and-a-cut-takes-its-cloth-with-it.md)

## Context

A seam paired the particles of its two sides by their share of each side's length on the flat panel. A top of
60 cm with creases that lay 18 cm over itself, sewn to a band of 42 cm, paired the cloth at 10 cm with the band
at 7 cm, though the folds put that cloth somewhere else: the stitches pulled the cloth against its creases. In
the same test the cloth was stretched by 38 %.

Pleats had met this already: what a pleat folds away is not sewn, and the cloth on either side of it meets one
place of what the edge is sewn to (`foldedAway`).

## Decision

- **Creases that fold the cloth right back do the same as pleats.** A crease of 160 degrees or more, held
  (hold above 0), that meets an edge across it (within about 12 degrees of a right angle on a straight edge)
  turns the cloth of that edge round. Walking along the edge, the stretch from where the cloth first runs
  back to where it has come as far again is laid over itself: it is folded away and not sewn, and the cloth on
  either side of it meets one place of the band. Two creases a depth apart, one each way (a knife pleat), fold
  away twice the depth.
- **It is the same function as for pleats** (`foldedAway`), so the seam's lengths, parts and stitches, and
  the cuts of the mesher, follow with no new path. The span depends on the way the edge is walked: the first
  crease met is the one where the fold starts, so the top of a skirt and its hem, walked in opposite ways,
  fold away the two sides of a pleat. Either sews the same cloth at one place of the band.
- **Other angles are not counted.** A fold of 90 degrees takes the edge out of line, and no band is that
  shape: the edge is sewn at its length, as before.

## Consequences

- A front of 60 cm with three knife pleats, sewn to a band of 42 cm, draws in with every stitch closed and
  stretches by 10 %, against 38 % before. That 10 % is the creases' own: the same pleats pinned by their top
  stretch by 6 %.
- A fold across the seam of an angle that is not half-way (say 120 degrees) is sewn at its flat length, and the
  limits are in [known-limits](../known-limits.md#creases).
- The layers of a pleat are sewn to the same place of the band, a layer's thickness apart; as with the Pleats
  layer, what lies between them hangs from the fold.

## Added on 24 December 2026: two sides folded alike

The side seam of a trouser leg whose hem is turned up by a crease goes across the crease on both of its sides. Each side
was cut down to what shows, by the way it is walked: the front's from the hem up, which left the 6 cm that are turned up,
the back's from the top down, which left the leg above them. The seam then sewed the turned up end of the one to the leg
of the other, and tore the leg (571 places where cloth went through cloth, stretched by 794 %).

- **Where creases fold both sides of a seam alike, nothing is left out**: the sides lie on each other folded as they do
  flat, so they are sewn by their whole lengths, the turned up part to the turned up part. Alike is: as many creases,
  each pair within 0.5 cm along the seam and turned to the same side of the garment. Where one side is longer and eased
  onto the other, a pair is measured from the seam's start, from its end and by its share of the length, and the nearest
  counts: measured from the start alone, a back 1 cm longer than the front was sewn right when the seam was drawn from
  the hem up and torn when it was drawn from the top down.
- A band, a flat side or a side folded elsewhere is sewn as before, to what shows.
- Pleats made by the Pleats layer are not looked at: their panels are sewn as before.
