# 0083. A second solver beside the first, chosen from a list

**Date:** 9 December 2026, with the owner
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
  - The particle a hand holds gives way to cloth it is pressed against as if it were free: a hand is
    stopped by cloth, it does not press cloth through cloth or stretch it.
  - Particles a stitch holds are passed by, as with `Particles`: a seam brings cloth to cloth. So are a
    particle's neighbours in its panel (nearer than 1.2 sides in the flat pattern): the mesh holds them
    apart. Parts of one panel are not asked to be further apart than 0.8 of what they are in its pattern,
    so that a fine mesh of a thick fabric does not push itself out of shape.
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
- What `Triangles` cannot do yet is in [known-limits](../known-limits.md#cloth).
