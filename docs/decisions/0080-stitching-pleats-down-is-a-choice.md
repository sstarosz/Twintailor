# 0080. Stitching pleats down is a choice

**Date:** 9 December 2026, with the owner
**Issues/PRs:** changes [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md)

## Context

A hip line did two things. In the pattern it gave the panel the cloth the hips need: each pleat takes in
less at the hip line than at the waist. In 3D it also stitched every pleat shut from the waist down to it.

Those are two different skirts. Pleats pressed and sewn into a waistband hang free from the band. Pleats
topstitched over the hips are held flat to the hip line and open under it. The second came with the first
whether the artist wanted it or not.

The owner: the hip line should only add the cloth round the hips, and sewing the pleats is a choice of its
own. Pleats is a tool that saves repeated work, not a way to one kind of skirt. A pattern that is right drapes
right; one that is too narrow for the hips is the pattern maker's to mend.

## Decision

- **The hip line shapes the pattern only.** It stitches nothing.
- **`Pleats::stitched` stitches the pleats down** from the pleated edge to the hip line, as 0077 describes.
  It is off for new pleats. With no hip line it does nothing.
- **It is set where the pleats are:** Stitched on the pleats' card on the table, and a tick in the Attribute
  Editor (`session::SetPleatsStitched`).
- **A file written before** has pleats with no such setting. They are read stitched, as they draped then.
- **The Pleated skirt sample keeps its pleats stitched**: it is the same skirt as before, and unticking
  Stitched shows the other.

## Consequences

- The Pleated skirt sample with Stitched off sews shut on the avatar and hangs with its pleats free from
  the band.
- A stitch as a tool of its own, anywhere and of any length, is still to come; these stitches then become
  stitches the artist can see.
- See [known-limits](../known-limits.md#pleats).
