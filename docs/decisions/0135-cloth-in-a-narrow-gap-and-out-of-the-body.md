# 0135. Cloth rests in a narrow gap of the body, and comes out of the body calmly

**Date:** 23 December 2026, for the owner to accept
**Issues/PRs:** none
**Changes:** [0120](0120-planes-keep-the-skin-from-showing-through.md)

## Context

- A sheet between two arms 8 mm apart never rested: it moved at 93 cm a second. The cause was thought to be that cloth
  keeps 3 mm off each skin. It is the grid of distances to the body, whose points are 1 cm apart: where a gap is
  narrower, they lie under the one skin or the other, and all of the gap counts as inside the body. On the avatar that
  is so in the armpits, between the fingers and at the crotch.
- A rod of 3 cm showed through cloth with 2 cm particles in 36 triangles. Planes ([0120](0120-planes-keep-the-skin-from-showing-through.md))
  are looked for again once a triangle has moved half as far as it was from the skin. Beyond 6 cm round the body's box that
  distance is not known and counted as endless, so cloth that started there got no planes, ever.
- Cloth arranged partly inside the body was pushed out particle by particle, with the speed of that push. A sheet that
  started 4 cm inside a ball leapt up to 19 cm, and 5 of 15 sheets were thrown off it.

## Decision

- A cell of the grid that has such a gap in it gets the distance to each of the two skins by itself, and the nearer one
  counts. A finer grid everywhere takes 15 times as long to make. A finer one in such cells alone, tried first, blurs the
  middle of a narrow gap: it pushed cloth along a gap of 3 mm, which then swung for ever.
- In a gap narrower than twice what cloth keeps off the skin, a particle keeps half of the gap from both sides.
- A triangle is looked at again after 2 cm at most.
- Panels that start inside the body are put outside before the first step, arranged ones too and not only those carried
  there. The lengths of loose cloth are put right on the skin before it may move. Those of cloth that is being sewn are
  not: tried on the T-shirt body, cloth then went through itself in 23 places instead of 6.
- A plane moves a corner beside one that stands still at most twice as far as the cloth is too near.

## What follows

- The first step after loose cloth is arranged inside the body takes longer, up to about a tenth of a second.
- A particle leaves the body by the nearest skin. A panel laid past the middle of an arm comes out on its other side.
