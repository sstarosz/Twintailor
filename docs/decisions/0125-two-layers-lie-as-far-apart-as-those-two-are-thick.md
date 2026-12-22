# 0125. Two layers lie as far apart as those two are thick, and half a millimetre

**Date:** 22 December 2026
**Issues/PRs:** #497

## Context

Every layer kept from every other by the thickness of the thickest fabric in the scene, and a millimetre
([0083](0083-a-second-solver-beside-the-first.md), [0103](0103-even-particles-and-cloth-kept-from-cloth-by-triangles.md)).
The rating shows it: sheets 1 mm thick rested 2 mm apart, a pile of five twice as high as it should be. In the School
uniform sample a shirt of 0.3 mm stood 2 mm off everything, because its jacket is 1 mm thick.

## Decision

- Two layers rest half of each one's thickness apart, and half a millimetre (`apartWhenTouching`). Each pair has its own.
- Half a millimetre more while seams are drawn shut, when the cloth is fast.
- The stitches that go through layers, and the start pose of a folded panel, use the same distance.
- How far ahead the solver looks for cloth is as before: it is not what the layers rest at.

## Why half a millimetre is left

With nothing beyond the thickness the shirt and the skirt of the School uniform went through each other within the
first third of a second. How much to leave was tried on the uniform with jackets of six widths, 6 seconds each. The
average number of triangles that cross at the end:

| Kept beyond the thickness | all | of two garments |
| --- | --- | --- |
| before: the thickest fabric and 1 mm | 141 | 20 |
| each pair, 0.5 mm, 1 mm while sewn | 140 | 51 |
| each pair, 1 mm | 101 | 20 |

These numbers differ much from one width to the next (0 to 112 between garments), so they do not decide alone. The
owner tried the last two in the window and chose half a millimetre: the skirt lies better over the shirt, and the
jacket's seams are shut. With 1 mm he saw a crack along them; measured, up to 0.3 mm stays open there, and 0.01 mm with
half a millimetre. The spot where the shirt shows through the jacket he pulls out by hand.

## What we gave up

In the rating, cloth drawn over itself at 300 cm a second keeps more crossings 2 s after (14 for 4 at 2 cm, 11 for 0 at
1 cm), and so does a curtain pushed at 300 (6 for 2). A hanging box of cotton still moves at the end (3.5 cm/s for 0.2).
Distances and folds of 170 and 180 degrees are nearer right. All together it is as before: 92.8 for 92.9.

## Tried and left

The cause under it is that the body wins over cloth: it pushes the inner layer out through the one over it, and the
planes between the two do not hold it. Holding the inner layer by those planes, also right before the cloth is looked at
anew, and keeping the planes of a panel that crosses something elsewhere, each made the uniform worse. Making cloth that lies on
the body give way less than the cloth over it helped one jacket width of three and not the others. When this is solved,
the half millimetre can go.

It comes back at one place: at the back of the uniform's right elbow the shirt showed through the jacket's sleeve in
most runs with the new distance and in none before it.
