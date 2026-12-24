# 0141. Beside a crease cloth keeps the room its fold leaves

**Date:** 23 December 2026
**Issues/PRs:** the pull request that adds this file; with [0101](0101-a-crease-alone-keeps-its-sides-apart.md) and [0118](0118-a-fold-turns-as-far-as-it-is-asked.md)

## Context

Pleats of 180 degrees sewn into a band never came to rest: 1 mm cloth went at up to 28 cm/s for good. A fold turned
shut leaves a wedge: a layer of room at the far corners of its two triangles, nothing at its line, half a layer halfway.
Cloth against cloth asked for a whole layer everywhere, also halfway, where the slanting sides of the two triangles
cross. The fold pressed them together, the contact pushed them apart, in every sub-step. Switching either off made the
pleats rest.

It showed only once cloth near cloth could go as fast as it falls; the speed limit before that held it still.

## Decision

- **Between two places on either side of a crease cloth asks for as much room as the wedge has there**, a whole layer from
  where the crease's triangles end (`wedgeEnds`).

## What follows

- Of 48 plain pleated strips (three fabrics and pleats, 16 particle distances) none goes faster than 5 cm/s in its sixth
  second; 30 did. That the layers do not rub there either ([0132](0132-cloth-has-room-along-its-way.md)) brings the last five
  under 1 cm/s.

- Neighbours in a panel are looked at only where the cloth is folded between them
  ([0150](0150-neighbours-are-passed-by-while-flat.md)). Beside a crease that divides a panel the search lists them always,
  with the room of the wedge and no friction: 0150 passes them by only where a crease ends inside a panel.

## Tried and left

- More room in the fold, twice the layer: as calm, but stiff cloth asked to fold 170 degrees stopped at 160.
- A fold that gives: it had to be as soft as the cloth beside it before the pleats came to rest.
- Cloth on either side of a crease looked at as at any other fold (0150), without a list of its own. In a heap it keeps cloth
  out of cloth: gentle creases go through at 2 of 12 particle distances, not 5, six sharp ones under a heavy sheet at 1, not 4.
  But it pushes pleats open while they are sewn, and they tip over their waistband: at 5 of 10 distances, against 2 of 12 as it is.
  Without the push, always or only while sewing, the band tips over at as many, or the heap is as before.
