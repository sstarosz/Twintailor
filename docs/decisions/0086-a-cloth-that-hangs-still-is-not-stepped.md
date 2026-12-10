# 0086. A cloth that hangs still is not stepped

**Date:** 10 December 2026
**Issues/PRs:** follows #385

## Context

While Play is on, the cloth's thread worked out sixty steps a second for as long as the program ran, also
for a garment that had hung still for minutes: a processor core kept busy, the 3D view drawn again for
every step, and no recovery copy of the drape, which is written only when the cloth is at rest and so
only at a Pause. The owner chose this as the next step for speed, before more work on a step itself.

How fast the fastest particle moves does not say that the cloth is still: the hems of pleats twitch a few
cm/s now and then in a skirt that hangs as it will hang, and a garment that slides slowly is under any
speed that allows for that.

## Decision

- `session::Simulation` looks through a second of steps at a time. When no particle ends the second
  further than 0.05 cm (`Simulation::stillWithin`) from where it began it, the cloth rests: no step is
  worked out and no news told. Where a particle is in between does not count, so a twitch that comes
  back is still.
- Never while seams are drawn shut, nor while the cloth is held.
- Anything handed to the cloth wakes it: a followed pattern, a hold, a restore, another body or solver,
  panels left out, and Play pressed again.
- `ClothNews::resting` says so, and the recovery copy takes a resting cloth as one at rest: the drape is
  copied while Play is on.
- It is in `session`, not in `sim`: `sim::Cloth::step` always steps, so tests and the cloth probe are as
  they were.

## Consequences

- The sample garments rest 4 to 8 seconds after Play (T-shirt body 5.6 s, trousers 4.9 / 3.9 s by
  Particles / Triangles, outfit 7.8 / 6.8 s, T-shirt 5.6 s, pleated skirt 5.3 s).
- Cloth that creeps less than half a millimetre a second stops where it is until it is woken.
- Cloth that never comes to rest (the Waistband sample by Particles) is stepped as before.
- The cloth's time stands still while it rests.
