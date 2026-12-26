# 0132. Cloth has its room along its way, and a touch changes both pieces

**Date:** 22 December 2026, for the owner to accept
**Issues/PRs:** #497
**Changes:** [0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)

## Context

How near other cloth is was measured every third sub-step, and until then each particle had to stay within a ball round
where it was, as wide as part of the way to that cloth. The ball counts any movement, also one along the other cloth
or together with it. So it was a speed limit: about 1 m a second beside other cloth, 2 to 3 for a loose sheet. A sheet
dropped for 0.75 seconds fell 117 cm where 196 is right, and three close to each other 83.

Three more faults showed once cloth went at its real speed. The speed that contact takes out was taken from each particle
by itself, as speed against the room and not against the cloth it touches, so two sewn panels that fell began to turn.
And cloth that goes through cloth lost all its speed in every sub-step: two such sheets hung in the air.
And the search passed by cloth on either side of a crease, as neighbours in the mesh, so nothing kept a layer from the
one it is folded on: a pleat pressed flat could go through itself beside its fold.

## Decision

- The room of a particle lies round the way it is going, not round where it is. The search for near cloth looks further
  round what moves fast, and round nothing else.
- The plane between two pieces may lie along the cloth, where one across the shortest way between them would stop cloth
  that only slides past.
- Of the two at a plane, one that goes away makes room for one that follows.
- What contact takes out of the speed is the speed of the two against each other, and each gets its share by its weight.
  A tangle, cloth that goes through each other in one place, moves and turns as one piece. Before it lost all speed.
  What holds a tangle only takes speed from it: given the speed of its pushes, layers through each other by a hair beside
  a fold threw each other to and fro. The cloth beside a tangle keeps its own speed: it has to
  give way for the tangle to come out. Loose cloth gets back as a whole what its
  tangles lost, so it falls and turns on. Cloth that is pinned, or lies on the body or the floor, does not: they took it.
- Cloth on either side of a crease is near cloth like any other. In a panel that goes through cloth it is left to the
  crease, which brings it back. The two layers do not rub there: the fold holds them to each other, and rubbing as hard as
  a pressed crease pushes them turned pleats to and fro for ever. With this and [0141](0141-beside-a-crease-cloth-keeps-the-room-of-its-fold.md)
  none of 48 pleated strips goes faster than 0.3 cm a second in its sixth second. Without either 30 went faster than 5, with
  only this one 1 faster than 1, with only 0141 5.
- Particles sewn into one point are one point here too. A side that begins at that point does not go through a triangle that
  has it as a corner, whatever their last digits say, and the point is stopped as far as its first particle is. Before, cloth
  over a folded seam and at the last sewn point of a T-shirt's side was moved out of nothing, or drawn to and fro, and came to
  rest late or never.
- A particle that leaves its room to the side is put back there the shortest way, and keeps its way along. Pulled back to where
  it started, cloth that fell fast was stopped in the air by a hair.
- Nothing that loose cloth does to itself changes how it moves or turns as a whole. After each sub-step it gets back, as one
  piece, what it lost of the speed and the turn it had, and loses what it got. Each particle is kept in its room as if something
  outside held it, so two panels sewn with a fold and falling freely pushed themselves round, by up to 288 degrees a second.
  And every correction turns cloth a little: a crease that shuts in the air did so by 4 to 28 degrees a second, without any
  contact. The first is now 3 at most, at 41 particle distances from 1.6 to 2.4 cm (21 before this decision), the second nothing.
  Cloth that hangs from a pin or a hand, lies on something, or is held up for its seams gets nothing back: it has given it to
  them. Nor does cloth that is set to pass through itself.
  Getting it back takes no particle over the solver's top speed: a corner of a sheet that was pulled twelve times its length
  was thrown at 617 cm a second. What that takes from it all of the cloth gets.
- The hand goes evenly to where it leads, through all the sub-steps of a step. Before, it was there in the first few, at 3 m
  a second, and waited: cloth that keeps up with it was jerked through the cloth it lay on.
- The particle a hand holds has room along the hand's way. Counted as one that stands still, it fell behind any hand faster
  than 1 to 2 m a second, and the finer the cloth, the later.
- A particle that its room stopped is given room along the way it was asked to go, as far as the cloth beside it goes that
  way, in the mean. By the speed left to it, next to none, it would have none, and stay behind for good while the cloth round it is drawn
  on. Given all it asked for, cloth that rests under strain did not come to rest: the Fitted shirt still moved after 3 seconds.
  Given as much as the fastest beside it went, whichever way, single points of it trembled for good: each let the next go on.
- Cloth under the hand is led through its own piece only while the hand goes ([0084](0084-the-hand-leads-cloth-through-cloth.md)
  led it through all cloth while it is held), and its own piece does not push what is held off the hand. Lifted fast by a
  corner, a sheet swings on past the hand that stops, and went through itself there.
- What is near cloth is searched for as far round each particle as it goes beside the rest in a while, however it is held.

## What follows

- A sheet falls 196 cm in 0.75 seconds, alone or with two others beside it, with 2 cm between its particles.
- Pleats pressed flat, folded from a flat sheet, go through themselves nowhere and come to rest, at six particle distances
  from 1 to 2 cm. Before, two places stayed through each other at three of the six.
- Pieces held up for their seams go no faster beside other cloth than before: the seams pull harder than anything real, and
  pieces that start through each other need the time to come out.
- Cloth that hangs still swings a little after it is let go, as a hanging cloth does. Before, contact inside a pressed
  pleat stopped that swing by itself.
- A step takes longer. With 0131 to 0134 and 0142 together, on the owner's computer over the first 2 seconds: School uniform 159 ms
  for 82, Fitted shirt and trousers 93 for 57, T-shirt and trousers 26 for 12, Pleated skirt 17 for 12.
- Tried and taken out again: slowing the cloth two sides round a tangle with it, so that it would not spring back from what
  moves the tangle out. That cloth could not give way: of 21 skirts made 20 cm longer at once, with their new cloth through
  itself at 60 places or more, 13 stayed so with it and 3 without it (6 before this decision). The band over a folded seam and
  the T-shirt, for which it was made, come to rest without it.
- Tried and taken out again: letting whole panels take their length again right after a tangle is moved out. Nothing else
  saw that movement, not friction, the skin, the room or the speed. It kept hanging cloth from ever resting, took the swing
  out of a band unseen, and pulled a shirt that starts across the arm off it by accident.
