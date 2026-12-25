# 0153. The particles of a panel are numbered along it

**Date:** 24 December 2026, by Claude, for the owner to confirm: the drape changes by chance
**Issues/PRs:** #104

## Context

A large panel is worked on in strips, one core each ([0114](0114-large-panels-are-worked-on-in-strips.md)). That saved little: on
four cores a sheet of 6629 particles took 81 ms a step, now 40. The particles inside a panel had the numbers in which the mesher tried
their places, drawn at random. So neighbours lay far apart in memory, and one stretch of memory held particles of every strip: the
cores took it from each other all the time.

## Decision

- Once a panel is meshed, its particles inside are numbered in the order in which they lie along its longer side. The strips are cut
  across that side, so each core works on memory of its own. The mesh is the same, but for its numbers.
- The triangles keep their old, mixed order. The solver works in that order: it goes on through the cloth as before, only the
  memory it reads lies together. Triangles sorted along the panel too were as fast, but a ruffle twice as long as its seam then went through
  itself at 17 of 60 particle distances, where it did at 8 before, and rose above its seam at 17, before 6. Likely (not proven) cloth that is always pushed from one end to
  the other keeps its slack at one end. As decided it does so at 9 and 6 of 60.
- The particles of the outline and on creases keep their numbers, the first ones: edges, seams and creases name them by those. So do the rows beside
  them: the strips share out particles that lie equally far along by their numbers, and so stay the same.
- Also timed: halves of halves down to eight particles, as the search groups cloth, over the whole panel and inside stretches of 256. The sheet
  took 48, 47 and 50 ms with the three on a busier computer. The simplest was taken.

## What follows

- A sheet that touches nothing falls as before, to the last digit. Where cloth touches cloth or is sewn, the sides of triangles are looked at in the order of
  their numbers, so the last digit changes, and with it, by chance, where a fold comes to lie. To keep that too, the solver would have to carry the old
  numbers along everywhere.
- A drape saved before is carried over to the new numbers by where each particle lies in the pattern. It hangs where it was, to the last digit,
  and played again it moves no more than with its old numbers (four samples, 0.1 to 0.3 mm on average in the first second).
- Small panels gain little: they are in the nearer memory whole.
