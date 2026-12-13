# 0099. A fold held less is round

**Date:** 13 December 2026, with the owner
**Issues/PRs:** none

## Context

The owner's case: the flared pleated skirt of 4 mm cloth beside a modelled one. The modelled skirt's folds
are loops of cloth 1 to 2 cm across, at the outer folds and the inner ones. Ours were corners: a crease
turned the cloth along one line of particles, whatever its numbers. The owner asked for that shape, and
accepted a slower cloth for it.

Two trials first. Holding the folds less changed nothing: the turn stayed on one line. Holding them not at
all gave round cloth, but the flared skirt opened into waves and was no pleated skirt.

## Decision

- **A fold has a radius.** The cloth turns about the crease's line on a circle, over a band as wide as the
  turn is long on that circle. Every side of two triangles in the band is a hinge that turns its share: as
  far as its four particles are turned when the flat panel is rolled round the circle.
- **The radius comes from numbers the artist has: Hold and the fabric's thickness.** It is 5 thicknesses
  times (1 - Hold). A fold held all the way is pressed sharp, as an iron presses it; one held less rolls,
  and thick cloth rolls wider. Where that is less than half the distance the layers keep, the fold is sharp
  as before: thin cloth and firm folds are as they were. No new number on the table.
- **At an end on a sewn edge the fold is sharp**, and grows round over 8 radii: a seam presses the cloth
  flat. Without this the waist seam of the skirt stayed open.
- **The 3D view draws a round fold as the cloth lies**, with no nose of its own.

## Why not the other ways

- **A number of its own for the radius**: more freedom, but one more number on every crease, pleat and
  card. Hold already says how hard a fold is pressed. It can be added if the two must be set apart.
- **Rows of particles of the fold's own**: a rounder loop on a coarse mesh, but a change to how every
  panel is meshed. A smaller particle distance does it today.

## Limits

In `docs/known-limits.md`. The loop is as smooth as the mesh is fine: a radius of 0.8 cm wants particles
0.7 cm apart or less. Hold sets how round and how firm together.
