# 0071. New pleats take their hip line from the avatar's tapes, and a problem is said where it is

**Date:** 7 December 2026
**Issues/PRs:** #348, #347

## Context

The owner added a Pleats layer to the uniform's skirt. Both numbers of the hip line started at 0, so the
pleats opened into a flare ("the skirt looks like trash"), and the card had no words to say what to type.
Switching from knife to box pleats was refused with a sentence in the status bar, at the bottom of the
window, where it is not seen while working on the table.

The case in numbers: a front 33 cm wide and 45 cm long, 8 knife pleats 2 cm deep (33 / 4 = 8 pleats, half
the 4 cm of room each has). On an avatar whose tapes say hips 96 cm round and waist 70 cm round, 18 cm
apart, the layer takes 18 cm below the edge and 96 x 33 / 70 = 45.3 cm wide folded, which leaves each pleat
(33 + 8 x 2 x 2 - 45.3) / 16 = 1.2 cm deep at the hips, and drapes pressed. With no tape at all: 18 cm
below, and 33 + 8 x 2 = 49 cm, where each pleat is half as deep as at the edge. Box pleats on 3 cm deep
pleats need 6 cm of room and have 4.1 cm: the kind stays knife, and the card says under the depth, outlined,
"make the depth 1 to 1.5 cm".

## Decision

- **A new Pleats layer has a hip line that works.** From the avatar's tapes when there are any: the hips are
  the widest tape lying level round the body, the waist the narrowest level tape 8 to 40 cm above them. The
  layer is `waist - hips` below the edge, to the half centimetre, and this edge has the share of the hips that
  it has of the waist (half of them when there is no waist tape). Without tapes, from the panel: 18 cm below
  the edge, or 45 % of the panel's length if it is shorter, and as wide as leaves each pleat half as deep as
  at the edge. The pleats are made deep enough that at least 1 cm of each shows at the hip line. The layer
  is never refused for its hip line: past the panel it is put nearer the edge.
- **The card says the hips in words** ("Hips: 96 cm round, 18 cm below the waist", or that no hips are
  measured and the line is a guess), and names its two numbers "below the edge" and "wide, folded". While one
  is pointed at or typed in, the table draws the hip line thick and whole.
- **A problem names the number that mends it.** `Error::field` says which field of a layer (as `fields()`
  lists them), `session::Problem` says where: the layer, that field, its panel, and the edge or corner the
  layer works on. The editor keeps the problem of the last refused change until the next change, undo or
  redo (`Editor::problem`, `Session::problem`), and a refused gesture carries it (`Outcome::problem`), with
  the edge or corner it was on.
- **The window shows a problem beside what it is about**, as well as in the status line: the Pleats card
  puts it under the row of the number to change, and outlines that number; any other refusal is a note on
  the table (`ProblemNote`) beside the edge, corner or outline it is about, which stays until the next change
  or its ✕, and swallows every click. A length typed on the table is said on its bar, which is beside the
  edge already.
- The sentences of pleats that do not fit say what the number is now and what to make it: "Box pleats 3 cm
  deep do not fit: a box is 6 cm wide and each pleat has 4.1 cm of room. To fit them, make the depth 0.5 to
  1.5 cm."

## Why

An artist cannot guess what 0 cm and "wide folded" mean; one who has measured the body has told the program
the answer already. A guess from the panel is better than a flare, and the card says it is one. A sentence
at the bottom of the window is not seen by someone looking at the table; the number that mends a problem is
known where the problem is found, so it is said there, not worked out again from the words.

## What we gave up

- Which tape is the hips and which the waist is a rule, not knowledge: a body whose chest is wider than its
  hips gets the chest. The card says what it took, and the numbers can be typed. Alignment points on the
  avatar (#90) would replace the rule.
- The words under the Pleats card's hips are said when the card opens; typing other numbers does not change
  them, because they are about the avatar, not the pleats.
- Only problems of a pleats layer name a number. Other layers' problems are said beside their edge or panel.
