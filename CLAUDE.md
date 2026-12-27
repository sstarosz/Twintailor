# Instructions for Claude

This is Twintailor: a parametric pattern CAD for clothing in C++23, with a 2D
table, a 3D view and a cloth simulation. `README.md` says why it exists,
[`docs/user-guide.md`](docs/user-guide.md) what it does,
[`docs/known-limits.md`](docs/known-limits.md) what it cannot do yet and
`ROADMAP.md` what is planned.

**Before changing code, read [`docs/architecture.md`](docs/architecture.md)**:
what each library holds and may use, and the rules that must stay true. The
reasons behind them are in [`docs/decisions/`](docs/decisions/README.md).

## Who it is for

First artists who dress 3D characters; also people who sew real clothes. When
their needs clash, the artists win. The program stays with designing clothes.

## What wins when goals clash

The higher one wins
([decision 0026](docs/decisions/0026-what-wins-and-whose-the-drape-is.md)):

1. **Never lose work.** A crash, closing, saving or one wrong click never
   throws away the pattern or the drape.
2. **Non-destructive.** Nothing is baked into the pattern: an early step can be
   changed and everything after it follows (the waist, changed after the
   armholes were cut, leaves the cut in place).
3. **Easy and forgiving to use.**
4. **Fast.** The interface and the cloth as fast as they can be; nothing is
   worked out per frame that has not changed.
5. **More features.**

Two rules about the cloth:

- **The drape is the artist's work**, not only output: it is saved, can be
  undone, and is kept through edits of the pattern as well as it can be.
- **Realistic by default; the artist has the last word.** The simulation aims
  for true folds, and the artist may hold, pull or freeze cloth into a shape
  physics would not give.

These are goals. Where the program falls short of them is in
[`docs/known-limits.md`](docs/known-limits.md).

## How the code should be

1. **Strong types, no string lookups.** Things are named by typed handles,
   never by text or bare indices. Strings are for people to read.
2. **Explicit types and a small, clean API.** Few verbs, each doing one
   thing. Hide implementation in a library's `src/` or in the `.cpp`.
3. **Code that reads like a DSL.** A plain struct describes a thing, a verb
   takes it and returns a handle:
   `OpRef<Rect> rect = doc.add(panel, Rect{.width = waist / 2, .height = 4_cm});`
4. **Easy to test.** Everything that matters works without a window.
5. **Viewport-driven interface.** Work happens on the table and in the 3D
   view with a small shelf; the docks only show and fine-tune. Little text:
   units on every number. What is new to tell is shown where the user is looking,
   not in the help line, which keeps the hints it has
   ([decision 0129](docs/decisions/0129-the-help-line-gets-nothing-new.md)).
   A number that changes the pattern or the drape is drawn on the table where it
   acts, in the same change that adds it
   ([decision 0081](docs/decisions/0081-a-number-shows-on-the-table.md)).
6. **Small steps.** One contained piece at a time, with its limits written
   down, not a large rewrite.

## Look before you add

- Before building a feature, write down who would use it and when. Without a use
  case it is not built.
- Where it is possible, a new feature is used in a sample (File > Samples): in
  one that exists where it fits, or in a new one, so that the samples show what
  the program can do.
- Before writing a helper, search for one that exists.
- Before adding a gesture, an operation, a verb, a setter or a public type,
  say which existing one cannot carry it. A field on an existing struct is
  usually better than a new function.
- A refactoring shows a benefit that can be measured: less code, or faster.
  Moving code about for its own sake, or into many more files, is not wanted.
  Where a change is mostly restructuring, say so.
- One action has one name everywhere: menu, shelf, card, tooltip, message.
- A view for the advanced, such as the grain arrows, is off until asked for.
- Every new public name in a header is named in the pull request with the
  reason it is needed.
- Delete what your change leaves unused, in the same change.

## Style

- Names are plain words for what a thing is (`shownMesh`, `clothSpot`,
  `sewingNow`), not abbreviations or pattern names.
- A private or protected member variable starts with `m_` (`m_session`); the
  fields of a plain struct do not.
- Curly braces always: also round one line after `if`, `else`, `for`, `while`
  and `do`.
- Parameters of a function stand one under another, also two short ones; the
  arguments of a call stay on one line while they fit.
- clang-format 23 lays out all C++ (`.clang-format`): run it on the files you
  changed ([how](docs/building.md#layout-of-the-code)). GitHub stops a pull
  request that is laid out otherwise.
- clang-tidy (`.clang-tidy`) reads all C++: the libraries, the program, the tests
  and the probes. A finding is mended, not switched off; where it is wrong, a
  `NOLINTNEXTLINE(check)` with the reason stands above that one line.
- No compiler flag that changes how numbers are rounded, and no code or test that
  needs one rounding: what fails for that is mended itself.
- `_WIN32` only where standard C++ and Qt have no way to do it: GitHub's
  clang-tidy does not read what is under it.
- One header, one source, one test file: `X.h`, `X.cpp`, `XTests.cpp`, never
  `XRead.cpp` and `XWrite.cpp` beside them. A source that does two jobs becomes
  two headers. The exceptions are in
  [`docs/architecture.md`](docs/architecture.md#inside-a-library).
- **Comments are the exception.** See [conventions](docs/conventions.md#comments).
  They go stale and mislead the next reader, human or agent.
- Messages to the user are one short sentence that says what to do next; more
  goes in the tooltip.
- Text is printed with `std::print` and `std::println`, not `printf`, `puts` or
  `std::cout`. Older tests, benchmarks and probes still use `printf`.
- No macros (the tests' `EXPECT`, `EXPECT_NEAR`, `EXPECT_THROWS` are the only
  ones), no global or hidden state anywhere in the program (only the cloth
  solver may break this and the other rules of style, where that makes it faster,
  [decision 0088](docs/decisions/0088-the-solver-may-break-the-rules-for-speed.md)),
  no inheritance where a `std::variant` or a table
  will do. Errors a caller must handle are `std::expected<T, std::string>`;
  prefer `std::optional` and small structs to out-parameters.
- Match the code around you before inventing a new way.

## Testing and checking

- Every feature and every fix arrives with a test that fails without it.
  Tests use Catch2 and read as sentences:
  `EXPECT(r.ok(), "cutting is not an error");` (`tests/support/Expect.h`).
  Unit tests sit beside each library, one file per header; tests across
  libraries in `tests/integration/`, in whatever files suit them; benchmarks in
  `tests/benchmarks/`. CTest labels: `unit`, `integration`, `benchmark`; a test
  that takes 10 seconds or more on CI is tagged `[slow]` and labelled
  `unit-slow` or `integration-slow`.
- **A failing test is answered by fixing the code.** A test is changed only when
  the test itself is wrong, and the report then says so and why. It is never
  changed so that it no longer looks at a fault that is still there.
- A failure that comes back is noted as recurring and its cause is looked for.
- An old comment in the code is not evidence. Measure, or look.
- Build and run:

      cmake --preset x64-win-msvc2026
      cmake --build --preset x64-win-msvc2026-release
      ctest --preset x64-win-msvc2026-release

- Build and test only what you changed while you work: one target, in one
  configuration (`cmake --build --preset x64-win-msvc2026-release --target
  twintailor_core_tests`, then `ctest --preset x64-win-msvc2026-quick -R
  "core:"`, which leaves the slow tests out). The whole build and all the tests
  are for the end; run the slow ones of what you changed before that.
- Before the pull request build the two clang-tidy presets:
  `x64-win-msvc2026-tidy` (its checks, on the files you changed) and
  `x64-win-msvc2026-analyze` (its static analyzer, on the library files among
  them),
  each as `cmake --preset <name>` and `cmake --build --preset <name>`. The
  normal build does not run clang-tidy, and CI does, on Linux: what is under
  `_WIN32` only these presets read
  ([decision 0049](docs/decisions/0049-clang-tidy-has-a-build-of-its-own.md),
  [0051](docs/decisions/0051-the-static-analyzer-reads-what-a-change-touched.md)).
- **A change to the simulator (`libs/sim`) comes with proof that the cloth is not
  worse**: the physics rating of the branch beside `main`. GitHub makes it and
  comments on the pull request
  ([the cloth's physics](docs/cloth-physics.md#on-github)). The report says what
  it found, and each set-up that ends worse is explained or fixed. It blocks
  nothing; the owner weighs it
  ([decision 0123](docs/decisions/0123-a-change-of-the-solver-is-rated-beside-main.md)).
- Before a changed solver is handed over, `node tests/probes/beforeHandOver.mjs` is run on Linux and each of its pictures looked
  at ([how](docs/cloth-sheet.md#before-a-changed-solver-is-handed-over)). The report says what it showed.
- **Speed never changes the result.** A slow computer makes the same steps as a fast one. A change that makes the solver
  faster may move the drape by a few percent more than chance does, and says how much; one that moves it more is a change of
  the physics and is proposed as that
  ([decision 0128](docs/decisions/0128-speed-never-changes-the-result.md)).
- **The solver aims at true cloth physics**, not at one garment's symptom. No
  quick fixes.
- Measure a baseline before changing the solver. One sample garment proves
  little: compare several particle sizes, and look at the pictures. The time of
  a step is measured on the owner's Windows PC while it is free, not on CI or in
  the cloud.
- Small costs in the solver's hot loops add up: allocate nothing there, and mind
  how memory is laid out ([performance](docs/architecture.md#performance)).
- A solver's step reads as a plain list of calls that are handed their data.
- A set-up of the physics rating says in one line what happens and what the
  right answer is, scores what can be seen in the picture, and carries the day
  and time it was added.
- After a change to `sim`, `session` or the drawing, run the benchmarks; see
  [`docs/benchmarks.md`](docs/benchmarks.md). New baselines only when the
  owner agrees.
- The owner builds with MSVC on Windows. If you verify with another
  compiler, or cannot run the window, say exactly that. Never report
  something as working that you have not run or seen; name the part you
  could not check.
- Warnings are defects and stop the build (`TWINTAILOR_WARNINGS_AS_ERRORS`);
  fix the warning, never turn the option off to get past it.
- It builds on Linux too, with GCC and with Clang (presets `x64-linux-gcc` and
  `x64-linux-clang`, [building](docs/building.md#on-linux)), where warnings stop
  the build as well.

## How to work with the owner

- Start on a clear request without asking for permission; ask only when a
  wrong guess would be expensive. When a requirement is unclear and you had
  to choose, say what you chose and why.
- When a change is built and tested, commit, push the branch and open the pull
  request without asking. Never merge: the owner does
  ([decision 0045](docs/decisions/0045-claude-opens-pull-requests-the-owner-merges.md)).
  Ask before filing issues, writing benchmark baselines or tagging. Never
  force a push or rewrite a branch's history.
- Branches are named `feature/<topic>`, `fix/<topic>`, `perf/<topic>`,
  `refactor/<topic>` or `docs/<topic>`, never a tool's default name. Several
  small issues go in one pull request, one commit each.
- Every pull request targets `main`, never another pull request's branch. Work
  that needs an open pull request goes into that one.
- A pull request or commit has no paths of the owner's machine, no "Requested
  by" line and no links to claude.ai sessions.
- Work on the branch in the owner's own folder, not in another worktree, so
  that the owner can build it and try it. Never commit the owner's own
  changes.
- A pull request that changes what the window shows has pictures of it in its
  description, and a new feature has one in `CHANGELOG.md`
  ([pictures](docs/pull-requests-and-follow-ups.md#pull-requests-pictures-of-what-the-window-shows)).
  One that adds set-ups to the physics rating has labelled pictures of them.
- A pull request whose effect needs a special pattern to be seen brings one
  ready to open: a sample that shows it, else a scene in `tests/scenes/`, which
  a test opens and plays from then on
  ([scenes](docs/pull-requests-and-follow-ups.md#pull-requests-a-scene-to-open)).
- Each pull request also gets its program built in the
  `NonDestructiveClothCad-issues` worktree (the pull request's commit checked
  out there) and copied to `out\pr-<number>\`, so that the owner can try it
  while their own copy runs: they are never asked to close it for a build. The
  report gives that `twintailor.exe` path.
- Report briefly: what changed, how to use it, what is limited, what was and
  was not verified. Plain words; English is not the owner's first language.
  For a fault: first what was wrong, then what was changed, then what the owner
  will see, then what was checked and what was not.
- When a try makes things worse, say plainly why and offer a way forward to
  say yes or no to, not another round of patches.
- When something is a real limitation, write it down
  (`docs/known-limits.md`, `ROADMAP.md`) instead of hiding it; the work to
  remove it becomes an issue
  draft ([`docs/pull-requests-and-follow-ups.md`](docs/pull-requests-and-follow-ups.md)).
- A choice made with the owner gets a record in `docs/decisions/`; a rule
  that changes is changed in `docs/architecture.md`, in the same pull request.
- Keep `docs/user-guide.md`, `docs/known-limits.md` and `ROADMAP.md` current
  when a roadmap step lands or a limit goes away.
- `README.md` stays short, for someone new: what a feature does goes to the
  user guide, what it cannot do to the known limits. One fact has one place;
  link to it instead of repeating it.
- Do not leave stray files in the project, do not delete the owner's files,
  and do not add dependencies without saying so first. They go in
  `vcpkg.json` and are found with `find_package`.
- If a request conflicts with the rules (a string lookup, a cache in `core`,
  computing in a window), say so and offer the way that keeps them.

## How-tos

- [Modules](docs/modules.md): the codes used for labels, meta issues and known
  limits.
- [Adding an operation](docs/adding-an-operation.md): every place it must
  appear.
- [Pull requests and follow-ups](docs/pull-requests-and-follow-ups.md):
  labels, milestones, and limits drafted as issues.
- [Benchmarks](docs/benchmarks.md): when to run them, and baselines.
- [The cloth sheet](docs/cloth-sheet.md): pictures and numbers of draped cases,
  a change beside `main`.
- [The cloth's physics](docs/cloth-physics.md): small set-ups with a known right
  answer, to rate the solver before any garment is looked at. A limit or a
  case met on the way that would make a good test goes in its list of ideas.
