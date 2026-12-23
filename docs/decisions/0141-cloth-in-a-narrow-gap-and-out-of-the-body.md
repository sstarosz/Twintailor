# 0141. Cloth rests in a narrow gap of the body, and comes out of the body calmly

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
- The corners of the cells round such a gap know both distances too, and beyond them the grid's own count. So the distance
  runs on without a jump: it jumped by up to 1.45 cm from the last such cell to the next one while only the gap's own cells had
  them. Where three parts of the skin meet, as at the crotch, the grid's distances stay.
- Loose cloth that is arranged inside the body comes out of it some 20 cm a second at any particle distance, inside the normal
  sub-step: its lengths, its friction and the cloth on it follow. It gains no speed from that, and nothing takes it further in.
  Twice as fast it leaps off a ball again. Panels held up for their seams are pushed out at once, as before: coming out while
  the seams close, the pleats of a skirt went through each other in 10 of 22 runs instead of 4.
- A plane moves a corner beside one that stands still at most twice as far as the cloth is too near.

## What follows

- Loose cloth 8 cm deep in the body is seen inside it for a quarter of a second.

Tried, and not kept: to put such cloth outside before the first step and its lengths right there. It saw no other cloth, and a
sheet lying on another one inside a ball or an arm ended through it in 38 of 192 runs (0 of 288 now, 4 of 240 before).
- A particle leaves the body by the nearest skin. A panel laid past the middle of an arm comes out on its other side.
