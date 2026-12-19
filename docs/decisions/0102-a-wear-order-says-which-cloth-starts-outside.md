# 0102. A wear order says which cloth starts outside

**Date:** 14 December 2026, proposed; it waits for the owner
**Issues/PRs:** #331 (which cloth is inside), #226 (the jacket sample)

## Context

Nothing said which cloth is worn over which. In the owner's school uniform file the jacket's fronts
were arranged 9 to 12 cm behind the shirt's front, inside it, and the cloth started with hundreds of
crossings between the garments; the jacket sank under the shirt. The document has no garments, only
panels, so the order has to be said of panels.

## Decision

- **A panel has a wear order** (`Panel::wearOrder`): 0 is worn next to the body, 1 over that, up to 9.
  It is part of the document, an undo step, and saved in the file as a `worn` line after the panel
  (none for 0). It is set in the Attribute Editor (Worn > Order) for every selected panel at once, and
  an instance or a copy is made with its source's.
- **A panel starts outside the cloth of every lower order** (`sim::arranged`): after every panel is
  arranged, each order in turn is moved out until it lies two layer gaps (`PanelMesh::layerGap`) out
  from the cloth under it, within 15 cm. Each particle is moved only as far as it needs, along the way
  the cloth under it faces, and the moves are smoothed over the panel, so it is bent a little and
  keeps its shape nearly; no move is longer than 15 cm and the gap. The `Arrangement` is not
  changed: the order acts where the cloth is computed, as everything else does, and a changed order or
  arrangement is followed at once.
- Keeping an outer order outside while the cloth drapes is a later step, in the solver.

## Why

- A number on the panel is the smallest thing that can carry the order: a garment group would be a new
  kind of thing in the document, the Outliner and the file, for one number. Panels of one garment are
  selected together and given one order.
- Doing it in `arranged()` and not in the arrangement keeps it non-destructive: the artist's place
  stays, and what the 3D view shows before Play is what the cloth starts from.
- Each particle as far as it needs, not the whole panel as far as its deepest particle: moved whole
  (straight out from the body, as far as the deepest particle needed, a few times over), the uniform's
  jacket started 12 to 69 cm out, its shoulders off the body, and fell to the floor when the seams
  had closed. A panel kept exactly flat cannot follow a shirt that is not.
- The solver's cloth-on-cloth code was being changed for the even mesh at the same time
  (`Cloth.cpp`, `Mesh.cpp`). Starting in order needs none of it, and it is most of what went wrong in
  the uniform: cloth that starts on the right side stays there unless it is pulled through.

## What it costs

- One more field, verb, command and line of the file. With every panel at order 0 nothing changes and
  nothing more is computed.
- With orders set, each change of the pattern searches the cloth under each outer panel: a grid of
  5 cm cells, every particle of the outer panels against the cloth within 15 cm.
- The limits are in [known limits](../known-limits.md#plc-placing-on-the-body).
