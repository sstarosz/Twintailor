# 0128. Speed never changes the result

**Date:** 22 December 2026

## Context

A garment dropped a little 1.4 s after it was sewn. The solver took fewer sub-steps once the seams were shut, to be
faster, and with fewer of them the cloth came to rest in another place
([decision 0127](0127-a-cloth-keeps-its-sub-steps-from-first-to-last.md)). Asked whether a slower step was the right
price, the owner said: performance can not change the results, this is a rule.

## Decision

- How fast a computer is does not change the drape. A slow one shows the cloth in slow motion; it makes the same steps, and
  skips none. Other hardware may round its numbers otherwise, so the drapes are alike, not equal: the owner named 98 %.
- A change made for speed may move the drape a little: by a few percent more than two starts of `main` differ from each other
  (`twintailor_drape_difference`, [benchmarks](../benchmarks.md#how-differently-two-versions-drape)). Its pull request says how
  much. One that moves it more is a change of the physics. It is proposed as one, rated beside `main`
  ([decision 0123](0123-a-change-of-the-solver-is-rated-beside-main.md)) and weighed by the owner.
- The solver does not switch to a cheaper way while it runs, by the time, the state of the seams or the load of the
  computer, where that moves the cloth.

## Consequences

- [Decision 0088](0088-the-solver-may-break-the-rules-for-speed.md) stands for the rules of style: the solver may be
  uglier to be faster. It may not be less right.
- The pull request of a speed-up shows the physics rating, and how alike the drapes are where they are not equal.

The owner cleared this up on 24 December 2026: he meant the speed of the computer. Until then the decision also asked every
speed-up for the very same drape.
