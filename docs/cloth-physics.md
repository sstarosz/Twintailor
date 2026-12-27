# The cloth's physics, test by test

`twintailor_cloth_physics` asks the solver questions with a known right answer, each on the smallest set-up that asks
it. No garment is in it: a collar that stands or a sleeve that tangles only shows that one of these is wrong.
[Garments](cloth-sheet.md) are looked at afterwards.

| Test | Right answer |
| --- | --- |
| Two strips of card sewn with a fold of 90 to 180 degrees, and one sheet with a crease of as much | the angle that was asked for, the same at a seam as at a crease |
| The same of soft cotton, 90 and 170 degrees | the line of a thin strip held at that angle and bent by its weight. Today the first row of particles stands out straight at the angle, where cotton runs down steeply, 63 degrees below it, after 1 cm |
| A sheet with two knife pleats pressed 140 and 180 degrees, hung | it comes to rest with no cloth through cloth, and at its lower edge each crease is turned as far as it is pressed. Today one hangs up to 100 degrees more open |
| Cloth turned over onto itself, as a collar or a rolled up sleeve, but straight: a flap pressed down by a crease; a flap sewn on from behind, its seam pressed over; an edge rolled up twice by two pressed creases; a flap that a hand turns over to the other side | all of it ends on one side and lies flat on the part below, one thickness off it; by a hand it hangs as cloth of its stiffness does. Today the roll jams half open, a flap from behind can go through the piece it is sewn to |
| Sheets lying on each other, a pile of five, a curtain pushed into another, a sheet drawn over itself, a sleeve that fits closely drawn along an arm that is bare or wears a sleeve already, slow and fast | as far apart as the fabric is thick, never through each other, each on the side it began on, and folded or drawn as far as the hand went |
| Cloth sewn over other cloth: a sheet drawn by its seams, at 3 m/s, over one held higher than they are; a jacket's sleeve drawn shut over a shirt's that has 1 mm or 1 cm to spare, both at once; a sleeve sewn to an armhole and shut, on a bare arm and over a sleeve; a jacket's front and back sewn at the sides and the shoulders over a shirt's, all at once, on a post; a jacket's sleeve laid and sewn over a loose shirt's that hangs on the arm already | the seams shut in time, no cloth is through other cloth afterwards, and the outer piece is the outer one all over: a jacket that ended whole inside a shirt crosses nothing. Today a loose sleeve is caught in the seam over it at 2 cm particles, and a loose shirt's body stays through the jacket's at the corners where side and shoulder seams meet: the straight way between a seam's two edges runs through what is worn under it |
| A sheet on a slope, of a body and of cloth, with three numbers of friction | it slides only where the slope is steeper than its friction holds, and then as fast as the rest of its weight pulls it |
| A seam that lifts a hanging sheet, and a loose sheet that falls meanwhile | shut in time whatever hangs on it, the sheet hangs straight below, as long as it was cut, or with a fold of 90 degrees along the line of a strip held level; and the loose sheet falls as any does |
| A heavy strip hanging by its own weight, along warp and weft | longer by what its fabric gives for that pull |
| Light cloth of 60 g/m² that carries 60 cm of cloth of 800 g/m², as a lining does a coat | longer by what its own fabric gives for that weight, 0.1 mm on 20 cm: it should look as long as it was cut. Today 5 mm, though cloth that carries its like is right |
| A strip that sticks out over an edge | it droops as a thin strip of its stiffness does |
| Cloth that bends far: a strip of stiffness 60 that hangs down steeply from an edge; two strips of one cloth, along its stiff warp and along its soft weft; a strip of card that stands on its held foot, 8.6, 12.3 and 16 cm high | the line of a thin strip bent by its own weight, worked out without a limit to how far it bends; the shortest strip of card stands, as any does up to 1.986 (stiffness / weight)^⅓ (Greenhill, 1881). Today the steep ones hang 6 to 26 degrees less than they should, mostly more so with 2 cm particles. Tried with stiffness 300 over an edge, a strip 2 cm wide is right and one of 8 cm and more is not |
| A strip of card that hangs, is bent aside and let go, of a fabric with no damping and with 30 % | it swings 3.3 times a second, as a beam held at one end does under its weight; the damped one swings less than a tenth as wide after 1 s. Today it does so with 2 cm particles, and with 1 cm it still swings a third as wide: its damping hardly works |
| Sewn cloth bends as one: a strip over an edge with a seam half way; card sewn into a ring, in one strip and in two halves | the same line as a strip in one piece, and a round ring. Today a seam with no fold is a hinge: the sewn-on half hangs straight down from it, a ring has a corner at its seam, and one of two halves folds flat. In soft cotton, or 100 cm round, a ring hardly shows it |
| A sheet on a ball and on an arm | never under the skin, 3 mm off it, hanging down round it, and it stays where it lay. |
| Cloth that starts inside a body: a hung sheet with a ball 3 and 10 cm deep in it, a sleeve of two halves 3 cm deep in an arm, a trouser leg of two halves 2 and 8 cm deep in an upright thigh | all of it comes out, on its own side, whole, as long as it was cut and at rest; the seams are shut and the limb is bare nowhere between the two edges. It comes out at 20 cm a second or faster; only the two sheets ask that, as pieces held up for their seams are put outside at once. Where up is a way out, as in a ball or an arm, cloth came out before the solver knew the way at any depth too |
| Next milestone: the arm then rises gently | the same, and the sheet rides along. Today it is lost |
| A sheet over a tip of 1 and 3 cm, as a shoulder or a breast has | it stays on the tip and hangs down round it, and no triangle of the cloth has skin showing through |
| A sheet that falls on a rod of 1 cm, thinner than its particles are apart | it hangs over the rod, which does not show through. Today it does with 2 cm particles |
| A sheet hung between two arms 8 mm apart | it is 1 mm thick and cloth keeps 3 mm off each arm, so it hangs still and straight. Today one arm pushes it all the way to the other, and its lower edge swings out by some cm |
| A cloth on another that a hand pulls over the floor, gently to 50 cm/s and hard to 100 cm/s | pulled gently the two go as one; pulled hard the upper slips back 12 cm, as friction passes on no more, and then goes along as fast as the lower. Today it slips back further, more so with 1 cm particles |
| Pieces with several seams: a square sewn on four sides, three in a row, a box, a tube sewn to itself and to a ring | all seams shut in the time one needs alone, and the cloth lies in the known shape and rests. The box has folds of 90 degrees at all its seams: without them its walls bulge, 1.9 cm for card, as a seam with no fold is flat |
| Four pieces apart on the floor, all drawn to one middle at once | no hole, and the whole neither moves away nor turns |
| Four pieces with one middle, and a band across a seam that may fold, with particles and fabrics of one kind or two | no hole and no crossing where the corners meet, all of it flat and as long as it was cut, or folded at the lower end of the seam to the side the seam asks |
| A stretched band round a post, straight and narrowing | until its seam is shut it goes down no faster than cloth falls, and from then on it holds, or is 10 cm lower as soon as cloth falls, as its friction says. Today, with 1 cm particles, one that should fall creeps down in 3 s |
| Wrinkles: a strip held at its ends 20 % closer together than it is long; a sheet held at its four sides, pulled longer one way and pushed together the other, of two stiffnesses | the strip keeps its length and sags as deep as a thread as long; the sheet folds along the pull, each fold and the hollow beside it 2 √π (stiffness / pull)^¼ √length wide (Cerda and Mahadevan, 2003), and as high as the 5 % it is pushed together make a wave of that width. Today the softer sheet has 4 folds at 2 cm and 5 at 1 cm, of 6 |
| More wrinkles: a strip sewn to an edge half and a third as long, as a ruffle; a sleeve on an arm, its ends held 20 % closer together than it is long | the free edge of the ruffle and the sleeve keep their length, the ruffle hangs below its seam, and no fold goes through another. Today the longer ruffle does, and the sleeve with 1 cm particles |
| A tight band drawn shut over a loose tube on a post, as a waistband over a shirt | the band holds, and is over the tube. Today it goes through the tube whole and ends under it, with no crossing left: so the part of it that is covered is asked too |
| Next milestone: a belt sewn shut over a hanging tube 1.15, 1.3 and 1.5 times as wide, as over a loose dress, on a post that widens downwards | the belt ends over the tube all the way round, and the tube lies in folds under it. Today the tube comes through the belt. A belt that has gone through whole crosses nothing: so one question counts crossings, belt under the tube and belt off its place, and it alone gives points. Not a test of friction: without any it scores as with it. At 1.5 times main has 6 points of 100, so that one can only show a gain |
| Next milestone: a tube and its lining, 1.3 and 1.4 times as wide as the band that both are sewn to, by one edge | the lining stays inside through all the folds. Today the two are through each other right under the band. Not a test of friction either |
| Next milestone: a narrow band, folded over the upper edge of a tube by a fold of 180 degrees in their seam, while both are drawn tight round a post; its particles half as far apart as the tube's | the band lies flat on the outside of the tube. One question counts crossings and what of the band is not on the outside, and it alone gives points. Today it goes through it, as much as with no contact between cloth at all: near a seam the solver does not look for contact, and cloth that already goes through is let loose while it is sewn |
| A sheet sewn by its left edge to its right one, dropped on the floor | the upper half lies on the lower |
| Fast cloth: sheets that fall 2 m edge on, alone and five side by side; a sheet drawn over a long one at 50, 150 and 300 cm/s | as fast as weight and air let it, and as fast as the hand, hardly longer than it is cut and still on top; it may bend and trail behind the hand. Today a sheet with 2 cm particles falls at most 1.7 m/s, five at 1.2 m/s, and one drawn over cloth at 3 m/s is stretched to many times its length, or lost |
| A sheet that a hand draws through empty air or over a floor at 100 and 250 cm/s and lets go | its middle goes on from the speed it has as any thrown body does, by weight, air and friction, and the sheet does not stretch or go through itself. Today it loses most of its speed at once, and at 250 cm/s in the air it is stretched to 9 and 20 times its length |
| Two sheets that start through each other and fall | as fast as one alone. Today they hang in the air |
| A sheet hung by its four corners, with a patch of finer cloth 20 cm beside it | it hangs as it does alone. Today it lies up to 19 mm elsewhere: the finest cloth of a scene sets how finely all of it is worked out |
| Cloth that starts crossed: a corner, the middle or all of the lower part of a hung sheet is through the sheet behind it; two sheets lie through each other on the floor; the lower edge of a hung sheet has gone round and through itself; the lower half of a pressed pleat is caught on the wrong side; a tube's hem is turned up already, and starts clear of it | it comes apart by itself and ends on the side it belongs to (of the two on the floor either may be on top); how many seconds that takes is shown. The hem stays outside. All come apart at every particle distance tried, but the pleat at 16 of 24. The hem goes through the tube at none of 24 particle distances from 1.55 to 2.5 cm; at 5 a part of it ends inside, where the tube twists under it |
| A sheet at rest on a ball while, a metre away, a seam that cannot shut is given up, or a hand lets go of other cloth | it does not move. Today it jumps by 1.5 to 3 mm when the seam is given up |
| Three sheets hung between two arms 8 and 5 mm apart; a jacket's sleeve over a shirt's on an arm 6 mm from the side | they rest in the order they began in, none through another, and no skin shows through. With 2 cm particles the sheets in 8 mm and the sleeves are easy: nine faults put into the solver on purpose cost them nothing (no friction between cloth, layers pushed half as far, no damping and others) |
| A curtain pulled aside by a corner, and a worn sleeve pulled at its hem, both let go | they come to rest, the curtain where it hung, and never have more energy than when they were let go: the energy is that of height and speed, told as the height the whole cloth would have to be lifted for it. The sleeve is counted from one step after, as it then gives back what the hand stretched: a push at that very moment only the curtain sees |
| Two sleeves sewn over each other, and a sheet folded over itself by a hand at 3 m/s, both done twice | the same drape both times at every moment, to the last digit |

Each runs with 2 cm and 1 cm between particles, as the answer must not change with them. All take about 9 minutes.

### What of the solver they test

Each set-up names the properties of the solver it tests: one alone, or several that have to work together. They stand
under its title on the page, and "Tests" above the list shows only the set-ups of one.

| Property | What the solver has to get right |
| --- | --- |
| weight and air | cloth falls, hangs and flies as its weight and the air's drag say |
| stretch | it gets longer by what its fabric gives for a pull, along warp, weft and bias, and no more |
| stiffness | it bends under its weight as its fabric's stiffness says |
| damping | it stops swinging as soon as its fabric's damping says |
| friction | it sticks and slides, on a body, the floor and other cloth |
| fold | a crease or a seam with a fold turns to its angle and keeps it |
| seam | a seam shuts in time, stays shut, and joins two pieces as if they were one cloth |
| cloth on itself | one piece never goes through itself |
| cloth on cloth | pieces lie on each other as thick as they are, never go through each other, and do not hold each other up |
| cloth on a body | it stays outside the skin, lies on it and is pushed the right way |
| pulled by a hand | it follows the hand that holds a point, and goes on as it should when it is let go |
| rest | it comes to rest and stays there, whatever happens elsewhere |

The size of the particles is no property of its own: each set-up runs with two sizes, and the answer should be the same.

    cmake --build --preset x64-win-msvc2026-release --target twintailor_cloth_physics
    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_physics.exe --name main --out out\physics\main

After a change, beside that run (`--only fold`, `turned`, `layers`, `over`, `slope`, `seam`, `stretch`, `stiffness`, `body`, `several`, `meeting`, `band`, `joined`, `wrinkles`, `fast`, `tangled` or `rest` runs one test):

    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_physics.exe --name "my change" --out out\physics\mine --beside out\physics\main

`--twice` does every set-up two times and asks that both are the same to the last digit, which takes twice as long. Cloth that is lost in either run is not the same. Two of
the set-ups are always done twice.

`--sizes 1.90,1.92,1.94,1.96` runs the set-ups with these cm between particles in place of 2 and 1. Twenty-two set-ups end by
chance: a hair more between particles and the cloth goes another way, up to 95 points better or worse. The page says so under
their title, with the points they had at 16 sizes near 2 cm; the list is `chance` in `physics.html`. `--chance` runs the 17 of them
that are in the score. GitHub runs these at 16 sizes and compares the averages of both runs: such a set-up is worse when its
average fell by 10 points or more, and by more than twice the error left in it. A new set-up is measured the same way
before it is trusted, and gets a `true` in the list at the end of `ClothPhysics.cpp` if it moves by 20 points or more.

`--at-once 4` runs four set-ups at a time, a long one beside short ones, and gives the same answers sooner. They then
slow each other, so the time of a step is not rated: leave it out to measure speed.

Open `index.html` in the folder. Summary says at once what to do, whichever score is shown:

| It says | When |
| --- | --- |
| Investigate | a set-up ends at least 10 points lower, over all its answers and without the time, and lower than chance alone takes it (see `chance` above) |
| Have a look | a set-up ends a little worse, an answer lost at least 5 points, or ends by chance and fell no lower than chance takes it |
| Right, but slower | none ends worse, but one in twenty takes a quarter longer, or most take over 1.15 times as long |
| Safe | none of these |

Below it are the set-ups to open. The list at the left holds the set-ups, those that became worse, better or slower than
the earlier run first; the arrow keys step through them and each plays beside it, with the right answer drawn dashed
and a ring where a hand holds the cloth. Time runs slower while the cloth moves fast. `results.csv` has every number.

Cloth is drawn as thick as its fabric is, half on each side of the triangles the solver moves, with a lighter rim, and the
line under the time says how thick. So the gap seen between two layers is the gap there is, and the dashed line of the
right answer runs through the middle of the cloth. Pieces joined by a seam that is shut are drawn as one cloth, with
no rim along the seam: a rim there means that the seam is open. A run from before its thickness was kept is drawn as thick as the run beside it.

A set-up stands in the list once, with the average of its two sizes; the buttons "Between particles" beside its title, or
the key P, swap them. Grouped by particle size, or in the lists of what changed, each size stands alone. Pink lines are
seams: the two edges that are sewn, and while they are apart, thin lines from each point to the one it is sewn to.

Drag turns the view, the right or the middle button (or Shift) moves it, and the wheel zooms to the pointer. The buttons
above the view, and keys:

| Button | Key | Shows |
| --- | --- | --- |
| Action | F | where it happens in this test: the edge of a pile, the way of the hand, the middle where seams meet |
| Whole | A | all of the set-up |
| Seams | S | the seams, or not |
| Front, Side, Top | 1, 2, 3 | the same place, seen straight on; once more goes back |

The choice stays for the next set-up. What each test frames is `action` in `physics.html`.

A crossing is a pair of triangles of which one goes through the other, though no seam joins them. They are red on the
cloth, and bars under the time show how many there are at each moment.

An answer's points are 100 / (1 + how far off / what earns half). From them the page works out a set-up's score, in one
of four ways, chosen above the list. Both can be read for any run, old or new, as a run keeps its answers and times:

- **3.0**, which GitHub uses without the time: a set-up has the geometric mean of what it really asks. The checks that nearly any
  cloth passes (no crossing at the end, at rest, no stitch open) count only when one is failed: else they lift a set-up whose one
  real answer is wrong, as a flap of cotton that has 13 points for its shape and 51 in all. All groups weigh the same in the
  score of the whole solver, however many set-ups each has. The [next milestone](#the-next-milestone) is apart.
- **2.1** was GitHub's until 24 December 2026: 2.0 without the time and with the next milestone apart.
- **2.0** is the geometric mean of all answers, with the time of a step as a fifth of it, which earns half at 1/60 s.
  Each answer that gets better raises it, and a low one weighs more than a high one.
- **1.0** is the worst answer alone. It hides what became better beside it.

So a score of 2.0 is compared with 2.0 only: choose the same one for both.

### The next milestone

Set-ups that ask for what the program does not do yet have a group and a score of their own, "Next milestone". They
run and are shown as all others, and count in no other score and not in what Summary says. Today it holds the arm that
rises, as no body moves yet, a belt over loose cloth, a lining sewn to the same edge of a band as its skirt, and a narrow band folded onto the tube it is sewn to.

The list `next` in `physics.html` puts a set-up there, by its test and a part of its name. Take its line out and it
counts again. Older runs, and the history on GitHub, are grouped by the same list.

The comment and the history on GitHub have a score for each question that is asked of the cloth. The page lists the set-ups by test, as before.

| Group | What the cloth should do | Tests in it |
| --- | --- | --- |
| Comes out of a tangle | cloth that starts through cloth comes apart and moves on | tangled, two sheets that start through each other |
| Layers stay apart | pieces lie, are drawn, pushed and sewn over each other, never through | layers, over, a sheet drawn over cloth, layers between two arms |
| Lies on a body | it stays off the skin and hangs down round it | body |
| Sticks and slides | it holds as long as its friction says, and then slides | slope, band |
| Falls and flies | it moves by its weight, the air and the speed it has | fast, a sheet that falls while a seam closes |
| Bends and swings | it bends by its stiffness, sewn cloth as one, and comes to rest by its damping | stiffness, joined |
| Stretches | it gets longer by what its fabric gives | stretch |
| Keeps a fold | a crease or a seam turns to its angle, what is turned over lies flat | fold, turned |
| Wrinkles | it keeps its length and folds as wide as its stiffness asks | wrinkles |
| Seams shut and hold | in time, with no hole where they meet | seam, several, meeting |
| Rests, and the same each time | still cloth stays still, the same start gives the same drape | rest |

The list `groups` in `physics.html` says which set-up is in which. A set-up keeps its test and its name whatever group it
is in, so its history stays. A new set-up goes into a test
that is in the group whose question it asks. It is renamed only when its shape changes.

A computer with other work to do makes every step longer. Where the steps of one run take over 1.3 times as long nearly
everywhere, the page says so and leaves the time out of both scores.

The All list is grouped by test or by particle size, and sorted as asked: by score, change, time or name, or newest first: then those that were added together stand under one heading, with the day and the time, the newest on top (those from before 22 December 2026 come last). A new set-up gets the time in `added`, the same for all of one pull request. A set-up added since then says under its title, in one line, what happens in it and what should. "Collapse all"
leaves only the groups with their scores.

Where a place of the cloth stops being a number, the cloth is lost: the film ends there, and every answer of the set-up has 0 points.

Only how a set-up ends counts: crossings while the pieces are being sewn are listed and do not lower
the points, as they may live for one step of 1/60 s and leave no trace.

## On GitHub

The workflow [Cloth physics](../.github/workflows/rating.yml) runs all tests
([decision 0123](decisions/0123-a-change-of-the-solver-is-rated-beside-main.md)):

- **On each merge to `main`**, but for one of documents alone. The answers are kept on the branch `ratings`, whose
  [page](https://github.com/sstarosz/Twintailor/tree/ratings) shows how each test has done over time.
- **On a pull request that changes `libs/sim/src` or `libs/sim/include`**, or this program. A comment says Safe, Have a
  look or Investigate, as the table above, and names what became worse. It also counts and names the
  set-ups that were added or taken away, with their scores; a renamed one is in both lists. Its link opens the page of
  the branch beside `main`. The next push writes the comment anew.
- **On request**, for any branch: Actions > Cloth physics > Run workflow. An open pull request of the branch gets the comment.

It is compared with the newest rated `main` that the branch has in it. The pages and the films stay for 90 days; the
answers on `ratings` stay for good. The page there is a fifth of the size of the program's own: it shows the answers at
once and unpacks the film of a set-up when it is opened.

## Ideas for rating tests

A limit of the solver, or a case worth asking, that is met while working on something else is noted here in one line.
It becomes a set-up when its turn comes, and its line then goes.

| Set up | Right answer | From |
| --- | --- | --- |
| Three to five sheets with small tilts that start through each other and fall on the floor, 36 random stacks | they come apart and lie on each other; today 5 of the 16 worst do not | the solver at real speed, 25 December 2026 |
| Two or three panels arranged in exactly one place, upright, that fall in a heap | they start a layer apart, and none goes through another | the Mirrored sleeve sample, 25 December 2026 |
| A hand pushes cloth hard through other cloth and lets go | the other cloth gives way, and none is through it afterwards; the pushed curtain asks a part of this | the owner, 22 December 2026 |
| A garment sewn on the avatar, looked at from the first moment | no skin shows through; today it can until every stitch is within 2 cm, 0.3 to 0.6 s | [known limits](known-limits.md) |
| Cloth sewn on a body and at rest, looked at for 5 s after its seams are shut | nothing moves it again: no jump in its speed when a part of the solver starts or stops | the owner, 22 December 2026 |
| A sleeve drawn along a sleeve on an arm, the one under it with wrinkles, not smooth | the outer one catches on the wrinkles: it comes along less easily than over a smooth one, and neither goes through the other | the owner, 22 December 2026 |
| How sharp the folds of a sleeve pushed up an arm are | cloth bends in rounds as wide as its stiffness asks; today it lies crumpled, and no answer asks for that | wrinkles, 22 December 2026 |
| A sleeve put on over one that hangs already, switched on in the same cloth as the program does it, its edges laid together | it ends over the other, and neither goes through the other; today the rating makes new cloth for the second one, and did not see that it tangled | the rating played through the program, 24 December 2026 |
| A sleeve of thin cloth a third wider than the sleeve sewn over it | it lies in folds inside, and goes through itself nowhere; today at about 85 places | the School uniform, 24 December 2026 |
| A strip on the floor, its two ends pushed together by 10 and 20 % | as many folds with 2 cm as with 1 cm particles; today two and one | wrinkles, 22 December 2026 |
| Wrinkles, whether they are right: a round cloth hung over a smaller disc (the Cusick drape test) | a stiffer fabric has fewer folds and a larger share of the ring in its shadow (the drape coefficient), to be held against values measured in a laboratory, still to be found; tried with a cloth of 30 cm on a disc of 18 cm and stiffness 5, today's folds are 3, 5 and 8 with 2, 1 and 0.5 cm particles | the owner, 22 December 2026 |
| Each of these with 2 cm and with 1 cm particles | as many folds with both | the owner, 22 December 2026 |
| A tube stretched by half on a cone and at rest, its triangles listed in another order | it stays at rest; today it climbs 0.5 to 4 cm, as the lengths are not worked out to the end | a line on draped cloth, 24 December 2026 |
| Cloth that starts folded in pleats on a gathered drape, layers 1.5 mm apart | the layers slide out and none goes through another; today about 95 places do in a small plain skirt, by the mean of twelve | pleats on draped cloth, 24 December 2026 |
| A tube at rest on a cone, made anew with the same points and triangles, the triangles listed in another order | it stays where it hangs; today it settles 0.5 to 2.3 cm away, by the order alone (fifteen orders, 6 of them over 1 cm) | a line across a draped tube, 24 December 2026 |
| Clean topology: the mesh of a sewn garment, where three and four panels meet too, as another program reads it | one point where seams meet, no gap, no edge on more than two faces, no face without area, triangles near equal | the owner, 22 December 2026 |
| Two halves that start up to 7 cm inside an arm and are sewn there, on arms of 1.5, 3 and 5 cm | they come out whole; today 5 of 18 stay caught with a corner on the arm's other side | planes against the avatar, 22 December 2026 |
| A sheet that starts crumpled through itself, held at its upper edge | it hangs down with no cloth through cloth; today 1 of 24 particle distances ends so. Where the line along which it crosses itself ends in a fold, no part of the sheet is the one on the wrong side | crossed cloth, 24 December 2026 |
| A round tube whose hem is turned up by a crease of 180 degrees from hanging straight | the hem lies on the outside all round; today it jams and crumples in the first tenth of a second, as cloth that turns over all round at once would have to get nearly twice as long round on the way | crossed cloth, 24 December 2026 |
| The same tube with its hem laid up already, 4 cm narrower at the hem than at the top | the hem stays outside and the tube lies in small folds under it; today 9 of 24 particle distances | crossed cloth, 24 December 2026 |
| A sheet of two halves, sewn side by side, that sinks in a heap under a heavy one, its folds aslant to the seam | no cloth through cloth; today 1 of 24 particle distances from 1.9 to 2.6 cm, and 3 with a sheet of one piece | cloth beside a seam, 26 December 2026 |
| A skirt of a front and a back over a cone, sewn at both sides | the seams run straight down to the hem; today a corner stays flipped through the other panel's at 6 of 192 starts. Cloth near the seam that is kept apart holds it there: with no contact after 0.3 seconds all turn back | cloth beside a seam, 27 December 2026 |
| A shirt laid into a trunk with arms | sewn round it, with nothing through itself; the trouser leg that starts in a thigh asks a part of this | cloth out of the body, 25 December 2026 |
| A sheet of 0.5 mm on one of 0.5 mm, with a sheet of 4 mm elsewhere in the scene | the thin two lie as near as they are thin; tried, the thick sheet makes no difference today | layering, 22 December 2026 |
| A collar on a flat round neckline held still in the air: a stand 3 cm high, a leaf folded down over it by 170 degrees, and the neckline's two halves starting 20 cm in front of it and behind | the leaf lies outside the stand, neither through the other; sewn by itself the collar does so, sewn at the same time as the shirt it keeps about 9 places through itself | the uniform's collar, 23 December 2026 |
| A sheet pulled up into the wedge between two arms that lean together, where the gap gets narrower than 6 mm | its upper edge comes to rest in the gap; in the avatar's armpits one particle goes to and fro between the two skins at up to 3 cm/s, for good, though each keeps half of the gap (decision 0143) | the T-shirt samples, 25 December 2026 |
| Cloth that starts inside a body, and how fast it is when it comes out | it comes out calmly and does not leap; pushed out in one step the five set-ups that start inside a body still have all points, and only a test of the solver sees it | cloth out of the body, 25 December 2026 |
| A sheet laid 2, 4 and 8 cm deep in a ball, alone and with another sheet on it | it lies on the ball within half a second and never leaps off it, and the two do not go through each other | cloth against the body, 23 December 2026 |
| Two sheets draped on a ball, one on the other, both moved 2 cm into it at once | the upper one still lies on the lower; today they end through each other in half of the runs, as before | the review of cloth against the body, 23 December 2026 |
| A hung sheet with an arm right through it, 1, 2 and 3 cm from its side edge, arms of 4, 6 and 8 cm | it comes off the arm and hangs as long as it was cut | cloth against the body, 23 December 2026 |
| A panel laid past the middle of an arm, on the side of its back | it comes out on the side it belongs to; today on the nearest one, so a sleeve of two halves does not go round the arm | cloth against the body, 23 December 2026 |
| A sheet of 0.5 mm on one of 0.5 mm, with a sheet of 4 mm elsewhere in the scene | the thin two lie as near as they are thin | layering, 22 December 2026 |
| A round tube that starts squeezed into 1.6 times less width than its cloth has, as a gathered skirt given more cloth while it is draped | it springs out in folds, and none of it goes through itself; today a skirt does so in about 200 places | a panel changed while draped, 23 December 2026 |
| The hem of a stiff jacket rests over a pleated skirt | the hem lies on the pleats, neither goes through the other, and the pleats keep their folds | the owner's outfit, 22 December 2026 |
| A pleated piece sewn under a flat band with room behind it, and with a body close behind it | the pleats' tops lie behind the band and nowhere come through it; `crossings` does not count that, `lapped` in the cloth probe does, and no set-up has such a seam today | the exported mesh, 24 December 2026 |
| A jacket's sleeve sewn over a shirt's that is much wider than it (50 cm round under 40) | the shirt lies folded inside, with no cloth through cloth; today it goes inside, but crumples through itself there | cloth of one garment through another, 23 December 2026 |
| A tight waistband sewn over a loose shirt, and a hand that then pulls the shirt out of it | the shirt hangs over the band and nothing pushes it back under | cloth of one garment through another, 23 December 2026 |
| A hand that draws a sheet over cloth at 300 cm/s stops at once, holds it for half a second and lets go, with 16 particle distances from 1.6 to 2.35 cm | the sheet swings on and lies on the other; today some end with a corner of what is under the hand through it | the hand, 23 December 2026 |
| A sheet on a slope of 17 degrees of cloth, for 10 s | friction holds up to 19.3 degrees, so it stays; today it creeps 0.7 to 1.9 mm | weak spots, 23 December 2026 |
| A box with sharp edges under a sheet | no edge shows through; today 13 triangles do with 2 cm particles and 2 with 1 cm | weak spots, 23 December 2026 |
| A sheet hung between two arms 4 mm apart | it hangs still in the middle of the gap, where cloth keeps half of the gap off both arms (decision 0143) | the review of the weak spots, 23 December 2026 |
| A strip cut on the bias and pulled 20 % longer | its threads turn and hardly stretch, so it narrows from 10 to 7.5 cm; today to 7.7 and 8.1 cm | weak spots, 23 December 2026 |
| A strip with four knife pleats of 180 degrees sewn to a band held still, pleats 2, 3 and 4 cm deep, with the pleat's inner fold also cut and sewn with a fold of 180 | no cloth through cloth, and it hangs still; today the cut one fails at 4 of 40 particle distances, pleats 2 cm deep at 22 | the pleated skirt, 24 December 2026 |
| Two pleated panels and the two ends of their band meeting at one corner, a pleat's inner fold lying under the next panel there, at 24 particle distances | no cloth through cloth and every seam shut within 1.5 s; a solver test asks this at six distances | the pleated skirt, 25 December 2026 |
| A light sheet stood on its edge that sinks in a heap under a heavy one, at 24 particle distances from 1.9 to 2.6 cm | no triangle goes through one beside it; a solver test asks this at five distances | cloth in a heap, 24 December 2026 |
| A facing sewn to a neckline that goes over the shoulders, with a fold of 180 degrees | it lies flat on the inside all round; today a corner at one shoulder comes through the front. Round a hole in a level sheet it lies right | common garments, 24 December 2026 |
| A placket: a strip and the shirt's other front sewn to one edge of the front, on a chest | the strip lies over the front below it; today it goes partly through. On a hanging sheet and on a ball it lies right | common garments, 24 December 2026 |
| A tube that is wide at one side only, with a belt sewn shut over it | the belt lies outside, and the wide side lies in folds that do not go through each other | common garments, 24 December 2026 |
| A strip sewn along the edge of one of two sheets that are sewn together over a ball, starting on the other sheet, its particles half as far apart as the sheet's | it lies flat on the other sheet. As a placket on a shirt it goes through, and with particles as far apart as the shirt's at half of 12 sizes | common garments, 24 December 2026 |
| A flat panel sewn into a closed end, as the toe of a sock or a mitten | it goes round the end; not to be asked before a panel can start bent two ways | common garments, 24 December 2026 |
| A sleeve put on over a draped one and laid partly through it, so that contact between the two decides | the outer sleeve lies on the inner. A set-up laid 1.5 cm off the arm was taken out: it had 100 points with contact between cloth switched off too, and with a narrower jacket nearly the same points with and without | faults put in on purpose, 24 December 2026 |
| A sheet of 20 cm held along its top, a corner led 28 to 100 cm away in a second and let go | it falls back and hangs at its own length; today it stays drawn out, still, at particles of 0.9 to 2 cm | the changelog of 0.3, 24 December 2026 |

## What it does not say

- It rates and never fails a build. What earns half of the points is a choice, not a measurement.
- Moving sheets are compared with the solver's own air drag, not with real air. Sheets that fall do so edge on, as real air hardly slows them so.
- The time of a step is that of the computer it ran on: compare runs of one computer only.
- Garments and repeated timings are not in it. On GitHub the time of a step is not rated at all, as its computers differ.
- The history on GitHub is of answers from there. A run of your own machine is compared with another of your own.
- The droop of a strip is compared with a beam that bends little; the strips droop up to a quarter of their length.
