# Instructions for Claude

This is Twintailor: a parametric pattern CAD for clothing in C++23, with a 2D table, a 3D view and a cloth simulation.
[`docs/user-guide.md`](docs/user-guide.md) says what it does, [`docs/known-limits.md`](docs/known-limits.md) what it cannot
do yet. What is planned is in GitHub's milestones and issues.

**Before changing code, read [`docs/architecture.md`](docs/architecture.md)** (the parts, and the rules that must stay
true), **[`docs/requirements.md`](docs/requirements.md)** (what the program must be like, module by module) **and
[`docs/conventions.md`](docs/conventions.md)** (style, comments, tests). Before turning a choice back, read
[`docs/decisions.md`](docs/decisions.md).

## Who it is for

First artists who dress 3D characters; also people who sew real clothes. When their needs clash, the artists win. The
program stays with designing clothes.

## What wins when goals clash

The higher one wins:

1. **Never lose work.** A crash, closing, saving or one wrong click never throws away the pattern or the drape.
2. **Non-destructive.** An early step can be changed and everything after it follows.
3. **Easy and forgiving to use.**
4. **Fast.** Nothing is worked out per frame that has not changed.
5. **More features.**

The drape is the artist's work: it is saved, can be undone, and is kept through edits of the pattern as well as it can be.
The simulation is realistic by default, and the artist has the last word: they may hold, pull or freeze cloth into a shape
physics would not give.

## Before you build

- Write down who would use a feature and when. Without a use case it is not built.
- One small contained piece at a time, with its limits written down, not a large rewrite.
- Search for a helper that exists. Before adding a gesture, an operation, a verb, a setter or a public type, say which
  existing one cannot carry it: a field on an existing struct is usually better.
- A refactoring makes the code smaller or faster, measurably. Moving code about, or into more files, is not wanted. Where a
  change is mostly restructuring, say so.
- Delete what your change leaves unused, in the same change.
- A new feature is used in a sample (File > Samples) where one can show it.

## Testing

- Every feature and every fix arrives with a test that fails without it.
- **A failing test is answered by fixing the code.** A test is changed only when it is wrong itself, and the report says so
  and why. It never stops looking at a fault that is still there. A failure that comes back is noted as recurring, and its
  cause is looked for.
- While you work, build and test only what you changed, in one configuration. Before the pull request run the labels `unit` and
  `smoke` and the new or changed tests; CI runs everything ([what to run when](docs/conventions.md#tests)).
- A tool or script that no workflow and no step of the work uses is deleted.
- CI runs clang-tidy on Linux. When you changed code that only Windows compiles, build the presets `x64-win-msvc2026-tidy` and
  `x64-win-msvc2026-analyze` before the pull request.
- An old comment in the code is not evidence. Measure, or look.
- Never report something as working that you have not run or seen. Name the part, the compiler or the system you could not
  check: the owner builds with MSVC on Windows.
- After a change to `sim`, `session` or the drawing, run the [benchmarks](docs/benchmarks.md). New baselines only when the
  owner agrees.

### The solver (`libs/sim`)

- It is held to [its requirements](docs/requirements.md#the-solver). No quick fixes.
- After each part that comes into the solver, developer mode shows it and its rating is run and looked at with the owner, before
  the next part.
- Measure before changing it, at several particle sizes, and look at the pictures. One sample proves little.
- A change comes with its [physics rating](docs/cloth-physics.md) beside `main`, which GitHub comments on the pull request.
  Explain or fix each set-up that ends worse. It blocks nothing; the owner weighs it.
- Before handing it over, run the smoke test beside `main`, look at each picture and report what it showed
  ([how](docs/benchmarks.md#comparing-two-versions-of-the-solver)).
- A change made for speed may move the drape by a few
  percent more than chance does, and says how much; more than that is a change of the physics, and is proposed as one.
- The time of a step is measured on the owner's PC while it is free, not on CI or in the cloud.
- A set-up of the rating says in one line what happens and what the right answer is, scores what can be seen in the picture,
  and carries the day and time it was added.

## Working with the owner

- Start on a clear request without asking for permission; ask only when a wrong guess would be expensive. When you had to
  choose, say what you chose and why. If a request conflicts with a rule, say so and offer the way that keeps it.
- Report briefly, in plain words; English is not the owner's first language. What changed, how to use it, what is limited, what
  was and was not checked. For a fault: what was wrong, what was changed, what the owner will see.
- When a try makes things worse, say plainly why and offer one way forward, not another round of patches.
- When a change is built and tested, commit, push and open the pull request without asking. **Never merge**: the owner does.
  Never force a push or rewrite history. Ask before filing issues, writing baselines, tagging or adding a dependency.
- Work on a branch in the owner's own folder, named `feature/`, `fix/`, `perf/`, `refactor/` or `docs/<topic>`. Never commit
  the owner's own changes, delete their files or leave stray ones.
- Build each pull request in the `NonDestructiveClothCad-issues` worktree, copy the program to `out\pr-<number>\` and give the
  path of its `twintailor.exe`. The owner is never asked to close theirs for a build.
- A pull request targets `main`, never another one's branch, follows the template, and has a milestone and labels: its kind and the
  code of each [module](docs/architecture.md#modules) it changes. Several small issues go in one, one commit each. It names no path
  of the owner's machine, no "Requested by" and no claude.ai link.
- A change of what the window shows has labelled pictures, before and after (`twintailor_window_shots`), on the `pictures` branch.
- An effect seen only on a special pattern comes with that pattern in `tests/integration/scenes/`, and the description says what to press and see.
- An improvement outside the request is drafted in `scratch/<topic>-issues.md`, and the owner decides whether it is filed.
- Write a limit down in `docs/known-limits.md`, never hide it. Keep the user guide and the limits current.
- **Never write down what is obvious or quickly found**, in a comment or a document: what a known tool is, what the next line does,
  what `vcpkg.json` or `LICENSE` says.
- **Documents stay short.** One fact has one place; link to it. One line here is better than an entry elsewhere. A decision is recorded
  only if it was a choice between real alternatives. No new document without asking.
