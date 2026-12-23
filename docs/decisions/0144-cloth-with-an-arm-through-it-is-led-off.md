# 0144. Cloth with an arm right through it is led off the arm

**Date:** 23 December 2026, for the owner to accept
**Issues/PRs:** none
**Changes:** [0120](0120-planes-keep-the-skin-from-showing-through.md)

## Context

- A garment often starts partly inside the avatar. Each particle comes out by the nearest skin, so of cloth beside an arm a
  strap can come out on the arm's far side, between the arm and an edge of the cloth, as at an armhole.
- The cloth is then three to five times its length there, for good. Its lengths pull the strap straight at the arm, and in
  every pass the skin puts it back where it was. A body shaped like a T-shirt stayed so at 19 of 49 particle distances, and a
  hung sheet with an arm through it near its edge, plain cloth, at all of 108.
- Without friction it comes free at some sizes only.

## Decision

- Of a side that is pulled long right through the body, the end nearer to a free edge of the cloth is led through the body,
  to where the other end lies, and so each particle after the one before it. How near an edge is, is measured along the
  cloth, over its seams, once when the cloth is made.
- A led particle goes at most 0.05 cm in a pass, gains no speed from it, and is neither held off the skin nor by friction.
  Led faster, cloth ended through itself in more places.
- After 1.5 seconds in all it is let go, wherever it is, and held off the skin again. Without that limit a cuff caught on a
  thumb was led to and fro for ever.

Tried, and not kept: to let all corners of such triangles through the body. Both sides of the cloth then went in, and came
out again where they had been, to and fro for ever.

## What follows

- The sheet comes free in 102 of 108 runs, the T-shirt's body at all 49 particle distances.
- On an arm only 3 cm thick a sheet still stays caught in half of the runs, as before.
- An arm right in the middle of a panel is led to the nearest edge too, which may not be what the user meant.
