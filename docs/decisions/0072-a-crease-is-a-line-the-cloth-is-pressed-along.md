# 0072. A crease is a line the cloth is pressed along

**Date:** 7 December 2026
**Issues/PRs:** #304; after the owner's feedback on pleats ([0064](0064-pleats-widen-a-panel-along-a-straight-edge.md))

## Context

The owner drafted a pleated skirt with the Pleats layer and found it was not how a pattern maker makes one.
On the table the pleated panel was a trapezoid; a pattern maker marks fold lines on a plain rectangle, all
straight and parallel, and presses them. The same piece of cloth is needed for a collar over its stand, a
lapel on its roll line and a cuff folded in half: an internal line the cloth folds along. Pleats pressed
shut for their whole length, with no taper, were tried in the cloth: on the avatar, 104 cm of tube with a
72 cm band fell to the floor, because a skirt must be narrower at the waist than at the hips and folds of
one depth cannot be. So the building block is the fold line, with how far it turns and how firmly it holds,
and what holds it may give way as far as the body asks.

## Decision

- **A `Crease` layer marks an internal line**: its `angle` in degrees (180 flat onto itself, 90 a right
  angle, 0 none; positive towards the front of the panel, negative towards its back) and its `hold`, 0 to 1.
  It changes no outline. A later cut takes the crease with its line; a second crease on a line replaces the
  first. A field on the line's own layers was not used: a crease can be put on a line any layer drew
  (Line, LineBetween, and one that a cut or a split left), and changed or switched off on its own.
- **The mesher puts particles along the line**, from where it meets the outline to where it ends, its pieces
  sides of triangles (as a pleat's lines are), and cuts the sewn edge it ends on there, so that a seam still
  pairs its particles one to one.
- **The solver turns the two triangles on either side of each piece to the angle**: a dihedral constraint
  on the four particles, which replaces the plain bend link over that side. `hold` is how much it gives:
  1 gives none, less gives as the cloth's own bend does at 0.5, 0 is no crease. The angle is a little short
  of the full turn so that two layers lie a layer apart with the crease between them, as the cloth lies
  apart anywhere else.
- **A crease that runs straight from one side of the panel to another is laid folded** in the arrangement,
  as pressed pleats are: the cloth beyond each such line, as seen from the panel's anchor, is turned about it,
  half a layer lifted at each fold, so that the cloth starts folded and the solver only holds it. A line that
  ends inside, or is curved, is held by the solver alone.
- **On the table the Crease tool folds along a line with a click**, flat towards the front; a second click
  turns it the other way. A fold towards the front is drawn dashed and one towards the back dash and dot, as on
  a pattern, with its angle by it. The angle and the hold are numbers in its layer.

## Consequences

- A knife pleat is two creases 180° apart in angle and a pleat's depth apart in place; a panel of such
  pleats hangs closed from its top, as its test shows.
- A seam on cloth that is creased across the seam paired its particles by their place on the flat panel, not
  where the folds put them: a creased top sewn to a band as short as what shows was pulled to it, and
  stretched. [Decision 0073](0073-a-seam-over-creased-cloth-is-as-long-as-the-cloth-shows.md) makes a seam as
  long as the cloth shows.
- A crease put on cloth that is draped already turns it only as far as the cloth lets it by itself: the
  start is laid folded, a drape carried over is not.
- Creases that cross each other are not meshed: the panel has no mesh, with the same message as an outline
  that crosses itself.
- The Pleats layer is not made of creases yet. That is the next step.
