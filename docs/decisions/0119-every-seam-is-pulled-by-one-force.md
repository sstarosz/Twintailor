# 0119. Every seam is pulled by one steady force

**Date:** 21 December 2026, with the owner
**Issues/PRs:** #497

## Context

Seams closed in two ways (0116): large panels at once, and light panels, seams with a fold and seams of a panel with
itself evenly, in up to 0.8 seconds. The owner: "Like why this cloth breaks law of physic and fly so slowly to seam",
and the rest of the garment had to wait for it. Each kind had come from one garment that went wrong.

## Decision

- Every seam is drawn in as by a steady pull: from rest, faster and faster (1000 cm per second squared). All the seams
  of one garment are shut at the same moment, so a small panel is not thrown ahead of a large one. Two garments that
  are not sewn to each other each take their own time.
- Friction with the body holds from the first moment, and is counted once in each sub-step.
- While seams close, cloth that goes through cloth is let through the cloth it is caught in, and no other. Before, a
  shirt caught in its own dart could go through the trousers under it.

- Once every stitch is within 2 cm, one whose sides are within half a centimetre has the last word in each sub-step,
  as it has in a sewn garment. Before, cloth pushed off cloth opened such a seam again, as at a collar where several
  layers meet, by up to 0.8 cm, and the garment counted as being sewn for 3 seconds more. A stitch still further open
  has no last word: it pulled cloth through the cloth it was on its way round. Added on 22 December 2026.

## What follows

- A garment is sewn in 0.2 to 0.35 seconds of cloth time, whatever its panels.
- About 40 lines of rules for kinds of seams are gone.
- Pulled four times as hard, seams shut in half the time, and that is the version the owner tried first. In the Fitted
  shirt and trousers the trousers then came out through the shirt at nearly every start position tried, and collars
  turned up more often.
- The start positions of the Trousers, the collar and the shirt worn over the trousers were set anew. The shirt
  over the trousers has no wear order any more: on its front and back alone, it put them over the shirt's own sleeves.
- The Fitted shirt and trousers still depends on where it starts: with the collar a centimetre away, one side of it can
  turn up.
- On the physics tests (0117), with friction counted once: slopes go from 55 to 76 points, seams that meet from 92 to
  100. Lost: a loose sheet slides off an arm that rises 15 cm in 0.6 seconds, and a sheet drawn over itself at 300 cm a
  second stays tangled.
- Cloth going through cloth while it is being sewn is not counted as a fault. What counts is what is left, and seen, once
  the cloth is at rest.
