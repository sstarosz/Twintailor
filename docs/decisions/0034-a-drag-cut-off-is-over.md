# 0034. A drag that was cut off is over, and what editing keeps

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Context

A review of `session` found cases where editing did something other than what
the mouse and the history showed. Each needed a choice about how it behaves.

## Decision

- A drag whose edit something else ended (a command, undo) is over: nothing
  more of it is done until the next `DragPhase::Begin`. What it had done stays.
- Of the drapes kept for undo and redo, those of states that neither can come
  to go first; then the oldest beyond 64 (`Drapes`).
- A free curve that is switched off counts as absent: its handles are not
  dragged, and Curve gives the edge a new one.
- A panel may have several mirrors applied last. What is done in the image of
  any of them is done on the drawn side, through each (`drawnSide`,
  `acrossTheMirrors`); a point on two axes that cross stays.
- One panel is turned and scaled about the spot its gizmo stands on, the middle
  of its own box turned with it (`middleOfPanels`).

## Why

- A drag says where it is from where it began, so what is left of it, done on
  top of what it had done, moved a panel twice as far.
- Changes taken back used up the places for drapes, so that states still in the
  history came back without theirs.
- A switched-off layer does not shape the outline, so it should not stop a
  change of it.
- A pattern may be drawn as a quarter.
- A gizmo that slides while it is used is hard to use, and it stayed put for a
  turn already.

## What we gave up

A drag cut off by a key must be begun again with the mouse. Two mirrors across
two sides of a quarter still leave an outline that cannot be meshed
([`known-limits.md`](../known-limits.md)): joining them is a change of `core`.
