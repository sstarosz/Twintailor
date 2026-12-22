# 0043. A change pauses the cloth

**Date:** 30 November 2026, with the owner
**Issues/PRs:** #137, #260

## Context

While the cloth played, each step of an edit was simulated at once: a corner
dragged, a number typed digit by digit. A half-made change could pull the cloth
apart or lose an arrangement. The drape is the artist's work
([0026](0026-what-wins-and-whose-the-drape-is.md)).

## Decision

- Any operation in 2D or in 3D pauses the cloth, and the artist presses Play:
  every change of the pattern, the seams, a panel's place and what takes part,
  and undo and redo. A drag pauses it as it begins.
- The camera, selecting and view settings do not pause it. Pulling the cloth
  works as before: it is how cloth is moved by hand. Since 22 December 2026 it works only while the cloth plays:
  paused, Select only selects (the owner; PR 550). Pausing in the middle of a pull lets go.
- It is one rule in `session`, for every command, also one the cloth does not
  see (a new name). A window shows it and says it in the help line.
- A change that is refused pauses nothing. Before there is any cloth, as while
  the avatar is made ready, Play stays as it was told. A drag taken back leaves
  the cloth paused.
- Pausing alone does not keep a drape, so cloth that is already draped keeps its
  weight and friction while a new seam closes.

## Why

A change is looked at before it moves anything. One rule for every command is
easy to know, and no new command can forget it.

## What we gave up

Watching the cloth follow a value while it is dragged. Every change now needs a
press of Space to be seen draped.
