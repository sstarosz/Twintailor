# Changelog

## 0.3.0 (in development)

Fabrics that fall as the real ones do, cloth that wraps the body at once and
keeps its garments in order, and a drape that stays while you change the
pattern.

![Four samples in 0.2.0 and in 0.3: the Circle skirt, the Pleated skirt, the
Fitted shirt, and the Fitted shirt and
trousers](https://github.com/sstarosz/Twintailor/blob/pictures/changelog-0.3/samples.png?raw=true)

Files saved by 0.2 open in 0.3. Files saved by 0.3 do not open in 0.2.

### New in short

- **Fabrics**: each panel is cut from a fabric with its own colours, weight,
  stiffness, stretch and friction. Five are ready to use.
- **A garment wraps the body at once**: all its seams are pulled shut together,
  most of them within half a second of cloth time after Play.
  ![The first second of the Fitted shirt after Play, 0.2.0 beside
  0.3](https://github.com/sstarosz/Twintailor/blob/pictures/changelog-0.3/first-second.gif?raw=true)
- **A jacket stays over the shirt**: the cloth knows which garment is worn over
  which, by where you laid them. A garment sewn over one that is draped already
  ends over it.
- **Freeze a panel**: drape a shirt, freeze it, and sew the skirt over it.
- **Change the pattern on the body**: draped cloth follows a wider or narrower
  panel instead of tearing.
- **School uniform sample**: a fitted shirt tucked into a flared pleated skirt,
  and a cropped jacket over both, in three fabrics.
  ![The School uniform from the front, the side and the
  back](https://github.com/sstarosz/Twintailor/blob/pictures/changelog-0.3/school-uniform.png?raw=true)

### Fabrics

- **A list of fabrics** in the Outliner: Cotton Poplin, Wool Suiting, Silk
  Satin, Classic Cotton Denim, Cotton Single Jersey, and your own. A fabric has
  a colour for its front and one for its back, the same in 3D and on the table.
  ![The Pleated skirt sample, navy with one red pleat, and its two fabrics in the
  Outliner](https://github.com/sstarosz/Twintailor/blob/pictures/508/fabrics.png?raw=true)
- **Fabrics fall differently**: weight, thickness, stiffness and friction are
  numbers in the units textile laboratories use.
  ![A T-shirt in each of the five ready
  fabrics](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-physics/t-shirt.png?raw=true)
- **Stiffness along warp and weft**: denim falls in other folds one way than the
  other.
  ![A round cloth over a plate in wool and denim, before and
  after](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-bending/drape.png?raw=true)
- **Stretch and grain**: a fabric stretches along its warp, its weft and on the
  bias. Each panel has a grain that says which way the warp runs. View > Grain
  on the table shows it as an arrow to turn.
  ![The collar of the Fitted shirt and trousers sample with its grain
  arrow](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-stretch/grain.png?raw=true)
- **Damping**: a number for how fast a fabric stops swinging, so a garment comes
  to rest sooner.
  ![How fast the Flared pleated skirt moves in each of the five ready fabrics,
  before and after](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-damping/speed.png?raw=true)

### Folds, pleats and seams

- **A fold turns as far as its angle says**, at a seam and at a crease: 90
  degrees is a right angle, where it stopped at 62 before.
- **Pleats pressed shut, or nearly, no longer go through themselves** at their
  folds. The red pleat of the Pleated skirt sample is pressed as the other pleats
  are, 140 degrees, and no longer comes through the skirt beside it.
- **A pleat beside a side seam is sewn to its band whole**: the part of it that
  lies under the next panel hung loose, came through that panel at the corner and
  could keep the seams there from shutting.
- **A hem can be turned up with a crease**, on a leg or a sleeve too. Before, the
  side seam tore the cloth.
- **A closed seam bends as the cloth beside it**, where it made a ridge before.
- **A closed seam is one line**: its two sides are exactly together, and they
  stay shut when you pull hard beside them.

### Cloth

- **No more small holes where the skin came through** at the tips of the
  shoulders and the breasts, once the seams are shut.
  ![Three samples, before and after](https://github.com/sstarosz/Twintailor/blob/pictures/avatar-planes/before-after.png?raw=true)
- **Cloth that starts partly inside the avatar comes out calmly**, comes to rest
  in narrow places such as the armpits, and an armhole no longer stays caught
  behind the arm.
- **Cloth that starts deep inside the body comes out by the nearest way**: more
  than 4 cm in, it climbed up inside the body first, and a shirt or a trouser leg
  came out crumpled through itself.
- **Cloth in a heap no longer goes through itself**, and layers that touch come
  to rest instead of shaking.
- **Cloth falls and slides as fast as it should**: near other cloth it went no
  faster than about 1 m a second. Pulled in 3D it follows the pointer evenly,
  without jerks.
- **A sleeve sewn over or under another lies smooth within a second or two**, where
  it lay crumpled through itself.
- **Cloth is as stiff as its fabric says**: it was up to a third too stiff, and now
  droops and folds more softly.
- **Pleats hang still**, thick and tightly folded ones too.
- **Panels arranged in one place** start a layer apart, and no longer fall through
  each other. Sheets that start through each other come apart more often.
- **A lining stays inside its skirt** nearly everywhere, where it came out through
  the folds in many places.
- **A waistband stays up while it is sewn**: it could fold over on its way to the
  body and lie caught under the skirt.
- **A piece sewn beside another is no longer pulled through it**.
- **Cloth that is through other cloth finds its way back**: where one piece hangs
  or lies through another from side to side, its smaller part goes back to its own
  side. Before, only a corner or a bulge did.
- **Cloth has its weight from the first moment**: a loose piece falls at once, and
  a garment as soon as it is sewn. It hung in the air until the last seam was
  shut.
- **Each garment is sewn by itself**: one that is sewn already no longer moves
  when a seam of another is given up.
- **Friction is what the fabric's number says**: cloth slides on a body and on
  other cloth as it should. On other cloth it only crept before.
- **Layers lie nearer each other**: as far apart as those two fabrics are thick,
  and half a millimetre.
- **Faster while it is sewn**: a step of the Fitted shirt and trousers, or of the
  Pleated skirt, takes a little more than half the time it took in 0.2.0. A light
  garment that is sewn already, such as the T-shirt, takes about 40 % longer than
  before (measured on Linux).
- **Large pieces of cloth move about twice as fast**.
- **Fine cloth starts at once**: its first step is worked out while you work on
  the pattern. With particles 0.5 cm apart the School uniform moves 0.03 seconds
  after Play, where it took 3.8 before that. Change something
  meanwhile, and what was being made ready is left at once.
- **Fine cloth is faster**: at 0.5 cm a step of the School uniform takes about a
  sixth of the time, and a third of the memory, of what it took before.
- **A step asks for next to no new memory once the cloth moves**: cloth that folds
  up, a hand that pulls and a garment being sewn did, tens of megabytes at a time
  with fine cloth. It falls the same.

### Working with the drape

- **Freeze a panel** with the snowflake on its row in the Outliner, or Shift+F
  for the selected panels. It keeps still while other cloth rests on it, also
  when a panel sewn to it is changed. In 3D it is pale blue.
  ![The School uniform's shirt draped and frozen, then its skirt sewn over
  it](https://github.com/sstarosz/Twintailor/blob/pictures/freeze-a-panel/freeze.png?raw=true)
- **Draped cloth follows a wider or narrower panel**: its seams and pleats stay
  where they hang, and the new cloth spreads between them. A fuller skirt was
  left torn and tangled before.
  ![Three skirts made wider while draped, before and
  after](https://github.com/sstarosz/Twintailor/blob/pictures/drape-follows/before-after.png?raw=true)
- **A panel switched on over draped cloth is worn over it**, also in a file just
  opened.
- **A skirt made longer no longer starts through itself** beside its side seams.
- **Pleats folded into draped cloth are laid on it folded**. Some still go
  through each other.
- **Play right after a change** waits for that change, so the drape no longer
  depends on how fast the computer is.
- **A project opens with its cloth as it hung**: played on, a draped garment stays
  where it was, also after undo and redo. Before, a tight skirt slipped and a
  loose one could jump. Project files are about two fifths larger.
- **Cloth is pulled only while it plays**: paused, Select (Q) selects and nothing
  moves.

### The window

- **Particle distance for several panels**: select them and set Particles >
  Distance once. Where they differ, the field shows the range and a dot for each
  number: click a dot to give it to all. Grain and Worn > Order work the same way.
  ![The particle distance of a T-shirt's four panels, 1 to 2 cm, with a dot for each distance in
  use](https://github.com/sstarosz/Twintailor/blob/pictures/particle-distance/several-panels.png?raw=true)
- **View > Body wireframe** draws the avatar's triangles over it in 3D.
  ![The avatar with its triangles](https://github.com/sstarosz/Twintailor/blob/pictures/avatar-planes/body-wireframe.png?raw=true)
- **The Outliner's buttons light up** under the pointer.
- **One solver**: "Particles (old)" and the list it was in, under Simulation, are
  gone.
- **A parameter in use can be removed**: the program closed when a layer was
  shown whose width, say, was that parameter and nothing else. The layer now
  shows `<removed>` there, and takes another value.

### Export

- **Export OBJ joins closed seams**: the two sides of a seam share their points
  in other programs too. A pleated edge stays apart from its waistband.

### Samples

- **The Circle skirt and the Waistband and skirt hang from the waist**. They fell
  to the floor.
- **The shirts have a collar cut as a collar is**: its stand is curved and as long
  as the neckline. It is stiffer than the shirt, so it rolls over smoothly.
- **A mirrored copy of a trouser leg** goes round the other leg. It could land
  flat in front of the body.
- The Pleated skirt is navy with one red pleat, and the Fitted shirt and trousers
  is a poplin shirt over denim trousers.

### Behind the program

- **The cloth is rated on physics**: 126 small set-ups with a known right answer.
  Of 100 points 0.2.0 gets 62, and 0.3 had 81 on 24 December. Every change of the
  cloth is rated before it goes in.
- **`twintailor-cli`**, a program for the terminal beside the one with the window.
  For now it says its version: `twintailor-cli --version`.
- **The version says more**, there and in Help > About: how many commits it is
  after the last release, and when it was built.
- **It builds on Linux too**, and GitHub builds and tests it there. The download
  is for Windows only.
- **Known limits, issues and this list are sorted by module**, such as Fabrics or
  Seams.
- **Projects that showed a fault are kept** and played again by the tests.

### Not in yet

> **Draft: remove this part before the release.** These two pull requests are
> open. Nothing below is in the program. When one is merged, its lines move up.

- **[566](https://github.com/sstarosz/Twintailor/pull/566)**: cloth falls and
  slides at its real speed close to other cloth, follows the pointer evenly, and is
  as hard to bend as its fabric says. A step takes longer.
- **[574](https://github.com/sstarosz/Twintailor/pull/574)**: damping works the
  same with fine and coarse particles. It waits for 566.

### Known limits

- No pins, and a panel is still placed on the body by hand.
- Fine particles and thick fabrics make the cloth slow.
- Cloth can still go through cloth beside a seam that is pulled tight, and at the
  waistband of the pleated skirts.
- In some drapes a part of the shirt samples' collar goes through the shirt or
  through itself.
- A small piece held along one edge and pulled very far can stay drawn out in the
  air. Reset brings it back.
- A garment is sewn shut where it would open: no zips or buttons.
- A line inside a panel cannot be sewn to.
- The exported OBJ is the cloth alone: no thickness, no seam allowance, no
  materials.

All of them: <https://github.com/sstarosz/Twintailor/blob/main/docs/known-limits.md>

## 0.2.0

Drafting on the table: darts, pleats, creases, curved lines, and seams sewn
where you click. A cloth that stays draped while you work, and keeps its layers
apart.

### Start

Windows 10 or 11 (x64) and a graphics card with a Vulkan 1.1 driver. Unpack
the zip (right-click, Extract All) and open `twintailor.exe` in it. There is no
installer. You do not need the zip whose name ends in `-symbols`: it is for
finding the cause of a crash.

The program is not signed, so Windows warns about an unknown publisher:
"Windows protected your PC". Choose "More info", then "Run anyway".

Files saved by 0.1 open in 0.2. Files saved by 0.2 do not open in 0.1.

### Drafting on the table

- **Darts**: a V into an edge, with straight, concave or convex legs, sewn shut,
  and a diamond inside a panel with two tips.
- **Pleats**: knife, box and inverted box pleats along a straight edge, stitched
  down as far as you say, and pleats on the inner edge of a ring that fan out.
- **Creases**: a line the cloth is pressed along, with an angle and a hold. A
  seam can fold the cloth too.
- **Lines** between any two places of a panel, straight or curved. Their ends
  are dragged onto a corner or an edge, and they follow corners that move.
- **Points and curves**: a point is one layer, measured in cm or as a share of
  its edge. Curve bends an edge into an arc, Free curve gives it two handles.
- **Modes** for panels, corners, edges and seams: each is selected, dragged and
  deleted where it lies.
- **Cards and numbers on the table**: a shape, a dart, a pleat or a seam shows
  its numbers where it acts. A number is typed or pulled sideways.
- **Halves and copies**: split a mirrored panel into a half and its mirrored
  instance, draft an instance further or keep it an exact copy. Copies come sewn
  as their originals.
- **Layers** can be named, and pointing at one lights what it does on the table.
  A refused change says why beside the field or by the pointer.

### Measurements and parameters

- **Measure the body** round or along the skin with a click, and use the length
  in formulas by its name. The tapes are drawn on the body.
- **An edge's length can be named** and changed as that name. Every edge shows
  its length.
- **A parameter is a length or a share**, can be duplicated, and says how many
  fields use it.

### Sewing

- Sew edge to edge, several edges to several, or part of an edge, and choose
  which way a seam runs. Seams are seen, changed, switched off and deleted on the
  table.
- A seam follows its edge across a split, and a point put on the edge leaves it
  whole.
- A seam whose sides differ in length is orange and says by how much.

### Cloth

- **Layers stay apart by the thickness of the fabric**, which is a number of its
  own. A new solver keeps cloth from cloth by its triangles; the old one is
  still in the list under Simulation.
- **A change pauses the cloth**, and draped cloth is not disturbed by it. Reset
  can take the selected panels only.
- Particles are spread evenly, and flat cloth is as hard to bend as its fabric.
- **Wear order**: says which cloth starts outside, as a jacket over a shirt.
- Select pulls the paused cloth. The ground can be switched off.

### The window

- The Outliner lists the measurements with the panels and seams, with an eye for
  each. H hides the selected panels and Shift+H deactivates them.
- F frames what is selected. View > Developer shows what each part of a cloth
  step costs.
- Six new samples: a T-shirt with sleeves, thigh-high stockings, a pleated
  skirt, a fitted shirt with a collar, alone and over trousers, and a flared
  pleated skirt. The trousers fit round the hips and have a waistband and darts.

### Safer

- Running out of memory, a file cut short and a power cut during a save no
  longer lose work, and an outline that would cross itself is refused.

### Known limits

- One fabric for everything: only its thickness can be set. No pins.
- A thick fabric or particles finer than 2 cm make the cloth slow, and cloth can
  still go through cloth beside a seam that is pulled tight.
- Cloth worn over other cloth is put in order only where it starts. While it
  drapes, a jacket pulled hard can still go through a shirt.
- A garment is sewn shut where it would open: no zips or buttons.
- The fitted shirt does not drape well at every size, and its collar can end
  rolled after a change of its numbers.
- A line inside a panel cannot be sewn to.
- The exported OBJ is the cloth alone: no thickness, no seam allowance, no
  materials.

All of them: <https://github.com/sstarosz/Twintailor/blob/main/docs/known-limits.md>

## 0.1.0

The first release of Twintailor: a pattern CAD for clothing in which nothing
is baked in. Draw a pattern, sew it, drape it on your own character, change any
measurement while it hangs, and take it into Blender or Maya.

### Start

Windows 10 or 11 (x64) and a graphics card with a Vulkan 1.1 driver. Unpack
the zip (right-click, Extract All) and open `twintailor.exe` in it. There is no
installer. You do not need the zip whose name ends in `-symbols`: it is for
finding the cause of a crash.

The program is not signed, so Windows warns about an unknown publisher:
"Windows protected your PC". Choose "More info", then "Run anyway".

A first garment, step by step:
<https://github.com/sstarosz/Twintailor#a-first-garment-trousers>

### What it does

- **Patterns on a table**: rectangles, circles, rings, added points, curves,
  internal lines, cuts and splits, mirrors, and the length of any edge.
  Every step stays a layer you can change or switch off.
- **Parameters and formulas** (`waist / 4 + ease`): change a measurement and
  every panel, copy, instance and seam that depends on it follows.
- **Seams** between edges, and instances that come sewn, so a second leg or
  sleeve follows the first.
- **3D**: panels placed around an avatar read from an OBJ file (in mm, cm, m
  or inches, scaled to the height you want, with any axis up, and shown as you
  choose), and a cloth simulation that stays draped while you edit the pattern.
  Pull the cloth, move panels with gizmos as in Maya, make the body
  see-through.
- **Undo** takes back every change of the pattern, and also a pull of the cloth
  or a Reset of it: the drape comes back as it hung. Escape during a drag takes
  the drag back.
- **Files**: one file holds the whole scene, the avatar and the drape
  included. You are asked before unsaved work is lost. Files saved by 0.1 open
  in every later version.
- **After a crash**: unsaved work is copied after every change, and the next
  start offers the copy. After an error it cannot go on from, the program
  copies your work, says so and closes.
- **Crash reports**: after a run that did not close properly, the program keeps
  a report in `%LOCALAPPDATA%\Twintailor\crash-reports`, with the last things
  it did, the pattern as last copied and, for some crashes, a dump. The report
  stays on your computer: nothing is sent. It holds your work, and a dump may
  hold your user name too, so look before you share one.
- **Export OBJ**: the garment as it hangs, in the units and axes of the
  avatar's file, one group per panel, with the pattern as UVs.
- Eight sample garments (File > Samples), from a skirt to a T-shirt with
  trousers.

### Known limits

- The undo history is not saved in the file and does not come back after a
  crash, and nor does the motion of cloth that was playing or being pulled.
- Undo keeps the drape of the last 64 steps. Reset drops the whole cloth, not
  one panel's.
- The avatar must be one closed surface. One of millions of triangles makes
  the pattern's file large (80 MB and more).
- One fabric for everything. No pins.
- Seams join whole edges, one to one. There are no darts or pleats.
- Cloth keeps clear of cloth by about 1 cm, and cloth pulled open or moving
  very fast can slip through.
- Pieces that do not fit mostly stretch until the seam closes, so not every
  misfit is reported.
- The exported OBJ is the cloth alone: no thickness, no seam allowance, no
  materials.
- A seam is chosen by its row in the Outliner, not on the table or in 3D.
- Without a Vulkan driver the table works, and the 3D view says what is
  missing.

All of them: <https://github.com/sstarosz/Twintailor/blob/main/docs/known-limits.md>
