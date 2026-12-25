# 0161. The way out of the body is known at any depth

**Date:** 25 December 2026, for the owner to accept
**Issues/PRs:** none
**Changes:** nothing; adds to [0143](0143-cloth-in-a-narrow-gap-and-out-of-the-body.md)

## Context

- Garments often start partly inside the avatar, and the program is to bring them outside without breaking anything.
- The grid of distances to the body was exact within 4 cm of the skin. Deeper, every point counted as 4 cm deep and no way
  out was known: "up" was taken. In a level arm that is right by luck. In an upright trunk or thigh cloth climbed inside the
  body, 4 cm a step, until it met a skin.
- A leg of two halves that starts in an upright thigh ended through itself, or not round the thigh, at 13 of 29 starts with cloth
  deeper than 4 cm, and at none of 35 less deep. A shirt laid into a trunk with arms did at 20 of 32.

## Decision

- Inside the body the distances go on from the band to the middle: each point of the grid asks the triangle nearest to the
  nearest point of the band, found row by row, and those that the points beside it ask. Outside nothing changes.
- That takes as long for each point however deep it is, and is shared among the cores. A first version went from the skin inwards,
  the nearest point first, on one core: a ball 4 m across took 38 s in place of 5, and two tests waited in vain. This takes 10 s,
  and the sample avatar as long as before.
- Cloth that finds itself inside a body that was not there the step before comes out by and by as cloth that was put there
  does (0143), not with the speed of the push. A body that takes another's place has moved, and pushes the cloth ahead.

## What follows

- The leg comes right at 64 of 64 starts, the shirt at 29 of 32.
- The physics rating could not see any of this, as no set-up of it started cloth deeper than 4 cm in an upright body. It has five
  now: a hung sheet in a ball, a sleeve in an arm and a trouser leg in a thigh. No new set-ups are otherwise added until the solver
  work is done; the owner made this exception, as cloth inside a body is a basic case.
- Cloth still leaves by the nearest skin, so a piece laid past the middle of an arm comes out on its other side.

Tried, and not kept: to send a piece that lies along an arm, past its middle, to the side that its garment faces. A loose sleeve laid
beside the arm then ends round it at 29 of 32 starts instead of 1. A sleeveless shirt got worse where an arm goes in through its
side, until the rule was so narrow that it changed nothing on five sample garments. And for pieces held up for their seams:
to take the speed of the push away. No difference in 96 starts of each of three set-ups.
