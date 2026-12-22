# 0126. A closed seam is one row of points

**Date:** 22 December 2026
**Issues/PRs:** the pull request that adds this file

## Context

A seam sewn edge to edge was two rows of particles, held together by a stitch between each two. Everything that pushed one
of the two (cloth, skin, another seam) opened the stitch a little: 0.1 to 0.2 mm where a waistband's side seam meets a
skirt's, 2 mm at a jacket's armpit, where the garment then counted as being sewn for 3 seconds more. In the exported file
the two rows were never joined, however well the seam had closed: another program saw loose panels.

## Decision

- Once a garment's stitches are all nearly shut, two particles sewn edge to edge that have met (0.5 cm) are one point: at
  one place, with one speed, as heavy as both. Where several seams meet, all their particles there are one.
- Each particle keeps its place in its own panel, so the pattern, the UVs and the panels stay as they were. The point is
  undone when a side of it is carried off or left out.
- Worn, what pushes one side of the seam off cloth pushes the whole point as far, as it would one particle. While seams
  close it does not: garments ended up through each other more often.
- Export OBJ writes one vertex for the two sides of a closed seam, with a place in the pattern for each.
- A stitch through layers stays a stitch: a pleated edge lies 3 mm under what it is sewn to
  ([0087](0087-a-pleated-edge-laps-under-what-it-is-sewn-to.md)), as a layer of its own, also in the file.

## What else was looked at

One particle instead of two in all the solver's lists. The lists are cut into strips panel by panel so that the cores can
work side by side, and a particle of two panels is in two strips. Sharing a place and a speed at the end of each part gives
the same result for 0.2 ms a step, and a seam can be opened again.

A corner of the T-shirt body's armhole that starts in front of the arm stays caught there at 7 of 25 distances between
particles; 6 before. Letting the body pass such a corner was tried in three ways: it came back at every distance, and skin
showed at 5 of 8 where it had at 1. It is left as it was.

## Consequences

- The jacket sample is sewn after 0.6 s, not 3.4 s, and the School uniform after 0.6 to 0.8 s at nine distances between
  particles (1.8 to 2.2 cm); before, one of the nine was still being sewn at the end of the 3 s looked at.
- Cloth that goes through cloth in the School uniform after 3 s, the average of the nine: 397 crossings, before 401. It
  goes from 262 to 626 from one distance to the next: this is not what cures it.
