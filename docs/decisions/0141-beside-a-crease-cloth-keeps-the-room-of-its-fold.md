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
  with the room of the wedge and no friction: 0150 passes them by only where a crease ends inside a panel,
  and is pressed short of shut (170 degrees).

## Tried and left

- More room in the fold, twice the layer: as calm, but stiff cloth asked to fold 170 degrees stopped at 160.
- A fold that gives: it had to be as soft as the cloth beside it before the pleats came to rest.
- Cloth on either side of a crease looked at as at any other fold (0150), without a list of its own. In a heap it keeps cloth
  out of cloth: gentle creases go through at 2 of 12 particle distances, not 5, six sharp ones under a heavy sheet at 1, not 4.
  But it pushes pleats open while they are sewn, and they tip over their waistband: at 5 of 10 distances, against 2 of 12 as it is.
  Without the push, always or only while sewing, the band tips over at as many, or the heap is as before.

## Added 25 December 2026: this and pull request 611, which did the same another way

On main [0150](0150-neighbours-are-passed-by-while-flat.md) had been added to meanwhile: across a crease pressed to 170 degrees
or more neighbours are looked at as at any other fold, but only once the panel's seams are shut. Both cannot stay. This one does,
with two changes:

- **Layers beside a crease are kept apart also while their panel goes through itself.** They were left alone then, and one place
  through itself let the whole pleat through.
- **What lies beside a stitch in the middle of a panel is kept off the layer it is stitched to.** The search passes by what is
  beside a seam, as the two sides of a seam go on into each other. But a pleat stitched down lies on the cloth beside it: the
  first particle under the stitching was not kept off that cloth, and went through it. This was behind most of what still
  failed, and it was so on main too.

A strip with four pleats sewn to a band, particles 2 to 2.95 cm apart, goes through itself after 3 seconds:

| Pleats, start | main (611) | this before | this now |
| --- | --- | --- | --- |
| 180 degrees, at the band | 1 of 20 | 10 of 20 | 0 of 20 |
| 176 degrees, at the band | 0 of 40 | 10 of 20 | 1 of 20 |
| 180 degrees, 25 cm from the band | 18 of 40 | 9 of 20 | 3 of 20 |

611's own test passes unchanged. Tried and left: 611's way in here, without waiting for the seams (as many failed as in "this before");
the second change also for a panel stitched onto another: the waistband of the Pleated skirt then went through it at 4 of 12
distances, 0 without.

One part of 611 had been lost by this and is back since 26 December: a crease pressed to 170 degrees or more that ends inside its
panel. The panel is one layer then, as both sides of the crease go on into each other round its end, so its two halves were
neighbours across a crease and passed by. Hung strips with four such creases went through themselves at 18 of 48 starts, now at 0.
