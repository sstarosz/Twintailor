# 0035. A mirror folds along the whole straight side

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Context

A pattern may be drawn as a quarter and mirrored twice. After the first mirror
the second side is two edges in one line, the drawn one and its image. A mirror
that took only the edge it names left the other inside the outline, walked once
each way, so that the outline crossed itself and the panel had no cloth.

## Decision

A `Mirror` folds the outline along the straight side that its `across` edge is
part of: that edge and every straight edge before and after it that runs on
along its line. All of them go, with the corners between them. Either piece of
the side may be named.

## Why

Several mirrors work with one rule, and so does a side split by a point. Two
edges that run on in one line are one side to whoever drafts the pattern.

## What we gave up

A mirror cannot fold along one piece of a straight side and keep the rest. The
corner in the middle of a quarter is no corner of the outline, and a seam or a
layer that uses an edge or corner that went shows a problem.
