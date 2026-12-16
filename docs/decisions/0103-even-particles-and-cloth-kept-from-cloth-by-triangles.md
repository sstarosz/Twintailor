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
- **A pleat's stitch-down may lie aside** of where it is sewn by as much as the layers between are thick
  (see below).

## Stitches, contact and friction (16 December 2026, with the owner)

On the even particles the pleated skirts did not rest: the band's seam was dragged into the body, the
skirt's top slipped out from under the band, and stitched-down pleats sent the skirt round the waist, some
50 degrees a second (on main too, at 10 cm stitched down). The owner asked whether that was fixing symptoms;
three causes were found, and the owner chose to remove all three:

- **Contact adds no speed.** Cloth pushed away from cloth keeps none of that push as speed away from it.
  Where a stitch or a fold holds cloth against cloth, the two pushed each other to and fro and the cloth
  never rested.
- **One distance between layers.** A stitch through layers holds them as far apart as cloth keeps from
  cloth (the fabric's thickness and 1 mm), not their thickness alone, so stitches and contact no longer
  fight over a millimetre.
- **A stitch through layers is sewn to a place on the cloth**, inside the triangle it falls in, and pulls
  only along the thread: it pushes the cloth nowhere as a whole. The band's stitches, sewn in from the
  edge, are held straight across the cloth; a pleat's stitch-down only no further than the layers are
  thick, because held across, the folds of knife pleats all pull the same way and turn the skirt.
- **The body's friction acts once a sub-step**, after the stitches, lengths and contact, by all the body
  pushed the cloth out in it. Applied in the middle of the corrections, it undid part of each, they redid
  it, and the two together ratcheted a garment round the body: this was the turning skirt. It holds back by
  how far the cloth was pushed in all, so that cloth pressed from two sides, between an arm and the body, is
  held too; the old Particles solver keeps its friction after each pass.

The pleated skirt sample then ends with no crossings, against 18 on main, and sample 13 rests at every
stitched-down length tried (0 to 40 cm).