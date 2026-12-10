# 0089. A point is one layer: its place in cm or as a share, and its offset

**Date:** 10 December 2026
**Issues/PRs:** #134

## Context

A point on an edge (`AddPoint`) had one number, its share of the edge. The owner's shirt front shows what
that cost: the neck point is "8.3 cm from the centre front", but could only be said as 70 % of the top
edge, so widening the front moved the neck. To put it right in cm, or by a parameter, an Adjust point was
added after it, and then two layers said where one corner is. A drag of the corner added an Adjust point
too, and another one each time a different kind of layer had come between.

## Decision

- **Fields on `AddPoint`, not a new operation.** `measured` says how `at.along` is read: a share of the
  edge, or cm from the edge's start or from its end. `offset` moves the new corner from that place. An
  operation of its own would have been `AddPoint` again with two more fields.
- **In cm the point stays so far from its corner** when the edge changes; a share keeps its share. On a
  free curve the cm are counted along the curve. Further from the corner than the edge is long is a
  problem of the layer, which says both lengths.
- **The Point tool makes the point in cm from the corner it is nearer to**, to a tenth of a centimetre,
  and asks for nothing: adding a point is a plain step, and the owner found a card at every point too
  much. **A double-click on the point opens its card** on the table: the place, the measure (an arrow to
  each corner, and %), and the offset. Switching the measure counts the place over, so the point stays
  where it is. What is set on the card is one undo step. The card stays where it opened while the point
  moves under it, and the point can be dragged while it is open. The table rings the point and draws its
  distance as an arrow from the corner it is measured from. Each cm button's arrow is the way its
  distance runs. A distance past a corner stops a millimetre before it, with no message.
- **A drag of one point moves no other point** (the owner: "if I move a point that another point depends
  on we move both: this is bad"). Where a later point lies on an edge the dragged corner ends, the drag
  is an Adjust point after it, not a change of the earlier layer. Dragged together with every point
  that lies on its edges, each changes its own layer: the points are put back where the drag wants
  them after the edges under them have moved.
- **A drag of the point's corner changes the layer's offset**, as long as nothing after the layer moves
  corners: points, curves, lines, creases and adjustments of other corners may follow. After a Scale, a
  length, a cut, pleats or a mirror in place, the drag is an Adjust point, as before.
- **The same rule keeps one Adjust point per corner**: a corner an Adjust point moves keeps that one when
  points, curves, lines and creases come after it.
- **Old files open unchanged.** A point saved before has no measure and no offset: it reads as a share on
  its edge, and an `AddPoint` with an `AdjustPoint` after it stays two layers. The file format is version 4.
- Only a point on an edge. A free point inside a panel stays what a line's end is.

## Consequences

- The shirt front's neck point is one layer, "8.3 cm from the end of the top edge", and stays there when
  the front is made wider.
- `Pattern::length(edge, upTo)` gives an edge's length as far as a share of it: the Point tool and the
  switch of the measure count cm with it.
- A point's `along` and offset can be formulas; a formula locks the corner against a drag as before.
- Not done here: the locks a formula's length puts on the ends of an edge a point divides (#198). A corner
  on a mirror line stays on it by [0090](0090-a-corner-on-the-mirror-line-moves-only-along-it.md).
