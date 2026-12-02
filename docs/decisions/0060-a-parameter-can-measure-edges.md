# 0060. A parameter can measure edges

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #237 (the length of an edge in a formula)

## Context

A sleeve's cap must be as long as the armholes it is sewn into, a collar stand as long as the neckline, a
waistband as long as the skirt's top. Typed as numbers they stay as they were when the bodice changes, which
is the opposite of non-destructive. Set length does the other thing: it gives an edge a length. Here an
edge's length has to be read, and something else made to follow it.

## Decision

- A **parameter** may hold edges (`Parameter::measures`, `PanelEdge` is a panel and one of its edges). Its
  value is then the total of their lengths, worked out by `evaluate`, and any formula uses it by its name,
  as it uses a parameter or a measurement of the body. A formula typed over it (`Document::set`) takes the
  edges away; `Document::measure` sets them.
- On the table: select edges in the edge mode and choose **Measure** (T). The total is kept as a parameter
  named `length1` and on, and the help line says so. With no edge selected Measure is the tape for the body,
  as before. The Parameters list shows the length and does not let it be typed over or dragged.
- In the edge mode each selected edge shows its length on the table, and several show their total under the
  last one: the number is read before it is kept. A click on one of those labels keeps the selection.
- A parameter reads the edges, or sets one of them, one way at a time: `LetParameterSetEdge` turns the
  reader of one edge into a number (or the formula that set the edge) and puts its name in the edge's length
  field, in one step. Both ways at once would be a circle, which nothing can work out. Several edges cannot be
  set by one number. Going back to reading is a new Measure.
- Every edge shows its length on the table (View > Lengths on the table), with `= formula` where a formula sets
  it and `-> name` where a parameter reads it, so that a link is seen.
- `evaluate` builds a panel that a parameter measures before the formulas that use the parameter. A panel
  that uses the parameter which measures it is a problem of that parameter, said in words, as a circle of
  parameters is. Panels that measure each other are followed 64 deep, so that a chain made by a program
  cannot run out of stack.
- The file has a line `lengthof <parameter> <count>` and the edges, after the panels they are of.

## Why

It is one thing found in one place (Parameters) and needs no new way to write a formula: nothing in a
formula is a name for an edge, and edges have none. It is also what a measurement of the body already is.

## What we gave up

- An edge cannot be clicked into a field while typing a formula; it is kept first, then used by name.
- The name is `length1` and on until it is renamed in Parameters; the table has no card to name it.
- Which edges a parameter measures cannot be changed after it is made: make another.
