# 0127. A cloth keeps its sub-steps from first to last

**Date:** 22 December 2026
**Takes the place of:** [0115](0115-a-fine-panel-takes-more-sub-steps-only-while-it-is-sewn.md)

## Context

About a second after the School uniform was sewn, its skirt fell: the waistband slid from 102.9 to 100.5 cm. The owner
saw it as an artificial correction, not physics.

At that moment the step went from 60 sub-steps to 30 (0115). The solver finds the pull in the threads anew in every
sub-step, by letting the cloth give a little, and what it gives grows with the square of the sub-step's length. A strip
of wool 60 cm long that should hang 0.013 % longer hangs 0.03 % longer at 60 and 0.09 % at 30. The waistband, pulled
much harder, went from 1.4 % to 2.9 % longer and slid to where the body is wider.

## Decision

A step takes as many sub-steps as the finest panel needs, from the first step to the last.

## What follows

- The waistband stays (102.9 cm, 103.0 after 3 s).
- Cloth goes through cloth in fewer places on the shirts: 22 for 46 on the Fitted shirt, 57 for 83 on the Fitted shirt
  and trousers. On the School uniform as many as before.
- A worn step takes longer where a garment has a finer panel: 24 ms for 15 on the Fitted shirt, 73 for 35 on the Fitted
  shirt and trousers, 83 for 51 on the School uniform. A garment of one particle distance falls as it did.

## Tried and left

- Carrying the threads' pull from one sub-step to the next: exact at 60, but at 30 the cloth rings along its threads
  like a spring. Letting the carried pull follow slowly was worse, and friction along the threads did not still it.
- 30 sub-steps with the lengths put right two, four and eight times as often: at eight the waistband still slides 1 cm.
