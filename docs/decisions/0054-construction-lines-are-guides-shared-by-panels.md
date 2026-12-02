# 0054. Construction lines are guides shared by panels

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #99

## Context

A pattern book is drafted on lines: the waist, hip, crotch and knee lines at heights
from measurements, and the grain line. Here a point on an edge is a fraction of that
edge, and nothing says "the knee" or "the hip" in centimetres. A first try, a Width
tool that set the width of a panel at a depth (#290), worked only level, on whole
panels, and would have been replaced by lines. It was held back.

## Decision

- A **guide** is an object of the document, like a parameter or a measurement: a name, a
  direction (level or upright), what it hangs from, a distance (a number or a formula)
  and the panels it is on. It is saved, undone and has its own handle (`GuideId`).
- It is **shared**: a front and a back are both on the hip line, and moving it moves it
  on both. The panels it is on are the ones it was made on (select several, click
  once) and can be changed in its card.
- It hangs from the **top or bottom** (level) or the **left or right** (upright) of the
  panel as it starts, that is the box of its first shape, so shaping the panel later does
  not move it; or from **another guide** of the same direction (`knee` is 25 cm below
  `hip`). The distance grows into the panel, or down from a guide.
- It is drawn **dashed on the table with its name and distance**, in teal, amber when its
  card is shown. It is not cut, not in the cloth and not in 3D.
- A guide that cannot be placed (hung on one that was removed or is not on that panel, a
  loop, a formula without a value) is not drawn there and says why in its card. It is not
  an error of a panel, as a broken seam is not.
- With Select a click on its line chooses it; dragging moves it, in tenths of a
  centimetre and as one undo step; a distance a formula gives is not dragged. Its card in the
  Attribute Editor holds name, what it hangs from, distance, panels and Remove; Delete
  removes it. The **Guide** tool (I) makes one at a click, level, or upright with Shift.

## Not yet (next steps of #99)

Points added where a guide crosses an edge, corners placed at a distance from a guide,
and the trousers and stockings drafted with them; the Width tool may return as a shortcut
that makes those from primitives. Angled guides. A list of guides in the Outliner.

## Why

Pattern makers think in these lines, and a hip line shared by the front and the back is
how a pattern is checked. Making the guide an object of its own, with the panels listed
in it, keeps panels free of each other: a panel does not know about the guide, so a copy
or an instance is not changed by it.

## What we gave up

A guide is not part of one panel, so removing or moving a panel changes a guide, and the
file holds the guides apart from the panels. A line measured from the first shape does not
follow a cut or a scale made later: that is the point, but it is also a surprise.
