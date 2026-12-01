# 0047. Selection modes on the table

**Date:** 1 December 2026, with the owner
**Issues/PRs:** #80, #79, #78, #9, #201, #271, #278, #279, #277

## Context

A seam was to be chosen by a click on its sewn edge, which in a click's old
meaning takes the panel. Selecting edges was planned too, and then one line on
the table would mean a panel's edge and a seam at once.

## Decision

- The table has selection modes, shown in the toolbox, each with a key: panels
  (1), corners (2), edges (3) and seams (4). A click or a box takes only what
  the mode names.
- The panel mode is the one the program starts in, and in it the table works as
  it did before there were modes.
- In another mode, what a click would take is lit under the pointer, the help
  line names the mode, and Escape goes back to panels. A tool with a gizmo goes
  back to panels too.
- The drawing tools pick what they need in every mode. One that leaves handles
  or a new corner to drag, as Curve and Point do, goes to a mode that has them:
  the panel mode, or for a corner the corner mode if that is on.
- The corner mode selects corners of any panels together; the panel mode shows
  one panel's. A corner taken out, deleted or undone in the corner mode, the last
  one selected, leaves no panel selected, so that the next Delete,
  meant for corners, removes no panel. A panel chosen in the Outliner or in 3D
  is selected as in every mode.
- A tool chosen while edges are selected acts on them at once: Sew on two,
  Curve, Length and Mirror on one.
- Delete removes what is selected, whatever the mode. Choosing a mode lets go of
  what the other had selected, so that Delete does not remove something the mode
  does not show.
- A box takes what it touches, in every mode, and the table shows what it would
  take while it is dragged.
- The 3D view keeps selecting panels.

## Why

Easy and forgiving comes before more features
([0026](0026-what-wins-and-whose-the-drape-is.md)). A rule of "whatever is
nearest wins" has to be learnt and still takes the wrong thing where two kinds
of thing lie on one line. Artists know selection modes from their 3D programs.

## What we gave up

A box that picks one edge without the neighbours that reach into it: it takes
those too, and is drawn smaller to leave them out. Also one click that takes
anything. A person in the wrong mode finds that a click
does nothing they expected, which the lit target, the help line and Escape are
there to shorten.
