# 0128. Speed never changes the result

**Date:** 22 December 2026

## Context

A garment dropped a little 1.4 s after it was sewn. The solver took fewer sub-steps once the seams were shut, to be
faster, and with fewer of them the cloth came to rest in another place
([decision 0127](0127-a-cloth-keeps-its-sub-steps-from-first-to-last.md)). Asked whether a slower step was the right
price, the owner said: performance can not change the results, this is a rule.

## Decision

- A change made for speed gives the same drape as before it. What it may change is the time of a step.
- A faster way that gives another drape is a change of the physics. It is proposed as one, rated beside `main`
  ([decision 0123](0123-a-change-of-the-solver-is-rated-beside-main.md)) and weighed by the owner.
- The solver does not switch to a cheaper way while it runs, by the time, the state of the seams or the load of the
  computer, where that moves the cloth.

## Consequences

- [Decision 0088](0088-the-solver-may-break-the-rules-for-speed.md) stands for the rules of style: the solver may be
  uglier to be faster. It may not be less right.
- The pull request of a speed-up shows the physics rating with no answer changed.
