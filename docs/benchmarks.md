# Performance and benchmarks

## When to run them

- **Run the benchmarks** (CTest label `benchmark`, optimised build,
  `ctest --preset x64-win-msvc2026-benchmarks`) after any change to `sim`,
  `session` or the drawing, with Twintailor closed and the machine idle.
- **Write new baselines** (`--update`) only when the owner agrees, and say
  which numbers moved and why; never to make a failure go away.
- Before blaming a change for a failure, run the same benchmark on `main` on
  the same machine: the yardstick shows when the machine was busy.

## How they work

What a frame and a cloth step may cost is checked by two benchmark programs,
`twintailor_core_and_sim_benchmarks` (core, meshing, cloth) and
`twintailor_window_benchmarks` (whole frames of the window, 1600 x 900,
without a screen: there the 3D view is drawn off screen and read back, which
costs more than showing it). Each measurement is held to a limit in
milliseconds and to its own baseline (`tests/benchmarks/baselines/`): a test fails
if it gets more than 1.4 times slower than the baseline. Times are measured
against a fixed piece of arithmetic first, so a baseline taken on one machine
still means something on another. That does not make up for another compiler:
code that one compiler makes faster than another is not measured fairly, so
baselines are written with MSVC, as the owner builds. In a build that is not
optimised the benchmarks do nothing and pass.

The benchmarks preset runs one that fails up to three times: a real slowdown fails each time, a moment of load rarely does.

After a change that makes something faster, or a deliberate trade, write new
baselines from an optimised build and commit them with the change:

    twintailor_core_and_sim_benchmarks tests/benchmarks/baselines/CoreAndSim.txt --update
    twintailor_window_benchmarks       tests/benchmarks/baselines/Window.txt --update

The limits stand beside each measurement in the two programs, which print them with the time they took. A drag also reports its slowest
1 frame in 20, held to twice the limit, and its worst frame: what a drag feels like is its slow frames.

**In the real window**, View > Developer (Ctrl+Shift+D) opens a dock along the
bottom of the window that shows the same, four times a second, over the last 60 of each: how far apart
the 3D view's and the table's pictures are (a gap of more than a quarter second
is a pause, not a frame), and how long a change of the document, the window's
tick, the table's painting and the 3D view's drawing take, then the cloth's
latest step, its particles and whether it runs, sews or is paused. These are
the numbers to read on the 4K screen while dragging; the benchmarks run without
a screen and read the 3D picture back, which the real window does not do.

The same dock splits the cloth's steps of the last five seconds into their
parts (`sim::StepPart`, in groups, `sim::stepGroups`: the search for cloth near cloth, untangling, the shape, the
stitches, cloth kept off cloth, the body and the speed, each of two to four parts), as a bar
for each step and a table of each part's mean, its slow one in twenty and its
share of a step, with how many particles, sub-steps and pairs of cloth near
cloth the latest step had. Copy as text puts it all on the clipboard.
Timing the parts costs a few dozen clock readings a
sub-step.

### Comparing two versions of the solver

`twintailor_core_and_sim_benchmarks` times a step of four samples, being sewn and worn, and under each the parts of that step.
Give both programs one file, on the owner's PC while it is free, and look at the column "x before":

    twintailor_core_and_sim_benchmarks out/steps.txt --update     (the program of main)
    twintailor_core_and_sim_benchmarks out/steps.txt              (the program of the branch)

How differently two versions drape is told by the smoke test, when it is given the folder of main's own run. Cloth on cloth is
chaotic: started 0.03 mm to the side, much of a garment comes to lie more than 5 mm elsewhere. So it says beside the share of
the cloth that lies elsewhere how much chance alone moves:

    twintailor_smoke_test out/smoke/main                           (the program of main)
    twintailor_smoke_test out/smoke/mine --beside out/smoke/main   (the program of the branch)

Which of two drapes is better it does not say: that is the [physics rating](cloth-physics.md).

To see where on the cloth a part's work is, the dock's "Colour the cloth by"
colours the cloth in 3D by what the latest step did to each particle
(`sim::Watched`): where the search found many pairs, where cloth was pushed off
cloth or out of the body, the stretch, and what is tangled. Paused, it
shows the step the cloth stopped at.
