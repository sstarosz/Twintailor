# 0057. Extend carries the end of a line to an edge or to another line

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #236

## Context

A line drawn inside a panel stops where it was clicked. To cut or split along it, its
ends must be on the outline; to be sewn to, or to meet another line, it must reach it.
Drawing it again is the only way, and the end clicked near an edge does not always land
exactly on it.

## Decision

- One tool, **Extend** (Shift+L): **one click** on the end of a line carries it on to the **first**
  edge or line it meets, so there is nothing to choose. A dot shows where it will go; an end with
  nothing ahead says so. (The owner tried two clicks, the end and then the target, and found it
  slow: an edge could only be chosen one at a time.)
- The command, `ExtendLine`, can also be given a target. The tool does not offer it yet; cutting a
  line back to where it crosses another (a trim) is that, and wants a tool of its own.
- The line goes on along itself: a straight line straight on, a curved one along its own
  circle (its bulge is worked out again). Of the places it meets, the nearest to the end counts
  (going on only, when no target is given). A target it never meets is refused, and the message says so.
- One command, `ExtendLine{panel, line, atEnd, to}`, changes the end's corner and offsets in
  the line's own layer: **no layer is added for the line**.
  - On an **edge**, the end becomes a corner of its own (an `AddPoint` layer, placed
    just before the line, as the Line tool makes one), or an existing corner where the line
    meets one. A later layer that works on that edge would change meaning when the edge is
    split, so that is refused, and the message says to move the line's layer below it.
  - On **another line**, the end is an offset, to a thousandth of a centimetre, from the
    nearest corner of the outline: not a corner of its own, and not linked to the other line.
- Where the line and the outline are worked out is where the line's layer stands, not at the
  end: a Scale after it does not change where its end lands.
- A line is carried to a line made later than itself by moving the line's layer
  after it, if no layer between them starts from this line (otherwise refused, naming the layer).
- Ends inside a panel are now offsets from the nearest **corner of the outline** only (not
  from another line's end, as in 0055): moving or trimming a line must not move another that
  was drawn near it.

## Why

It is what Marvelous Designer's trim and extend do, and what a pattern cutter does with a
ruler: draw loosely, then bring the line to the edge. It is one command on the same layer, so
the number of layers does not grow with the work.

## What we gave up

- An end on another line is not linked to it: if that line moves, the end stays where it was.
  A construction line, or a point on a line, will carry that link.
- The corner an end had on an edge stays when the end leaves it. Remove its layer if it is not
  wanted.
- A line another layer drew (an angled `Line`) and one whose bulge is a formula are not extended.
- A line is carried to an edge or a line only on the drawn half of a symmetric panel.
