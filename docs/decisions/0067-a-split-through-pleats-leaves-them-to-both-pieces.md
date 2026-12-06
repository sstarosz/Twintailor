# 0067. A split through pleats leaves them to both pieces

**Date:** 6 December 2026, with the owner
**Issues/PRs:** #228, #325 (closed), #327

## Context

The uniform's pleated skirt has red cloth among its charcoal. In the real skirt the red piece is sewn to
the charcoal inside a pleat, at its inner fold, where the seam does not show. A first try (#325) made the
red face a panel of its own, with a pleats layer of its own and sides that went under the folds of the
panels beside it. The owner closed it: it was a tool for one skirt, it broke as soon as the pleats were
changed, and it is not how a pattern maker works. A second try added a layer for a line along a pleat,
bending at the hip line, and cut the front twice, around one red face. The owner turned that down too: a
tailor would not cut two pieces for one pleat in another colour, and a plain line and a split already give
the cut they want. The drawing on the table must be one a real piece of cloth could be cut from.

## Decision

- **A pleated panel is split with the tools there are**: a line where the seam goes (the Line tool) and
  Split along it. No layer or tool is made for pleats.
- **A cut leaves every pleat to both pieces**, each with the lines on its side (`Pleat::lines`), none for a
  pleat wholly on the other side. So the pieces of one pleated panel fold in one frame, and a cut through a
  pleat is a side of each piece, not a hem.
- **The rows of particles that turn a pressed pleat round go with the cloth**: each piece has them where
  the whole panel has them, as far as they lie in it, whatever line cut it. A fold is as round next to a cut
  as anywhere else.
- **A seam follows its edge across a split.** A stretch over a whole edge sews too the parts of it a split
  gave to another piece, unless a seam of its own sews them: a side the split takes whole is sewn on the
  piece that has it, an edge it divides on both pieces, and with the cut switched off the whole edge again.
  So the cut can be switched off and on and the garment stays sewn. Within one panel a point still divides
  a seam, as before: a side seam below an underarm point must not close the armhole above it.
- **In 3D the cloth hidden in a pleat that a split goes through follows the face of the piece that has
  it**: it is tied to that piece's face, found by the pleat (its layer and its ends on the flat panel).
  Pieces with the same pleats are one cloth to the collisions between cloth.

## Why

It is the pattern maker's way: a line, a split and a seam, so it works for any pleated panel and any cut,
not only the sample's. A pleat's inner fold runs straight down even below a hip line, which takes as much
cloth from either side of it, so a straight line from the top to the hem there is a seam hidden in the
pleat. Keeping all pleats in every piece is what lets the pieces fold as the whole did without a second
pleats layer, and keeping the rows with the cloth is what keeps the folds round next to any cut.

## What we gave up

- The two cut edges are sewn by hand with the Sew tool. A seam on an edge that a point divides, as the
  point the Line tool makes to start a line on it, sews only the part before the point.
- The pieces must come from one pleated panel: the cloth of a pleat is found in the other piece by where
  the pleat was on the flat panel.
- In an exported file the hidden cloth of a pleat a split goes through stays in its pressed layers.
