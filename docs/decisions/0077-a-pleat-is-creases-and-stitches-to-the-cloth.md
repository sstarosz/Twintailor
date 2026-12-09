# 0077. A pleat is creases and stitches to the cloth

**Date:** 9 December 2026, with the owner
**Issues/PRs:** #369, #370 (changes [0064](0064-pleats-widen-a-panel-along-a-straight-edge.md)); changed by [0080](0080-how-far-down-pleats-are-stitched.md): a pleat is stitched down as far as asked, not to the hip line

## Context

Pleats with a hip line were pressed in 3D: the cloth a pleat hides was no cloth of its own but was held to the
face over it, shown in layers that were worked out, drawn sunk under the face and exported standing in the
fold. That gave a still skirt with shut pleats, and it was a great deal of code for one kind of skirt: the
hidden cloth did not meet the body, could not open, and every new case (a cut through a pleat, a slanted hem,
a thick wool) needed more of it.

The owner wants pleats as a general tool: the Pleats layer adds the cloth for the folds and says where the
cloth folds, and that is all. A pattern that is right then drapes right, and one with wrong measurements
drapes badly. The cloth must not be tuned for one skirt.

The hip line stays in the pattern. It is what gives a skirt enough cloth at the hips from a waist that is
narrower: the cloth each pleat takes in between the waist and the hip line is a dart hidden in the pleat. A
fold line that bends at the hip line cannot be folded flat by a crease alone; in a sewn skirt such a pleat is
stitched down from the waist to the hips.

## Decision

- **The hip line shapes the pattern only.** The cloth has no pleats: when the mesh is made, each pleat becomes
  lines and stitches (`sim::meshOf`), and nothing after that knows of pleats or hip lines.
- **A pleat's visible fold and its inner fold are creases**, turned right back, each in two straight pieces
  that meet at the hip line. With no hip line each is one piece from the pleated edge to the side across.
- **From the pleated edge to the hip line a pleat is stitched down:** each particle of its visible fold is sewn
  to the one as far down the line it is laid on. These are stitches like a seam's, in one panel, with no seam
  of the document behind them. Under the hip line nothing holds the pleat but its creases.
- **The arrangement lays the panel folded along the creases as they hang from the hip line**, so it starts as
  wide as its hips all the way and the stitches draw the top in.
- **Everything that pressed pleats is removed:** the hidden particles and their ties in the cloth, the rows of
  particles across a pleat's turns, the finer mesh of a pleated panel, the pressed layout, the sunk drawing in
  the 3D view and the cloth standing in its fold in an exported file.

## Consequences

- The Pleated skirt sample hangs with real layers: shut from the waist to the hip line, open in folds under it.
  It comes to rest in about twelve seconds, where the pressed skirt was still at once, and some cloth passes
  through itself where the stitches draw the folds shut.
- A pleat a split goes through is not stitched down: its fold and the line it is laid on are in two panels.
- The stitches cannot be seen or changed. A stitch as a tool of its own, to hold layers together wherever the
  artist wants, comes later; a pleat's stitches then become stitches the artist can see.
- See [known-limits](../known-limits.md#pleats).
