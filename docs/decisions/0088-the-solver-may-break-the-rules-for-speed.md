# 0088. The solver may break the rules for speed

**Date:** 10 December 2026
**Issues/PRs:** follows #385 and [0086](0086-a-cloth-that-hangs-still-is-not-stepped.md)

## Context

A step by Triangles took about 40 ms on the Pleated skirt and the outfit samples, more than half of it
in finding which cloth is near which, measuring how near, and untangling. Work was spread over the cores
by starting threads for every call, which costs about half a millisecond a call: as much as the smaller
pieces of work take, so that only the large search was worth spreading, and it paid that price twice a
search.

Threads that are started once and kept are state that outlives a call, which the rules of style forbid
("no global state"). Asked, the owner said: global state is fine for things like threading; the rule is
meant for other areas. The solver is a component where speed decides, and it may break the rules, and be
uglier or more complex, where that makes it faster.

## Decision

- In the cloth solver and what it works with in `libs/sim` (the search for cloth near cloth, the spreading
  of work), the faster way is taken where it breaks a rule of style. The pull request says which rule,
  and what it bought. Elsewhere the rules stand.
- `spread()` hands its work to the program's workers: threads started at the first call and kept until
  the program ends (`Spread.cpp`). While they are busy with another call, from another thread or from
  inside a piece of work, a call starts threads of its own, as every call did before.
- What is spread writes only at its own things or into a list of its own stretch, joined in the
  stretches' order: the cloth drapes the same however many cores there are.

## Consequences

- With the workers kept, the measuring of each near pair and the search for cloth through cloth are
  spread too. Timed in turn with the build before, six seconds of each sample by Triangles: the Pleated
  skirt 43 ms a step before, 31 after; the T-shirt 14.4 and 13.4; the outfit between 5 and 20% less (its
  runs differed more among themselves). The drapes are the same to the last digit shown.
- The workers wait when there is no work and take no processor time then.
- A step by Particles is as it was.
