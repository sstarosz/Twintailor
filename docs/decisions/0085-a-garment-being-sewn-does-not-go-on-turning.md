# 0085. A garment being sewn does not go on turning round the body

**Date:** 10 December 2026
**Issues/PRs:** #381; follows [0082](0082-a-pleat-a-split-goes-through-is-stitched-across-its-pieces.md)

## Context

The owner saw the pleated skirt turned a little round the waist: the piece cut off its front, meant to
show at the front, was more to the side and towards the back.

Measured on the Pleated skirt sample, by the corner where the band's ends meet, which is arranged at the
wearer's right side (167 degrees round the body, the side being 180): after sewing it was at -150 degrees
before the layers of a pleat were kept in order, -146 with them, -141 with the pleat stitched across a
split. All of the turn happened in the first half second, while the seams were drawn shut, at about 100
degrees a second, and none after.

While seams are drawn shut the cloth is held by nothing: it feels 3% of its weight and no friction on the
body, so that the pieces meet where they were arranged and a seam is not held open. A garment that the
closing seams set turning then goes on turning until the seams are shut. What was tried:

- The stitches that hold a layer off the cloth (through pleats at a band, a fold in front of the line it
  is laid on) as plain threads, or with no offset while sewing: the skirt turned as much or more (248
  degrees with no offset), and was restless.
- The body's friction kept while sewing, a part of it or all: the skirt still turned 30 degrees, and
  other garments stretched.
- All speed damped while sewing: the skirt stayed (176 degrees), and a seam of the trousers ended on the
  wrong side of a leg.
- The turn of all cloth as one taken away: the same for the outfit of T-shirt and trousers.

## Decision

- **While seams are drawn shut, each garment loses 1% of its turn round its upright axis each sub-step**,
  a quarter of it a step. A garment is the panels its seams join; the axis is the upright line through its
  middle. Nothing else of its motion is touched.
- **A garment with cloth that is draped already is left alone**: the body's friction holds it there.
- 1%, not more: at 5% a seam of the trousers ended on the wrong side of a leg with the Triangles solver,
  at 2% the trousers stretched past what their test allows. At 1% the band's ends are at 177 degrees.
- **How fast the cloth moves is measured over a whole step** (`Cloth::fastest`), from where a particle was
  to where it is, not by the speed of the step's last part. A particle pushed to and fro between the parts
  of a step moves 2 mm and back and is not seen, and read as 370 to 600 cm/s: the outfit and the
  Waistband and skirt sample never "came to rest" by that number while nothing in them moved.

## Consequences

- The test of the sample asks that the band's ends meet at the wearer's right side within a quarter of
  their distance from the middle; it fails without this.
- Why the closing seams set the skirt turning is not known. The turn is taken away, not its cause.
- A garment that should turn about the upright axis while it is sewn is slowed.
