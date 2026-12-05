# 0065. A hem shaped after pressed pleats is trued

**Date:** 5 December 2026, with the owner
**Issues/PRs:** #308, PR #313

## Context

The owner cut the Pleated skirt sample's hem on a curved slant after its Pleats layer, the back the
mirror of the front. Cut on the flat, open cloth, each layer of a pleat ended at a different height when
the pleats were folded: the hem stepped at every fold, and the cloth a pressed pleat hides reached below
the face over it. That cloth follows the face it lies under, so it was pulled up to where the face ends,
and in 3D the skirt showed torn flaps: edges stretched to twice their length, 14 of 24 pleats open at the
hem.

## Decision

- **A hem shaped after pressed pleats is trued**, as a pattern maker trues a hem with the pleats folded.
  After every layer (`outline::fitPleats`, through `trueTheHem`), an edge that crosses pressed pleats'
  lines below the hip line is made, as it lies with the pleats folded, the straight line or the arc
  between its two folded ends. Every layer of each pleat is cut to it.
- **On the flat panel the hem zigzags across each pleat**: the edge becomes pieces, one between each two
  pleat lines. The first keeps the edge's name and the others take it with the edge's operation added, as
  do the corners between them.
- **The ends stay where they are**, so the sides keep the lengths the cut gave them and what is sewn to them
  still fits. A hem straight across, as the Pleats layer leaves it, is left one edge.
- **A seam on a trued hem sews only what shows**: a piece between the lines of one pleat is folded away
  whole (`foldedAway`).
- Left as cut: a free curve (Bezier), an edge that crosses a pleat above its hip line, and pleats without a
  hip line, which lie open at the hem.

## Why

The owner chose truing over keeping the flat cut. It is how real pleated skirts are made: every layer of a
pleat ends at the hem, and the line drawn is the line worn. With the hidden layers ending where the face
over them ends, the owner's skirt hangs as the uncut one does: every pleat shut at the hem, no edge
stretched by more than 20%, at rest after 6 seconds.

## What we gave up

- On the flat pattern the face's hem no longer lies on the line that was drawn: the line is squeezed by
  the cloth the pleats hide, so its ends meet the sides where it was drawn, and in between it is steeper.
- The piece a cut removes (Offcut) is cut along the drawn line, not trued: it does not fit the trued hem
  exactly.
- A hem made of a free curve is not trued.
