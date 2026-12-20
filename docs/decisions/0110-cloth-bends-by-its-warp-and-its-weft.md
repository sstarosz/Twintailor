# 0110. Cloth bends by its warp and its weft

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #498

## Context

A fabric had one stiffness. A woven one is stiffer along its warp than along its weft, a twill such as denim most
of all. The owner also asked for buckling: cloth that gets easier to bend once it has folded.

## Decision

- A fabric has a stiffness along the warp and one along the weft, in µN·m. Each bend of the cloth takes the one of
  the way it curves, by the panel's grain, and halfway between the two on the bias.
- Across a seam the cloth has the middle of each fabric's two numbers.
- A file with one stiffness has it both ways, so it falls as it did.
- Buckling is left out.

## Why

- Both are on a data sheet (B-1 and B-2 of the FAST test).
- Measured, and what the ready fabrics start from: wool blends of 211 to 398 g/m² are 1.4 to 1.7 times as stiff along
  the warp, the one of 211 g/m² 10.6 and 7.6 µN·m, which Wool Suiting has
  ([a study of bending, table 2](https://epubl.ktu.edu/object/elaba:3102916/MAIN)); cotton and polyester twills of
  155 g/m² 2.5 and 4 times, a plain weave 1.5 times
  ([a study of seams, table 2](https://matsc.ktu.lt/index.php/MatSc/article/download/2482/3151)).
- A new pattern's Cotton Poplin has 5 µN·m both ways, so no pattern falls differently.
- Cloth curved along its warp bends at triangle sides that run every way. Each side given the stiffness of its own
  direction evened the two out, so a side leans 2.3 times as far to the warp's or the weft's. Measured on a flap:
  160 and 80 µN·m hang as 161 and 73, and 192 and 48 as 193 and 49.
- Buckling was tried, with the stiffness falling to a fifth and to a tenth once cloth is bent past a radius of 3 and
  of 10 cm. On a T-shirt and a pleated skirt, in wool and in denim, it made no steady difference. A round cloth over a
  plate had narrower folds in denim with the stronger one, and looked the same in wool. No measured numbers for it
  were found.

## What follows

- Less than a quarter of the softer way's stiffness is never used, however far the two are apart.
- `twintailor_cloth_probe drape` lays a round cloth over a round plate, to judge the next change of a fabric.
