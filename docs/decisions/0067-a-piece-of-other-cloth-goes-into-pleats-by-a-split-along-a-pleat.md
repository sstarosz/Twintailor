# 0067. A piece of other cloth goes into pleats by a split along a pleat

**Date:** 5 December 2026, with the owner
**Issues/PRs:** #228, #325 (closed)

## Context

The uniform's pleated skirt has one red face among its charcoal ones. In the real skirt the red piece is
sewn to the charcoal inside the pleats, at their inner folds, where the seams do not show. A first try
(#325) made the red face a panel of its own, with a pleats layer of its own and sides that went under the
folds of the panels beside it. The owner closed it: it was a tool for one skirt, it broke as soon as the
pleats were changed, and it is not how a pattern maker works. The pattern maker draws the pleated
rectangle, draws a line where the seam goes, cuts there and sews the piece back in another cloth.

## Decision

- **A line along a pleat is a layer of its own** (`PleatLine`): the pleat's number in a Pleats layer and
  how far across its cloth, 0 at the fold, 0.5 at the inner fold, 1 where the cloth comes out. It runs from
  the pleated edge through the hip line, where it bends as the pleat does (`InternalLine::bends`), to the
  side across, and follows the pleats when they change.
- **A cut leaves every pleat to both pieces**, each with the lines on its side (`Pleat::lines`), none for a
  pleat wholly on the other side. So the pieces of one pleated panel fold in one frame, and a cut along a
  line through a pleat is a side of each piece, not a hem.
- **In 3D the cloth hidden in a pleat that a split goes through follows the face of the piece that has
  it**: it is tied to that piece's face, found by the pleat (its layer and its ends on the flat panel).
  Pieces with the same pleats are one cloth to the collisions between cloth.
- **The Line tool places it**: a click on the pleated edge inside a pleat draws the line as far across as
  the click. Split takes it as any other line; the two cut edges are sewn with the Sew tool.

## Why

It is the pattern maker's way, with tools the program has: a line, a split and a seam, so it works for any
pleated panel, not only the sample's. The seam can be anywhere across the pleat, as the owner's picture of
the uniform shows, and a change to the pleats moves the line with them. Keeping all pleats in every piece
is what lets the pieces fold as the whole did without a second pleats layer.

## What we gave up

- The line is placed by a click and changed by its numbers; it is not dragged on the table yet.
- The pieces must come from one pleated panel: the cloth of a pleat is found in the other piece by where
  the pleat was on the flat panel.
- A split between a pleat's lines leaves the turn next to the cut without its rows of particles, and in an
  exported file the hidden cloth of a pleat a split goes through stays in its pressed layers.
