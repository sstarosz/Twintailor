# 0096. A line is selected as an edge is, and a crease is set on a card

**Date:** 12 December 2026, with the owner
**Issues/PRs:** follows [0094](0094-a-pleats-folds-are-lines-a-crease-can-take.md) and [0072](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md)

## Context

A crease of its own on one fold of a pleat (0094) was made by a click with the Crease tool, and its numbers
were typed in the Attribute Editor. Rebuilding a pleated skirt, the owner found this not done: nothing on
the table showed that a fold can be clicked, the Crease tool did not light a pleat's fold under the pointer
as it lights a line, and a fold could not be selected as an edge is. In the owner's words: the edges a
Pleats layer makes should be selected like normal edges, and without a highlight the user is not told they
can be clicked.

## Decision

- **Lines are selected in the edge mode with the edges.** A line inside a panel, drawn by a layer or a
  pleat's fold, visible or inner, is lit under the pointer, taken by a click or a box, and drawn amber when
  selected, as an edge is; Shift and Ctrl add and take out. An edge near the pointer wins over a line. No
  mode of their own: a fifth key for lines would split what the artist sees as one thing, the lines of the
  pattern. The selection keeps them beside the edges (`Selection::lines`, `SelectEdges::lines`).
- **One selected line is acted on by its tools** as an edge is: Crease, Curve, Length and Split, as soon as
  the tool is chosen.
- **A crease is set on a card on the table**, as a dart and pleats are: folded, hold and opens. The Crease
  tool's click opens it, on a line and on a pleat's fold; a double-click in the edge mode on a crease or a
  fold opens it again. The crease the click made and what is typed on its card are one undo step; Esc takes
  both back. The card's Delete takes the crease away, and a fold is the Pleats layer's again.
- **A double-click on a fold with no crease of its own** gives it one, with the numbers it has, and opens the
  card: what the artist wants to change is that fold. On a plain line with no crease a double-click types
  its length, as on an edge; the Crease tool makes the crease.
- **The Crease tool lights a pleat's fold** under the pointer, as it lights a line.

## Why

The fold is a line of the pattern to the artist, whatever layer drew it, so it is picked where lines and
edges are picked. A card on the table keeps the work in the 2D view, where the fold is; the Attribute
Editor stays the back end.

## What we gave up

- Delete does not remove a selected line: a line goes with its layer, and a crease from its card.
- Lines cannot be sewn or measured as edges are: Sew and Measure need edges.
- The card shows one crease. Several selected folds are not set together; the Pleats card sets all of them.
