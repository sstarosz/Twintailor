# 0118. A fold turns as far as it is asked, at a seam as at a crease

**Date:** 21 December 2026, with the owner
**Issues/PRs:** #497

## Context

The physics tests ([0117](0117-the-solver-is-rated-on-physics.md)) showed every fold stopping short: 45 degrees
came out as 30, 90 as 62, 170 as 131. The fold was made to lean so that its two layers have room, for layers 0.6 of
a particle distance apart (1.2 cm at 2 cm particles). That was how far the solver before this one kept its layers;
this one keeps them a thickness and 1 mm apart. And the lean was taken off every angle, also a right angle, where
no layer touches another.

The pleats of the samples were folded 180 degrees and looked right only because they stopped 40 degrees short.

## Decision

- A fold turns as far as it is asked, but no further than its two layers can lie on each other, as far apart as
  cloth keeps from cloth. Only a fold of nearly 180 degrees is held back by that.
- A seam's fold and a crease's angle are one rule in the solver, and the physics tests ask both the same questions.
- 180 degrees stays the default of a Crease and of Pleats: it says what is wanted, a fold pressed flat. The owner:
  a real fold of 180 is not physical, as cloth cannot go into cloth, but it is fine as what is meant.
- The pleated samples fold their pleats 140 and 145 degrees, which is what they showed before.
- `PanelMesh::layerGap` is that distance too, the thickness and `touchingBeyond`: the fold and the layout at the
  start, which lays folded layers and garments worn over others, go by one number.

## Consequences

- A pattern saved with pleats or creases of 180 degrees drapes flatter than it did. Nobody has such files yet.
- Cloth folded flat lies on itself, and cloth on cloth is slow: that is the cloth's collision to make faster, not
  the fold's to avoid.
- Pleats pressed flat, 180 degrees, lie on each other and do not come to rest; the tests of pressed pleats fold
  theirs 140 degrees, and the physics tests keep asking about 180.
- Other numbers left from the solver before (the weight and the friction while seams close, the distance layers
  rest at) are looked at one by one after this.
