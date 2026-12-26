# 0160. The cloth finds which part of it is on the wrong side

**Date:** 25 December 2026, for the owner to accept
**Adds to:** [0131](0131-the-cloth-knows-which-garment-is-worn-over-which.md), which knows it between two garments worn over each other

## Context

Where cloth goes through cloth there is a line. The solver moved the cloth so that this line gets shorter. A line across a
corner or round a bulge can get shorter until it is gone. One that runs from side to side is as long wherever it lies, so
the pushes along it cancelled each other: the lower part of a sheet that hung through another came out at 3 of 24 particle
distances, two sheets laid through each other on the floor at 3, a pleat caught on the wrong side at 2.

Two more things held such cloth where it was. Crossed cloth had its speed set to zero in every sub-step, so its weight
could not draw it out: two crossed sheets hung in the air. And the push gets weaker with time.

## Decision

- **The mesh is cut along the line, and the smallest piece that falls off goes back.** Not one that something holds (a pin,
  a hand, a frozen panel), and not one that has both sides of the crossing in it. A line and a piece go on over a closed seam.
- **Where one line cuts nothing off, all the lines between the same two pieces of cloth are cut together.** A belt that a part
  of a tube has come over is cut only by two. The pieces on either side of a line are of different kinds; the kind with less
  cloth in all goes back.
- **Where a line ends inside the other cloth**, as the edge of one is there, the cut goes on the shortest way to the edge of
  that cloth, if that is no longer than the line. Two sheets that hang beside each other need this.
- **A piece that does not get smaller is moved less and less**, by a hundredth each time, and left alone after half a second.
  What holds it would push it to and fro for good. This is kept panel by panel. A hand that lets go begins it anew.
  An opened project and undo go on from where it was: pushed at full strength again, a caught pleat would jump by 1 cm.
  How long a part was looked for in vain, and the least that was found, are kept too: else it is looked for at another moment.
- **Where nothing was found to go back for a tenth of a second**, it is looked for once a step only, instead of ten times, and
  after each time in vain half as often, down to about once a second: such cloth mostly stays as it is, and the search costs
  time. The T-shirt, whose sleeves stay through its body, took 2 ms a step for it on Windows. Whether several lines together cut
  something off needs a look at much more cloth: after a time in vain that is asked once a step.
- **Two panels that go through each other keep the speed they have together**, and lose what they have past each other. So
  they still fall, and what squeezes them does not drive them further through. A panel through itself keeps all of its speed
  at first, so that a pressed fold can draw itself out, and loses it once pushing it out has not helped for about a second,
  or as soon as no part was found to go back for a tenth of a second: then it is pushed out by guess, and would shake.
- **Moving cloth out does not throw it**: where two panels go through each other, and two triangles round there, no particle
  gets faster past the cloth it is with than it was, beside what falling gives it. Moving cloth out sets it down elsewhere
  and stretches the cloth round it. That stretch then drew itself together and threw the layers apart: a band over a seam
  folded to 170 degrees, through itself by a hair for one step, went from 2 to 11 cm/s and was not at rest after 4 s.
  This is left out once no part was found for a tenth of a second: such cloth is moved less and less, and rests as well.
- While seams are drawn shut nothing of this is done, and between two garments whose order is known decision 0131 decides.

Tried, and not kept: to let the piece that goes back pass freely through all of the other cloth. It changed nothing, and
needed as much code again. To let two panels keep all of their speed: of three sheets squeezed into a gap of 5 mm the middle
one was then for 28 % on the wrong side, 7 % before. To take the speed from a panel through itself as well: a caught pleat
then stays caught at 23 of 24 distances.
To measure the speed that cloth may not gain from the floor, and not from the cloth it is with: held up for a moment, it could
not catch up again, and two crossed sheets fell slower. To hold a panel through itself to it too: a caught pleat stays caught
at 22 of 24 distances.

## What follows

- Lower part, two on the floor, a loop through itself, two sheets beside each other: right at 24 of 24 distances. A
  belt too, the caught pleat at 16.
- "The smaller piece" is a guess. Where a hand has drawn more than half of a sheet through another, the rest follows it.
- A sheet crumpled through itself stays so (0 of 24, 2 before): its lines end in folds, and no piece is the one on the wrong side.
- Bands sewn tight over a loose tube are as they were. What goes through there is the loose tube through its own folds.
- What swings after it was sewn, or as it comes apart, swings a little longer: crossed cloth is no longer stopped dead.
  So does a tangle that does not come apart: a belt round a tube 1.5 times as wide, with particles 1 cm apart, still moves
  at 3 cm/s after sewing (middle of 8 distances) where it stood still before.
- `tests/scenes/sheet-through-a-sheet.twintail` shows it: open it and press Play.
- It costs time where cloth goes through cloth for long, as at the armholes of the T-shirt. There a step takes 8.0 ms in the
  second after it was sewn, 7.1 before (Windows), and 4 % more once it hangs. The T-shirt gains nothing from it: 40 places
  through each other after 8 s, 43 before (48 starts). Most of the time goes where a part is found and brought back.
- Looking less often does not pay. Several lines taken together less than once a step: cloth pinned through a frozen sleeve
  shakes (2 of 48 distances, 0 as it is). The cloth round a crossing gathered once a step: a band sewn over a sharp fold
  moves at up to 6.5 cm/s (1.2). One line looked for once a step from the start: the pleat comes free at 67 of 96, not 71.

## Added 25 December 2026: together with what the solver knew before

Written on main, this met other rules for crossed cloth in the pull request that adds this part. What stays of each:

- **Finding the part that goes back, and moving it**, is as above. Where no part is known, cloth is pushed by guess as before
  ([crossed cloth](../known-limits.md)): two loose panels for 3 seconds, a panel through itself less and less at once.
- **How crossed cloth moves on** is not as above. Cloth that is through each other in one place moves on as one piece, with
  the speed and the turn it has together, and what it loses goes to the rest of its garment. The rule above, which let two panels keep only
  the speed they have together, is out: both do the same, and stacks of sheets come apart as often with either.
  A panel with creases that goes through itself keeps all of its speed while its part on the wrong side is moved out, as above:
  a caught pleat came free at 10 of 48 particle distances without that, and does at all 48 with it, as on main. One without
  creases does not: a worn sleeve, crumpled under a tight one in fine cloth, then stayed through itself at 6 of 8, not at 2.
- **Moving cloth out does not throw it** stays, and now what one particle loses all cloth at that place gets back. Without that,
  two sheets through each other fell 89 cm in half a second, not 97.
- **Cloth pressed through again each time it is out** is moved less and less too. It was begun anew each time all was clear, and
  so moved for good.
- **An opened project goes on exactly the same.** Which particles their room had stopped, and which panels go on together as they
  go through each other, is saved too: without it 1 of 6 caught pleats went on otherwise. Forgetting it at each step was tried and
  is worse: a jacket's front over a shirt then flaps at 60 cm/s for good.

Three to five sheets that start through each other and fall on the floor come apart at 18 of 18 stacks with this, 14 without it.
