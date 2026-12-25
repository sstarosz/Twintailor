# Changelog

## 0.3.0 (in development)

- **Fabrics**: a list of fabrics in the Outliner, with five ready ones by name
  (Cotton Poplin, Wool Suiting, Silk Satin, Classic Cotton Denim, Cotton Single
  Jersey), and a fabric for each panel. Each has a colour for its front and its
  back, the same in 3D and on the table, and a thickness. The Pleated skirt
  sample is navy with one red pleat.
  ![The Pleated skirt sample, navy with one red pleat, and its two fabrics in the
  Outliner](https://github.com/sstarosz/Twintailor/blob/pictures/508/fabrics.png?raw=true)
- **Fabrics fall differently**: each has a weight, a stiffness and a friction
  beside its thickness, in the units textile laboratories use. The Fitted shirt
  and trousers sample has a poplin shirt over denim trousers.
  ![A T-shirt in each of the five ready
  fabrics](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-physics/t-shirt.png?raw=true)
- **Stretch and grain**: a fabric stretches along its warp, its weft and on the
  bias, each a number of its own, and each panel has a grain that says which way
  the warp runs. View > Grain on the table shows it as an arrow to turn.
  ![The collar of the Fitted shirt and trousers sample with its grain
  arrow](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-stretch/grain.png?raw=true)
- **Damping**: a fabric has a number for how fast it stops swinging by itself, so
  a garment comes to rest sooner, a denim one most of all.
  ![How fast the Flared pleated skirt moves in each of the five ready fabrics,
  before and after](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-damping/speed.png?raw=true)
- **A fold turns as far as its angle says**, at a seam and at a crease: 90 degrees is a right angle, where it
  stopped at 62 before. Pleats of 180 degrees now lie flat; the pleated samples have 140.
- **Cloth falls and slides as fast as it should**: near other cloth it went no faster than about 1 m a second, and
  loose cloth fell no faster than 2 to 3. Pulled in 3D it follows the pointer evenly, without jerks.
- **A fabric stiff one way and soft the other** hangs over an edge as far as its softer way says.
- **A sleeve worn under one that is sewn on lies smooth within a second.** It lay crumpled through itself for two
  to three.
- **A piece sewn beside another is no longer pulled through it**: it was taken to be worn over it.
- **A skirt made longer no longer starts through itself**: beside a side seam the new cloth of the front could lie through that
  of the back.
- **A hem can be turned up with a crease**: the side seam of a leg or a sleeve joins the turned up part to the turned up part.
  Before, it joined it to the leg and tore the cloth.
- **Pleats pressed flat no longer jump**: where cloth touched something held still, one corner of it could be thrown up
  to 24 cm. The pleats went through themselves, and at times the whole cloth broke down.
- **A waistband stays up while it is sewn**: it could fold over on its way to the body and lie caught under the skirt.
- **A lining stays inside its skirt** where both are gathered to one waistband: it came out through the folds in many places,
  now in few.
- **Large pieces of cloth move about twice as fast**: the parts of a panel that lie side by side now also lie side by side in
  the computer's memory.
- **Cloth pulled very far by hand comes back**: a corner of finely divided cloth pulled a metre away could make the whole
  drape break down, so that it was lost.
- **A garment no longer drops a little about a second after it is sewn**: a waistband stays where it came to lie.
- **A line, a point or a cut on draped cloth leaves the cloth where it hangs**: a line from side to side of a draped skirt threw
  the cloth beside it up to 51 cm away, and it went through itself. The same for a crease, a point on a sewn edge, and a
  panel split in two and sewn again.
- **Pleats folded into draped cloth lie on it, layer on layer**: in a skirt without gathers half as much cloth goes through
  itself after it as before, in a gathered one somewhat less than before.
- **No more small holes where the skin came through** at the tips of the shoulders and the breasts: cloth is kept off the
  avatar between its particles too, as soon as its seams are nearly shut.
  ![Three samples, before and after](https://github.com/sstarosz/Twintailor/blob/pictures/avatar-planes/before-after.png?raw=true)
- **Cloth that starts partly inside the avatar comes out calmly**: it no longer leaps off, or is thrown away.
- **Cloth rests in narrow places of the avatar**, as in the armpits: it was pushed to and fro there for ever. A thin limb no
  longer shows through cloth that was arranged far from it.
- **An armhole no longer stays caught behind the arm**: cloth that starts with an arm through it, near its edge, comes off it.
- **The same garment falls the same each time**: one that starts with an arm through it could end a little otherwise from
  one Play to the next, as the cores of the computer happened to share the work.
- **The drape no longer hangs on how fast the computer is when you press Play right after a change**: the cloth waits for the mesh of
  that change. It could take its first steps on the mesh from before, or on the particles that a frozen panel had kept until Reset.
- **Body wireframe**: View > Body wireframe draws the avatar's triangles over it in 3D.
  ![The avatar with its triangles](https://github.com/sstarosz/Twintailor/blob/pictures/avatar-planes/body-wireframe.png?raw=true)
- **Cloth has its weight from the first moment**: a loose piece falls at once, and a garment as soon as it is sewn,
  while others are still being sewn. It hung in the air until the last seam was shut.
- **Each garment is sewn by itself**: one whose seams are shut, or cloth without a seam, no longer moves when a seam of
  another garment is given up.
- **Seams stay shut** when cloth is pulled hard beside them in 3D.
- **Garments sewn over each other go through each other less**: a sleeve drawn shut over another keeps it inside.
- **A garment wraps the body at once**: all its seams, those of the collar and the bands too, are pulled shut together
  within half a second of cloth time after Play. Cloth slides along other cloth instead of sticking to it.
  ![The Fitted shirt and trousers 0.3 seconds after Play, before and
  after](https://github.com/sstarosz/Twintailor/blob/pictures/seams-pull/after-play.png?raw=true)
- **Friction is what the fabric's number says**: cloth on a body or on other cloth slides at the slope and as fast
  as it should. On a body it was held twice as hard before, and not at all just after sewing. On other cloth it crept: on
  a slope of 35 degrees it slid 8 cm in a second instead of 90.
- **The collar of the shirt samples is cut as a collar is**: its stand is curved and as long as the neckline, where it was a
  straight strip 1 cm too long. In the School uniform it goes through itself about half as much.
- **The collar of the shirt samples rolls over smoothly**: it is cut from interlined cloth, many times stiffer than the
  shirt's, as a real one is. It was crumpled under its fold all the way round the neck.
- **A mirrored copy of a trouser leg** goes round the other leg, also where the first is bent far round and near the
  middle of the body. It could land flat in front of the body.
- **Fine cloth steps faster**: the school uniform with particles 0.5 cm apart takes about a sixth of the time a step and a
  third of the memory, and the first step after Play about half. Only the cloth that may touch soon is listed, and further cloth
  is asked for when it matters. Cloth at the usual 2 cm takes as long as before. All of it falls the same.
- **Fine cloth starts at once**: the first step, much the longest of all for fine cloth, is worked out while you work on the
  pattern, half a second after your last change. A new change stops it. The cloth falls the same.
- **Faster cloth**: the panels of a garment are worked out side by side, and the search for cloth near other cloth takes
  less than half the time. A step takes about half as long as in 0.2.0, and the cloth falls the same. A
  later change takes another fifth to a third off a step while a garment is sewn. Large panels are
  shared out over the cores too: a step of the pleated skirts takes a quarter to a third less. The cloth is
  made ready while you work on the pattern, so it moves sooner after Play. Garments worn over one another take about
  a fifth less: only cloth that moved is looked through for cloth that went through it. A garment with a
  finer collar takes half the time once it is sewn: the collar's extra sub-steps are kept only while it is
  sewn on.
- **Cloth is as stiff as its fabric says**: it was up to a third too stiff, and now droops and folds more softly.
- **Cloth caught in cloth comes to rest**: layers that go through each other by a hair are moved back by that hair, not
  thrown to and fro.
- **Pleats sewn into a band hang still**: thick or tightly folded pleats went on moving at several cm a second.
- **Knife pleats of fine cloth hang still**: at one start of six a whole pleat went to and fro for good.
- **Pieces sewn in the air stay where they are**: while a seam drew them together they drifted sideways and turned.
- **A seam bends as cloth**: cloth goes round at a closed seam as it does beside it, where it folded to a ridge. Card sewn
  into a ring is a ring.
- **Stiffness along warp and weft**: a fabric is as hard to bend along its warp and along its weft as its data sheet
  says, so denim falls in other folds one way than the other.
  ![A round cloth over a plate in wool and denim, before and
  after](https://github.com/sstarosz/Twintailor/blob/pictures/fabric-bending/drape.png?raw=true)
- **Layers lie nearer each other**: two layers rest as far apart as those two fabrics are thick, and half a millimetre.
  It was the thickest fabric in the scene, and a millimetre, so a shirt under a thick jacket stood off everything.
- **A closed seam is one row of points**: its two sides are exactly together, also where four pieces meet at the side of a
  waistband, and Export OBJ joins them there. A garment whose seams were held a little open is sewn sooner.
- **A jacket stays over the shirt**: the cloth knows which garment is worn over which, by where you laid them, and brings
  cloth that is on the wrong side back through. A garment sewn over one that is draped already ends over it, also where it
  was laid partly inside it. Nor does it come through little by little later, where the jacket is drawn tight. A panel
  activated over draped cloth is sewn over it too, also where its edges were laid together already, and also when the
  project was opened again or the pattern changed in between.
- **School uniform sample**: a fitted shirt tucked into a flared pleated skirt, and a cropped jacket over both, in three
  fabrics (File > Samples).
- **Cloth is pulled only while it plays**: with the simulation off, Select (Q) selects and nothing moves; before, a drag
  pulled the paused cloth too.
- **Freeze a panel**: the snowflake on its row in the Outliner, or Shift+F for the selected panels. It keeps still while
  other cloth rests on it: drape a shirt, freeze it, and sew the skirt over it. It stays exactly as it is when a panel
  sewn to it is made larger, finer or coarser.
  ![The School uniform's shirt draped and frozen, then its skirt sewn over
  it](https://github.com/sstarosz/Twintailor/blob/pictures/freeze-a-panel/freeze.png?raw=true)
- **A selected panel in 3D shows whether it is frozen**: a frozen one is pale blue, and a pale sand colour when it is selected. It was the
  same amber on both.
  ![A shirt in six colours: plain, frozen, with its front selected, and
  both](https://github.com/sstarosz/Twintailor/blob/pictures/freeze-a-panel/selected.png?raw=true)
- **The Outliner's buttons light up under the pointer**: the eye, the switch and the snowflake.
- **Particle distance for several panels**: select panels and set Particles > Distance once: all of them take it, in one
  undo step. While the number is pulled the window stays smooth: the cloth is made again when the number stands still.
  Where the panels differ, the field shows the range and a line of dots: click a dot to give its number to all, or pull
  along the line. Grain and Worn > Order have it too.
  ![The particle distance of a T-shirt's four panels, 1 to 2 cm, with a dot for each distance in
  use](https://github.com/sstarosz/Twintailor/blob/pictures/particle-distance/several-panels.png?raw=true)
- **One solver**: the old way to work the cloth out, "Particles (old)" in the list under Simulation, is gone, and the
  list with it. The cloth falls as it did by "Triangles".
- **Draped cloth follows a wider or narrower panel**: its seams and its pleats stay where they hang, and the new cloth
  spreads between them. It was laid straight on past the seam, through the panel on the other side, and a fuller or more
  flared skirt was left torn and tangled.
  ![Three skirts made wider while draped, before and
  after](https://github.com/sstarosz/Twintailor/blob/pictures/drape-follows/before-after.png?raw=true)
- **Cloth in a heap no longer goes through itself**: a triangle could fold through the one beside its neighbour, unseen, and
  a tangle grew from there.

Files saved by 0.2 open in 0.3. Files saved by 0.3 do not open in 0.2.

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
