# 0114. Large panels are worked on in strips, and each part of a step can be timed alone

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #497

## Context

Work on the solver was slow: each try meant draping whole garments for minutes. Measured part by part, a worn garment's
step is mostly lengths, folds, bends, the body and speed, not the search. Those run on all cores, but a panel at a time
([0111](0111-the-cloth-s-panels-are-worked-on-side-by-side.md)), so the largest panel decides how long they take.

## Decision

- A step is a list of named parts, all in the solver's own file. `twintailor_solver_parts` runs each by itself from
  a saved moment of a drape and compares its time and what it did with the run before.
- A panel of more than 600 particles and twice an eighth of the cloth is cut across its longer way into strips. What holds cloth together is
  within one strip or on the border of two; strips are worked on side by side, and after them the borders.
- No more strips than that: each round of borders costs time, and a garment of many panels keeps the cores busy
  without them. The number does not depend on the computer's cores, so the cloth falls the same everywhere.
- Which layers sewn through each other are near is found on all the cores, and only those are then moved.

## What follows

- The order in which a large panel is worked out is another one, so garments with large panels settle a little
  differently than before. Garments of small panels fall as they did.
- Stitches, the order of layers in the sub-steps, the folds of seams and cloth off cloth are still on one core.
