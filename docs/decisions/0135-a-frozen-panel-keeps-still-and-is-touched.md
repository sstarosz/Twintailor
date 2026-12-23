# 0135. A frozen panel keeps still and is touched

**Date:** 23 December 2026, by Claude, for the owner to confirm
**Issues/PRs:** #211

## Decision

- A panel is active, deactivated or frozen, never two of them. A deactivated panel is touched by nothing and its seams
  hold nothing. A frozen one keeps still too, but other cloth rests on it and hangs from its seams.
- To the solver a frozen panel is cloth that nothing can move: its particles have no lightness, as those of a
  deactivated panel, but it stays in the search for near cloth and its stitches stay. Nothing else in a step knows of it.
- A frozen garment is still one garment, though the seams between its frozen panels hold nothing: which is worn over
  which ([0131](0131-the-cloth-knows-which-garment-is-worn-over-which.md)) is known for it as for any other.
- A frozen panel keeps its particles too (confirmed by the owner on 23 December 2026). Along a seam both edges have the
  same particles; beside a frozen panel they are the frozen one's, and the other edge takes its own from them. Its mesh is
  handed the one before for that (`MeshSettings::kept`), so the mesh of a document with frozen panels depends on when they
  were frozen; a file has their particles in its drape. Unfrozen, a panel is meshed from the document alone again.
- How it is saved: `still` and the panel's number. The word `frozen` in a file has meant deactivated since 0.1 and keeps
  meaning that.

## Why

A garment is built a piece at a time: what is finished should stay as it is while the next piece is draped over it.
Deactivating it does not help, as the next piece falls through it.

Before it kept its particles, a finer sleeve gave a draped T-shirt's frozen front another mesh, and its shape was carried
over to that a little wrong each time: up to 9 mm after one change and 17 mm after some thirty.

## What we gave up

- Cloth that starts through a frozen panel has to come out alone, as the frozen one does not give way.
- An even, fine seam on the cloth beside a frozen panel: it is as coarse there as the frozen edge.
- Making the frozen panel a part of the body, which would be faster to miss but would need a body that changes, and a
  rule for its two sides.
- One word for one thing in the file: renaming the old word would break files that people have.
