# 0100. A seam sewn start to start folds towards its first side's front

**Date:** 13 December 2026, with the owner
**Issues/PRs:** #227; changes one point of [0079](0079-a-seam-can-fold-the-cloth.md)

## Context

The Fitted shirt sample's collar is a stand and a leaf. The leaf is turned down over the stand and shows its
front, so across their seam the two fronts face opposite ways: the seam is sewn start to start. By 0079 such a
seam folded nothing, "for no way is towards both fronts". The owner set a fold on that seam, saw that nothing
happened, and was surprised: the collar lay as if it had not been ironed.

A collar in one piece with a Crease on its roll line was tried first. It starts folded and the fold is crisp,
but the folded piece catches on the shirt while its seam to the neckline closes: in 9 of 12 changes of the
collar's numbers the leaf ended standing up. A seam's fold turns the cloth only once its stitches are shut, so
a leaf that is a panel of its own hangs free while the collar is sewn on and is pressed afterwards.

## Decision

- **A seam sewn start to start folds too.** A positive `Seam::fold` turns the cloth towards the front of side
  `a`, a negative one towards its back. The hinge is read from side `a`'s triangle, as for every seam.
- **Nothing else of a seam's fold changes**: it acts as far as the stitches are shut, and `opens` and `hold`
  are as 0079 and its followers say.
- **The sample's collar is two panels**, the leaf pressed by a fold of 170 degrees on its seam to the stand,
  and the stand's two ends are sewn to each other at the centre front, as a buttoned collar's are: a stand
  that is a closed ring stays standing, an open one tips outwards and takes the leaf with it.

## Consequences

- A file with a fold on a seam sewn start to start drapes differently: the fold acts. No sample had one.
- The table and the seam's card do not say which side is the first; a fold that turns the wrong way is
  set right by its sign.
- The collar is turned down in all 12 changes of its numbers tried, but not pressed flat: at the seam the
  leaf stands about 75 degrees from the stand. See [known-limits](../known-limits.md).
