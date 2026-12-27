# Conventions for the code

clang-format and clang-tidy check what they can (`.clang-format`, `.clang-tidy`; [how to run them](building.md)). A finding
is mended, not switched off; where it is wrong, a `NOLINTNEXTLINE(check)` with the reason stands above that one line.

## C++

- **Things are named by typed handles** (`PanelId`, `EdgeRef`), never by text or bare indices. Strings are for people to read.
- **A small API that reads like a DSL.** A plain struct describes a thing, a verb takes it and returns a handle:
  `OpRef<Rect> rect = doc.add(panel, Rect{.width = waist / 2, .height = 4_cm});`
- Few verbs, each doing one thing. Implementation is hidden in `src/` or in the `.cpp`.
- Errors a caller must handle are `std::expected<T, std::string>`. `std::optional` and small structs, not out-parameters.
- A `std::variant` or a table, not inheritance, where one will do.
- No global or hidden state and no macros but the tests' `EXPECT`, `EXPECT_NEAR` and `EXPECT_THROWS`.
- What does not change is `const`; a constant is `constexpr`, and so is a function that can run while compiling and whose body is
  in a header already or local to a `.cpp`.
- Text is printed with `std::print` and `std::println`. Older tests and probes still use `printf`.
- `_WIN32` only where standard C++ and Qt have no way: clang-tidy on GitHub does not read what is under it.
- No compiler flag that changes how numbers are rounded, and no code or test that needs one rounding.
- Warnings stop the build. Fix the warning.
- Only the cloth solver may break these, where that makes it faster; the pull request says which and what it bought. Its hot
  loops allocate nothing, and a step reads as a plain list of calls that are handed their data.

## Names and layout

- Names are plain words for what a thing is (`shownMesh`, `clothSpot`, `sewingNow`), not abbreviations or pattern names.
- A private or protected member starts with `m_`; the fields of a plain struct do not.
- Curly braces always, also round one line.
- The parameters of a function stand one under another. The arguments of a call stay on one line while they fit in 140 characters.

## Files

- **One header, one source, one test file**: `Editor.h`, `src/Editor.cpp`, `tests/EditorTests.cpp`, and no `EditorUndo.cpp`
  beside them. A source that does two jobs becomes two headers.
- Exceptions: tests that need files are in `tests/integration/` under the same name; all of `ui` is tested through the whole
  window, in `QtWindowTests.cpp`; a private header may declare what another header's source gives its own library
  (`core/src/internal/FieldAccess.h`).
- **A header declares what it only names** (`class Document;`) by reference, pointer or in a signature, and includes what it holds,
  also inside `std::optional`, `std::variant` or `std::vector`. The small headers of plain values (`Ids.h`, `Math.h`, `Units.h`,
  `Tools.h`, `Threading.h`, `ChangeRules.h`) are always included.

## Comments

Comments go stale and mislead the next reader, human or agent. Clear names and tests come first.

- A comment is only for: **why**, when the code cannot say it; **an equation**, with what its letters stand for; **a source**,
  the paper or the algorithm.
- No block at the top of a header that explains how to use it: the tests are the examples.
- Never history or plans, and no issue or pull request numbers. A test may name the issue it guards.
- A change that makes a comment wrong updates or deletes it. When in doubt, delete it.

Older code has more comments. They are brought in line when the code around them is changed.

## Tests

- Catch2, and they read as sentences: `EXPECT(r.ok(), "cutting is not an error");` (`tests/support/Expect.h`).
- Everything that matters works without a window, and is tested so.
- Unit tests sit beside each library and read and write no files: bodies are made in memory. Tests across libraries, and those on
  the avatar, are in `tests/integration/`; benchmarks in `tests/benchmarks/`.
- CTest labels: `unit`, `integration`, `benchmark`. A test that takes 10 seconds or more on CI is tagged `[slow]` and labelled
  `unit-slow` or `integration-slow`.
- A test depends on no other test and on no folder another one uses: they run side by side.

## Units, axes and colours

- Lengths in cm, angles in degrees, with the literals `_cm`, `_mm`, `_deg`.
- Outlines run counter-clockwise; an edge's start and end follow the outline.
- In space y is up, the floor is y = 0 (`Body::floor`, or `sim::noGround`) and the body faces +z.
- Colours with a meaning are in `Theme.h` and `libs/render`: teal is driven by a formula, violet an instance, pink symmetry, blue a
  seam, amber selected; x red, y green, z blue.
- The 3D view works in picture pixels (`SpaceView::pixelScale`); Qt scales the widgets.
