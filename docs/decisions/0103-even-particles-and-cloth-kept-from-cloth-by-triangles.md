# 0103. Particles spread evenly, and cloth kept from cloth by triangles

**Date:** 15 December 2026, with the owner
**Issues/PRs:** the roadmap's "Cloth against cloth with triangles, not only particles"

## Context

The particles of a panel stood in rows across it, every triangle the same. Cloth folded along those rows
more readily than across them, so a drape showed the mesh. The particles are now spread evenly at random
over the panel and smoothed, so that the triangles are all about as large and lie no one way; along the
outline and along each crease and pleat line they still stand in rows.

The old solver, Particles, keeps cloth from cloth by keeping particles six tenths of their distance apart.
That holds only where the triangles are as even as the rows made them. On the evenly spread particles some
triangles are wider: cloth went through cloth there, two panels sewn to each other went through each other
beside their seam, and the T-shirt's back crumpled (stretched 312 %). Without rows along the outline the
T-shirt was right but the pleated skirt never came to rest. No spreading of the particles passed every
cloth test and draped every sample.

The owner chose, out of: keeping cloth from cloth by its triangles in the solver the program starts with;
keeping the rows and the even particles behind a switch; or tuning the particles further.

## Decision

- **Triangles is the solver the program starts with** (`Cloth::step`, `Session`, `Simulation`, the list
  under Simulation, the cloth probe). Two layers rest as far apart as the fabric is thick and 1 mm,
  whatever the particles' distance ([0083](0083-a-second-solver-beside-the-first.md)).
- **Particles stays in the list, as "Particles (old)"**, to compare on the same garment. It goes with the
  list once the roadmap's step is done. [0101](0101-a-crease-alone-keeps-its-sides-apart.md) is about its
  search and changes nothing by Triangles.
- **Rows along the whole outline**, sewn or not, and along every crease and pleat line. Particles inside
  are kept 0.85 of a particle distance from them: at 1.0 a strip three particles wide got a single row
  inside, a straight line it folded along.
- **The tests measure by the fabric's thickness**, not by the particles' distance: how far a sheet rests
  above another (its middle height), how far a fold is pulled sideways (along the hand's way, at the line
  it is laid on, not at the particle nearest it).

## Why

Contact by triangles is the one that does not depend on how the particles lie, which is what the even
particles change. It was there already, tried beside the old one for a week. With it the T-shirt's back is
clean (1 crossing, the old way on rows 33) and the fitted shirt's collar shows no cloth through cloth (19
crossings against 69).

## What we gave up

- **Speed.** A step takes 1.2 to 2 times as long as by Particles on the rows: the T-shirt and trousers
  40 ms against 21.5 ms, the fitted shirt 47 ms against 30 ms. A third of it is the search for cloth near
  cloth, made about once a step while the cloth moves. Sorting points into its grid instead of boxes made a
  step about 15 % faster, but one seam-fold test then missed by a few degrees; it is left for its own change.
- **The pleated skirt sample** keeps about 160 crossings, most where the waistband's top edge folds over
  the skirt, against 18. How many crossings stay changes much with small changes (5 to 160 in trials).
- Found on the way, not changed: a stitch that holds a fold in front of the cloth pulls at a place off the
  cloth, which turns a knife-pleated skirt round the body. Without rows along the outline nothing held it.
  Pushing the cloth round the stitch back as much as the pull turns it stopped the turning; it is in the
  known limits, for its own change.
