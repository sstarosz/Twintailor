# 0079. A wrapped pleated panel is arranged round the body

**Date:** 9 December 2026, with the owner
**Issues/PRs:** follows [0077](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md) and [0078](0078-a-seam-on-a-pleated-edge-is-sewn-through-the-pleats.md)

## Context

A pleated panel was arranged with every pleat folded all the way, as wide as its pleated edge from top to
bottom. A skirt is as long round as the waist there, and the hips are wider: wrapped all the way round, it
started inside the body, and the body threw the cloth out as the cloth fell.

Arranged with every pleat open instead, the ring is as long as all its cloth. That is clear of the hips, but
far from the waistband it is sewn to, and on the avatar it lands on the arms.

A real pleated skirt is put on shut at the waist and its pleats open over the hips as far as the hips need.

## Decision

- **The arrangement looks at the body.** `sim::arranged(doc, cloth, body)` takes the body the cloth is draped
  on. It reads it and keeps nothing: the same pattern and body give the same placement. With no body, every
  panel is arranged as before.
- **Each height of a wrapped panel whose pleats are all folded right back is as wide as the body is there.**
  Shut where the panel folded goes round the body; opened, every pleat of a height as far as the others,
  where the body is wider, with a centimetre to spare, the cloth folded under the panel included. Never wider
  than its cloth laid open.
- **Never narrower than a height above it**, as a skirt hangs from the hips and does not follow the legs in.
- **It leans out gently.** A height above a much wider one opens before the body asks it to, half a
  centimetre further out for each centimetre of height, so that no cloth is stretched from one height to the
  next.
- **The panel keeps the upright axis it has shut.** It widens about that axis, not backwards.
- **Not for a panel with a hip line.** Its pleats open along their lines by the pattern, and it is arranged
  as the pattern says.
- **This is the arrangement of any creased panel, not of a skirt**: nothing in it knows the Pleats operation.

## Consequences

- A pleated skirt with no hip line that started with a third of its particles inside the avatar starts with
  none inside it, and its seams close.
- On the Pleated skirt sample with no hip line, as much or less cloth passes through cloth with most counts
  and depths of pleat (24 pleats: 262 pairs of triangles where there were 695; 4 cm deep: 167 where there
  were 763), and a little more with a few (16 pleats: 91 where there were 58). The other samples drape as
  they did.
- `session::ClothMesher::arrange` is given the body, and arranges again when the body is another.
- A draped panel whose wrap changes is still bent as if shut at both wraps: the drape is carried, not
  arranged anew.
- See [known-limits](../known-limits.md#pleats).
