# 0120. Planes keep the skin from showing through between the cloth's particles

**Date:** 21 December 2026, with the owner
**Issues/PRs:** none

## Context

Small holes were left in draped cloth at the tips of the shoulders and the breasts: only the cloth's particles were
kept off the body, and a triangle 2 cm wide is flat where the body under it is round. Over the 14 samples, 105
triangles had skin showing through after four seconds.

## Decision

- Each triangle of cloth is looked at in places at most 0.7 cm apart. Where the skin is rounder than its corners say,
  a plane between the skin and that place keeps it at least 1 mm off, as planes keep cloth from cloth
  ([0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)).
- The planes come from the grid of distances to the body, not from the skin's triangles: an avatar may have two
  million. Between its points the grid cuts narrow rounds off; `DistanceField::contactOnRounds` puts that right, and only
  the planes ask it. Used for every particle, it stretched the cloth in the T-shirt's armpit.
- A plane's push holds the cloth back by friction as the body's does, counted once. The two sides of a seam share
  it: held back apart from each other, they opened a seam that was pulled hard.
- Planes start 1.5 seconds after sewing began. From the start they caught the seams in the armpits.

## Consequences

- One triangle in the 14 samples still shows skin (the stockings). With particles 1.9 to 2.1 cm apart, four samples
  went from 339 such triangles to about a dozen in 20 runs. Cloth goes through cloth as often as before.
- The physics tests have a sheet over tips of 1, 1.5 and 3 cm, and the probe counts the triangles the skin crosses.
- Until the planes start, skin can show through.
