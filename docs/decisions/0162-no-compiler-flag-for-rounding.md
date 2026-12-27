# 0162. No compiler flag makes Linux round as Windows does

**Date:** 27 December 2026
**Issues/PRs:** none
**Changes:** takes out `-ffp-contract=off`, added with the Linux build (#604)

## Context

- GCC and Clang may round a product and a sum at once where the processor can. MSVC rounds each by itself.
- `-ffp-contract=off` stopped that. It did not make the two platforms give the same result bit for bit, and what it
  gained was within chance: a draped tube settled 1.1 cm from Windows' without it and 0.6 cm with it, where the order
  of the triangles alone moves it by 0.5 to 2.3 cm.

## Decision

- The flag is taken out. The owner prefers to have no unusual compiler flags, and code that works with either rounding.

## Consequences

- Meshes and drapes on Linux may differ a little more from Windows'. Windows stays the measure.
- A test or a fault on Linux that depends on the rounding is fixed in the code or the test: no exact comparison of
  computed numbers.
