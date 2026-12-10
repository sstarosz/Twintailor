# 0080. How far down pleats are stitched is a number of its own

**Date:** 9 December 2026, with the owner
**Issues/PRs:** changes [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md)

## Context

A hip line did two things. In the pattern it gave the panel the cloth the hips need: each pleat takes in
less at the hip line than at the waist. In 3D it also stitched every pleat shut from the waist down to it.

Those are different skirts. Pleats pressed and sewn into a waistband hang free from the band. Pleats
topstitched over the hips are held flat for some way and open under it, and how far is the pattern maker's
choice, not the hip line's.

The owner: the hip line should only add the cloth round the hips, and sewing the pleats is a choice of its
own, a length, so that the folding is controlled from top to bottom. Pleats is a tool that saves repeated
work, not a way to one kind of skirt. A pattern that is right drapes right; one that is too narrow for the
hips is the pattern maker's to mend.

## Decision

- **The hip line shapes the pattern only.** It stitches nothing.
- **`Pleats::stitchedDown` is how far across from the pleated edge each pleat is stitched down**, as 0077
  describes the stitches: 0 nothing, which new pleats have; short of the hip line, to it or past it; further
  than the panel reaches is all the way. It needs no hip line.
- **A length, not a share**: every number of a pattern has a unit, and a formula gives a share where one is
  wanted (`= hip_line`, `= skirt_length / 2`).
- **It is a field of the layer like the others**: typed or pulled on the pleats' card on the table and in the
  Attribute Editor, set by `SetField`. No command of its own.
- **The table shows it**: a thread in the seams' colour along each pleat's fold as far as it is stitched,
  with a bar where it ends. Where the stitches are is worked out in one place (`stitchesOf` in `core`), which
  the mesh and the table both read.
- **A file written before** has pleats without it. They are read stitched down to their hip line, as they
  draped then.
- **The Pleated skirt sample** has a parameter `stitched_down`, 14 cm as its hip line: the same skirt as
  before.

## Consequences

- The sample sews shut on the avatar at every length from 0 cm to all the way: with 0 its pleats hang free
  from the band, with 60 cm it is shut to the hem.
- Where its stitches end short of the hip line or under it, a pleat's visible fold is a crease in one more
  piece, so that a particle lies where they end.
- A pleat a split goes through is still not stitched (changed by
  [0082](0082-a-pleat-a-split-goes-through-is-stitched-across-its-pieces.md)).
- A stitch as a tool of its own, anywhere and between any cloth, is still to come; these stitches then
  become stitches the artist can see.
- See [known-limits](../known-limits.md#pleats).
