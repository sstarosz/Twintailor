# 0098. Flat cloth is as hard to bend as its fabric

**Changed by [0107](0107-a-fabric-has-measured-physics.md):** the stiffness is the fabric's own number.

**Date:** 12 December 2026, with the owner
**Issues/PRs:** none

## Context

The owner's case: the flared pleated skirt with box and knife pleats, 4 mm cloth. Every box pleat's face was
dished, where a sewn skirt's is flat or bulges a little. In the owner's words: a real solution, however hard,
with a better solver if it takes one, and any rule may be broken but physics.

The cloth had no bending stiffness near flat. What resisted bending was a link between the far corners of two
triangles: its pull grows with the cube of the angle, so for a gentle bend it is next to nothing. A flap of
4 mm cloth 4 cm long hung straight down. A pleat's face, 5 cm wide with its folded layers heavy at both
edges, sagged in between them.

## Decision

- **Flat cloth resists bending as a plate of its fabric does.** Every side of a triangle that is no crease
  has a second constraint beside the far-corner link: the four particles round it stay in one plane (the
  quadratic bending of Bergou and others, 2006, for cloth cut flat). The same across a seam whose fold has
  faded out.
- **The stiffness is a fabric's, and follows the thickness** by its square, as folding did:
  `Behaviour::bendingStiffness`, 50 g cm²/s² for 1 mm, a cotton shirting as it is measured. A 4 mm cloth is
  16 times that. A test holds the sag of a flap against the sag of a beam of that stiffness, on a 1 cm and a
  2 cm mesh.
- **The far-corner links stay.** The new push fades to nothing on a fold right back, where the links push
  hardest. A fold that nothing presses opens by them.
- **It is solved first in each sub-step, and only 0.6 of each correction is made.** After the lengths, a
  plain two-panel tube stretched 15 % in places; at full correction a 5 mm strip over a thin bar crept along
  it for good.

A fold under straight faces is one line of particles, and shows as a sharp edge. The sagging faces had hidden
that. So the 3D view draws a fold's nose as the fabric's thickness gives it: a piece of a circle that both
sides run into. Softening the crease instead only unsettled the cloth.

## Why not the other ways

- **The dihedral angle of every side**, as a crease is solved: right at every angle, but a step of the skirt
  took about twice as long.
- **The quadratic bending in place of the links**: cheaper, but a pleat whose folds are not pressed stayed
  shut.
- **Damping, or fading the push out as the cloth bends**: each calmed one case and unsettled another.
- **Better settings of the skirt**: fold angle, hold, opening, depth, thickness and particle distance were all
  tried first, and every face stayed dished.

## Limits

In `docs/known-limits.md`. The stiffness cannot be set apart from the thickness. A step takes about a sixth
longer. Some body garments cross themselves in more places, and the fitted shirt sample keeps moving a
little.
