# Conventions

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

## Compiler flags

No unusual compiler flags: the code, or the test, handles what compilers do
differently. No computed number is compared exactly, as one compiler may round
it differently from another.
