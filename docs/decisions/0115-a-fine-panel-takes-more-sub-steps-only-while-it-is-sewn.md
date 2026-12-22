# 0115. A fine panel takes more sub-steps only while it is sewn or tangled

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #497
**Replaced by:** [0127](0127-a-cloth-keeps-its-sub-steps-from-first-to-last.md)

## Context

Finer cloth takes more sub-steps, so that it stretches as little as cloth at 2 cm: twice as many at 1 cm. The finest
panel set them for the whole cloth, so the small 1 cm collar of the Fitted shirt made all of it take 60 sub-steps,
and its worn step twice as long as at 2 cm.

With 30 sub-steps for all of it, cloth went through cloth in 114 places on the Fitted shirt and 338 on the Fitted shirt
and trousers, against none. They go through while the seams close, with 60 sub-steps too, and those are undone again
only with 60: once worn, 30 sub-steps undo none of them.

## Decision

- While seams close, and while cloth goes through cloth anywhere, a step takes as many sub-steps as the finest panel
  needs, as before.
- Else it takes as many as the particle distance of most of the cloth needs, and a finer panel puts its lengths that
  do not give right as many times in each sub-step as it would have more sub-steps. Lengths that give (a fabric with
  stretch) are put right once: putting them right twice makes the fabric twice as stiff.
- A cloth all of one distance takes as many sub-steps as before.

## What follows

- A worn Fitted shirt takes about 9 ms a step instead of 23, and the Fitted shirt and trousers 28 instead of 40, with
  no cloth through cloth. The other samples fall as they did, to the last digit.
- Their stitches end about half a millimetre further apart (0.05 cm against 0.04).
- Tried and left: 30 sub-steps all the time (cloth through cloth, as above), 60 while sewing for every garment (more
  cloth through cloth on three samples without a fine panel), and measuring the room to move every sub-step.
