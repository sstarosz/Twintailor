# 0055. Internal lines run between corners and points inside the panel

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #235

## Context

An internal line could only go from one place on an edge to another (or from a
corner at an angle). It stored two positions, so nothing could hang on it, it
could not start inside a panel, and moving a corner did not move it. The owner
asked for one general foundation instead of a feature for each need (lines,
guides, widths), starting with freedom to draw inside a panel. Construction
lines (references that are not part of the shape, like the pink mirror axis) are
a separate feature and come next.

## Decision

- A panel's shape holds **points inside** (`Pattern::points`, made by the
  `AddInnerPoint` operation): a point placed by an offset from a corner of the
  outline or from another point, so it moves with that one. `AdjustPoint` moves
  it like any corner; it is dragged with Select; Delete removes it.
- `LineBetweenCorners` draws a line between any two corners or points. The
  line keeps the names of its ends (`InternalLine::startCorner`, `endCorner`)
  and goes where they go, also when a later step moves them.
- The Line tool takes a click on a corner, on a point inside, on an edge or
  inside a panel. A place on an edge gets a corner (the edge is split, as the
  Point tool does); a place inside gets a point. So every end is a named
  thing.
- The Point tool also works inside a panel.
- `LineBetween` (two places on edges) and `Line` (a corner and an angle) stay
  for now, for files and for the "add a layer" list. They are folded into this
  next, with curves for lines, extending and trimming, and sewing to a line.
- A panel with a mirror applied last takes no point inside yet; a line between
  corners on it works.

## Why

Ends that are names, not positions, are what lets a line follow its panel, be
measured and, later, be sewn to or given a length. A point inside is the
smallest thing that lets a line start away from the outline.

## What we gave up

For now there are two other line operations next to this one, and a cut
along a line that ends inside a panel is refused (it says so).
