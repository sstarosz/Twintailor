# The cloth's physics, test by test

`twintailor_cloth_physics` asks the solver questions with a known right answer, each on the smallest set-up that asks
it. No garment is in it: a collar that stands or a sleeve that tangles only shows that one of these is wrong.
Garments are looked at by the [smoke test](conventions.md#tests).

What each set-up asks, and what its right answer is, stands under its title on the page the program writes, with the properties of
the solver it tests. Each runs with 2 cm and with 1 cm between particles, as the answer must not change with them. All take about
9 minutes.

    cmake --build --preset x64-win-msvc2026-release --target twintailor_cloth_physics
    out\build\x64-win-msvc2026\tests\rating\Release\twintailor_cloth_physics.exe --name main --out out\physics\main

After a change, beside that run (`--only fold`, `turned`, `layers`, `over`, `slope`, `seam`, `sewn`, `stretch`, `stiffness`, `body`, `several`, `meeting`, `band`, `joined`, `wrinkles`, `fast`, `tangled` or `rest` runs one test):

    out\build\x64-win-msvc2026\tests\rating\Release\twintailor_cloth_physics.exe --name "my change" --out out\physics\mine --beside out\physics\main

`--twice` does every set-up two times and asks that both are the same to the last digit, which takes twice as long. Cloth that is lost in either run is not the same. Two of
the set-ups are always done twice.

`--sizes 1.90,1.92,1.94,1.96` runs the set-ups with these cm between particles in place of 2 and 1. Twenty-two set-ups end by
chance: a hair more between particles and the cloth goes another way, up to 95 points better or worse. The page says so under
their title, the program marks them (`ask(..., true)` in `ClothPhysics.cpp`). `--chance` runs the 17 of them
that are in the score. GitHub runs these at 16 sizes and compares the averages of both runs: such a set-up is worse when its
average fell by 10 points or more, and by more than twice the error left in it. A new set-up is measured the same way
before it is trusted, and gets a `true` in the list at the end of `ClothPhysics.cpp` if it moves by 20 points or more.

`--at-once 4` runs four set-ups at a time, a long one beside short ones, and gives the same answers sooner. They then
slow each other, so the time of a step is not rated: leave it out to measure speed.

Open `index.html` in the folder. On top are the score, how many tests are right (80 points or more), partly right and wrong (under
45), which are buttons that show only those, and an icon for each group. Below is a picture for each question, the lowest score
first. Its numbers are the points: a column for each version of the test, a row for each distance between particles. The versions
that are wrong are named in red. A picture opens all versions side by side, a number that one alone with all that was asked. The
table on the right chooses what plays. Under it are the numbers of the cloth that the solver gets, marked where the test is about
them. The right answer is drawn dashed, a hand is a ring, and cloth is dark grey where a particle is held still and violet along a crease; the line above the time is red where cloth goes through cloth.
`results.csv` has every number.

Beside an earlier run it also says what to do, and opens with what became worse and what became better:

| It says | When |
| --- | --- |
| Investigate | a set-up ends at least 10 points lower over all its answers, and does not end by chance |
| Have a look | a set-up's answer lost at least 5 points |
| Safe | none of these. Set-ups that differ by chance alone are counted beside it |

Cloth is drawn as thick as its fabric is, so the gap seen between two layers is the gap there is. A rim along a seam means that it
is open.

A crossing is a pair of triangles of which one goes through the other, though no seam joins them. They are red on the
cloth, and the line where they cross is drawn over all.

An answer's points are 100 × 0.5^(how far off / what earns half): twice as far off is a quarter, and far off is 0. In Score 5.0 a set-up is as right as its worst answer. An answer that should be 0 (cloth through
cloth, an open seam, cloth that still moves) counts only when it is failed: cloth that fell away has none of these faults either. A set-up that asks nothing else has 100 while none is failed. All groups weigh the same. Where a place of the cloth stops being a number, the cloth is lost and the
set-up has 0 points. Only how a set-up ends counts: crossings while pieces are being sewn are listed and do not lower it.

### Adding a set-up


- Set-ups that ask for what the program does not do yet are "Next milestone": `.nextMilestone` of the set-up. They have a score
  of their own and count in no other.
- A right answer is worked out from the equation of the physics, never from what a solver gave, and never from the
  solver's own steps.
- A set-up always runs the whole solver, never a part of it alone. A group has at least three tests.
- The page works nothing out: it shows what the program wrote.
- A set-up names its group in `.group`, one of the list `groups` there. A set-up is renamed only when its shape changes, as
  its history goes by its name.
- Its `.title` puts it beside those that ask the same question, and its `.label` tells it from them. The page shows what the program
  gives it and files nothing itself.
- `added` has the day and time, the same for all of one pull request.

## On GitHub

The workflow [Cloth physics](../.github/workflows/rating.yml) runs all tests:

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
| Two sheets sewn together over a fold of a third that stands between their edges, 1 to 4 cm high, loose and held | loose, it is pressed down and the seam shuts over it; held, the edges climb over it; nothing goes through it, and all comes to rest | belts sewn over a loose tube, 2 January 2027 |
| The same with so little free cloth that the edges cannot meet over the fold, and then more | the edges lie still on both sides of the fold, and shut once they reach | belts sewn over a loose tube, 2 January 2027 |
| The same held fold, from 32 starts, and how much energy the two sheets have on the way | never more than their weight and the pull of the seam along half its thread give them: no edge flies off the fold | belts and sleeves together, 2 January 2027 |
| A belt sewn over a tube 1.3 and 1.5 times as wide, from 32 starts that differ by a ten-thousandth | it shuts and all lies still in every one; today a fold of the tube goes on moving in 4 of 60, and 1 stays open | belts sewn over a loose tube, 2 January 2027 |
| A strip is stuck through the middle of a hung sheet, a longer part on one side | it comes out on the longer side and falls to the floor | the repair of crossed cloth, 1 January 2027 |
| Two sheets, each held at two opposite edges, go through each other | they cannot come apart: they lie still, hardly stretched | the repair of crossed cloth, 1 January 2027 |
| Those two, and beside them a sheet whose lower part is behind another with an arm in the way; then the arm is gone | the second comes apart as soon as it can; the first lies still all the time | each crossing by itself, 1 January 2027 |
| Three to five sheets with small tilts that start through each other and fall on the floor, 36 random stacks | they come apart and lie on each other; today 5 of the 16 worst do not | the solver at real speed, 25 December 2026 |
| Two or three panels arranged in exactly one place, upright, that fall in a heap | they start a layer apart, and none goes through another | the Mirrored sleeve sample, 25 December 2026 |
| A hand pushes cloth hard through other cloth and lets go | the other cloth gives way, and none is through it afterwards; the pushed curtain asks a part of this | the owner, 22 December 2026 |
| A garment sewn on the avatar, looked at from the first moment | no skin shows through; today it can until every stitch is within 2 cm, 0.3 to 0.6 s | [known limits](known-limits.md) |
| Cloth sewn on a body and at rest, looked at for 5 s after its seams are shut | nothing moves it again: no jump in its speed when a part of the solver starts or stops | the owner, 22 December 2026 |
| A strip over a round bar of cloth, one side hanging longer | it holds while the longer side weighs no more than a rope's would (e^(friction x angle), with the weight of what lies on the bar), and slides beyond | friction between cloths, 1 January 2027 |
| A tight band of knit cloth on a post | it holds where it is stretched by weight x radius / (friction x stiffness) or more, and slides below that | friction between cloths, 1 January 2027 |
| Strips of 1.25, 1.5 and 2 times a waistband, gathered onto it, with particles of 2, 1 and 0.5 cm | the band keeps its length within 2 %, the far edge keeps its own, and it comes to rest | gathers, 1 January 2027 |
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
| The same tube with its hem laid up already, 4 cm narrower at the hem than at the top | the hem stays outside and the tube lies in small folds under it; today 9 of 24 particle distances | crossed cloth, 24 December 2026 |
| A shirt laid into a trunk with arms | sewn round it, with nothing through itself; the trouser leg that starts in a thigh asks a part of this | cloth out of the body, 25 December 2026 |
| A sheet of 0.5 mm on one of 0.5 mm, with a sheet of 4 mm elsewhere in the scene | the thin two lie as near as they are thin; tried, the thick sheet makes no difference today | layering, 22 December 2026 |
| A collar on a flat round neckline held still in the air: a stand 3 cm high, a leaf folded down over it by 170 degrees, and the neckline's two halves starting 20 cm in front of it and behind | the leaf lies outside the stand, neither through the other; sewn by itself the collar does so, sewn at the same time as the shirt it keeps about 9 places through itself | the uniform's collar, 23 December 2026 |
| A sheet pulled up into the wedge between two arms that lean together, where the gap gets narrower than 6 mm | its upper edge comes to rest in the gap; in the avatar's armpits one particle goes to and fro between the two skins at up to 3 cm/s, for good, though each keeps half of the gap | the T-shirt samples, 25 December 2026 |
| Cloth that starts inside a body, and how fast it is when it comes out | it comes out calmly and does not leap; pushed out in one step the five set-ups that start inside a body still have all points, and only a test of the solver sees it | cloth out of the body, 25 December 2026 |
| A sheet laid 2, 4 and 8 cm deep in a ball, alone and with another sheet on it | it lies on the ball within half a second and never leaps off it, and the two do not go through each other | cloth against the body, 23 December 2026 |
| Two sheets draped on a ball, one on the other, both moved 2 cm into it at once | the upper one still lies on the lower; today they end through each other in half of the runs, as before | the review of cloth against the body, 23 December 2026 |
| A hung sheet with an arm right through it, 1, 2 and 3 cm from its side edge, arms of 4, 6 and 8 cm | it comes off the arm and hangs as long as it was cut | cloth against the body, 23 December 2026 |
| A panel laid past the middle of an arm, on the side of its back | it comes out on the side it belongs to; today on the nearest one, so a sleeve of two halves does not go round the arm | cloth against the body, 23 December 2026 |
| A round tube that starts squeezed into 1.6 times less width than its cloth has, as a gathered skirt given more cloth while it is draped | it springs out in folds, and none of it goes through itself; today a skirt does so in about 200 places | a panel changed while draped, 23 December 2026 |
| The hem of a stiff jacket rests over a pleated skirt | the hem lies on the pleats, neither goes through the other, and the pleats keep their folds | the owner's outfit, 22 December 2026 |
| A pleated piece sewn under a flat band with room behind it, and with a body close behind it | the pleats' tops lie behind the band and nowhere come through it; `crossings` does not count that, "through the layer sewn over it" of the smoke test does, and no set-up has such a seam today | the exported mesh, 24 December 2026 |
| A jacket's sleeve sewn over a shirt's that is much wider than it (50 cm round under 40) | the shirt lies folded inside, with no cloth through cloth; today it goes inside, but crumples through itself there | cloth of one garment through another, 23 December 2026 |
| A tight waistband sewn over a loose shirt, and a hand that then pulls the shirt out of it | the shirt hangs over the band and nothing pushes it back under | cloth of one garment through another, 23 December 2026 |
| A hand that draws a sheet over cloth at 300 cm/s stops at once, holds it for half a second and lets go, with 16 particle distances from 1.6 to 2.35 cm | the sheet swings on and lies on the other; today some end with a corner of what is under the hand through it | the hand, 23 December 2026 |
| A sheet on a slope of 17 degrees of cloth, for 10 s | friction holds up to 19.3 degrees, so it stays; today it creeps 0.7 to 1.9 mm | weak spots, 23 December 2026 |
| A box with sharp edges under a sheet | no edge shows through, at any place of a triangle; a solver test asks this with edges, rods and cones | weak spots, 23 December 2026 |
| A sheet thrown at 10 m/s at a lying wire 4 mm thick, with 2 and 1 cm between its particles | it wraps round the wire and none of the wire shows; today it stays halfway through at 2 cm | sharp edges of the body, 2 January 2027 |
| A sheet that starts flat 1.5 cm under the top of an upright plate 4 mm thick | it comes up over the edge and hangs; today it stays in the plate | sharp edges of the body, 2 January 2027 |
| A sheet hung between two arms 4 mm apart | it hangs still in the middle of the gap, where cloth keeps half of the gap off both arms | the review of the weak spots, 23 December 2026 |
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
| A tube sewn round an arm and a side that meet at a sharp angle, its lower corner drawn into the angle by its seams | no edge longer by more than 15 % once it rests; on the avatar's armpits up to 30 % | a test of a T-shirt that is gone, 27 December 2026 |
| A strip with creases of 180 degrees at its upper edge that open to 0 towards its lower one, sewn to a band held still | its folds lie shut at the band and fan out evenly below, and it hangs still | a test of a skirt that is gone, 27 December 2026 |
| A sheet slides down a slope that is rougher or smoother than itself, as the floor and as a body | the friction between two surfaces is the root of the one times the other | friction with the avatar, 1 January 2027 |
| Three layers hang between two arms, 8, 5 and 3 mm apart | they lie still in their order; today there are at most two in a set-up | cloth against the avatar, 1 January 2027 |
| Two layers start 1, 2, 4 and 7 cm in a ball | both come out, neither through the other | cloth against the avatar, 1 January 2027 |
| A sheet flies past a ball, 4 to 5 cm beside it, at 10 and 20 m/s | it goes on as if there were no ball | cloth against the avatar, 1 January 2027 |

## What it does not say

- It rates and never fails a build. What earns half of the points is a choice, not a measurement.
- A flat sheet in the air is compared with still air that pushes the same on all of it. Real air also turns and flutters a falling sheet; that is not asked.
- The time of a step is that of the computer it ran on: compare runs of one computer only.
- Garments and repeated timings are not in it. On GitHub the time of a step is not rated at all, as its computers differ.
- The history on GitHub is of answers from there. A run of your own machine is compared with another of your own.
- The droop of a strip is compared with a beam that bends little; the strips droop up to a quarter of their length.
