# 0044. The Attribute Editor holds still

**Date:** 30 November 2026, with the owner
**Issues/PRs:** #256, #257

## Context

A layer is switched off and on again to compare. The rows under the pointer
moved: a seam the layer broke wrote why on its card, above the layers, and the
card grew; so did the problem words of newer layers.

## Decision

- Seams stay above Layers.
- Every seam card has the same height. It says in a few words that a seam is
  broken, or how far apart it was left, and the tooltip says why and what to
  do.
- A layer switched on or off stays where it is on screen: the list of layers
  scrolls by what the rows above it gain or lose.

## Why

The eye of a layer is clicked again and again without looking for it. Seams
are read before the layers, so they keep their place.

Seams below Layers would have kept the whole sentence on the card. The owner
chose to keep them above.

## What we gave up

Why a seam is broken or left open is not read at a glance: the card is pointed
at.
