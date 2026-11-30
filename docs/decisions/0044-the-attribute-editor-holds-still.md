# 0044. The Attribute Editor holds still

**Date:** 30 November 2026, with the owner
**Issues/PRs:** #256, #257

## Context

A layer is switched off and on again to compare. The rows under the pointer
moved: a seam the layer broke wrote why on its card, above the layers, and the
card grew; so did the cards of newer layers that came to have a problem.

## Decision

- Seams stay above Layers.
- No card changes its height with what it has to say. A seam's card says in a
  few words that it is broken, or how far apart it was left; a layer with a
  problem has a red name and says "problem". The tooltip says why, and what to
  do.

## Why

The eye of a layer is clicked again and again without looking for it. Seams
are read before the layers, so they keep their place.

Seams below Layers would have kept the whole sentence on the seam's card. The
owner chose to keep them above.

Scrolling the list to make up for a taller card was tried: a list of a few
layers has nothing to scroll. The words below the list, outside the cards, were
the other choice.

## What we gave up

Why something is wrong is not read at a glance: the card is pointed at.
