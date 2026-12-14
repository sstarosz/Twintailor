# 0101. A crease alone keeps its two sides apart

**Date:** 14 December 2026, proposed; it waits for the owner
**Issues/PRs:** PR #417 (the knife pleat test that failed on it)

## Context

With more sub-steps for finer cloth, the knife pleats pressed by creases did not come to rest: the fastest
particle went at 3.5 to 7 cm/s for as long as the panel hung, and at 1 cm the layers went through each
other. Two rules decided the distance of the same particles. The crease does it by its angle and the gap
its layers need, and the search for cloth near cloth kept the same particles apart by their distance as
well. Neither could win, and the cloth went to and fro. Switching either off made the panel settle.

## Decision

- **Particles on the two sides of a crease, each within 1.25 particle distances of its line, are left to
  the crease** (`besideACrease`, `acrossACrease` in `Cloth.cpp`): the search for cloth near cloth does not
  pair them.
- **Two particles that each lie on a crease turned the same way are left to the creases too**
  (`onACrease_`): they are the edges of folds, which meet side by side as a knife pleat's fold meets the
  next pleat's. The two folds of one pleat are turned opposite ways and lie a layer apart: they are kept
  apart as all other cloth. Left to the creases as well, the flared pleated skirt sample did not come to
  rest on the avatar (3.6 cm/s against 1.1).
- All other pairs are kept apart as before, layers of the same pleat that two creases lie between
  included.

## Why

The crease knows the right distance and the search does not: the search's distance is a share of the
particle distance, the crease's is the fabric's layer gap. It is the smallest change that ends the fight,
and the cloth with no creases is untouched.

## What we gave up

Two folds that meet are not kept apart by their particles; only the triangles' own search keeps them from
going through each other. A fold narrower than two particle distances twitches more than before: a knife
pleat of 3 cm folds at 2 cm goes at up to 12 cm/s, where it went at 2.2 (in `docs/known-limits.md`).

## The next steps

Each one small, with a test that fails without it:

1. This change, with the test that knife pleats stay at rest at 2, 1.5 and 1 cm.
2. Folds narrower than two particle distances. What moves at 2 cm is the pair of meeting fold edges:
   kept apart by the particle distance, the 1 cm pleats go through each other; by the layer gap, the narrow
   fold rests (1.4 cm/s) but the 1 cm pleats do not. Still open: a distance between the two by how wide the
   folds are, or a note on the table that the fold is narrower than the cloth can show.
3. The pleated skirt sample whose hem is cut on a slant, which twitches now and then: measure it again
   after step 1 and fix what is left.
