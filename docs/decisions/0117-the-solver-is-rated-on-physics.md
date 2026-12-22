# 0117. The solver is rated on physics with a known answer, not on garments

**Date:** 21 December 2026, with the owner
**Issues/PRs:** #497
**Changed by:** [0122](0122-the-score-counts-every-answer-and-the-time.md): how a set-up's score is made of its answers

## Context

Changes of the solver were judged by garments: a collar that stands, a sleeve that tangles. Each fix was made for the
garment that showed the fault, and broke another. The owner: the goal is a proper cloth simulation, not one garment.

## Decision

- Each piece of physics is tested alone, on a small set-up with a known right answer: a seam's fold, cloth against
  cloth, friction, a closing seam, stretch, stiffness, cloth on a body, a piece with several seams, seams that meet, a stretched band ([the cloth's physics](../cloth-physics.md)).
- Each test has a view that plays in 3D as well as its numbers, and two builds are shown side by side.
- A case has the points of its worst answer: an average would hide it.
- Garments come last, to look at.

## Consequences

- A change of the solver is run through these tests first, beside `main`.
- They rate and do not fail a build, as the solver is far from right on several of them.
