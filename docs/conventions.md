# Conventions for the code

A finding of clang-tidy ([how to run it](building.md)) is mended, not switched off; where it is wrong, a `NOLINTNEXTLINE(check)`
with the reason stands above that one line.

## C++

- **Things are named by typed handles** (`PanelId`, `EdgeRef`), never by text or bare indices. Strings are for people to read.
- **A small API that reads like a DSL.** A plain struct describes a thing, a verb takes it and returns a handle:
  `OpRef<Rect> rect = doc.add(panel, Rect{.width = waist / 2, .height = 4_cm});`
- A `struct` is plain data that describes a thing, all of it public. What looks after a state is a `class`, all of its members private.
- `[[nodiscard]]` where dropping the result is a mistake: what the caller now owns or must end (`Edit`), and a problem that would
  go unseen. Not on every function that reads.
- Few verbs, each doing one thing. Implementation is hidden in `src/` or in the `.cpp`.
- No `bool` parameter that chooses what a function does: `play()` and `pause()`, not `run(bool)`.
- Errors a caller must handle are `std::expected<T, std::string>`. `std::optional` and small structs, not out-parameters.
  Where one cannot be avoided, its name ends with `Out` (`pushesOut`).
- No pimpl, and no class that only wraps another. Members are plain values, and a constructor does not configure: what a verb
  needs to know is handed to it.
- A `std::variant` or a table, not inheritance, where one will do.
- No global or hidden state and no macros but the tests' `EXPECT`, `EXPECT_NEAR` and `EXPECT_THROWS`.
- What does not change is `const`; a constant is `constexpr`, and so is a function that can run while compiling and whose body is
  in a header already or local to a `.cpp`.
- Text is printed with `std::print` and `std::println`. Older tests and tools still use `printf`.
- `_WIN32` only where standard C++ and Qt have no way: clang-tidy on GitHub does not read what is under it.
- No compiler flag that changes how numbers are rounded, and no code or test that needs one rounding.
- Only the cloth solver may break these, where that makes it faster; the pull request says which and what it bought. Its hot
  loops allocate nothing, and a step reads as a plain list of calls that are handed their data.

## Names

- Names are plain words for what a thing is (`shownCloth`, `clothSpot`, `sewingNow`), not abbreviations or pattern names.
- A field that needs a comment to say what it is has the wrong name. One concept has one name everywhere: `leastClothDistance`, not `gap` here and
  `fromBody` there.

## Files

- **One header, one source, one test file**: `Editor.h`, `src/Editor.cpp`, `tests/EditorTests.cpp`, and no `EditorUndo.cpp`
  beside them. A source that does two jobs becomes two headers.
- Exceptions: tests that need files are in `tests/integration/` under the same name; all of `ui` is tested through the whole
  window, in `WindowTests.cpp`; a private header may declare what another header's source gives its own library
  (`core/src/internal/FieldAccess.h`).
- **A header declares what it only names** (`class Document;`) by reference, pointer or in a signature, and includes what it holds,
  also inside `std::optional`, `std::variant` or `std::vector`. The small headers of plain values (`Ids.h`, `Math.h`, `Units.h`,
  `Tools.h`, `Threading.h`, `ChangeRules.h`) are always included.

## Comments

Comments go stale and mislead the next reader, human or agent. Clear names and tests come first.

- Never what a known tool is or what the next line plainly does, in CMake and the workflows too.
- A comment is only for: **why**, when the code cannot say it; **an equation**, with what its letters stand for; **a source**,
  the paper or the algorithm.
- No block at the top of a header that explains how to use it: the tests are the examples.
- Never history or plans, and no issue or pull request numbers. A test may name the issue it guards.
- A change that makes a comment wrong updates or deletes it. When in doubt, delete it.

Older code has more comments. They are brought in line when the code around them is changed.

## Tests

- Catch2, and they read as sentences: `EXPECT(r.ok(), "cutting is not an error");` (`tests/support/Expect.h`).
- Everything that matters works without a window, and is tested so.
- Unit tests sit beside each library and read and write no files: bodies are made in memory. Everything else is in `tests/`.
  Its CTest label says when it is run (`ctest -L garments`), and is the folder, or in `integration/` the file:

  | Label | Run it when you changed | Holds |
  | --- | --- | --- |
  | `solver` | `core`, `sim` | how cloth moves, on simple pieces with a known right answer |
  | `garments` | `core`, `sim`, `session` | whole garments on the avatar, and project files that show one thing each (`integration/scenes/`) |
  | `safety` | `core`, `session` | saving, recovery copies, crashes, damaged files, no memory left |
  | `window` | anything the window uses | the window driven through its widgets, without a screen |
  | `release` | the version, the notes, the package | |
  | `rating` | `sim` | the [physics rating](cloth-physics.md), which rates and does not pass or fail |
  | `smoke` | `core`, `sim`, `session` | three samples from many starts: a fault seen at a glance, more often than on `main`, fails. It writes a page of pictures |
  | `tools` | the window | the program that takes the [pictures of a pull request](../CLAUDE.md#working-with-the-owner) |
  | `benchmarks` | `sim`, `session`, the drawing | times [against baselines](benchmarks.md) |

- Before a pull request `unit`, `smoke` and the new or changed tests run on the own computer. CI runs all of them, the slow cloth tests
  on Linux alone until the pull request is merged.
- A test that takes 10 seconds or more on CI is tagged `[slow]`, which adds `-slow` to its label.
- A test depends on no other test and on no folder another one uses: they run side by side.
- A right answer of the rating that no equation gives is worked out without the solver by a Python file in
  `tests/rating/answers/`, one for a test, which the test names. They need numpy and scipy; nothing else in the project does.

## Units, axes and colours

- Lengths in cm, angles in degrees, with the literals of `Units.h` (`0.3_cm`, `20_deg`, `0.1_s`): a number's unit is in the
  code, not in a comment.
- Outlines run counter-clockwise; an edge's start and end follow the outline.
- In space y is up, the avatar stands on y = 0 and faces +z.
- Colours with [a meaning](requirements.md#the-window-and-the-table) are in `Theme.h` and `libs/render`.
- The 3D view works in picture pixels (`SpaceView::pixelScale`); Qt scales the widgets.
