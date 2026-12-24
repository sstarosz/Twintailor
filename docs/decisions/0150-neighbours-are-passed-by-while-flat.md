# 0150. Neighbours in a panel are passed by only while the cloth is flat between them

**Date:** 24 December 2026, for the owner to accept
**Issues/PRs:** #248
**Changes:** [0083](0083-a-second-solver-beside-the-first.md): what is passed by when near cloth is looked for

## Context

- Two parts of a panel nearer than 1.2 sides in the flat pattern were passed by, both when cloth is pushed off cloth and
  when it is looked through for crossings. The reason given was that the mesh holds them apart.
- The mesh does not. In a heap a triangle folds over onto one that is next to its neighbour, with no corner in common,
  and goes through it unseen. From there the tangle spreads to cloth that is looked at.
- A light sheet stood on its edge that sinks in a heap under a heavy one went through itself at 11 of 24 particle
  distances from 1.9 to 2.6 cm. Each first crossing that was traced was between two triangles 0.7 to 1.04 sides apart
  in the pattern.

## Decision

- Two parts of one panel nearer than 1.2 sides in the pattern are passed by only while the cloth lies flat between them:
  while their middles are at least 0.8 as far apart as in the pattern. Once it folds there, they are looked at like any
  other cloth. What has a corner in common is passed by always, as before.
- Across a seam nothing changes: a particle and what lies within 1.2 sides of the one it is sewn to are always passed by.
  Two panels have no common pattern that says how near the two may come.
- Across a pressed crease nothing changes either: neighbours on either side of it are always passed by. The crease itself says
  how its two sides lie.
- Parts of one panel are still not asked to be further apart than 0.8 of what they are in the pattern (0083), so a fine
  mesh of a thick fabric does not push itself out of shape.
- A particle may go part of the way to the nearest cloth. A neighbour counts for that only once the two may touch: else the
  pair that is looked at in one step and passed by in the next would hold cloth back in the one and not in the other.
- Two neighbours on either side of a fold are asked to be as far apart as the wedge between them is wide when the fold is
  shut: a layer where the fold's triangles end, nothing at its line.
- The search keeps a list of neighbours made once. In each search it only looks how far their middles are apart, so flat
  cloth costs next to nothing.

Tried, and not kept:

- To look at every pair. Flat cloth held itself back when it fell fast: a sheet fell 1.4 m where it should fall 1.9. Two
  panels sewn with a fold turned in the air at 18 of 24 particle distances (main 4).
- To let folded neighbours count for the way a particle may go, and to ask a whole layer of room at a fold: two pressed
  pleats went on moving at up to 4.5 cm/s and never came to rest.
- To look at neighbours across a pressed crease too. It kept two pressed knife pleats clean (0 crossings, else 3), but pushed the
  pleats of a skirt open, and they tipped over the waistband sewn to them. Folded places of the band, 12 particle distances and 8
  starts each: 185, on main 87, and 87 with creases passed by. Without the push, only kept from going through: 102.
- To look at every pair in the search itself: right, but a step of a T-shirt of 1 cm particles took 895 ms (main 275).

## What follows

- The sheet in a heap is clean at all 24 distances.
- In the physics rating cloth that is folded sharply goes through itself less. Mean number of crossings at the end, 20 particle
  distances each: a ruffle three times as long as its seam 7 (before 49), one twice as long 3 (4), a box with
  folded corners 2 (4). Two pressed knife pleats are as before (3).
- A narrow band of finer particles, folded up over the end of a tube on a post, goes through the tube at 2 of 24 distances
  (before 24).
- Pressed pleats come to rest as before.
- Smooth garments take as long a step as before (T-shirt, T-shirt and trousers). Cloth that is all folds has more near it to look at: the Pleated skirt
  takes 24 to 27 ms a step (before 22), the Flared pleated skirt 36 ms (29 to 34).
- Neighbours that lie flat when near cloth is searched for are not in the list, and nothing keeps them apart until the next search. That comes at the latest
  when two particles may have come 0.3 cm nearer to each other. By that, particles 0.7 cm apart and more should not fold shut unseen; finer cloth that moves fast could.
