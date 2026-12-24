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
- Parts of one panel are still not asked to be further apart than 0.8 of what they are in the pattern (0083), so a fine
  mesh of a thick fabric does not push itself out of shape.
- What is met in the search is first told apart along the way between the two middles. This leaves out only what the nearest
  places would leave out too, so it changes no result.

Tried, and not kept:

- To look at every pair. A particle may go part of the way to the nearest cloth, so flat cloth held itself back when it
  fell fast: a sheet fell 1.4 m where it should fall 1.9. Two panels sewn with a fold turned in the air at 18 of 24
  particle distances (main 4).
- To look at every pair, but count neighbours in the way a particle may go only once they may touch. The drape was right,
  but a step of a T-shirt of 1 cm particles took 895 ms (main 275).

## What follows

- The sheet in a heap is clean at all 24 distances.
- In the physics rating cloth that is folded sharply goes through itself less. Mean number of crossings at the end, 20 particle
  distances each: a ruffle three times as long as its seam 8 (before 49), one twice as long 0.5 (4), two pressed knife
  pleats 0 (3), a box with folded corners 0.6 (4). The other answers stay as they were, but for chance.
- The pressed pleats move a little longer: 0.6 cm/s at 4 to 6 seconds (before 0.07).
- A step takes as long as before: 278 ms for a T-shirt of 1 cm particles (before 275), 94 ms for the school uniform (104).
