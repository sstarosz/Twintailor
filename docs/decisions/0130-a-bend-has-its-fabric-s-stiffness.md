# 0130. A bend has its fabric's stiffness

**Date:** 23 December 2026
**Issues/PRs:** the pull request that adds this file

## Context

Cloth was too stiff: a strip held along its middle drooped 6 to 46 % less than a beam of its fabric's stiffness, at 1 and
2 cm between particles. The energy of a bend was 3 times its stiffness over its area. That is right for cloth curved as
much both ways; bent one way, as nearly all cloth is, it came to 8/3 times what the fabric says. A second number, 0.6 of
each correction, hid a part of it: what it hid changed with the stiffness and the particle distance.

The rating did not show it. Its strip was held at one end, where coarse triangles have only half of the bend they need, so
it hung too low by as much as the solver held it too high.

## Decision

- A bend's energy is 9/8 of its stiffness over its area. On even triangles, cloth bent round a cylinder then has the energy
  its stiffness gives it.
- Each correction is made whole.
- Beside a triangle held still at all its corners a bend has only the other triangle's area: the held one cannot bend. Card
  12 cm high, held at its foot, then leans 80 and 87 degrees at 2 and 1 cm (right 80), and not 91 at both; main had 58 and 57.
- A side leans 2 times as far to the warp's or the weft's stiffness, not 2.3 (0110): 400 and 200 µN·m then hang as 401 and
  196, for 418 and 172. Later the same day: 1.3 times, and wholly from 30 degrees off either on. A cloth of 200 and 20 was held
  up by its warp where its weft hung over: 69 degrees down at 1 cm, for 75; now 73.
- The rating and the test hold their strip along its middle, and ask softer fabrics too.

## What follows

- A strip of 500 µN·m, 8 cm on each side, droops 1.91 cm at 1 cm between particles; right is 1.92, and it was 1.47.
- Soft cloth on coarse particles is still too stiff: 13 to 19 % at 2 cm. Its triangles cannot follow so round a curve.
- Cloth folded hard goes through itself in a few more places while it moves: two pleats pressed flat, at 2 cm.
