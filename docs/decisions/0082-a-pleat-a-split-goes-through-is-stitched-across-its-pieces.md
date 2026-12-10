# 0082. A pleat a split goes through is stitched and sewn across its two pieces

**Date:** 9 December 2026, with the owner
**Issues/PRs:** changes [0078](0078-a-seam-on-a-pleated-edge-is-sewn-through-the-pleats.md) and
[0080](0080-how-far-down-pleats-are-stitched.md); follows [0079](0079-a-seam-can-fold-the-cloth.md)

## Context

A panel split down a pleat, as the Pleated skirt sample's front is for its red piece, leaves that pleat's
visible fold in one piece and the line it is laid on in the other. Its stitches (0080) and the band's
stitches through its layers (0078) were made inside one panel only, so that one pleat was neither stitched
down nor sewn through at the band: of 24 pleats 23 were shut at the hip line, the cloth's back showed under
the band there, and the hem had a notch.

0078 tried to sew those layers four ways and each left more cloth through cloth. What was missing then is
there since 0079: the split's seam folds the cloth as the inner fold did, so the two halves lie folded into
each other.

## Decision

- **The pleat's stitches go from one piece to the other.** Each particle of the fold in the one piece is
  sewn to the one as far down the line in the other, as far as `Pleats::stitchedDown` says. `stitchesOf`
  says the same stretches for both pieces; `linesOf` says which of the two lines a piece has.
- **Only where the two pieces are sewn to each other** by a seam that is on: pieces that are apart are not
  held together by a pleat.
- **A seam along the pleated edge is sewn through that pleat too**: the layer in the piece with the fold a
  thickness under its face, the layer in the other piece two.
- **A seam that folds right back leans nothing where its two sides are stitched to each other.** A fold
  leaves its two layers a layer apart; these stitches lay them on each other, and the two would pull against
  each other for ever.
- **Nothing here knows of the sample.** It holds for any panel split through a pleat.

## Consequences

- The sample at 12 seconds, stitched 0, 5, 14, 30 and 60 cm down: 2, 36, 22, 19 and 16 triangles through
  each other (33, 33, 25, 24, 16 before), 24 of 24 pleats shut at the hip line, and no cloth's back under
  the band at the split.
- The pieces are still laid one by one, not folded into each other: the cloth starts with some triangles
  through each other there, and the seams and stitches fold it. Laying the piece with the fold folded was
  tried and draped worse.
- A layer that the split cuts in two (a split not down the inner fold) is not sewn through at the band.
- In cloth 5 mm thick the pleats' hems twitch now and then; they did before, less. See
  [known-limits](../known-limits.md#pleats).
