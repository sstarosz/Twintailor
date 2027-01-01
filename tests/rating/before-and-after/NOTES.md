Night work on the solver: where it stands. This folder is temporary and goes before the merge.

**The page.** `index.html` + `scenes.js` play `data/<scene>-before.js` and `-after.js`, which `record.cpp` writes
(`record <scene> before|after <folder>`, `record list`). Build it twice, with `Sheets.h` from `libs/sim/tests/cloth` in the
include path, linked with `twintailor_sim` and `twintailor_core`: with `BEFORE` defined against commit eacad9f6 (yesterday's
solver), and without it against the code of now. `#scene@frame@front|side|top|slant` in the address shows one frame, for pictures.
The times of a step in the scenes need a free computer; the baseline took 1.1 s a step for `pile` (1555 particles), 0.6 for `over-a-bar`.

**Done: the waiting thread** (`findCaught`). While a triangle of a stitch's own fold lies between its ends the thread lets go.
All six hanging tucks shut in 29 to 52 steps with no crossings. All cloth tests passed with it except the heavy and limp tuck, which
was marked as known to fail and now shuts; its mark is taken off.
Not done: tests for other cloth between the edges that is taken away, for an unrelated fold beside, for caught cloth at the start.

**Found, not solved**
- 5 on 500 uNm, 2+2 and 1+3 cm: open at 1 cm particles, shut at 0.5 cm, and shut with a crease of 60 degrees either way.
- Cloth laid between the rows at the start: 200 g shuts (33 steps; limp 62). 2000 g keeps one stitch of six. Limp cloth with no weight
  stays caught: no force takes it out.
- 2000 g limp that fell taut stays at 98 % of its length for ever: it stands out to the other side than `foldsTo`. Idea, not built:
  without a crease, turn `foldsTo` once it is squeezed as far as `squeezedToFold` and turned the other way by more than `foldLeans`.
- Idea, not tried: all open stitches of a tuck wait while one of them is caught.

**Gathering.** In the baseline 18 cm on 12 cm ends at 14.1 cm, 24 cm at 15.7. "Taken up at the seam" gave 12.0 to 12.1: in `prepare`, the
triangle at the longer side of a seam gets a rest shape (`trianglesAtRest`) whose side is as long as the other panel's.
Traps: the width it changes depends on the particle size; equal seams, darts and pleats must stay as they are.

**Traps.** A way that Protection changes must be in `particlesShortened`, or it is not applied and cloth crosses.
`stitchesClosing == 0` can also mean stitches that wait. A test marked as known to fail hides a crossing.
