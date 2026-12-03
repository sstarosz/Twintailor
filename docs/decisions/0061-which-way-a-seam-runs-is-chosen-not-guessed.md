# 0061. Which way a seam runs is chosen, not guessed

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #252 (several edges sewn to several), #96 (a point keeps a seam whole); replaces #297
**Changed by:** [0063](0063-a-seam-is-sewn-straight-unless-turned.md): only the first edge's click chooses its
way, every other edge runs the way that sews the seam straight, and edges of one panel that meet are sewn in
the order the seam walks them; a notch near each edge's start in place of arrows; the two sides in blue and
green, the pieces sewn to each other told apart; the seam being sewn in 3D.

## Context

A seam joined one whole edge to one whole edge, and the Sew tool chose which ends met from where the two
clicks were. #297 added sewing several edges to several, and guessed which way each edge ran from where
the panels lay on the table. The owner could not sew a collar with it: one band edge round the four neck
edges of the T-shirt (a back half, a front half, and the mirror image of each). A neckline goes round the
body; on the table the back lies beside the front and a mirror half runs the other way, so no guess from the
layout is right for all four, and turning the whole seam round cannot mend one edge. Which way an edge ran
could not be seen, a seam could not be changed once it was made, and part of an edge could not be sewn.

## Decision

- **A seam sews stretches of outline to stretches.** A `SeamStretch` is a panel, where it starts and ends
  (an edge and a share of it, 0 at its start, 1 at its end) and whether it is walked the way the outline runs
  or against it; it may pass corners. A seam is two lists of them. Each side is walked stretch after stretch,
  and **the start of one side meets the start of the other, the end meets the end**: there is no hidden twist
  setting. `evaluate` turns each stretch into the parts of single edges it passes, and everything after it
  (the cloth, the table) uses the parts. The file is version 3; a version 2 seam line is read as whole edges.
- **The user chooses which way every stretch runs, and sees it.** Two tools: **Sew** (S), one edge to one
  edge in two clicks, and **Sew several** (Shift+S), the edges of one side in order, Enter, those of the
  other, Enter. A click takes an edge from the end nearer the pointer; a press dragged along the outline takes
  only what it passes, past corners too, the way it went. Arrows along every seam (light, with a dark rim, over
  the light of the seam under the pointer) and a dot at each side's start show which way it runs; a dashed line
  from the start and the end of each sewn edge to the place it meets on the other side shows what is sewn to
  what. Stitch lines about every 2 cm show only with View > All stitch lines: in the first build they showed for
  the seam under the pointer, the selected ones and the one being made, and the owner found them too many to
  read, and a seam to a front and a back unclear without a line at the start of each edge. Ctrl+Z takes back
  the last edge chosen before it undoes the pattern. The preview of a seam being made is drawn by the same
  code as a made one.
- **A seam is changed after it is made**, each change one undo step (`SetSeam`): on one selected seam a click
  on an arrow turns that stretch round, and the ring at a stretch's end is dragged along the outline; Shift+S
  opens the seam in Sew several with both sides chosen.
- **A point on a sewn edge keeps the seam whole.** The ends of stretches on the edge that a new corner splits
  move to the piece they lie on, at the same place, in the same step.

## Why

A guess from the layout is wrong for some garments however clever it is, and a wrong guess that cannot be
seen or mended stops the work. A direction the user sets, sees before sewing and can change after is never
wrong for long. Shares of an edge keep a stretch's place when the panel grows, which is what a
non-destructive pattern needs.

## What we gave up

- #297 is closed, not merged; its branch's direction guess and its "chain" of edges are not carried over.
  Files with seams from that branch are not read.
- Ends in cm from a corner, at a notch, or set by a formula; sewing to an internal line; arrows in 3D; a
  band made and sewn in one go (#233). These are in `docs/known-limits.md`.
- A seam over more than two panels is not copied to instances.
