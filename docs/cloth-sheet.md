# The cloth sheet: looking at a change of the cloth

`twintailor_cloth_probe` drapes garments without the window and prints how
the cloth gets on. With `--sheet` it also writes a picture of every case and
one page, `sheet.html`, that shows them with their numbers; with `--beside`
the page has an earlier run next to it, case by case. A change of the cloth
is judged by that page: on every case, not on the one that was being fixed.

## How to compare a change with `main`

In VS Code, Terminal > Run Task has both steps: **Cloth sheet** on `main`
(name it `main`), then **Cloth sheet, beside another run** on the branch. Each
builds the probe, drapes the strips and the pleated skirt sample, and opens
the page. By hand:

Build the probe (once on each branch, in a Developer Prompt):

    cmake --build --preset x64-win-msvc2026-release --target twintailor_cloth_probe

On `main`, write the run to compare with:

    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_probe.exe strips 11 --seconds 10 --quiet --sheet out\sheets\main --name main

On the branch, build again and write its run beside that one:

    out\build\x64-win-msvc2026\tests\probes\Release\twintailor_cloth_probe.exe strips 11 --seconds 10 --quiet --sheet out\sheets\mine --name "my change" --beside out\sheets\main

Open `out\sheets\mine\sheet.html`. The sheets are under `out/`, which git
does not keep, so they stay when the branch changes.

## Before a program is handed over: the check of a minute

`twintailor_quick_check` looks for what is seen at a glance when the program is
opened: a waistband or a collar folded over, cloth through cloth, skin that
shows, cloth that does not come to rest, seams that close late, a slow step. It
is run on every change of the solver **before** the owner gets a program.
It took a minute and a half on four cores of a rented Linux machine.

    twintailor_quick_check out/check --name main                 (the program of main; kept until main changes)
    twintailor_quick_check out/check --name mine --beside main   (the program of the branch)

It drapes three samples: the Pleated skirt from 64 starts of half a second, the
T-shirt from 6 and the Fitted shirt from 4, whose cuff is then pulled up and let
go. The first start is the sample as it opens; the others have their particles
up to a fifth nearer together or further apart, because a fault often shows at a
few distances only. For each it writes one picture, `out/check/11.mine.png`,
with `main` above and the branch below, seen from the same place: as the sample
opens, the branch's worst start with a close-up of the fault, and `main`'s worst
start. The places are marked on the cloth, dimmed where something hides them.

**Look at every picture**, also where the words find nothing. The words say
where to look first:

- **WORSE**: more than `main`, and chance alone does that less than once in
  fifty times. Find out why before the program is handed over.
- **LOOK**: more than `main`, or not on `main` at all, but it may be chance.
  Look at the picture; ask more starts (`11 --starts 200`) if it matters.
- **seen**: it is there, on `main` as much.

Other garments are named by the sample's number or a file, with `--starts` and
`--seconds`: `twintailor_quick_check out/check 15 --starts 3 --name mine --beside main`
(the School uniform takes longer than all the others together, so it is not in
the usual set). `--kept` draws the pictures again without draping.

It is a preview on garments, not a judge of the solver: that is the
[physics rating](cloth-physics.md). A step's time is only a hint, since it is
measured once, on whatever machine this is ([benchmarks](benchmarks.md)).
A fold is looked for only along the sides of narrow pieces, under 10 cm; at their
ends, in a sleeve or in a skirt it is seen in the picture alone.
A collar counts as standing up only where it is turned back by less than about 45 degrees.

## What it drapes

- `strips`: pleated strips that hang from a band held still, with no body and
  no ground, so that a fold that goes wrong is the fold's own fault. Each is
  36 cm wide when pleated and 40 cm long, of six knife pleats 3 cm deep or six
  box pleats 2 cm deep, made by the Pleats layer and by a plain rectangle with a Crease of 180
  degrees on every fold line; one more has six inverted box pleats 1 cm deep.
- `drape`: a round cloth 60 cm across over a round plate 24 cm across that is
  held still, as laboratories measure drape. Its folds are free, so it shows
  what a fabric's numbers do.
- a sample's number (`11` is the pleated skirt), `all`, or a saved
  `.twintail` file, on the avatar.
- `--fabrics 1,2` cuts all panels from each of the ready fabrics, by its place
  in their list, one case each.
- `--grain 45` cuts all panels on the bias.
- `--particles 1,2`, `--thickness 1,3` and `--set name=a,b` give the same
  garment other particle distances, thicknesses and values of a parameter,
  one case each. `--help` lists everything.

## How to read a picture

The cloth from the front and from the back: its front is yellow, its back
blue, so cloth that shows its wrong side or pokes through is seen. Under them
are three level cuts through the cloth seen from above, the cloth's front
downwards: near the top, in the middle and near the bottom. A pleat shows
there as a Z. Each green bar is 10 cm long.

## The 3D view's pictures

Under that picture the page has the case as the program's 3D view draws it,
by the same renderer with no window: from the front, the side and the back,
and near its top from the front and from the back, where a garment is sewn to
its band. A click on one shows it in full. What only the 3D view shows is seen
there: the shading at a fold, a sharp crease, the cloth's back in blue where
it pokes through at a seam.

`--view yaw,pitch,from,to,closer` adds one more: degrees round the cloth (0 is
the front), degrees down on it, the part of the cloth's height shown from its
top (0) to its bottom (1), and how many times nearer the camera stands than
shows all of that part. `--view 60,35,0,0.25,2.5` looks closely at the waist
from the side.

These pictures need a graphics card. On a machine with none (the build
server) the probe says that they are left out, and the sheet is whole without
them. Each is about 2.4 MB: the files are written unpacked.

## The numbers

| Column | What it says |
| --- | --- |
| ms/step | how long a step of the cloth takes on average |
| fastest cm/s | how fast the fastest particle still moves at the end: near 0 is at rest |
| crossings | pairs of triangles that pass through each other; those with corners sewn together are passed over |
| lapped | such pairs passed over where a seam holds one layer under another, as a skirt's top under its waistband; layers that only touch are not counted |
| at start | the same as the cloth was arranged, before it moved |
| in body | particles inside the body |
| widest stitch cm | how far apart the two sides of the widest stitch are |
| stretch | the most stretched side of a triangle, over its flat length |
| folded % | how far the cloth is turned at its creases, of what they ask: near the top, in the middle, near the bottom |
| state | whether the seams have closed |

The probe checks nothing and fails nothing: the tests do that.
