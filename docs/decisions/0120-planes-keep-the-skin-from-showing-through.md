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
- A plane's push holds the cloth back by friction as the body's does. The two sides of a seam share
  it: held back apart from each other, they opened a seam that was pulled hard.
- Planes start 1.5 seconds after the seams are drawn in. From the start they caught the seams in the armpits, and
  from the moment the seams are shut they held cloth that was caught between the arm and the side where it was:
  the T-shirt body was left pulled long at 11 of 14 particle distances, and at 5 with no planes. Waiting, at 6.
- Letting go of the triangles beside a caught one did as well as waiting, but on a lone arm it left cloth caught that the
  planes bring out. It is not in.

## Consequences

- Since seams are pulled by one force ([0119](0119-every-seam-is-pulled-by-one-force.md)), 12 triangles of the 14 samples
  still show skin. With particles 1.9 to 2.1 cm apart, samples 8, 9, 12 and 14 went from
  661 such triangles to 55 in 20 runs. Cloth goes through cloth as often as before.
- The physics tests have a sheet over tips of 1, 1.5 and 3 cm, and the probe counts the triangles the skin crosses.
- Until the planes start, skin can show through.
