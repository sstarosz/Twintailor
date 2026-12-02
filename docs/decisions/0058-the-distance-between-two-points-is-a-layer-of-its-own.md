# 0058. The distance between two points of the outline is a layer of its own

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #250

## Context

The lines work (decisions 0055, 0056) began because the knee width of trousers could not
be controlled: there is no edge between two points of the sides, so no length to type.
The width tool (a horizontal measure at a height), the guides, and then curves and extend
did not solve that. What is wanted is the distance between any two points of the outline,
at any angle, as a number, a parameter or a formula, that the panel follows.

## Decision

- A line between two points on the outline (made with the Point and Line tools, or the Line
  tool from edge to edge) can be given a **length**: the distance between its ends. It is a
  new layer, `SetLineLength{line, length, keeping}`, the counterpart of `SetLength` for an
  edge. `SetLength` cannot carry it: it names an edge of the outline, and a line is not one.
- The two ends, which are corners of the outline, **slide along the line** until it is that
  long, and the edges that meet there follow, so a side bends at the knee. `keeping` says
  which end stays (the start, the end, or neither, both moving evenly), as for an edge.
- It is typed on the table as an edge's length is: the **Length tool** takes a line as well
  as an edge, a double-click on the line's label does too; the bar, its anchors (left, middle,
  right fixed) and its preview are the same. The layer is made as long as the line is now,
  so nothing moves until a number is typed. One undo step.
- Every line drawn between two points has its **length written beside it** on the selected
  panel (and the formula, when one sets it). A curved line's length is the distance between
  its ends.
- A line with an end that is not a corner of the outline (an end inside the panel) has nothing
  to move: refused, with how to draw one that has. A formula's length locks the two corners,
  as for an edge.

## Why

It is one layer with a number, a parameter or a formula, found where every other length is.
It uses what is there (the layer, the typing bar, the parameters) and adds the one thing that
was missing: a length between points that is not an edge.

## What we gave up

- Only lines whose two ends are corners of the outline: not yet a distance between a point
  and another inside the panel, or a distance driven the other way (a point placed from a
  distance), or a length along a curve.
- A line that is cut away, or an edge that a later layer removes, leaves the layer with a
  problem, as for any layer that names something.
