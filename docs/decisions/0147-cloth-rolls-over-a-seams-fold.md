# 0147. Cloth rolls over a seam's fold

**Date:** 24 December 2026
**Issues/PRs:** the pull request that adds this file; adds to [0103](0103-even-particles-and-cloth-kept-from-cloth-by-triangles.md)

## Context

A flap folded over at a seam, with less room than it is long, should lie in one soft belly: worked out apart from the
solver, as the strip of least energy, there is no other rest for it. With particles of about 0.8 and 1 cm, as a collar has,
flaps of 4.5 cm, 16 and 40 cm wide, stayed crumpled in a sharp Z under the seam at 52 of 96 particle distances, and most
often went through themselves there. Two causes:

- Cloth folds only along the sides of its triangles, so a roll goes through it from row to row. The rows beside the seam
  broke off before the panel's ends, where the particles of the side edges lie at other heights. A roll stuck there.
- Two triangles are pushed towards one plane with the sine of the angle between them, which is right for small
  bends. Laid right back on each other they were hardly pushed at all.

## Decision

- **Beside an edge whose seam folds cloth back, by more than 90 degrees, the rows lie as far apart as the particles on the
  edges it meets**, so each row ends at one of them. These rows are laid before all others, and those beside the edges it
  meets after all others: they lie across the way a roll goes. The last particle of a row is put a quarter of a piece
  further in when it would be too near the side edge.
- **Two triangles bent by more than 30 degrees also get the push they lack**, the angle less its sine, by turning them about
  their common side.
- All other panels keep the particles they had. The same rows were tried beside every edge, and beside every seam with
  a fold. They lie up to 1.3 times as far apart as even ones: a strip of card then swung too slowly at every particle
  distance, and boxes folded by 90 degrees went through themselves more often.

## What follows

- The same flaps are stuck at 1 of the 96 distances.
- Rows that lean from the side edges to the even distance over 5 or 10 pieces do not do: at 13 and 15 of 24 the wide flap
  stays stuck. A roll wants them straight all along.
- With only three rows from the seam to the free edge (particles of 1.3 cm for 4.5) it sticks at 9 of 24, before at 3.
  Such a flap needs finer cloth.
- A seam whose fold is changed from less than 90 degrees to more, or back, gets other particles on its two panels.
- Creases keep their rows as they were.
