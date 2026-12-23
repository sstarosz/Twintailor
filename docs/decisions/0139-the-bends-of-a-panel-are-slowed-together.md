# 0139. The bends of a panel are slowed together

**Date:** 23 December 2026
**Issues/PRs:** the pull request that adds this file

## Context

A fabric's damping ([0109](0109-cloth-loses-its-swing-as-it-bends.md)) was taken from the speed of one bend after the other,
in every sub-step. With fine particles that hardly slows a wide swing: each bend is slowed at once as far as it can be, and
its neighbours undo most of it. A strip of card with a damping of 30 % should hang nearly still after a second;
the air alone leaves 0.4 of its swing. It had left:

| Between particles | before | now |
| --- | ---: | ---: |
| 2 cm | 0.063 | 0.006 |
| 1 cm | 0.338 | 0.006 |
| 0.5 cm | 0.397 | 0.012 |

## Decision

- What all the bends of a panel pull at its particles is turned into the speeds they lose together, by a solve for each
  panel, every third sub-step. The factors of it are made once, and again when other particles are pinned; what is too
  little to count is left out of them.
- It is solved twice over: the factors do not know the shape the cloth has now, and the second time puts right what that
  got wrong.
- The hand holds a particle that the factors take for free. What a pull on it does is solved beside the rest, and taken off
  so that it stays still. Left out, stiff cloth shook itself apart in the hand. Factors made anew would cost time and
  memory each time the hand takes hold.
- Loose cloth starts with a stir of at most a tenth of a millimetre a second, the same at every run.
- A bend is slowed as hard as its fabric's stiffness says, not by the 3 times that main's bends push back with. Now that
  the damping does its work, those 3 let a strip of a 30 % damping creep back without swinging past.
- What 0109 says of the physics stays: only a bend that grows or goes is slowed, by the same time, and cloth being sewn is not.

## Why

The tries were made with the bending of pull request 566, whose cloth is softer than main's.

- More goes over the bends one after another do not help: conjugate gradients needed 250 of them a step at 1 cm, and at
  0.5 cm still more.
- Once a step is enough for the swing, but not for cloth that touches cloth: a sheet slid 130 cm down a slope of cloth and
  not 143 (right: 145), and cloth drawn over itself went through itself more often. Every third sub-step it is as before at
  ten particle distances.
- Solved once, bent cloth began to turn: a folded piece that falls freely turned 3.5 degrees a second. Solved twice, 2.5,
  and before this 3.0.
- It costs less than before: 2.6 for 7.5 ms a step on a panel of 2,200 particles at 2 cm, 8.6 for 17 on one of 3,100 at 1 cm
  and 27 for 35 on one of 8,800 (Linux in the cloud, 4 cores).
- The old damping moved flat cloth out of its plane by itself. With the softer bending, that alone made the loose fronts
  of the Shared base sample fall down: they start perfectly flat and upright, and without it they stood for 2 seconds
  and more, with no damping at all too. Started 0.001 mm uneven, they fell in 0.7 s before and after alike. No cloth is
  perfectly flat, so loose cloth is stirred when it is put down. Sewn cloth is not: its seams stir it. Nor is cloth that
  goes on from where it was.

## What follows

- Garments of ordinary fabric come to rest sooner, as their damping now does what it says.
- The fold of a seam is still not slowed.
