# 0094. A pleat's folds are lines, and a Crease on one presses that fold its own way

**Date:** 11 December 2026, with the owner
**Issues/PRs:** #322, #319, follows [0093](0093-pleats-on-an-arc-fan-out.md), [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md) and [0072](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md)

## Context

Every fold of a pleat was folded flat and held, from the pleated edge to the side across. A skirt whose
pleats are pressed at the waist and open towards the hem, or one soft pleat among pressed ones, could not
be made. The owner's case: the flared skirt of 0093, 12 pleats a half, every fold pressed at the waist and
60 degrees more open at the hem; and one fold of it softer than the rest.

The owner asked for the crease of all folds set to one value, or of one fold to its own, and proposed how:
the lines a Pleats layer makes are selected like any line, and a Crease put on one overrides the Pleats
layer for it. Asked which numbers: the angle is enough, all three are welcome.

## Decision

- **The Pleats layer has a crease's three numbers for all its folds**: Angle (how far each fold is turned at
  the pleated edge, 180 is flat), Hold, and Opens (how much less it is turned at the side across). As made
  they are 180, 1 and 0: pleats in files saved before are as they were.
- **Each fold is a line with a name**: the visible fold and the inner fold of pleat 1, 2, 3 and so on,
  counted from the pleated edge's start, a box pleat as two pleats. The owner chose the number over the
  place along the edge: pleat 3 stays pleat 3 when the count or the depth changes.
- **A Crease layer on a fold replaces the Pleats layer's numbers for that fold.** Switched off or removed,
  the fold is the Pleats layer's again. No list of exceptions inside the Pleats layer, and no new layer.
- **The pleat keeps the way its folds turn.** Only the size of a Crease's angle counts on a fold, and it
  opens from the pleated edge to the side across, as the layer's does.
- **A Crease on a pleat that is gone** (fewer pleats now) is a problem of that Crease layer, which says to
  give the Pleats layer more pleats or take the crease away. The pleats are made all the same, and the
  crease is back when the pleat is.
- **A mirror's image of a fold has the fold's name**, so both sides are creased alike.
- **Pleats start shut in 3D whatever they are pressed to**, as they are sewn at their edge; the cloth opens
  them as far as their numbers let it. A crease the cloth has for a pleat says so (`CreaseLine::laidShut`).
- **A crease fades out where it is hardly turned.** Turned less than 30 degrees it holds as much less
  firmly, and where it is not turned at all it is no crease: the cloth bends as anywhere else. So a fold
  that opens all the way is pressed at the waist and plain cloth at the hem, and not a line held flat.
  This is so for every crease, not only a pleat's.
- **No crease is a sharp line in 3D.** Cloth has a round edge also where it is pressed, so the view lights
  the cloth round a crease, in a band 3 mm wide on each side, by how the cloth really lies there and not by
  the crease's numbers. The band is points of the drawing only (`Surface::between`): the cloth has no more
  particles for it, so a step takes as long as before. Particles of their own beside each crease, which
  would make the fold itself round, were weighed and left: they slow every step and change how pleats
  drape, for a roundness of a few millimetres.
- **Nor is a seam.** Cloth folded along a closed seam has one normal on both sides, out of the fold, and
  the same band beside it. Before, two sides more than 90 degrees apart each kept their own, and the seam
  showed as a hard edge.
- **On the table** the Crease tool takes a pleat's fold as it takes a line. The click makes the Crease layer
  with the numbers the fold had, to be changed in the layer. A fold with a crease of its own is drawn
  thicker and always has its angle by it; a fold that opens has its angle by the pleated edge too. The
  Pleats card has a Folds row with the three numbers.
- **In a file** such a line is written `f <layer> <fold>`; a Pleats line has three more values, and one
  without them is read folded flat, held, not opening.

## Why

A fold is a crease to the cloth already (0077), and a Crease is what the artist knows for "how sharp is
this line". Naming the fold lets the layer that exists carry the exception, with its undo, its switch and
its place in the list.

## What we gave up

- A fold cannot be turned the other way by a Crease: that is the pleat's kind.
- A Crease on a fold has no card on the table: its numbers are typed in the Attribute Editor, as any
  Crease's are. (Given back by [0096](0096-a-line-is-selected-as-an-edge-and-a-crease-set-on-a-card.md).)
- The seam on the pleated edge still sews the pleats folded flat. An Angle much under 180 pulls against
  that seam; Opens is the number for a skirt that is pressed at the waist and soft below.
- The line a fold is laid on is no fold and has no name. Stitches stay one number of the layer.
- A Hold under 1 lets the layers of a pleat pass through each other more often.
