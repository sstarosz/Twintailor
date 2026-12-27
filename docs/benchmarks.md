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
`twintailor_qt_window_benchmarks` (whole frames of the window, 1600 x 900,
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
    twintailor_qt_window_benchmarks    tests/benchmarks/baselines/QtWindow.txt --update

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
cloth the latest step had. Copy as text puts it all on the clipboard. The cloth
probe (`twintailor_cloth_probe`) prints the same parts, averaged over each
case, without a window. Timing the parts costs a few dozen clock readings a
sub-step.

To make one part of a step faster, time it by itself with
`twintailor_solver_parts out/parts 11 --only stitches`. It drapes a garment to
two moments (being sewn, and worn) once and keeps them in the folder; after that
it runs each part many times from exactly that moment, which takes seconds. It
says how long a part took before and takes now, and whether it still does the
same to the cloth. What it compares with is the first run in that folder, or the
last one with `--keep`. "memory" is how often a part asks for memory in a step once the cloth
runs: it should be 0. For each garment it also says how long its solver takes to
make, and its first two steps: what Play waits for when the cloth was not made
ready before.

### Comparing two versions of the solver

A step's time says little on another machine than the owner's, and changes from hour to hour on any. `twintailor_step_cost`
takes it apart, so that one sees which part of a gain or a loss holds elsewhere. Run both versions in turn, a few times, and
then compare:

    twintailor_step_cost out/cost --name main          (the program of main)
    twintailor_step_cost out/cost --name mine          (the program of the branch)
    twintailor_step_cost out/cost --name mine --beside main --runs 0

It makes the same steps again and again, times each piece of work by itself and keeps the least time of each, so that what
else runs on the machine falls out. Its columns:

- **1 core, 4 cores, 8 cores, 16 cores**: the pieces cut as on a machine of so many cores, run one after another on one, and
  dealt out as the workers do. This is what the step would take if cores did not disturb each other. (With MSVC only this
  machine's own number.)
- **measured**: the same steps on this machine's cores. "The pieces take 1.6 times as long side by side" is what the cores lose
  to each other: they wait for each other's memory. That number belongs to this machine. A change whose gain is only there must
  be timed on the owner's PC before anything is said of it.
- **on one core alone** is what no number of cores makes shorter, and **times work is dealt out** how often all cores wait for
  the slowest.

It fails if the cloth goes another way on another number of cores, or with the pieces in the other order: then two cores share
something they should not.

Times still drift, on a rented machine by a fifth within minutes. **Counted instructions do not**: the same steps give the same
count to a few in a million, however busy the machine is. On Linux, with Valgrind (`valgrind` in every distribution) and Node.js:

    node tests/benchmarks/stepCounts.mjs <twintailor_step_cost of main> out/cost --name main
    node tests/benchmarks/stepCounts.mjs <twintailor_step_cost of the branch> out/cost --name mine --beside main

It says for each garment what one core does alone, what is shared out, and what that makes on 8 cores (one of them is left for the
window), then the functions that do more or less than before. "Missed" is how often a step would look for memory that a core like
the owner's does not have at hand: a change of how memory is laid out shows there and nowhere else. It is simulated for one core,
so it gives the direction, not the time. Take the time of a step from the counts with care:

| Pull request, on 8 cores | Counted, being sewn / worn | The owner's PC, first 2 s |
| --- | --- | --- |
| 566, T-shirt and trousers | +27 % / +16 % | +32 % |
| 566, Pleated skirt | +7 % / +10 % | +20 % |
| 566, Fitted shirt and trousers | +12 % / +15 % | +13 % |
| 566, School uniform | +16 % / +28 % | +16 % |
| 585, the same four | 0.00 % | -3 to +12 % |

- Waiting is not counted: for memory, for each other, for the slowest of a round. A change of who does what counts as
  nothing (585) and has to be timed on the owner's PC.
- GCC's instructions are counted, not MSVC's.

### How differently two versions drape

A faster solver may drape a little differently; a slower computer may not. `twintailor_drape_difference` says how much, in one number:

    twintailor_drape_difference out/drapes 9 11 --name main                 (the program of main)
    twintailor_drape_difference out/drapes 9 11 --name mine --beside main   (the program of the branch)

Cloth on cloth is chaotic: started 0.03 mm to the side, much of a garment comes to lie more than 5 mm elsewhere. So each garment
is draped from 12 starts, and what counts is how much more two versions differ than two starts of one version do. "ALIKE 99.7 %"
means 0.3 % of the cloth more, and it says whether chance alone gives as much. Below stand the panels by themselves, the least
alike first: a collar is lost in the share of a whole outfit. `--kept` compares again what the folder has, without draping, and
main beside main from other starts (`--name again --beside main --from 100`) must come out as chance. The same folder copied from
one machine to another compares the machines. It does not say which of the two drapes is better: that is the
[physics rating](cloth-physics.md).

To see where on the cloth a part's work is, the dock's "Colour the cloth by"
colours the cloth in 3D by what the latest step did to each particle
(`sim::Watched`): where the search found many pairs, where cloth was pushed off
cloth or out of the body, the stretch, and what is tangled. Paused, it
shows the step the cloth stopped at.
