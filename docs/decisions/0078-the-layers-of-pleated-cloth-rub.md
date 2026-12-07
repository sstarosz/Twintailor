# 0078. The layers of pleated cloth rub

**Date:** 7 December 2026, with the owner
**Issues/PRs:** #304

## Context

A pleated skirt could hang with a knot low on a side, in a place that moved with any small change of the pleats,
and the owner asked for it to be fixed. The knots formed in the first second. Pleated cloth starts with its layers
stacked a millimetre or two off what the solver holds, and a position-based solver turns what it corrects into
speed: two particles of a link moved against one another at tens of cm a second, in cloth of three layers whose
only order is that each stays behind the one over it.

## Decision

- **In a pleated panel, the two ends of every link lose a fifth of the speed they have against each other, every
  sub-step.** The correction is shared by their lightness, so their common motion is left as it is: the cloth falls
  and swings as before.
- Only panels with pleats: other cloth moves as it did.

## Options that were tried

Each over the same skirt at several depths and hips, which is needed because one run can be clean by luck.

- **More air drag for pleated cloth.** Fewer knots, but a pleated skirt would fall slowly.
- **No speed at all while the seams are drawn closed.** Fewer knots, but the waistband stayed jagged.
- **Friction only between a layer and the cloth over it.** Helped less than between the ends of links.
- **Switching off or strengthening the order of the layers, hinges, self collision; more sub-steps or passes.**
  No better than chance, or worse.

## Consequences

- A pleated panel does not ripple: [known-limits](../known-limits.md#pleats).
- What the start gets wrong is still there; its corrections only stop being thrown on as motion.
