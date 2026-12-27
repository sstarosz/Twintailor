# 0162. One code style, kept by clang-format and clang-tidy

**Date:** 27 December 2026
**Issues/PRs:** none

## Decision

- A private or protected member variable starts with `m_` (`m_session`), where it
  ended in `_`. The fields of a plain struct keep their plain names.
- Every body of `if`, `else`, `for`, `while` and `do` stands in curly braces,
  also one of a single line.
- The parameters of a function stand one under another, also two short ones. The
  arguments of a call stay on one line while they fit.
- clang-format 22 lays out all C++ (`.clang-format`), and CI stops a file that is
  laid out otherwise. A line is at most 140 characters, which is what the code
  had; comments are not wrapped anew.
- clang-tidy reads all C++, where it read the libraries only: also the program,
  the tests, the benchmarks and the probes. Tests are not asked for speed, nor
  for a check before each optional.

## Why clang-format is run by a script

Its option for one parameter per line (`BinPackParameters: AlwaysOnePerLine`)
also breaks a type at the comma between its arguments, as in
`std::expected<void, std::string>`; versions 21 to 23 all do, and no option says
otherwise. `cmake/format.mjs` gives it such a type as one word of the same
length and puts it back afterwards. When a version keeps these types whole, the
script can go.

## What follows

- An editor that formats on save breaks those types, so it is not used.
- A branch from before this conflicts with `main` wherever it changed code. Fewer
  places do when the branch is laid out by the script before the merge.
- `git blame` shows this change on most lines. A search in old commits and issues finds the old names.
- The checks with clang-tidy take longer, as there is more code to read.
- A private `static constexpr` member is not seen by the naming check: clang-tidy
  cannot tell it from a public one.
