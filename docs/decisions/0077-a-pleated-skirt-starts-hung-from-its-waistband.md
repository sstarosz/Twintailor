# 0077. A pleated skirt starts hung from its waistband

**Date:** 7 December 2026, with the owner
**Issues/PRs:** #304

## Context

How a pleated skirt draped depended on where it was put: from **Wrap** 270, 300 and 340 degrees it hung clean,
from 320 and 360 it crumpled, and left flat it fell to the floor. The owner arranges the waistband and expects
the skirt sewn to it to come out the same however, and whether, the skirt itself was wrapped.

## Decision

- **A skirt pleated along its top and sewn by it to a band that goes round starts hung from the band**, whatever
  its own arrangement: at the top as the band, from the hip line down 1.05 times as wide round as it will hang,
  its seam open. Sewing and weight bring it in.
- A band goes round when it is wrapped 270 degrees or more and stands upright, so that a cuff round an arm is not
  one.
- It is part of the layout (`sim::arranged`), so the 3D view shows the start before anything falls.
- A draped skirt is carried by its own arrangement when moved, as any panel; a new Wrap leaves its drape as it is.

## Options that were tried

- **The same Wrap for everyone.** No one value was clean, and the skirt's place still mattered.
- **Starting much wider, clear of the body.** At 1.2 times one skirt hung cleanest of all, but the Pleated skirt
  sample, whose hips already have ease, came out crooked and moving.
- **Assuming wider hips for a skirt with no hip line:** it changed little.

## Consequences

- The skirt's place and Wrap have no effect while it is sewn to such a band and not draped.
- The drape is the same from anywhere, but it is as clean as that one start makes it:
  [known-limits](../known-limits.md#pleats).
