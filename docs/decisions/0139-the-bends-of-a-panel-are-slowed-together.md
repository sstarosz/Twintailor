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
  panel, every sub-step. The factors of it are made once, and again when other particles are pinned; what is too
  little to count is left out of them.
- One solve for a large panel would keep one core at it while the others wait. A panel of 700 particles or more is cut across into
  parts of at least 350 that are solved side by side, and the particles over each cut are solved between the two halves of that
  work. How many parts there are depends on the panel alone, so that it moves the same on any computer and beside any other cloth.
- The hand holds a particle that the factors take for free. What a pull on it does is solved beside the rest, and taken off
  so that it stays still. Left out, stiff cloth shook itself apart in the hand. Factors made anew would cost time and
  memory each time the hand takes hold.
- A narrow piece held up for its seams, and what is sewn to it, is slowed by the same solve, as if its damping took a second.
  Its numbers are made anew when it is let go and when it is sewn.
- Loose cloth starts with a stir of at most a tenth of a millimetre a second, the same at every run.
- A bend is slowed as hard as its fabric's stiffness says, in the way out of the cloth at that place. Before, only what went
  along the way it was bent already was slowed. Nearly flat cloth has hardly one, and lost less than half of what it should;
  main made up for it by slowing 2.7 times too hard, which is right for small bends only.
- What 0109 says of the physics stays: only a bend that grows or goes is slowed, by the same time, and cloth being sewn is not.

How much of what beam theory says a damping takes from a small swing (a hanging strip of card, 12 cm long, 10 %):

| Between particles | before | now |
| --- | ---: | ---: |
| 2 cm | 0.40 | 0.70 |
| 1.5 cm | 0.15 | 0.82 |
| 1 cm | 0.06 | 0.96 |
| 0.7 cm | 0.02 | 0.92 |

## Why

The tries were made with the bending of pull request 566 ([0142](0142-a-bend-has-its-fabric-s-stiffness.md)), which main has now.

- More goes over the bends one after another do not help: conjugate gradients needed 250 of them a step at 1 cm, and at
  0.5 cm still more.
- Once a step is enough for the swing, but not for cloth that touches cloth: a sheet slid 130 cm down a slope of cloth and
  not 143 (right: 145). Every third sub-step was too seldom as well: of two sleeves drawn shut one over the other, 30 of 128
  starts ended with cloth through cloth, with every sub-step 63 of 384, and 46 of 384 without this change.
- Solved twice over in each sub-step, for the shape that the cloth has now, it ends no better (52 of 384) and costs more.
- The pulls along the way out of the cloth turned a tightly folded piece that falls freely, by 3 degrees a second. Friction between
  its threads can't, so what they turn the panel by as a whole is taken off again. Then it does not turn. A panel with a
  particle held still is left as it is.
- It costs more than before, as one core does four to five times the old damping's work. Before panels were cut, a step on Windows
  was 5 to 22 % longer in the first two seconds and 44 % in the Waistband and skirt, where one core slowed a panel of 1904 particles. Cut
  into parts, the damping of that sample takes 2.0 ms a step for 3.3 on three threads (Linux; the old one 1.0). Smaller parts gain nothing
  more: what lies between them grows. Its numbers are kept in as little memory as they take: larger, they pushed what the rest of
  the step needs out of the core's own memory. Reckoned for 8 cores, a worn skirt's step is then 8 to 18 % longer than with the old damping.
- The rows of the solve are filled up to 12 numbers with nothings, so that the processor guesses where each ends, and four
  bends are worked out at a time. Neither changes the order of a sum, so the drape is the same to the last bit, and the
  damping takes about a fifth to a quarter less time (five samples, one core, Linux; the times above are from before that).
- The old damping moved flat cloth out of its plane by itself. With the softer bending, that alone made the loose fronts
  of the Shared base sample fall down: they start perfectly flat and upright, and without it they stood for 2 seconds
  and more, with no damping at all too. Started 0.001 mm uneven, they fell in 0.7 s before and after alike. No cloth is
  perfectly flat, so loose cloth is stirred when it is put down. Sewn cloth is not: its seams stir it. Nor is cloth that
  goes on from where it was.

## What follows

- Garments of ordinary fabric come to rest sooner, as their damping now does what it says.
- Small bends move more than before, and cloth that moves fast through itself is caught less well: a sheet that the hand draws
  over itself at 150 cm/s has 27 crossings on the way for 16. With the cloth against cloth of pull request 566 there were 3, measured before pull request 571.
- A strip as short as 4 cm loses 0.4 to 0.7 of what theory says. That is the bending of coarse triangles and not the damping:
  the energy of the bends themselves, summed for that swing without running it, is 0.38, 0.53, 0.73 and 0.67 of the beam's at
  2, 1.5, 1 and 0.7 cm, and the strip loses 0.38, 0.54, 0.73 and 0.67. Half of what is missing is that triangles held still are
  counted as if they bent.
- Neither the fold of a seam nor the bending across it is slowed yet.
