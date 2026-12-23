# 0131. Each garment is sewn by itself

**Date:** 23 December 2026, for the owner to accept
**Issues/PRs:** #497
**Changes:** [0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)

## Context

While seams are drawn shut, cloth lives by other rules than when it is worn: it does not stretch, contact takes no speed
from it, cloth that goes through other cloth is not held by it, layers keep half a millimetre more between them, planes
do not yet keep it off the skin, and its bending is not damped. All cloth went by them until the last seam anywhere was
shut or given up, 3 seconds after its thread was drawn in. Then all of it changed at once. A sheet at rest on a ball
jumped by 3 mm, at 13 cm a second, because a seam a metre away was given up.

## Decision

- Whether cloth is being sewn is known of each garment, the panels that seams join. Its own seams end it: once they are
  all shut, or 3 seconds after the last of their threads was drawn in.
- Cloth without a seam is worn from the first step.
- Where one of two garments that touch is still sewn, the two keep the distance of cloth that is sewn.
- `Cloth::sewing()` still says whether anything is being sewn, and the seams of all garments are still drawn in from the
  same moment.

## What follows

- What is given up in one garment is not felt in another.
- A garment that is done counts as draped while others are still being sewn.
- A shirt's loose sleeve that went through the jacket's sleeve sewn over it comes out again: once its own seam is shut,
  the jacket holds it.
- A garment's own jump at the end of its sewing stays: its rules still change all at once.
