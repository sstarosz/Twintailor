# 0060. An edge's length can be named

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #237 (the length of an edge in a formula)

## Context

A length that matters, a hem, a waist, is wanted by name: to use it in other formulas, and to change it in
one place. A parameter typed into an edge's length did that in one way only: the number in Parameters
changed the edge, but typing the edge's length on the table replaced the parameter's name with a number,
and the corners at the edge's ends were locked with a message about formulas. The owner asked for one value
that the table and Parameters both change.

A first try (in the same pull request) had a parameter read edges: their total length, which followed them.
It was dropped: reading one edge is a copy that can be typed by hand, a parameter could read an edge any
number of times, and the switch from reading to setting felt like a lock on the edge.

## Decision

- **NameLength**: in the edge mode, select one edge and choose **Measure** (T). The field that sets the edge's
  length becomes the name of a new parameter, `length1` and on, which holds what the field held: a number,
  or a formula. Only that edge is named: the field is its shape's setting when the setting sets no other edge,
  else a length of its own, given first (a rectangle's bottom named, the top keeps the width). A bar opens by
  the edge's label with the name `length1` selected: Enter takes the name typed, Esc or a click elsewhere keeps
  `length1`. Naming and name are one undo step, since the naming stays open in the typing edit until the bar is closed.
  An edge whose length is a parameter's name already keeps it: no second name is made.
- A length whose field is **a parameter alone** (`asParameter`) is typed as that parameter. Double-clicking it
  on the table opens the bar with `hem =` before the number; what is typed is `hem`'s value, so the edge
  keeps its name and everything that uses `hem` follows. This holds for every length so written, and for the
  distance between the ends of a line, whether it was named with Measure or typed by hand. A double-click on
  any panel's length types it, in every selection mode.
- On the table such a length reads `hem = 30 cm`, the name first, in the formula colour; one set by a formula
  reads `35 cm  = waist / 2`. Every edge of every panel shows its length (View > Lengths on the table).
- Its corners are still not dragged: a drag moves a corner two ways, and a length is one number. The lock says
  which parameter holds it and that a length is changed by a double-click.

## Why

One value in one place, shown and changed where the work is. Nothing new in the file or in `evaluate`: a
named length is a parameter and a formula that is its name.

## What we gave up

- A named edge cannot be given a plain number again on the table: that is done in its layer, in the
  Attribute Editor.
- A name that is kept is `length1` and on until it is renamed in Parameters.
- One panel following another panel's edges (a collar as long as the neckline) is not here; it comes with the
  band along an edge (roadmap step 12), on the edge that must match.
