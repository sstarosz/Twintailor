# 0055. An internal line has two ends, each a corner and an offset

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #235

## Context

An internal line could only go from one place on an edge to another (or from a
corner at an angle). It stored two positions, so nothing could hang on it, it
could not start inside a panel, and moving a corner did not move it. A first try
added points inside a panel as things of their own, with a second operation for
the line; the owner found a lone point pointless, a line with nothing to edit
and operations that would pile up. Lines, guides and widths were to come from
one foundation. Construction lines (references that are not part of the shape,
like the pink mirror axis) are a separate feature and come next.

## Decision

- **One operation, `LineBetween`.** Each end is a corner (of the outline, or the
  end of another line) and an offset in the panel's x and y; zero puts the end on
  the corner. All four numbers and both corners are in the layer, and can be
  formulas.
- A line's ends are corners too (`start()`, `end()`), shown as points of the
  pattern (`Pattern::points`). A later line may start from one. A point goes
  where its corner goes. There are no points of their own.
- The Line tool takes a click on a corner, on the end of a line, on an edge or
  inside a panel. A click on an edge makes a corner there (an `AddPoint`, as the
  Point tool does), so the end is on a named corner; a click inside is an
  offset from the nearest corner of the outline (not from another line's end,
  which would make one line move with another). One undo step per line.
- Select drags the end of a line that is off the outline: its offset changes, and
  the lines that start from it go along. A formula offset is not dragged.
- A cut keeps the lines only where they are inside what is left: a line wholly
  outside goes (with its points), one across the cut is cut short, the cut's
  own stays. The offcut gets the lines on its side.
- `LineBetween` replaces the older version of itself (two places on edges), which
  is why files written before are not read. `Line` (a corner and an angle) stays: what is
  edited there is the angle (decision 0023).
- A panel with a mirror applied last takes no line end inside it yet; corners and
  edges of it take lines.

## Why

Ends that are corners are what lets a line follow its panel, be started from, and
later be measured, given a length or sewn to. An offset keeps the end editable
without a second operation, and a free end needs no thing of its own.

## What we gave up

A line is straight and cannot be sewn to yet. Mirror does not copy lines. A cut
along a line that ends inside a panel is not offered.
