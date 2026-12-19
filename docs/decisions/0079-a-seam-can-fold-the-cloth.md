# 0079. A seam can fold the cloth

**Date:** 9 December 2026, with the owner
**Issues/PRs:** follows [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md) and [0080](0080-how-far-down-pleats-are-stitched.md)

## Context

A pleated panel is often cut in two down a pleat's inner fold, where the seam does not show: the Pleated skirt
sample's front is. A fold is a crease, and a crease is a line inside one panel. On the cut there is no cloth
of one panel on both sides, so that one pleat had no inner fold: it hung open or stepped out where its
neighbours lay flat, the most noticeable fault of the sample.

The owner: the fold should be the seam's, an angle among the seam's settings.

## Decision

- **`Seam::fold` is how far the cloth is turned at the seam**, in degrees, as `Crease::angle` is at a line:
  180 is one side folded flat onto the other, positive towards the two fronts, negative towards the backs, 0
  (a new seam) no fold.
- **In the cloth it is a crease's hinge across two panels**: where two neighbours on one side's outline are
  sewn to two neighbours on the other's, the triangle on each side is turned about that side as a crease's two
  are. It turns the cloth as far as the two stitches there are shut, so an open seam folds nothing.
- **It is the seam's, not the pleat's.** Nothing in it knows of pleats: any seam can fold.
- **It is set on the seam's card** in the Attribute Editor (`session::FoldSeam`), saved with the seam, and kept
  when the seam is changed or divided.
- **The table marks it as a crease is marked**, over the seam: dashes for a fold towards the front, dashes and
  dots for one towards the back, with the angle
  ([0081](0081-a-number-shows-on-the-table.md)).
- **Start to start it folds nothing**: a twisted seam's fronts face opposite ways, and no way is towards both.

## Consequences

- With the sample's split folded 180 degrees, 23 of its 24 pleats are shut at the hip line, and the step at the
  front is gone.
- One angle for the whole seam, held firmly: no hold and no opening along the seam, as a Crease has.
- The arrangement does not lay panels folded at a seam; the sample's pieces are placed where they lie folded.
- A pleat a split goes through is still not stitched down across the two panels, nor sewn through at the band.
- See [known-limits](../known-limits.md#seam-seams).
