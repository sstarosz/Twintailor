# 0090. A corner on the mirror line moves only along it

**Date:** 11 December 2026
**Issues/PRs:** #346, follows [0089](0089-a-point-is-one-layer.md)

## Context

The owner's shirt front is mirrored across its centre front, and the neck is the rectangle's corner on
that line, moved down by `neck_depth`. A drag already kept such a corner on the line. A number typed
for the move across it was taken: the mirror folds along the edge as it is at the end, so the line
turned with the corner, or, for a point in the middle of the line, the halves opened or overlapped.
The owner: "moving it in x will go through the mirror line, so the value should ideally be kept at 0".

## Decision

- While a panel has a mirror that is applied last, a corner on the straight side the mirror folds
  along moves only along that side. An Adjust point, or a Point layer's offset, with a part across the
  line is a problem of that layer: "the corner is on the line the panel is mirrored across, and moves
  only along it: leave the move across the line at 0". As any layer with a problem it is left out, and a
  change in the window that would make it so is refused.
- The side is the one the mirror would fold along if it were applied at that layer: the edge it names
  and the straight pieces that run on along it.
- A mirror in place (not applied last) holds nothing: the layers after it shape the whole panel, each
  half alone, as before.
- It is a rule of the pattern (`core`), not only of the drag: a formula and a file are held by it too.

## Consequences

- The centre-front neck of a mirrored bodice can be moved down by a drag, a number or a formula, and
  not sideways.
- A file that moved such a corner across its line shows a problem on that layer. None of the samples
  does.
- Not held: a length set on an edge that ends on the line (Set length) can still turn it. The help
  line does not name the line during a drag (#202).
