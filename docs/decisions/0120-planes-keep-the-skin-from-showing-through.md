# 0120. Planes keep the skin from showing through between the cloth's particles

**Date:** 21 December 2026, with the owner
**Issues/PRs:** none

## Context

Small holes were left in draped cloth at the tips of the shoulders and the breasts: only the cloth's particles were
kept off the body, and a triangle 2 cm wide is flat where the body under it is round. Over the 14 samples, 105
triangles had skin showing through after four seconds.

## Decision

- Each triangle of cloth is looked at in places at most 0.7 cm apart. Where the skin is rounder than its corners say,
  a plane between the skin and that place keeps it at least 1 mm off, as planes keep cloth from cloth
  ([0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)).
- The planes come from the grid of distances to the body, not from the skin's triangles: an avatar may have two
  million. Between its points the grid cuts narrow rounds off; `DistanceField::contactOnRounds` puts that right, and only
  the planes ask it. Used for every particle, it stretched the cloth in the T-shirt's armpit.
- What decides the planes is where each particle was when they were found, and nothing else. They are found again under the
  triangles at a particle that went 2 mm, or further where the skin is far. Those places are saved with the drape: a tight
  skirt that was opened again rested on other planes than before, and slipped. Found anew in every step instead, they made
  the step of a garment that lies on the body up to twice as long.
- A plane's push holds the cloth back by friction as the body's does. The two sides of a seam share
  it: held back apart from each other, they opened a seam that was pulled hard.
- Planes start once every stitch is within 2 cm, 0.3 to 0.6 seconds after Play, also if one stays a little open. While the
  pieces are still on their way to each other they pushed the School uniform's shirt out through its jacket, and caught the
  seams in the armpits: the Fitted shirt and trousers then ended
  with 91 crossings, not 12. At first they started 1.5 seconds after the garment counted as sewn, up to 4.5 seconds after
  Play. Changed on 22 December 2026: cloth at rest showed holes for that long, and then jumped as they were shut.
- Planes leave a stitch alone while its two sides are more than half a centimetre apart. Held off the skin apart from
  each other, they stayed so, and a Fitted shirt counted as being sewn for 3 seconds more.
- A triangle that goes through the body and is pulled to 1.5 times its length has a corner caught there, as between an arm and
  the side. The planes under the triangles beside it let go until it is out, not only until it is shorter: a cuff on a
  thumb was let go and held again for ever, and a step took three times as long. Without letting go, the T-shirt body stayed
  caught in the armpit, pulled to four times its length, where with no planes it came free by itself two seconds after Play.

## Consequences

- Since seams are pulled by one force ([0119](0119-every-seam-is-pulled-by-one-force.md)), a few triangles still show skin, 9 in the
  14 samples. With particles 1.9 to 2.1 cm apart, samples 8, 9, 12 and 14 went from 661 such triangles to 103 in 20 runs.
  Cloth goes through cloth as often as before.
- On a lone arm, cloth caught on its other side comes out as often as with no planes, and less often than if they held.
- The physics tests have a sheet over tips of 1, 1.5 and 3 cm, and the probe counts the triangles the skin crosses.
- Until every stitch is within 2 cm, skin can show through. Cloth at a thumb inside a cuff keeps showing it.
