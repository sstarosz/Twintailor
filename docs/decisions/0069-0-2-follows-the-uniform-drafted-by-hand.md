# 0069. 0.2 follows the uniform drafted by hand

**Date:** 6 December 2026, with the owner
**Issues/PRs:** milestone 0.2; new issues #331 to #351; refines [0042](0042-0-2-is-about-drafting-on-the-table.md)

## Context

Decision 0042 made 0.2 about drafting on the table, with five target garments. On 4 December the targets
became one school uniform from the owner's pictures. By 6 December the stockings and the pleated skirt's
pattern were done, and the steps that make the table easier to use (cards for the tools, exact moves, the
right-click menu) had not been started.

The owner then drafted the whole uniform by hand on main. It can be done, but the notes (about forty) and the
file show where it hurts:

- every shaped point is two layers, a point at a share of its edge nobody chose and an offset that holds the
  real number;
- the bodice was copied four times (shirt front and back, two jacket bodies), so a change is made four times;
- the pleats' hip line has no useful default, some folds turn the wrong way, a cut breaks a seam, and the
  export of the skirt is broken;
- curves are found by trial, a layer does not show what it changes, and problems are said only in the status
  bar.

None of these is on the list of tool cards and menus that 0.2 planned for the table.

## Decision

- **0.2 is out when the uniform is drafted by hand, sewn and draped,** as 0042 and #225 say. The tie, the
  belt, the boots, buttons and gold edges stay after 0.3.
- **What the owner found drafting it comes first,** in this order: the skirt's faults; pleats that can be
  used; one Point layer with its place in cm and its offset; numbers and parameters; layers that say what they
  do; halves and copies; then the operations the shirt and jacket still need (darts, curves, seam lengths, a
  crease, a colour per panel) and the garments themselves. The order is in `ROADMAP.md`.
- **Steps are grouped in lanes** (pleats, drafting, window, copies) so that steps in different lanes can be
  built at the same time.
- **Tool cards, exact moves, the right-click menu and the smaller table steps stay in 0.2 only if time is
  left,** and go to 0.3 when the uniform is out. Drafting the uniform did not ask for them.
- Sewing in the 3D view goes to 0.3 (#352).

## Why

The first round of drafting by hand (0.1.0, stockings) gave the steps that made the most difference in 0.2:
a drape that stays put, measurements, named lengths, the sewing tools. The second round is the same kind of
evidence for the rest. What hurts while drafting a real garment is the "drafting on the table" that 0042 asks
for; a list of features planned before anyone drafted the garment is not.

## Consequences

- The old step numbers of 0.2 (1 to 24, T1 to T5) are gone from `ROADMAP.md`; done steps are listed under
  "Done", with their issues.
- #134 is rewritten from "a point added at a distance in cm" to one Point layer that holds the place and the
  offset. Old files keep their Add point and Adjust point layers and still open.
- #10 (which side of a seam is longer) moves from 0.3 into 0.2.
