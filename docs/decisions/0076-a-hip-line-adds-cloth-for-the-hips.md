# 0076. A hip line adds cloth for the hips

**Date:** 7 December 2026, with the owner
**Issues/PRs:** #304 (changes the hip line of [0064](0064-pleats-widen-a-panel-along-a-straight-edge.md))

## Context

A hip line made the pleats shallower at the hips and left the cloth as wide as it was, so on the table it did
nothing, and hips wider than the cloth were refused. The owner draws the panel as wide as the waist and wants the
hips to widen the pattern from the hip line down, hem included.

## Decision

- **The cloth is as wide as the hip line asks and what the pleats hide there**, with straight sides.
- **`depth` is the pleats' depth from the hip line down.** At the pleated edge, which keeps its length folded, each
  is deeper by its share of the difference between the hips and the edge.
- With no hip line nothing changes: every pleat is `depth` deep.

## Options that were turned down

- **A cloth narrow at the waist and wide from the hip line** (a house shape) with pleats of one depth. In one
  piece the folds then fan out: on the owner's skirt (waist 69 cm, hips 103 cm, 18 cm down) the outer ones slant
  43 degrees, about 7 cm longer than the body is there, which bunches at the closing seam.
- **A curved waist,** about 15 cm deep for that skirt, and **several shaped panels:** neither is a pleated
  rectangle, which is what the owner draws.

## Consequences

- Folded shut, the skirt is as wide as the waist at the top and as the hips from the hip line down.
- A file saved with a hip line before this opens with more cloth. No released version wrote one.
- Hips much narrower than the pleated edge leave the pleats no depth there, and are refused.
