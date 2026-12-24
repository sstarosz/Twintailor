# 0116. Seams pull hard from the first step, and planes keep cloth from cloth

**Date:** 21 December 2026, with the owner
**Issues/PRs:** #497
**Changed by:** [0119](0119-every-seam-is-pulled-by-one-force.md): how seams are pulled, and the sliding

## Context

Every seam was drawn in at 40 cm a second, so a garment took up to 1.8 seconds to close, crumpled on the way, while
other programs close one at once. And while seams closed, nothing kept cloth from going through cloth: a particle had
to stay within a ball as wide as part of the way to the nearest cloth, and a ball holds a panel back that has to slide
past another, so it was switched off then.

The owner chose the method of "Divide and Truncate" (Chen, Diaz and Yuksel): a plane between two pieces of cloth that
may touch, instead of a ball round each particle.

## Decision

- Each pair of cloth parts that may touch gets a plane between them. Neither side goes through it, and each gets as
  much of the way as it wants to move towards the other. Along the plane cloth slides freely. It holds while seams close too.
- The ball stays where a plane says nothing or the wrong thing: for cloth far from all other cloth, for two parts
  near each other in one panel's pattern, and for a panel that goes through cloth somewhere.
- Cloth that goes through cloth is not pushed off it, as how near the two are does not tell the way out. Two panels that
  one seam joins to a third along 10 cm or more are the exception while they are sewn, if they lay clear of each other when it
  began: let loose at a few places they went on through each other from there, as a lining through its skirt. For any two panels
  sewn to each other ruffles came out a little worse, at 100 particle distances. Without the 10 cm, front and back of a
  pleated skirt counted too, which meet at the band only where a side seam ends or a pleat is cut open: caught in each other
  there they stayed so (added 24 December 2026).
- Large panels are pulled together as by a spring, from the first step.
- Three kinds of seams close evenly instead, all at the same moment, in 0.8 seconds or less: those of a panel lighter
  than a tenth of the heaviest one, those that sew a panel to itself, and those with a fold.
- A garment whose seams all pull hard slides on the body, with no friction, until 1.5 seconds after sewing began. Its
  seams are shut in 0.1 seconds, before it lies on the body; held at once, the T-shirt body was caught in an armpit and
  hung twisted from there at 3 of 8 particle distances. A garment with seams that close evenly has settled by the time
  they are shut, and keeps its friction then: without it a skirt slipped 4 cm down from its waistband.
- The extra sub-steps for cloth that goes through cloth (0115) stop once it hardly comes out any more.

## What follows

- Sewn on the clock of the cloth: the T-shirt body in 0.1 seconds instead of 0.7, the Trousers in 0.8 instead of 1.1,
  the Fitted shirt and trousers in 0.9 instead of 1.8. The Fitted shirt takes 0.9 instead of 0.8.
- The T-shirt sample ends with cloth through cloth in more places: 71 after 4 seconds against 11. Its sleeves start through
  its body. All 14 samples together end with 81 against 12.
- A step of worn cloth takes as long as before, within a tenth, in six of nine garments measured; 1.3 to 1.4 times as
  long in the Fitted shirt, the Flared pleated skirt and the Fitted shirt and trousers.
- The benchmark "cloth step, 2,800 particles" times its skirt one second after the start. It fell off the body before it
  was sewn; now it is sewn at once and stays on, crumpled. It takes 1.6 to 2 times as long, over its limit.
- Where cloth ends through cloth depends on very small changes: a rounding error alone moved the Fitted shirt and
  trousers from 0 places to 300. A change here is judged by all samples together, not by one.
- Tried and left: the spring for every seam (the Fitted shirt's light collar crumpled within 0.03 seconds and went
  through itself in 147 places; a fold in a seam was thrown open), a faster even speed for every seam (100 and 200 cm a
  second: 900 places over all samples), and looking for contact across a seam (the seam then cannot close).
