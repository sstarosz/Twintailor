# 0122. A set-up's score counts every answer and the time of a step

**Date:** 22 December 2026, with the owner
**Issues/PRs:** #537, #497
**Changed by:** [0124](0124-set-ups-for-the-next-milestone-have-their-own-score.md): set-ups for the next milestone are not in it

## Context

A set-up of the physics tests had the points of its worst answer alone (0117). A sheet drawn over itself fast ended with
4 places of cloth through cloth instead of 21, and its score hardly moved, as another answer was worse still. How long
a step takes was shown and counted nowhere.

## Decision

- Score 2.0 is the geometric mean of all answers. A plain average would let easy answers hide a bad one; in this one a
  low answer weighs more.
- The time of a step is a fifth of it, whether a set-up has one answer or five. It earns half at 1/60 s, where the cloth
  falls behind the clock.
- The points of an answer stay as they are. The page works out both scores from the answers and times each run has
  kept, so 1.0 and 2.0 can be read for old runs as for new.
- Where nearly every step of one run takes over 1.3 times as long as in the other, that computer was probably busy: the
  page says so, and the time counts in neither run.

## What follows

- Scores of two computers cannot be compared in 2.0.
- A change that makes everything slower by a third or more reads as a busy computer. Run again before believing either.
