# 0105. Modules have codes, and each has a meta issue

**Date:** 19 December 2026, with the owner
**Issues/PRs:** the meta issues #485 to #505

## Context

Issues had the labels of the libraries (`Core`, `Sim`, `Qt`). A seam is in all of them, so no search
showed what is open on seams, and a release was planned from a list of issues and not from what the
program does. The owner's project Mifune has a code for each module and one meta issue for each, and
it worked there.

## Decision

- The program is divided into 21 modules by what a person uses, each with a code
  ([modules](../modules.md)). The code is the label, the name of the meta issue and the heading in the
  known limits.
- New issues and pull requests get the codes of the modules they change. The library labels stay on
  the issues that have them and are not given to new ones; neither is `UI/UX`, which `UI` replaces.
- Shapes and lines are one module, `SHP`: an edge and a line inside a panel are drawn and changed with
  the same tools. Darts, pleats, creases, cut and split are one module, `OPS`: a dart is a cut with a
  seam, and a pleat is lines with creases. `OPS` may be divided when it grows too big to read.
- A new feature says who would use it and when, before it is built. One without a use case is not
  built.

## Why

- A release is planned module by module: a few improvements to each, beside a few major features.
- The files of a pull request already say which libraries it changes.

## What follows

- A meta issue's list is kept by hand: whoever files an issue adds it there.
