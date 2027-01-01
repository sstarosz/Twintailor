Night work on the solver: where it stands. This folder is temporary and goes before the merge.

**The page.** `index.html` + `scenes.js` play `data/<scene>-before.js` and `-after.js`, which `record.cpp` writes
(`record <scene> before|after <folder>`, `record list`). Build it twice, with `Sheets.h` from `libs/sim/tests/cloth` in the
include path, linked with `twintailor_sim` and `twintailor_core`: with `BEFORE` defined against commit eacad9f6 (the solver
before the night), and without it against the code of now. `#scene@frame@front|side|top|slant` in the address shows one frame,
for pictures. The times of a step need a free computer.

**Traps**
- Hard folds end by chance: judge a change over 12 or more starts that differ by a hair, never over one.
- A way that Protection changes must be in `particlesShortened`, or it is not applied and cloth crosses.
- `stitchesClosing == 0` can also mean stitches that wait. A test marked as known to fail hides a crossing.
- The width that a gather changes must not depend on the particle size; equal seams, darts and pleats stay as they are.

**Tried and dropped**
- Folds that begin sooner (from a smaller lean, or a smaller `foldBegun`): more folds go to the wrong side or are caught.
- `squeezesToFold` twice as fast: heavy tucks shut later.
- All threads of a tuck wait together, or only those with near ends: no better. A taut thread that pushes the crest: worse.
- Sliding along the planes in Protection, instead of a shorter way: no gain that could be measured.
- A thread that lets go for as long as it meets its own fold: the cloth falls, waves and is caught again.

**What made gathers sway**, after ten cures that did not help: two sides of triangles half a centimetre apart were taken to touch
(`NearCloth::faceUnder`). Found by listing each pair that presses with how far its two places really are apart.

What is left open is in docs/known-limits.md, under the cloth solver.
