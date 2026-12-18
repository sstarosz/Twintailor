# 0056. A curved internal line is a bulge in its layer, and a cut along it leaves its curve

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #235
**Changed by:** #336: a sixth number, **Bulge at**, says how far along the line it is highest. In the middle it
is the arc below; nearer one end it is a free curve with one bulge, and a cut along it leaves that curve. The handle
sets both.

## Context

Internal lines (decision 0055) were straight, so a cut along one could only
leave a straight edge: no armhole, no curved hem. The owner wants lines of any
shape, and not another operation for each need.

## Decision

- `LineBetween` has a fifth number, **Bulge**: how far an arc rises to the right
  of the direction from the line's start to its end (the way a positive bulge
  goes for a Curve). Zero is straight. It is a number or a formula, in the same
  layer as the line's corners and offsets.
- The **Curve tool** takes a line too: a click bends a straight one a gentle sixth
  of its length and shows its handle. The **handle in the middle of a line** is
  dragged with Select: the line bulges through the pointer, to a tenth of a
  centimetre, one undo step. A bulge a formula gives is not dragged, and says why.
- A **cut along a curved line leaves a curved edge** (an arc between the cut's two
  corners), and a split gives both pieces the same curve, walked the other way round.
- A cut keeps what is left of a curved line as part of the same circle. Scale
  keeps the angle a curved line turns through; a mirrored instance bulges the other way.
- A line drawn by `Line` (a corner and an angle) stays straight.
- **A line stays inside the panel.** A line, with its curve, that leaves the outline as it
  is where the line is drawn is a problem of its layer ("the line leaves the panel") and
  is not drawn, so it cannot be cut along. A bend that would do that is refused while
  dragging (the handle stops where the line still fits), and the Curve tool's gentle
  bend is made smaller where the usual one would not fit.
- A cut leaves a line that lies inside the new outline, or on it, exactly as it was;
  only a line that goes out through the cut is cut short.

## Why

One more number in the layer is all a curve takes, and the cut already works with
the line's two corners. An arc is what a hem, an armhole or a neckline needs first;
a free curve with handles can follow in the same field style.

## What we gave up

Arcs only, not free curves. A line is not yet measured along its curve, and cannot
be sewn to. A line cannot go outside the panel as it is when the line is drawn, even
where a later step could use that.
