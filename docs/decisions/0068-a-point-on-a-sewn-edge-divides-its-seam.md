# 0068. A point on a sewn edge divides its seam

**Date:** 6 December 2026, with the owner
**Issues/PRs:** changes part of [0067](0067-a-split-through-pleats-leaves-them-to-both-pieces.md)

**Replaced by [0097](0097-a-point-leaves-a-seam-whole.md):** a point leaves a seam whole.

## Context

A point put on an edge splits it in two. Until now a seam over that edge stayed one seam, with one stretch
that walked over the new corner. The owner wants more: with a point on a sewn edge, the seam becomes two,
so that the user can keep both or take one away. A front and a back sewn side to side are one seam of 30 cm
to 30 cm. A knee point 10 cm down the front's side should give front 0 to 10 cm sewn to back 0 to 10 cm, and
front 10 to 30 cm to back 10 to 30 cm, and a click on either part chooses it, Delete removes it.

## Decision

- **A new corner on an edge divides every seam that passes it into two seams, one each side of the
  corner.** Together they sew what the one seam sewed. It is done by the Point and the Line commands
  (`AddCorner`, `AddLine`), in the same undo step as the point, and there is no new verb or option: the user
  who does not want the part takes it away like any seam.
- **The other side is divided at the same share of its length**, as the cloth is stitched and as the pieces of
  a seam are told apart ([0063](0063-a-seam-is-sewn-straight-unless-turned.md)). A seam of several stretches is
  divided in the stretch the point is in, and the stretches of the other side stay whole except the one the
  share falls in; where the share falls between two stretches, no stretch is cut. The place that is made on
  the other side is a place by length on its edge (`OnEdge`), not a corner: if that edge changes length, the
  place moves with it.
- **Each stretch keeps its way** (`forwards`), so a side walked backwards is divided the same way.
- **The first seam keeps the old seam's place in the document and its id**; the others come after the last
  seam. A seam that is off gives seams that are off.
- **A point at a stretch's own end, or at the start or the end of the seam, divides nothing.** A seam that is
  broken is left as it is.
- **A seam over several new corners at once** (a line with both ends on it) becomes as many seams as there are
  parts between them.
- On a symmetric panel the point goes on the drawn half, and a seam over the mirrored image of the edge is
  divided at the image of the point.

## Why

The choice is the artist's: a seam that was one has two ends that mean something to the user. Dividing
keeps the work (nothing is lost, and the sewn length is the same) and gives the choice. Keeping one seam
whole, as before, could not be taken apart without sewing again by hand. Doing it in the commands, where
the corner is made, means nothing in `core` has to guess that a seam was divided, and a pattern file only
holds seams as they are.

## What we gave up

- A point put on an edge by anything but these two commands (a sample written in code, `Document::add`
  with `AddPoint`) does not divide the seam: its stretch sews only the part of the edge before the point, as
  [0067](0067-a-split-through-pleats-leaves-them-to-both-pieces.md) says.
- Undoing the point takes the division back; taking away one of the two seams does not bring the point
  back, and putting the two together again is sewing a seam by hand.
