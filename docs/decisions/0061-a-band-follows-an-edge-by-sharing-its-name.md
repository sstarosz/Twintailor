# 0061. A band follows an edge by sharing its name

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #233 (a band along an edge), #252 (several edges sewn to several)

## Context

A waistband, a cuff, a collar stand and a stocking's top band are as long as the edges they are sewn to.
The plan was a new starting operation, `Band`, that held the edges it follows, with a width and an ease.
The owner pointed out that this link already exists: an edge's length can be named (decision 0060), and any
formula can use the name. Two things that use the same parameter are linked, and the table and Parameters
change it alike.

## Decision

- **No `Band` operation.** A band is a `Rect` whose width is a formula over the names of the edges it goes on
  (`waist + 1.5 cm`). It is made with what is there: Measure names an edge, a double-click on the rectangle's
  length types the formula, the Sew tool sews it.
- **Several edges, several pieces.** The band's long edge is divided with the Point tool, so it has one piece
  for each edge; a point's place is a formula (`front_neck / (front_neck + back_neck)`), so it stays where
  the edges meet when they change.
- **A chain is sewn in one go** (`SewChain`, step 23, #252): with the Sew tool, four or more selected edges are
  two sides, the first half and the second half in the order chosen, and the first of one is sewn to the first of
  the other, and so on, as one undo step. Nothing is sewn if one pair cannot be. The ends are not guessed: each
  seam is made as pieces lying side by side meet, and a seam with the wrong ends is twisted on its card.
- **A tool that does this in one go is not built.** It would only be a shortcut over three steps that work; it
  is a follow-up issue, with the question of where such tools, which combine existing commands in one undo step,
  belong in the code.

## Why

One mechanism, the name, links an edge to everything that uses it, with nothing new in the file or in
`evaluate`, and nothing locked beyond what a named length is already. The link is editable from the table and from
Parameters. What was missing for several edges was sewing several to several.

## What we gave up

- A band follows the name, not the edge: a later layer that changes the edge (a cut, a scale) leaves the name as it
  was. The edge's label shows its real length, so the difference is seen.
- An edge whose length comes from its shape (a free curve, a dragged corner) cannot be named, so a band cannot follow
  it. A shirt's curved neckline and a sleeve cap wait for that.
- A band that keeps its width along a curve (a lapel's facing) is not here.
- Making a band takes several steps by hand.
- A point added on a sewn edge still shortens its seam (#96); it needs a seam along part of an edge (#98).
