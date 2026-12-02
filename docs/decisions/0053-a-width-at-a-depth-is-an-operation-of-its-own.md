# 0053. A width at a depth is an operation of its own

**Date:** 3 December 2026
**Issues/PRs:** #249; related #99

## Context

A leg is shaped at the knee and the calf by adding a point to each side,
guessing how far down it is, and moving both until the width is right. Three
steps, two guesses, and a changed leg length leaves the points where they were.
Pattern books say it in one line: "the width at the knee, 40 cm down".

Construction lines (#99) will be lines at heights set by measurements, shared by
panels. They are not built yet, and the width cannot wait for them.

## Decision

- **Width at depth** (`WidthAt`) is an operation: two sides, a depth below the
  top of the outline so far, and a width. It puts a corner on each side where
  the side crosses that depth (using a corner that is already there), and moves
  the two apart or together, level, evenly about the middle between them. It
  draws a line across, which can be cut along.
- Both numbers are fields, so each may be a formula, and the depth may be a
  measurement or, later, a named construction line. #99 does not need to
  replace it: a construction line becomes a value the depth can use.
- The **Width** tool (D) makes one from a click on a side: the other side is the
  one across at that height, the depth is how far down the click was and the
  width is how wide the panel is there, so that nothing changes until the numbers
  are typed.
- The two numbers are typed in the layer's card, for now.

## Why

Existing operations cannot carry it: `AddPoint` has no height and no width,
`AdjustPoint` moves one corner by a number, and `SetLength` sets an edge, not the
distance between two sides. A field on one of them would be the same operation
under another name.

## What we gave up

- On a panel with a mirror the width must be set on the whole shape; the half's
  fold side cannot be one of the two sides yet.
- It does not stay at a height if the panel changes its top: the depth is from
  the top of the outline as it is when the layer is reached.
- The width and depth cannot be typed on the table yet, only in the layer.
