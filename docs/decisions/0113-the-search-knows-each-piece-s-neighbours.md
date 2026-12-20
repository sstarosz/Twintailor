# 0113. The search for cloth near cloth knows each piece's neighbours beforehand

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #497

## Context

The search for cloth near cloth was 40 to 55 % of a step. About 97 % of what it looked at was cloth next to itself in
the mesh, found again in each search only to be passed by. Between searches every pair it had listed was measured
again ten times a step, though few of them could touch.

## Decision

- The triangles, sides and particles are put in groups of eight by where they lie in the pattern, with boxes round the
  groups, once for a cloth (`Nearby`). A search works out the boxes anew and compares eight at a time.
- Which pieces are next to which in the mesh, or sewn to it, is worked out once too, a bit for each piece of a group.
- Between two searches only pairs that can have come near enough to touch are measured again: no nearer than they were
  at the search less what both have moved. Of the others, a particle's room to move is what that leaves.
- The pairs are pushed apart in the order they were before: by particle, then by place in space.

## Why

- Cloth that is together in the pattern is together in space, so the groups stay good however the cloth hangs.
- Put in the order of the mesh, the Fitted shirt and trousers sample ended with 417 crossings on average over 15
  particle distances, against 292. It may be chance, but the old order costs little.

Measured in turn with the version before, the best of 4, over the first seconds in which a garment is sewn: a step of
the T-shirt and trousers 21.7 to 14.7 ms, of the pleated skirt 22.0 to 17.5 ms, of the flared pleated skirt 27.4 to
21.1 ms. The search itself takes about half the time.

## What follows

- With the room measured for all pairs the garments fell the same to the last digit. With this one a few settle a
  little differently; crossings and open seams stay about as they were.
- Making the groups and the neighbours is work for each new cloth, done in its first step.
- Pushing pairs apart and the stitches are still on one core.
