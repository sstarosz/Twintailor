# 0130. Cloth has its room along its way, and a touch changes both pieces

**Date:** 22 December 2026, for the owner to accept
**Issues/PRs:** #497
**Changes:** [0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)

## Context

How near other cloth is was measured every third sub-step, and until then each particle had to stay within a ball round
where it was, as wide as part of the way to that cloth. The ball counts any movement, also one along the other cloth
or together with it. So it was a speed limit: about 1 m a second beside other cloth, 2 to 3 for a loose sheet. A sheet
dropped for 0.75 seconds fell 117 cm where 196 is right, and three close to each other 83.

Two more faults showed once cloth went at its real speed. The speed that contact takes out was taken from each particle
by itself, as speed against the room and not against the cloth it touches, so two sewn panels that fell began to turn.
And cloth that goes through cloth lost all its speed in every sub-step: two such sheets hung in the air.

## Decision

- The room of a particle lies round the way it is going, not round where it is. The search for near cloth looks further
  round what moves fast, and round nothing else.
- The plane between two pieces may lie along the cloth, where one across the shortest way between them would stop cloth
  that only slides past.
- Of the two at a plane, one that goes away makes room for one that follows.
- What contact takes out of the speed is the speed of the two against each other, and each gets its share by its weight.
  A tangle, cloth that goes through each other in one place, moves and turns as one piece. Before it lost all speed.

## What follows

- A sheet falls 196 cm in 0.75 seconds, alone or with two others beside it, with 2 cm between its particles.
- Pieces held up for their seams go no faster beside other cloth than before: the seams pull harder than anything real, and
  pieces that start through each other need the time to come out.
- Cloth that hangs still swings a little after it is let go, as a hanging cloth does. Before, contact inside a pressed
  pleat stopped that swing by itself.
- How long a step takes was not measured.
