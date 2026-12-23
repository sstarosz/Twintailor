# The cloth's physics, test by test

`twintailor_cloth_physics` asks the solver questions with a known right answer, each on the smallest set-up that asks
it. No garment is in it: a collar that stands or a sleeve that tangles only shows that one of these is wrong.
[Garments](cloth-sheet.md) are looked at afterwards.

| Test | Right answer |
| --- | --- |
| Two strips sewn with a fold of 45 to 180 degrees, and one sheet with a crease of as much | the angle that was asked for, the same at a seam as at a crease |
| A sheet with two knife pleats pressed 140 and 180 degrees, hung | it comes to rest with no cloth through cloth |
| Sheets lying on each other, a pile of five, a curtain pushed into another, a sheet drawn over itself, a sleeve that fits closely drawn along an arm that is bare or wears a sleeve already, slow and fast | as far apart as the fabric is thick, and never through each other |
| Cloth sewn over other cloth: a sheet drawn by its seams onto one in its way, so that they meet at 1, 2 and 3 m/s; a jacket's sleeve drawn shut over a shirt's that has 1 mm or 1 cm to spare, both at once; a sleeve sewn to an armhole and shut, on a bare arm and over a sleeve; a jacket's front and back sewn at the sides and the shoulders over a shirt's, all at once, on a post; a jacket's sleeve laid and sewn over a loose shirt's that hangs on the arm already, once so near the arm that it starts half inside it | the seams shut in time, no cloth is through other cloth afterwards, and what was laid outside is outside |
| A sheet on a slope, of a body and of cloth, with three numbers of friction | it slides only where the slope is steeper than its friction holds, and then as fast as the rest of its weight pulls it |
| A seam that lifts a hanging sheet, and a loose sheet that falls meanwhile | shut in time whatever hangs on it, and the loose sheet falls as any does |
| A heavy strip hanging by its own weight, along warp and weft | longer by what its fabric gives for that pull |
| A strip held along its middle | it droops on both sides as a beam of its stiffness does |
| A sheet on a ball and on an arm | never under the skin, 3 mm off it, and it stays where it lay |
| Next milestone: the arm then rises gently | the same, and the sheet rides along |
| A sheet over a tip of 1, 1.5 and 3 cm, as a shoulder or a breast has | no triangle of the cloth has skin showing through |
| Pieces with several seams: a square sewn on four sides, three in a row, a box, a tube sewn to itself and to a ring | all seams shut in the time one needs alone, and the cloth lies in the known shape and rests |
| Four pieces apart on the floor, all drawn to one middle at once | no hole, and the whole neither moves away nor turns |
| Four pieces with one middle, and a band across a seam that may fold, with particles and fabrics of one kind or two | no hole and no crossing where the corners meet |
| A stretched band round a post, straight and narrowing | it holds or slips as its friction says |

Each runs with 2 cm and 1 cm between particles, as the answer must not change with them. All take about 6 minutes.

    cmake --build --preset x64-win-msvc2026-release --target twintailor_cloth_physics
    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_physics.exe --name main --out out\physics\main

After a change, beside that run (`--only fold`, `layers`, `over`, `slope`, `seam`, `stretch`, `stiffness`, `body`, `several`, `meeting` or `band` runs one test):

    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_physics.exe --name "my change" --out out\physics\mine --beside out\physics\main

`--at-once 4` runs four set-ups at a time, a long one beside short ones, and gives the same answers sooner. They then
slow each other, so the time of a step is not rated: leave it out to measure speed.

Open `index.html` in the folder. Summary says at once what to do, whichever score is shown:

| It says | When |
| --- | --- |
| Investigate | a set-up ends at least 10 points lower, over all its answers and without the time |
| Have a look | a set-up ends a little worse: an answer lost at least 5 points |
| Right, but slower | none ends worse, but one in twenty takes a quarter longer, or most take over 1.15 times as long |
| Safe | none of these |

Below it are the set-ups to open. The list at the left holds the set-ups, those that became worse, better or slower than
the earlier run first; the arrow keys step through them and each plays beside it, with the right answer drawn dashed
and a ring where a hand holds the cloth. Time runs slower while the cloth moves fast. `results.csv` has every number.

Cloth is drawn as thick as its fabric is, half on each side of the triangles the solver moves, with a lighter rim, and the
line under the time says how thick. So the gap seen between two layers is the gap there is, and the dashed line of the
right answer runs through the middle of the cloth. Pieces joined by a seam that is shut are drawn as one cloth, with
no rim along the seam: a rim there means that the seam is open. A run from before its thickness was kept is drawn as thick as the run beside it.

Drag turns the view, the right or the middle button (or Shift) moves it, and the wheel zooms to the pointer. The buttons
above the view, and keys:

| Button | Key | Shows |
| --- | --- | --- |
| Action | F | where it happens in this test: the edge of a pile, the way of the hand, the middle where seams meet |
| Whole | A | all of the set-up |
| Front, Side, Top | 1, 2, 3 | the same place, seen straight on; once more goes back |

The choice stays for the next set-up. What each test frames is `action` in `physics.html`.

A crossing is a pair of triangles of which one goes through the other, though no seam joins them. They are red on the
cloth, and bars under the time show how many there are at each moment.

An answer's points are 100 / (1 + how far off / what earns half). From them the page works out a set-up's score, in one
of three ways, chosen above the list. Both can be read for any run, old or new, as a run keeps its answers and times:

- **2.1** is 2.0 with the [next milestone](#the-next-milestone) apart. GitHub uses it, without the time.
- **2.0** is the geometric mean of all answers, with the time of a step as a fifth of it, which earns half at 1/60 s.
  Each answer that gets better raises it, and a low one weighs more than a high one.
- **1.0** is the worst answer alone. It hides what became better beside it.

So a score of 2.0 is compared with 2.0 only: choose the same one for both.

### The next milestone

Set-ups that ask for what the program does not do yet have a group and a score of their own, "Next milestone". They
run and are shown as all others, and count in no other score and not in what Summary says. Today it holds the arm that
rises, as no body moves yet.

The list `next` in `physics.html` puts a set-up there, by its test and a part of its name. Take its line out and it
counts again. Older runs, and the history on GitHub, are grouped by the same list.

A computer with other work to do makes every step longer. Where the steps of one run take over 1.3 times as long nearly
everywhere, the page says so and leaves the time out of both scores.

The All list is grouped by test or by particle size, and sorted as asked: by score, change, time or name, or newest first, by the day a set-up was added (those from before 22 December 2026 have no day and come last). A set-up added since then says under its title, in one line, what happens in it and what should. "Collapse all"
leaves only the groups with their scores.

Only how a set-up ends counts: crossings while the pieces are being sewn are listed and do not lower
the points, as they may live for one step of 1/60 s and leave no trace.

## On GitHub

The workflow [Cloth physics](../.github/workflows/rating.yml) runs all tests
([decision 0123](decisions/0123-a-change-of-the-solver-is-rated-beside-main.md)):

- **On each merge to `main`**, but for one of documents alone. The answers are kept on the branch `ratings`, whose
  [page](https://github.com/sstarosz/Twintailor/tree/ratings) shows how each test has done over time.
- **On a pull request that changes `libs/sim/src` or `libs/sim/include`**, or this program. A comment says Safe, Have a
  look or Investigate, as the table above, and names what became worse. Its link opens the page of the branch beside
  `main`. The next push writes the comment anew.
- **On request**, for any branch: Actions > Cloth physics > Run workflow. An open pull request of the branch gets the comment.

It is compared with the newest rated `main` that the branch has in it. The pages and the films stay for 90 days; the
answers on `ratings` stay for good. The page there is a fifth of the size of the program's own: it shows the answers at
once and unpacks the film of a set-up when it is opened.

## Ideas for rating tests

A limit of the solver, or a case worth asking, that is met while working on something else is noted here in one line.
It becomes a set-up when its turn comes, and its line then goes.

| Set up | Right answer | From |
| --- | --- | --- |
| A sheet with 2 cm particles pulled over cloth at 50, 150 and 300 cm/s | it goes as fast as it is pulled, at each speed; reported to stop at about 108 cm/s, to be measured | layering, 22 December 2026 |
| A sheet falls 2 m, flat and on its edge, alone and with others a few mm apart | as fast as its weight and the air let it, and layers together no slower than one; reported to be at most about 3 m/s, and slower in layers, to be measured | layering, 22 December 2026 |
| A hand pushes cloth hard through other cloth and lets go | the other cloth gives way, and none is through it afterwards; the pushed curtain asks a part of this | the owner, 22 December 2026 |
| A garment sewn on the avatar, looked at from the first moment | no skin shows through; today it can until every stitch is within 2 cm, 0.3 to 0.6 s | [known limits](known-limits.md) |
| Cloth at rest on a body, looked at for 5 s after its seams are shut | nothing moves it again: no jump in its speed when a part of the solver starts or stops | the owner, 22 December 2026 |
| A sleeve drawn along a sleeve on an arm, the one under it with wrinkles, not smooth | the outer one catches on the wrinkles: it comes along less easily than over a smooth one, and neither goes through the other | the owner, 22 December 2026 |
| Wrinkles, whether cloth makes them: a flat sheet pushed together by 10 %, and a sleeve pushed up an arm | the sheet buckles and keeps its length, the sleeve folds into rings | the owner, 22 December 2026 |
| Wrinkles, whether they are right: a strip stretched at its two ends | as wide as Cerda and Mahadevan's formula says for its thickness and stretch, to be looked up | the owner, 22 December 2026 |
| Wrinkles, whether they are right: a round cloth hung over a smaller disc (the Cusick drape test) | a stiffer fabric has fewer folds and a larger share of the ring in its shadow (the drape coefficient) | the owner, 22 December 2026 |
| Each of these with 2 cm and with 1 cm particles | as many folds with both | the owner, 22 December 2026 |
| Clean topology: the mesh of a sewn garment, where three and four panels meet too, as another program reads it | one point where seams meet, no gap, no edge on more than two faces, no face without area, triangles near equal | the owner, 22 December 2026 |
| Two halves that start up to 7 cm inside an arm and are sewn there, on arms of 1.5, 3 and 5 cm | they come out whole; today 5 of 18 stay caught with a corner on the arm's other side | planes against the avatar, 22 December 2026 |
| A strip sewn to an edge half its length, as a ruffle is, and to one a third of it | the seam shuts, and the long side stands in waves that do not go through each other | the owner, 22 December 2026 |
| A sheet of 0.5 mm on one of 0.5 mm, with a sheet of 4 mm elsewhere in the scene | the thin two lie as near as they are thin | layering, 22 December 2026 |
| A tight band drawn shut over a loose sheet on a body, as a waistband over a tucked shirt | the band closes, the sheet stays under it, no crossings | the School uniform sample, 22 December 2026 |
| A sheet sewn by its left edge to its right one, dropped on the floor: a flat loop | two layers that lie apart; today they lie through each other | a test of the solver, 22 December 2026 |
| The hem of a stiff jacket rests over a pleated skirt | the hem lies on the pleats, neither goes through the other, and the pleats keep their folds | the owner's outfit, 22 December 2026 |
| A jacket's sleeve sewn over a shirt's that is much wider than it (50 cm round under 40) | the shirt lies folded inside, with no cloth through cloth; today it goes inside, but crumples through itself there | cloth of one garment through another, 23 December 2026 |
| A tight waistband sewn over a loose shirt, and a hand that then pulls the shirt out of it | the shirt hangs over the band and nothing pushes it back under | cloth of one garment through another, 23 December 2026 |

## What it does not say

- It rates and never fails a build. What earns half of the points is a choice, not a measurement.
- Moving sheets are compared with the solver's own air drag, not with real air.
- The time of a step is that of the computer it ran on: compare runs of one computer only.
- Garments and repeated timings are not in it. On GitHub the time of a step is not rated at all, as its computers differ.
- The history on GitHub is of answers from there. A run of your own machine is compared with another of your own.
- The droop of a strip is compared with a beam that bends little; the strips droop up to a quarter of their length.
