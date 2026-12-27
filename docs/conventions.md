# Conventions

## Layout and names of the code

- A private or protected member variable starts with `m_`; the fields of a plain
  struct keep plain names. clang-tidy checks it, except a private
  `static constexpr` member, which it cannot tell from a public one.
- Every body of `if`, `else`, `for`, `while` and `do` stands in curly braces.
- The parameters of a function stand on one line while they fit, else one under
  another. A line is at most 140 characters.
- clang-format lays out all C++ ([how to run it](building.md#layout-of-the-code)).
  Its setting for one parameter per line in short functions too
  (`BinPackParameters: AlwaysOnePerLine`) is not used, because it also breaks
  types such as `std::expected<void, std::string>` at the comma.
- clang-tidy reads all C++. Some checks are not asked of the tests, benchmarks and
  probes; `cmake/Twintailor.cmake` says which and why.

## Comments

Comments go stale and steer the next reader, human or agent, away from what the
code does now. Clear names and tests come first; a comment is the exception.

- A comment is allowed only for:
  - **why**, when the code cannot say it: a choice that is not obvious, a trap
    that was hit;
  - **an equation**, with what its letters stand for;
  - **a source**: the paper or the algorithm the code follows.
- No blocks at the top of a header that explain how to use it: the tests are the
  examples.
- Never history or plans: what it used to be, what was tried, what comes later.
  Those go into commits, pull requests and issues. No issue or pull request
  numbers; a test may name the issue it guards.
- A change that makes a comment wrong updates or deletes it in the same commit.
  When it is not clear whether a comment helps, delete it.

Older code has more comments than this. They are brought in line when the code
around them is changed, not all at once.
