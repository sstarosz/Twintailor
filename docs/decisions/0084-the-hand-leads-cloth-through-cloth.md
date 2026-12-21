# 0084. The hand leads cloth through cloth

**Date:** 10 December 2026, with the owner (changed by [0117](0117-a-pull-pushes-other-cloth-along.md): only with Shift)
**Issues/PRs:** follows [0083](0083-a-second-solver-beside-the-first.md)

## Context

A drape ends with small errors: a piece of cloth on the wrong side of another, or through it, most of them
beside seams. The owner wanted to put them right by hand, and could not. A pull held one particle, and
cloth kept clear of cloth while it was pulled, so the piece could not be brought to the other side. Tried on
the T-shirt sample's crossings, 24 pulls with each solver, nearly every pull left as many crossings as
before, or more.

Asked what a pull should do, the owner chose: the piece under the hand passes through other cloth while it
is held, with the same gesture and no new tool. A larger hand that still stops at cloth was the other
choice, and was not taken.

## Decision

- **The cloth under the hand is led through other cloth while it is held.** That is what lies within 4 cm
  of the held particle along the cloth, across seams too. It is neither kept from other cloth nor pushed
  off it, and with `Triangles` it is not moved back out while it goes through.
- **Let go, it keeps clear of cloth again**, on the side it was left on. With `Triangles`, what was left
  half through is moved out as any cloth through cloth is.
- **Both solvers, the same gesture.** The help line says so when the cloth is pressed.
- The body and the floor still stop the cloth under the hand.

## Consequences

- A hand no longer pushes other cloth aside with what it holds: it goes through it.
- Cloth further than 4 cm from the hand does not pass. A larger piece is brought over in several pulls.
- The 4 cm are fixed and not drawn in 3D. A size the artist sets would be a number that changes the drape,
  and would be drawn where it acts ([0081](0081-a-number-shows-on-the-table.md)).
