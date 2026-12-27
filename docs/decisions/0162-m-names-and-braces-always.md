# 0162. Members start with m_, and braces are always there

**Date:** 27 December 2026
**Issues/PRs:** none

## Decision

- A private member variable starts with `m_` (`m_session`), where it ended in
  `_`. So does a protected one: it is as hidden, and there were a few. The
  fields of a plain struct keep their plain names.
- Every body of `if`, `else`, `for`, `while` and `do` stands in curly braces,
  also one of a single line.
- clang-tidy stops the build of a library for either
  (`readability-identifier-naming`, `readability-braces-around-statements`).

## What follows

- A search in old commits, issues and pull requests finds the old names.
- The tests and the program are not read by clang-tidy, so there the rule is
  kept by hand. A private `static constexpr` member is not seen either: clang-tidy
  cannot tell it from a public one.
