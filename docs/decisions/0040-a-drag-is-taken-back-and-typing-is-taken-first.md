# 0040. A drag can be taken back, and what is typed is taken first

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Context

A review of the window found work lost or kept against the user's will. Escape
during a drag on the table left the panel where it had got to. A button of a
dock, which takes no focus, changed the pattern while a number was still being
typed: the number was lost, or the program crashed as the field was removed.
Save said "Saved." while the length bar showed something it could not use.

## Decision

- Escape, or choosing a tool, while something is held on the table or in 3D
  takes the drag back (`session::CancelDrag`): the pattern or the drape is as
  it was when the drag began, there is no undo step, and the rest of the drag
  does nothing.
- In 3D, while one mouse button holds something, another changes nothing.
- What is typed in a field is taken, as Enter takes it, before a click anywhere
  else does anything. The length bar on the table is left to itself.
- What is being typed in the Attribute Editor is taken for its panel before the
  editor shows another one, also when no click chose it. A field that shows
  another panel by then is not marked; the help line says why it was refused.
- Whatever would take what is typed (Save, New, Open, closing, Export) waits
  while the length bar shows a problem.

## Why

- Escape drops what is half done, in a drag as in a drawing tool.
- A click means the typing is finished. Taken first, the number is an undo step
  before the click's own, so undo takes back the click and keeps the number.
- A file is what the user sees. What cannot be taken stops the save, as it does
  in a field of a dock.

## What we gave up

A click on an empty part of a dock takes what is typed, where it did nothing. A
drag taken back does not bring back what could be redone before it began.
