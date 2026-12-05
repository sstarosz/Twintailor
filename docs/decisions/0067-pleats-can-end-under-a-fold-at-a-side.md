# 0067. Pleats can end under a fold at a side

**Date:** 5 December 2026, chosen while building #320; the owner confirms it in its pull request
**Issues/PRs:** #320, #228

## Context

The uniform's skirt has one red pleat among the charcoal ones. In the owner's reference draft the skirt is
twelve panels, each 18 cm at the top with fold lines at 6 and 12 cm: a 6 cm face, then a pleat whose two
layers end at the panel's side, where the next panel's face is sewn on. Folded, that seam lies behind the
visible fold, and the red panel is one of the twelve cut from another cloth.

A Pleats layer spread its pleats evenly, half the room between two pleats at each end of the edge, so
panels sewn side by side had their seams in the middle of a face, where they show. #320 asked for more: a
side anywhere inside a pleat (at its fold, its inner fold or between them), the Pleats layer counting the
panel sewn there as the rest of the pleat, and the hidden cloth going on across the seam in 3D.

## Decision

- **A Pleats layer can have its sides under folds** (`Pleats::sidesUnderFolds`, "Sides under folds" on
  the card and in the Attribute Editor). Knife pleats are then put from one side instead of evenly: the
  edge starts with a face and ends where its last pleat's cloth comes out under that pleat's fold. That
  line is the side, so a panel sewn there goes on from under the fold, as in the draft.
- **Each panel stays whole**: a pleat's cloth lies in one panel, and the seam lies where it comes out. The
  Pleats layer does not count a neighbouring panel as part of a pleat, and in 3D the hidden cloth never
  crosses a seam. Panels sewn so fold as one panel with the same pleats would.
- The side the last pleat's line lies on must be straight and square to the pleated edge. Box pleats are
  refused: between two boxes there is a face, which would be split at the side.
- A file has the setting only when it is on, as a second number after the kind; files without it open
  as before.

## Why

It is how the draft and a real pleated skirt are sewn: the seam goes where the cloth comes out under a
fold, so it is never seen and the panels need nothing of each other. It is one field on the layer that
already places the pleats, not a new operation or a link between panels, and the cloth simulation keeps
every pleat inside its panel, as it was built and tested.

## What we gave up

- A seam at a pleat's visible fold or its inner fold, and box-pleated panels with hidden seams.
- A pleat deeper than the face before it at the panel's side, as the sample's are at the waist, keeps its
  hidden cloth a centimetre in from that side, pressed together there, rather than going round the seam.
