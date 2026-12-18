# 0104. An instance is drafted further, unless it is an exact copy

**Date:** 29 November 2026, with the owner; made 18 December 2026
**Issues/PRs:** #192

## Context

Whether a corner of an instance could be dragged depended on how its source was drafted: a formula in
the source's shape, or on a corner the source moved, locked the corner on the instance too; a formula on an
edge's length did not. A drag on an instance only adds a layer to the instance, so those locks kept no
formula safe. Some instances are meant to stay as their source is (the other sleeve), others are a base
drafted further (a back made from a front).

## Decision

- **A setting on `Instance`, "Exact copy"**, ticked in the instance's layer in the Attribute Editor, and
  saved with the file. It is off for a new instance.
- **Off:** the instance's shape can be changed wherever its source uses formulas. Formulas in the
  instance's own layers lock its corners as in any panel.
- **On:** every change that gives the instance a new layer of its own is refused, saying to change the
  source or to untick Exact copy. Its corners, handles and bulges are locked on the table with the same
  words. It can still be moved, turned, placed in space and sewn; the layers it had stay and apply, and
  can be removed or changed in the Attribute Editor.

## Why

The two uses are both real, and only the artist knows which one an instance is. A setting says it once,
where the instance is made, instead of locks that follow from how the source happened to be drafted.

## What we gave up

- An exact copy's layers that it had before the setting was ticked are kept, not taken away: the setting
  refuses only what comes after.
- A file saved before this setting does not open: the instance's layer holds one more setting (the file
  format changes freely before 0.1).
