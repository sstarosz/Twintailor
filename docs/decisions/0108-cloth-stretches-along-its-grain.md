# 0108. Cloth stretches by its warp, weft and bias, and each panel has a grain

**Date:** 19 December 2026, with the owner
**Issues/PRs:** #498

## Context

All cloth kept the sides of its triangles as long as they were cut, the same in every direction. A jersey did
not give, and a skirt cut on the bias fell as one cut straight.

## Decision

- A fabric has three more numbers: how much longer it gets, in %, pulled along its warp and its weft with
  100 gf for each cm of width, and on the bias with 5 gf. These are E100 and EB5 of the FAST tests, so they can
  be copied from a data sheet. The shear stiffness follows from EB5: 123 / EB5, in N/m.
- A panel has a grain, in degrees. With none of its own it has that of the panel it follows or was split from,
  mirrored where that is mirrored.
- The arrow that shows the grain on the table is off until asked for (View > Grain on the table). This is the
  owner's exception to [0081](0081-a-number-shows-on-the-table.md): the grain is for an advanced view.
- Each triangle is kept to its size along warp and weft and square between them, giving by those numbers, four
  triangles at once (SSE2). This takes the place of keeping the sides of triangles.
- A panel still being sewn, and a fabric whose three numbers are 0, keep the sides of their triangles as before.
- A file without the numbers gets 0, so it falls as it did. A new pattern's Cotton Poplin stretches a little.

## Why

- Kept by its sides, how much a triangle gives depends on how it lies to the threads, so no such cloth can have
  a warp and a weft.
- Sewn with the new rule, the shirt of the Fitted shirt and trousers sample crumpled into the trousers: 171
  to 446 places where cloth went through cloth, against 60 before. Sewn by the sides and stretched once
  it hangs: 41.
- Measured shear: a wool of 211 g/m² 31 N/m, a cotton jersey 20 to 34, a plain cotton 106, a satin of 115 g/m²
  13 to 27 ([a thesis, tables 3.1 and 5.19](https://etheses.whiterose.ac.uk/id/eprint/16070/1/Wang_Y_Design_PhD_2016.pdf));
  a denim 3.51 gf/cm·degree, 197 N/m ([a study of denims](https://li05.tci-thaijo.org/index.php/Textile/article/download/1056/583/9138)).
- Not found measured, and estimated: the stretch along warp and weft of all five ready fabrics.

## What follows

- On the bias cloth gives about two thirds of its number, and stretches in proportion however far it is pulled
  ([known limits](../known-limits.md#fab-fabrics)).
- How fast cloth stops swinging is in [0109](0109-cloth-loses-its-swing-as-it-bends.md); a stiffness of its own along warp and weft comes next.
