# 0134. Cloth bends across a seam as beside it

**Date:** 23 December 2026
**Issues/PRs:** the pull request that adds this file, #74; changes the last point of [0095](0095-a-seams-fold-opens-and-holds-as-a-creases.md)

## Context

A closed seam with no fold was a hinge: it bent as if there were no cloth. Card sewn into a ring got a corner at its seam,
and a ring of two halves, as a sleeve or a skirt is, lay folded flat: 1 cm wide where 12.7 is right. On 12 December every
seam was made to resist, and it was taken back: the trousers stretched more and a pleated skirt stayed restless.

That trial also kept the far corners of the two triangles apart, as `m_folds` does inside a panel: a hard link, which
pulls. The bend alone is enough.

## Decision

- **Where no fold is asked, the two triangles beside a closed seam bend as two of one panel do**, by their fabric's
  stiffness. No link keeps their far corners apart.
- The rating's box folds all its edges by 90 degrees. Its upright ones had no fold, and stood square only as hinges do.
  With no fold its walls bulge, and it is not asked for a shape.

## What follows

- The ring of two halves is 12.5 to 13.1 cm wide all round.
- Nine samples stretch and rest as before, those that stopped it on 12 December among them.
- A seam that should make a corner, as a box's, needs a fold.
- The seam's allowance, which makes a real seam stiffer than its cloth, is not there.
