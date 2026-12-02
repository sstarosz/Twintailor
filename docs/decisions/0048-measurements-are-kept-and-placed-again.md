# 0048. A measurement of the body is kept, and placed again on a body of another shape

**Date:** 1 December 2026, with the owner
**Issues/PRs:** #250

## Context

Garments are drafted from the girths and lengths of limbs, on whatever avatar
the artist brings. A button that read one girth of one body would not serve.

## Decision

- A measurement is part of the document (`Measurement`): a name, how its tape
  lies, the spot on the body (`SurfaceSpot`: a triangle and where in it) and the
  length measured last. It is saved, undone and removed like anything else.
- A tape lies **level** or **across**; the artist says which, with a plain click
  or Shift-click. A third kind, **along**, goes over the skin through two or more
  spots (`Measurement::spots`): the shortest way over the surface, found over
  points on the triangles' edges and then made as short as the strip of
  triangles it runs through allows. Two clicks make it; Ctrl-click goes on
  through more.
- On an avatar with the same triangles it is measured again by itself. On any
  other it keeps its name and length and has no spot, until the artist places
  it: nothing is guessed.
- The length is worked out in `sim` when the measurement or the avatar changes,
  not at each evaluation.
- A formula uses a measurement by name, as it uses a parameter, and by handle
  inside (`Expr(MeasurementId)`), so that renaming breaks nothing. Evaluation
  reads the length kept in the document and records which measurements a
  formula reached (`Result::measurements`), so that putting on another avatar
  works the outlines out again only when a measurement that is used is another
  length. The drape is not reset for a measurement nothing uses.
- A measurement and a parameter cannot share a name: formulas could not tell
  them apart. There is no parameter made of a measurement: the measurement,
  listed with the parameters, is used by its own name.
- A measurement that waits to be placed gives its last length to formulas; the
  pattern does not jump when an avatar is put on.

## Why

A wrong place looks as right as a good one, and a garment drafted from it fits
nobody. Avatars differ in pose, proportions and mesh, so a guess from heights
can land anywhere; a click is quick.

One automatic way of laying the tape was tried: the shortest way round through
the spot. It goes straight across arms and legs, but through the trunk it runs
aslant (a "hip" from 70 to 97 cm up), so the choice is the artist's.

## Shown whenever there is a body

A tape is drawn on the body with whichever tool is chosen, with its length
written beside it, because a measurement the artist cannot see is not trusted,
and one that vanishes with the tool looks lost. The View menu turns them off,
since the view controls what is seen. The length is written by the renderer with
strokes of its own and not by a Qt widget over the view: the same code then
draws it in the window and in the off-screen picture the tests look at.

How it looks was tried and changed. A dark plate behind the numbers and a dark
halo under the line looked heavy, and the plate, put on the tape itself, hid the
front of a ring. Now the numbers are plain white lettering with a faint edge,
standing beside the tape (under a ring, to the right of a path), the line is a
clear teal, and a tape along the skin has a dot on each spot it goes through.

## What we gave up

A new avatar of another mesh needs a click for each measurement. A length kept
in the document can be old until its measurement is placed.
