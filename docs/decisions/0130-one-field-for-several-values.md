# 0130. One field for several values

**Date:** 23 December 2026, with the owner
**Issues/PRs:** #24

## Decision

- A number that several selected things take together is shown in one field. Where their numbers differ, the field has a
  lemon border and says the range, "1 to 2 cm", and a line under it has a dot at each number in use.
- A click on a dot gives its number to all: the first dot is the smallest, the last the largest. A pull along the line
  gives a number between them. A number typed is given to all.
- When all are equal it is the ordinary field, with no line.
- Every such number uses the same widget, `ValueLine` beside its `ValueField`.

## Why

The fewest clicks win, and one property should not need several controls. A list or a row for each thing grows with the
selection; a line does not. Amber means selected, so the field needs a colour of its own.

## What we gave up

The rows under the field move up when the line goes. The number of a dot is read by pointing at it. A field that shows
a range is not pulled sideways; its line is.
