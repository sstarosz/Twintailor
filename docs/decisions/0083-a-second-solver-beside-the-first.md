# 0083. A second solver beside the first, chosen from a list

**Date:** 9 December 2026, with the owner
**Replaced by [0112](0112-each-solver-has-a-place-of-its-own.md):** `Particles` and the list are gone.
**Issues/PRs:** the roadmap's "Cloth against cloth with triangles, not only particles"

## Context

The cloth kept cloth from cloth by keeping particles apart. That ties how far layers rest from each other
to the particles' distance, not to the fabric: with particles 1.2 cm apart layers lie some 7 mm apart
whatever the thickness says. Between its particles a triangle stops nothing, so cloth pulled by a hand or
by a seam goes through cloth, and a finer mesh makes it worse, not better. Cloth lying on cloth has no
friction and nothing that calms it, so it trembles. The owner met all of these on the pleated skirt by
changing the particles' distance and the thickness, and by pulling the cloth.

The owner asked for a better way to work the cloth out, and to have it beside the present one, picked from
a list in the simulation's settings, so that the two can be compared on the same garment while it plays.
The present one stays until the new one is better; then it goes.

## Decision

- **Two solvers, one cloth.** `sim::Solver` names them: `Particles`, as before, and `Triangles`. Which one
  works out a step is said with the step (`Cloth::step(body, solver)`), so a cloth changes from one to the
  other between any two steps and keeps its drape. Nothing else of the cloth is double: lengths, folds,
  creases, stitches, the hand, the body and the floor are the same code for both.
- **`Triangles` differs in how cloth is kept from cloth.**
  - Pairs are a particle with a triangle, and a side with a side: where two triangles are nearest. A pair
    nearer than the fabric's thickness and 1 mm is pushed apart, and held back sideways by the cloth's
    friction. How far layers rest apart is the fabric's, whatever the particles' distance.
  - What lengths, folds, stitches, weight and the hand ask for moves a particle no further at a time than
    part of the way (0.45) to the nearest cloth; how near that is, is measured again every third sub-step.
    Two parts that come towards each other so never meet, so cloth that is not through cloth does not go
    through it.
  - The particle a hand holds gives way to cloth it is pressed against as if it were free: a hand does
    not press cloth through cloth. The cloth under the hand is led through other cloth
    ([0084](0084-the-hand-leads-cloth-through-cloth.md)).
  - Sewn cloth takes part like any other, against all but what it is sewn to and that one's neighbours:
    passed by altogether, as with `Particles`, it ended through cloth at every seam (10 December, after the
    owner saw the same crossings with both solvers). A particle's neighbours in its panel (nearer than 1.2
    sides in the flat pattern) are passed by: the mesh holds them apart. Parts of one panel are not asked
    to be further apart than 0.8 of what they are in its pattern, so that a fine mesh of a thick fabric
    does not push itself out of shape.
  - While seams are drawn shut cloth is not held back part of the way, only pushed off cloth: a seam
    brings its cloth past other cloth, and what could not follow stayed behind, stretched.
  - Cloth that goes through cloth is moved back out: where a side of one triangle goes through another
    triangle, the side is moved one way and the triangle the other, the way that shortens the line along
    which the two cross. Such cloth is neither held back from nor pushed off what it crosses. What does
    not come out, because a seam holds it there pulled tight, is moved less and less and then left, so
    that the cloth comes to rest. Only a move that does not leave fewer crossings than ever counts, and
    then for 1% (added 24 December 2026, before that every move counted, for 0.2%): the same move that leads a
    lifted sheet out holds a crumpled sleeve through itself. Sewn over a draped sleeve, one came clear only as the
    moves faded, after up to 4 seconds, now after 1 at most (48 particle distances). Without any such move it came
    clear too, but a sheet drawn over cloth by hand then stayed through it at 5 of 6 distances. Cloth that is
    pressed through again each time it is out counts as well, and strength lost comes back only by and by: a cuff
    shook at 10 cm a second when it came back at once. While a hand holds cloth it is 0.2% as before: a sheet that
    swings from the hand goes through itself and out again, and at 1% was still through itself when let go in 12 of
    144 trials, at 0.2% in none. Two panels through each other are moved in full for 3 seconds before that begins (since
    25 December, before it was 0.1): sheets that start through each other and fall on the floor take a second or two to come
    apart, and left alone sooner they crumpled through each other more and more. Of the 16 worst of 36 random stacks 5 stay
    through each other so, at 14 places on average; with 0.1 seconds it was over 200, and with 1 second 59. What a seam draws
    through the cloth it is sewn to counts as well, also while its threads are drawn in (since 25 December). Until then it
    did not, as the stitches were thought to bring it back: they did not, it was pushed off the cloth it was through, and the
    layers of a pleated skirt stayed through each other. Tried and dropped: taking the speed from tangled cloth while seams
    close (the trousers' seam then closed round the wrong side of the ankle), and letting the cloth
    around a crossing through as well (more crossings, none fewer).
- **A first try that was dropped:** placing each particle in turn where its weight, the lengths, the
  stitches and the cloth it touches together want it. At the cost of the present solver it left the cloth
  20% stretched where the present one leaves 3%; holding lengths as well took three times the work. The
  lengths are therefore kept as they are, and only cloth against cloth is new.
- **It is the program's choice, not the document's.** The list is under Simulation in the Outliner, beside
  Ground. It is not saved and is no undo step: a file opened by a program without the beta drapes as
  always, and a program started anew steps by particles.
- **It is called beta in the list** until it is at least as good as `Particles` on every sample; then
  `Particles` is taken out and the list with it.

## Consequences

- `sim::Solver`, a second parameter of `Cloth::step`, `Simulation::setSolver`, `Session::setClothSolver` and
  `clothSolver`, `AttributeEditor::SimulationNow::solver`, `solverList` and `solverChosen`,
  `MainWindow::setClothSolver`.
- The cloth probe takes `--triangles`, so that a change to either solver is measured on both.
- What `Triangles` cannot do yet is in [known-limits](../known-limits.md#sol-cloth-solver).
