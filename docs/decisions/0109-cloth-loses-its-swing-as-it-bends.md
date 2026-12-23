# 0109. Cloth loses its swing as it bends

**Date:** 19 December 2026, with the owner
**Issues/PRs:** #498
**Changed by:** [0139](0139-the-bends-of-a-panel-are-slowed-together.md): slowed together, every third sub-step

## Context

Only the air slowed cloth, all of it alike (`Behaviour::airDrag`). A denim skirt moved at 7 cm/s three seconds after
its seams had closed. A real fabric loses much of what bends it to the friction of its threads.

## Decision

- A fabric has a damping, in %: its loss factor at one swing a second. The solver turns it into a time,
  damping / 2 pi seconds, and a bend pushes back against being changed by its stiffness times that time.
- It is taken from the speed at the end of each sub-step, not inside the corrections of the places.
- Only a bend that grows or goes is slowed, not one that turns as a whole.
- Cloth that is being sewn is not slowed, so its seams close as before.
- A file without the number gets 0, so it moves as it did.

## Why

- Inside the corrections, as XPBD usually has it, the damping also held up what gravity had just added: a flap
  of cloth at rest then sagged less the more it was damped. Taken from the speed, a flap sags 6.49 cm at 0 and
  at 200 %.
- Slowed as it turns too, a cloth let go from the hand stayed standing on the floor 14 cm high.
- Slowed while it is sewn, the pleated skirt closed its seams seconds later.
- No measured values that could be trusted were found, so the five fabrics' numbers are estimates: more for a
  knit and a heavy cotton, less for wool and silk.
- It runs in every sub-step, and takes about 2 ms of a step of 2,900 particles. In every fifth it cost less, but a
  flap swung twice as wide after a second.

## What follows

- Stretching has no damping of its own, and cloth keeps nothing of a bend ([known limits](../known-limits.md#fab-fabrics)).
