# 0062. Play is an undo step

**Date:** 3 December 2026, with the owner
**Issues/PRs:** none

## Context

Each state of the history keeps its own drape ([0026](0026-what-wins-and-whose-the-drape-is.md)): undo goes
back to the state before a change and to the cloth as it hung then. Playing the cloth was no step, so the
cloth's movement belonged to the change before it. The owner sewed a seam and played the cloth to see whether
it closed the right way; Ctrl+Z then took away the seam and the movement together, where the owner expected
the movement alone.

## Decision

- **Play is an undo step**, as a pull and a Reset are: the drape as it hangs when Play is pressed, or none if
  there is no cloth yet, is kept for the state before it. Ctrl+Z puts the cloth back so and keeps the change
  made before Play; the next Ctrl+Z takes that change back.
- Played again with nothing done since the last Play (paused and played, or held while an avatar is chosen),
  it goes on in that step: one run of the cloth is one step.
- Play during an edit that has changed something (a drag) is no step of its own: that edit is the step.
- The step is not copied for recovery as it is made: the cloth is copied when it comes to rest, as before.

## Why

Looking at the cloth is how a seam is checked. If the check cannot be undone apart from the seam, a seam that
is right but whose drape went wrong, or a drape worth keeping on a seam that is wrong, cannot be got at one by
one. A step like a pull's needs nothing new: the history already keeps a drape for every state.

## What we gave up

- Play after an undo ends what could be redone, as any change does.
- More steps in the history, so the 64 drapes kept for undo reach less far back in changes of the pattern.
