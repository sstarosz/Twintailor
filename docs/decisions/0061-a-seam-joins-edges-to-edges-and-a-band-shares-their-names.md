# 0061. A seam joins edges to edges, and a band shares their names

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #233 (a band along an edge), #252 (several edges sewn to several)

## Context

A waistband, a cuff, a collar stand and a stocking's top band are as long as the edges they are sewn to, and
those edges are often several: trousers have a front and a back panel on each leg, so a waistband meets four
waists; a T-shirt with a mirrored front and back has four neck edges. A seam joined one whole edge to one
whole edge, so the band had to be cut in as many pieces as there are edges. Marvelous Designer has M:N
segment sewing for this.

The first plan was a new starting operation, `Band`. The owner pointed out that its link already exists: an
edge's length can be named ([decision 0060](0060-an-edge-length-can-be-named.md)), and any formula can use the
name. Two things that use the same parameter are linked, and the table and Parameters change it alike. A
second try then sewed the chosen edges pair by pair in the order of the clicks; that did not answer the case
above, in which one edge meets several.

## Decision

- **No `Band` operation.** A band is a `Rect` whose width is a formula over the names of the edges it goes on
  (`waist + 1.5 cm`). It is made with what is there: Measure names an edge, a double-click on the rectangle's
  length types the formula.
- **A seam joins edges to edges.** `Seam::a` and `Seam::b` are lists of `SeamEdge` (an edge, and whether it is
  walked backwards). Each side is walked edge after edge; start meets end, as before, unless the seam is
  reversed. Where an edge ends on one side, the other side has its place for it, by length: `evaluate` reports
  each edge's length (`SeamResult::partsA`, `partsB`), `sim::meshOf` cuts each edge where the other side's edges
  end and pairs the particles stretch by stretch, and the table links those places. A seam of one edge to one is
  the same type with one edge on each side; it is written to a file as before, and a seam of several has a
  `chain` line of its own. Files without chains open and save as they were.
- **Sewing is the way of the other pattern programs: clicks and Enter** (`SewSides`). With the Sew tool the edges
  of a side are clicked in the order along the seam (a click on a chosen edge lets it go) and Enter ends the side;
  the other side the same way, and its Enter makes the seam, as one undo step. The table says in a caption what is
  asked, lights and numbers the edges chosen, and draws the links of what Enter would sew: the view and the
  command both use `planSewing`, so what is shown is what is made. How each edge is walked, and whether the seam
  is reversed, follow from where the edges lie on the table (for one edge to one edge, from the ends clicked
  near); the seam's card twists a seam that has the wrong ends. Two selected edges and the Sew tool's key are
  still one seam at once. Two earlier versions were dropped: taking a side with S on selected edges gave no sign
  on the table that a mode was on, and Shift on all but the last click of a side was not found natural.
- **An edge on a seam of several edges has no other seam.** Its particles are cut for that seam alone;
  `AddSeam` refuses another, with why. A seam of several edges is not copied to an instance.
- **A tool that makes a band in one go is not built.** It would only be a shortcut over steps that work; it is a
  follow-up issue, with the question of where such tools, which combine existing commands in one undo step,
  belong in the code.

## Why

One mechanism, the name, links an edge to everything that uses it, and one kind of seam, with a list on each
side, sews a band to any number of edges without cutting it. Nothing new is locked beyond what a named length
already is. The link is editable from the table and from Parameters.

## What we gave up

- A band follows the name, not the edge: a later layer that changes the edge (a cut, a scale) leaves the name as
  it was. The edge's label shows its real length, so the difference is seen.
- An edge whose length comes from its shape (a free curve, a dragged corner) cannot be named, so a band cannot
  follow it. A shirt's curved neckline and a sleeve cap wait for that.
- A band that keeps its width along a curve (a lapel's facing) is not here.
- Making a band takes several steps by hand.
- The seam sews whole edges. A point added on a sewn edge still shortens its seam (#96); a seam along part of
  an edge (#98) would be needed for it.
- The ends are found from the table when the seam is made; the card twists the whole seam, not one edge of a
  side.
- The file format has a new line, `chain`, for these seams. Not bumping its version means a program that
  knows only the old lines refuses such a file with a message, as for any line it does not know.
