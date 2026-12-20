# 0111. The cloth's panels are worked on side by side

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #497

## Context

The properties of fabrics made a step of the cloth slower: lengths, bends, folds, damping and the body were over half
of the trousers' step, all on one core. While cloth is sewn, half of a step was the search for cloth near cloth.

## Decision

- What stays within a panel is worked out for all the panels at the same time, on the processor's cores. What joins
  panels (stitches, the folds of seams, layers, cloth off cloth) is worked out between, on one.
- The cores' threads look for work for 60 microseconds before they sleep.
- The search keeps its memory from one time to the next, for each thread that searches (a `thread_local`, which
  [decision 0088](0088-the-solver-may-break-the-rules-for-speed.md) allows).
- The search reads a plain grid of about a cell for each triangle, with each triangle in one cell.
- Speed is not bought with another drape: the twelve garments the change was tried on fall the same to the last digit.

## Why

- Panels share no particle, so the order in which they are worked out changes nothing, however many cores there are.
- A step has 30 sub-steps of well under a millisecond; waking a thread that sleeps would take as long as its work.
- A search took megabytes anew: 580 allocations and 7.6 MB a step of the trousers as they are sewn, now 91 and 0.2 MB.
- The hashed grid held about ten copies of each triangle, and rounded each of its places by a call into the library.

Tried and left out: comparing four boxes at once, which was slower as the boxes of one cell are few; and lengths and
folds worked out two or four numbers at a time, which gained about 1 % for harder code.

Measured on a quiet PC (i7-9700K), best of three in turn with version 0.2.0: a step of the trousers 11.5 to 5.2 ms, of
cloth on a scanned body 36.4 to 19.4 ms, of cloth with no body 9.3 to 7.5 ms. While sewing, against the program just
before: trousers 23.0 to 9.3 ms, T-shirt and trousers 46.9 to 18.2 ms, pleated skirt 35.4 to 19.8 ms.

## What follows

- The search finds the same pairs as before, but the hashed grid's chance collisions changed the order of a few, and
  that order is gone. A garment on the edge can settle another way. One test was: it sewed a skirt to a band the wrong
  way round, so that the seam could close only through the body, and whether it did was chance. Sewn the right way it
  closes at all of 16 widths, with either order.
- A garment of one large panel gains little: its lengths are still on one core.
- The stitches of a garment with many seams, and the search, are the next to look at.
