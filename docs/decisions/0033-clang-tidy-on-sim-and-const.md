# 0033. Sim is checked too, and const and constexpr are asked for

**Date:** 28 November 2026, with the owner
**Issues/PRs:** none

## Decision

- clang-tidy checks `libs/sim` as it checks `libs/core`
  ([0029](0029-clang-tidy-on-core.md)). The checks are in one file for the
  libraries that ask for them, `libs/.clang-tidy`; its `HeaderFilterRegex`
  names those libraries.
- A local value that is never changed is `const` (`misc-const-correctness`,
  which 0029 had off).
- A constant is `constexpr`, and so is a function that can run while the program
  is compiled: one whose body is already in a header or that is local to a
  `.cpp`. A public function is not moved into a header to make it `constexpr`.
- Where a finding stays, it is silenced on that line, with why.

## Why

The owner asked for `const` and `constexpr` as part of writing modern C++. Worked
out during compiling, a `constexpr` function cannot have undefined behaviour
unseen; `static_assert` in the tests does that for core's vector maths.

## What we gave up

Time: built from nothing on 8 logical processors, core took about 18 s without
clang-tidy and 65 to 90 s with it, sim about 15 s and 33 to 49 s. MSVC cannot
yet run `std::sqrt`, `std::hypot`, `std::sin` or `std::floor` during compiling,
so lengths and turns are not `constexpr`.
