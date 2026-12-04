# 0064. Pleats widen a panel along a straight edge

**Date:** 4 December 2026, with the owner
**Issues/PRs:** #232

## Context

The school uniform's skirt has knife pleats all round: each half 33 cm at the waist, 12 pleats each hiding
2 x 3 cm, so 105 cm of cloth, sewn to a 66 cm waistband. Drawn by hand, every pleat was a panel of its own,
and the band had to be sewn to every top: twelve panels and twelve seams for one half.

## Decision

- **Pleats are one layer on a straight edge**: how many, how deep and which kind (knife laid towards the
  edge's end or its start, or box). They are spread evenly along the edge as it is before the layer, so its
  finished length stays. A knife pleat takes twice its depth of cloth, a box pleat four times.
- **Each pleat runs straight across the panel** to the side across, which must be a straight edge parallel to
  the pleated one; everything past it moves along the edge. No edge is split, so the edges keep their names
  and a seam on the top is one click. Where that cannot be, the layer says why.
- **A seam on the pleated edge sews only what shows**: the cloth folded away is skipped, and both ends of each
  hidden stretch are stitched to one place of the other side. The band is as long as the finished top.
- **The Pleats tool** pleats the edge clicked with a guess (about one pleat every 4 cm, half as deep as the
  room between them) and opens a card by the edge for the count, the depth and the kind; Enter keeps, Escape
  takes it back, one undo step. Every pleat has the same depth.
- **In 3D a pleated panel starts folded at the pleated edge, opening towards the side across**: at the edge
  each pleat lies pressed flat, its hidden cloth behind the face; it opens evenly until it lies flat at the
  side across. Each height is laid about its own middle. The mesh has particles along every fold, so no
  triangle lies across one.

## Why

One layer keeps the skirt parametric: the waist changed, the pleats follow; twelve pleats become eight with
one number. Sewing what shows lets the band be as long as the waist, as it is sewn in real life. Starting
folded at the waist puts every stitch next to its place on the band, so the seam closes; opening below it
keeps the hidden cloth out of the body, since a hem with all its pleats pressed would be 72 cm round over
hips of about 100.

## What we gave up

- Pleats laid flat in 3D from the start were tried: the band then had to gather three times its length and
  tore. Pleats folded all the way down started inside the hips.
- The pleats are not pressed below the seam: knife pleats open into a flare until a crease holds them
  (#304).
- Pleats of different depths, or on part of an edge, are separate panels.
