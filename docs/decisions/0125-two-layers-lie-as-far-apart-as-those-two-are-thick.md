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

Seven versions were tried on the School uniform with jackets of three widths, 6 seconds each. Triangles of two garments
that cross at the end:

| Kept beyond the thickness | 98.5 cm | 99 cm | 100 cm |
| --- | --- | --- | --- |
| before: the thickest fabric and 1 mm | 25 | 6 | 87 |
| each pair, 1 mm | 19 | 37 | 78 |
| **each pair, 0.5 mm, 1 mm while sewn** | **17** | **0** | **0** |
| each pair, 0.3 mm, 1 mm while sewn | 121 | 0 | 59 |
| each pair at least 1.2 mm, 0.5 mm more while sewn | 24 | 10 | 19 |
| each pair at least 1 mm, 1 mm more while sewn | 139 | 212 | 188 |
| each pair at least 1 mm, 0.5 mm more while sewn | 338 | 166 | 142 |

With nothing beyond the thickness the shirt and the skirt went through each other within the first third of a second.

## Tried and left

The cause under it is that the body wins over cloth: it pushes the inner layer out through the one over it, and the
planes between the two do not hold it. Holding the inner layer by those planes, also right before the cloth is looked at
anew, and keeping the planes of a panel that crosses something elsewhere, each made the uniform worse. When that is
solved, the half millimetre can go.
