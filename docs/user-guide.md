# Using Twintailor

How to start the program and make a first garment is in the
[README](../README.md#try-it). What it cannot do yet is in
[known limits](known-limits.md).

## Your own avatar

An OBJ file does not say its unit or which way is up, so after you choose one
a small dialog opens, filled in with a guess, and the 3D view shows the body
as you choose it, with your panels around it:

- **File unit**: what the file's numbers are in: mm, cm, m or inch.
- **Scale**: makes the body larger or smaller than the file has it. 100 % is
  the file as it is.
- **Height**: how tall the body comes out. Type one (`172`) to set the scale
  that gives it. Both numbers can be pulled sideways too.
- **Up** and **Facing**: the file's axes that point up, and out of the body's
  front.

While the dialog is open you can turn, move and zoom the 3D view (Alt and the
mouse, the wheel, F); the rest of the window waits, and so does the cloth. OK
puts the avatar on, its feet on the floor, in the middle, as one undo step.
Cancel, or Escape, changes nothing.

After OK the program works out how the cloth collides with the new body, with
a bar at the bottom of the window while it does: a blink for one like the shipped avatar,
one or two seconds for a model of millions of triangles. You can press Play
meanwhile; the cloth starts when the body is ready.

Every file dialog starts in the folder of the last file of its kind: patterns
(Open and Save), avatars, and exports (a first export is offered beside the
pattern). This is remembered from one start of the program to the next.

The guess takes the longest side of the file's box as up (y, then z, if one is
barely longer), and the unit in which the body is 120 to 230 cm tall, at
100 %. A model that is that tall in no unit (many generated models are about 1
unit tall) is taken in the nearest unit and scaled to 170 cm. Facing cannot be
read from a mesh: it is +Z with Y up, and -Y with Z up, as Blender has it.

## Measuring the body

With **Measure** (T, on the Draft shelf), a click on the body in the 3D view
measures how far **round** it is there, as a tape would lie: across hollows,
and round the one limb that was clicked.

- A click lays the tape **level**: waist, hips, a thigh.
- **Shift-click** lays it **across** a limb, however the limb is held: an upper
  arm, a wrist.

With **Measure along** (Shift+T, beside it), two clicks measure the way **along
the skin** from one spot to the other, as a tape pulled taut over the body lies:
from the hip to the knee, from the shoulder to the wrist. The first click marks
the spot with a cross, the second makes the measurement. **Ctrl-click** goes on
through another spot before the last, as when the tape is to pass the knee.
Escape gives the spots clicked so far up; another Escape goes back to Select.

Each click (two, for a tape along the skin) makes a measurement, listed under **Parameters** as `measure1` and
on, with its length. There it can be renamed, laid the other way (not one
along the skin, which has no other way to lie), or removed; all of these are
undo steps. Its tape is drawn on the body in teal, with its length written beside it in
white, whichever tool is chosen; a tape along the skin has a dot on each spot it
goes through. The one whose row the pointer is on is amber. The Outliner lists the measurements too, in the
group **Measurements** under the seams: the eye of one hides its tape, with its length and dots, and the eye on the group
(or **View > Measurements**) hides them all, or shows them again when all are hidden. That is saved with the file and is
no undo step; formulas use a hidden measurement as before, and its tape shows while the pointer is on its row under
Parameters. Where cloth lies over a tape the tape is drawn faint. A click on the
body works through the cloth on it; with the body hidden there is nothing to
click. Escape, in the 3D view, goes back to Select.

Measurements are saved with the pattern. On another avatar made of the same
triangles (the same mesh, reshaped or scaled) each is measured again by
itself. On any other it keeps its name and last length, shown greyed, until its
**Place** button and a click on the new body say where it is measured (two
clicks, for one along the skin).

**Using a measurement.** A measurement's name stands for its length in cm in
any formula, as a parameter's does: `hip / 4 + ease`. Rename it under
Parameters to a name that suits the formula (letters, digits and underscores, starting with a
letter: `calf_girth`, not `calf girth`); every formula and layer that uses it shows the new name
at once, since they hold the measurement and not its name. Whatever uses it follows when the
body is measured again or the measurement is placed again.

**Ease.** The box beside a measurement's length is the room to leave for a garment: `2 cm`, or
`-3 %` for a stocking that is tighter than the body. A formula that uses the measurement gets its length
with the ease, and the list shows what it comes to; the tape on the body still shows what was measured.
Leave it empty for none. It is saved with the measurement. A parameter and a measurement cannot have the same
name. A measurement that is removed leaves what used it without a value, which
is said, as when a parameter is removed; undo brings it back.

## Lengths on the table

Every edge of every panel shows its length beside it, in every mode (View > Lengths on the table turns the
other panels' lengths off; the chosen panel's and the selected edges' stay). The lengths of the other panels
are quiet and are left out while something is dragged, so that the drag stays fast. A length in teal is linked:
`35 cm  = waist / 2` is set by a formula, and `hem = 30 cm` is the parameter `hem` (below). In the edge mode
several selected edges show their total under the last. A click on a length keeps what is selected; a
double-click on any panel's length types it, in every mode, and chooses that panel. In the edge mode a
double-click on an edge types its length too (with Shift or Ctrl it is two clicks, that pick edges).

## Naming a length

A length that matters can have a name: the hem, the waist. On the table, choose the **edge mode** (3), click
one edge and choose **Measure** (T). The edge's length becomes a parameter, and a bar opens by its label with
the name `length1` (then `length2` and on) selected: type a name that suits (`hem`) and press Enter, or press
Esc to keep `length1`. Use the name in any number: `hem / 2 + 1 cm`. The name can be changed later under
**Parameters**. Undo takes the naming and its name away together.

It is one number that you can change in two places. Double-click the length on the table and the bar shows
`hem =` before the number: what you type is `hem`, so the edge keeps its name and everything that uses `hem`
follows. Type or drag `hem` in Parameters and the edge changes on the table. Only the edge you chose is
named: a rectangle's top and bottom share its width, so naming the bottom gives it a length of its own, and the
top keeps the width (until `hem` changes, both are as long as before). Measure on an edge that has a name
already says so and makes no second one. The corners at the ends of a named edge are not dragged: the help line says to double-click the
length. With no edge selected, Measure is the tape for the body (above).

## What it does

### Patterns

- **Patterns in 2D**: rectangles, circles, rings, points added on any edge
  (the Point tool) to shape a shoulder, a waist or an armhole, free curves, internal
  lines, cuts and splits, mirrors that keep both halves in step (also two, for a
  piece drawn as a quarter; a corner on the mirror line, as the neck on the centre front, moves
  only along the line: a drag keeps it there, and a move across it typed as a number is a problem
  of its layer; any other corner stops 0.1 cm before the line and does not cross it), instances
  and mirrored instances, moving single corners or groups of them, and
  scaling a panel along its own x and y (the scale gizmo changes the lengths
  of its rectangle, circle or ring, or a Scale layer), and giving any one
  edge its own length (the Set length layer): a trousers' waist and ankle,
  which a rectangle's top and bottom cannot say, or a T-shirt's shoulder.
  Added from a panel's list of layers, it starts at the length of the edge
  you choose for it, so the outline stays as it was.
  The Length tool (Draft tab): click an edge, then type its length in a bar
  on the table. A double-click on an edge's length label opens the same bar;
  on an edge nothing sets it adds a Set length layer as long as the edge is
  now. What is typed shows at once, with the outline as it was dashed beside
  it and an arrow for each end that moved. Enter (or the tick) keeps it,
  Escape (the cross, or a click elsewhere) takes all of it back, even a
  layer that was made for it; a length that cannot be is said under the field
  and Enter waits, as Save, New, Open and closing do. Another change made while the bar is open (undo, a number
  dragged in a panel at the side) closes it: what was typed before is kept as
  an undo step of its own. A drag cut off in the same way (undo, or Ctrl+D in
  3D, while the mouse is held) keeps what it had done and moves nothing more
  until the mouse is pressed again. Where the shape has a setting for the edge (a rectangle's
  width or height) a list in the bar says which is typed: "Edge only", a
  length of its own, so the top and bottom of a rectangle can differ, or the
  shape's setting, where the opposite edge follows (the tool starts on "Edge
  only", a double-click on the shape's setting). For an own length three
  anchors show on the edge, "Left", "Midpoint" and "Right" (Top and Bottom
  for an edge that runs up; in a row beside it where the edge is short on the
  screen): a click on one says which end stays where it is, and the end
  that stays is marked on the edge.
- **A shape's numbers as it is drawn**: a rectangle, a circle or a ring dragged out (a ring from its
  centre to its outer edge: half a turn hanging down, its inner edge a quarter of the way out) opens a
  card under it (over a ring) with all its numbers: a rectangle's **width** and **height**; a circle's
  **radius**, **diameter** or **circumference** (the r, ⌀ and C buttons; the layer keeps the radius, and
  the table marks the size being typed), and its **sweep**; a ring's **inner length**, **sweep** and
  **depth**. The first number is ready to type, Tab goes to the next, and the shape follows what is
  typed. Each takes a number or a formula of the parameters, or a pull sideways. Enter (or the tick) keeps
  the shape with its numbers as one undo step; Esc (or the cross) takes it back, the panel too; a click
  elsewhere keeps it. A double-click inside the shape later opens its card again: what is typed there is
  one undo step, and Esc leaves the shape as it was.
- **Placing a corner exactly**: double-click a corner, in the panel mode or the
  corner mode, and a card by it says where it is on the table, x and y. What
  you type puts it there, a number or a formula of the parameters; Enter keeps
  it as one undo step and Esc takes it back. A corner a formula places opens no
  card: the help line names the formula.
- **A dart**: the Dart tool puts a dart where an edge is clicked: a V taken out of the edge, in one
  Dart layer, with its two legs sewn to each other, so the cloth is drawn shut there and rises over a
  round of the body (a back waist over the seat, a shoulder, a bust). A card opens beside it: how
  **wide** it is at the edge, how **high** (how far its tip is from the edge), **tip further** (how much
  further the tip goes than the height puts it, 0 at first, for fine tuning; below 0 less far), and its legs:
  **Straight**, **Concave** (the legs bow into the dart, and less cloth is taken between the edge and
  the tip) or **Convex** (they bow out of it, and more is taken), with how far they **bow**. It
  starts 2 cm wide and 10 cm high with straight legs. Enter keeps it, Esc takes it back, and the
  dart with its numbers and its seam is one undo step. On the table a dart has a dashed line from
  its opening to its tip, and on the selected panel a dashed line across its opening too, with its
  height and its width written on the two lines. **Delete** on its card takes the dart out with its
  seam, and so does the Delete key with one of its corners selected (press 1, click the corner). A
  click in a number of the card selects the number for typing, and its unit stays: type 8 and it
  is 8 cm. The card never lies over the dart: where the view's border is in the way it goes to
  another side of it.
  Drag its tip to move it: along the edge the dart goes with it, in or out it gets deeper or less
  deep (the height stays, and **tip further** takes the change). Drag an end of its opening to make it wider or narrower. Double-click one of its corners to
  open the card again. The dart keeps its place in cm from the corner of the edge it is nearer to, as
  a point does, and is square to the edge, so its legs are always the same length. A seam over the
  edge (a waistband) is divided at the dart into two seams, which sew the edge on either side of it
  and not its legs. On a mirrored panel the other half gets the dart too, sewn as well. The seam of
  a dart is drawn quietly: its two legs in the seam's colour, with no notches and no dashed line
  across the opening, and the seams beside it have no dashed line to the ends of the opening. The
  legs of a dart have no length written by them: it follows from the width and the height.
- **A dart inside a panel**: with the Dart tool, press inside a panel, selected or not, and drag:
  the dart is drawn as a diamond from where you pressed to where you let go (the waist dart on a
  shirt's back), one tip at each, its widest place half way, and it is shown while you drag. It
  is measured from the edge it runs most nearly square to, so a drag up the panel is measured from
  the hem and a drag across it from the side, and drawn diagonally it **leans** from square to that
  edge. Nothing is snapped: the tip follows the pointer. Hold **Ctrl** while you drag for a dart
  square to its edge, or one that leans 45 degrees, whichever is nearer; what you see while
  you drag is the dart you will get. Any lean can be typed in the card. Esc while dragging drops it. A click without a drag
  puts a dart of the usual size: its widest place where the click was, one tip further in and a
  second tip, the **tail**, back towards the edge. Its card is for correcting it afterwards. It is the
  same Dart layer, measured from the edge under it: its **foot** is the place on that edge square
  under the dart, kept in cm from the nearer corner, and **From edge** says how far in the widest
  place is. For a click the edge is the one the dart stands most upright on (along the grain), so on a
  shirt's back it is the hem, not a sloping shoulder that is nearer, and the dart follows when the hem or the waist changes. A clicked dart starts
  2 cm wide and 18 cm high, its tip 10 cm from its widest place and its tail 8 cm, or smaller where the panel has no room; a drawn one is 2 cm wide. Its
  **height** is from the tail to the tip, half on each side of the widest place, so one number makes the
  whole dart longer or shorter. **tip further** and **tail further** take the tip or the tail alone further (below 0, less
  far), for fine tuning; a drawn dart has 0 in both. Its card has
  the same numbers as a dart into an edge and three more: **tail further**, **from edge** and **lean**; the card opens
  beside the dart, where it covers neither the dart nor its image on a mirrored panel. Its four legs
  are sewn to each other from the tail to the tip in one seam. On the table it has a dashed middle
  line, and on the selected panel a dotted line from its foot with how far in it is, and its width
  and its height beside it, and its lean past its tip if it leans. Drag the tip along the dart to
  make it deeper or less deep (its **tip further** changes; the height stays); taken more than 1 cm to the side of the dart's middle line, the
  dart turns about its widest place to lean that way too. Dragged numbers are
  whole millimetres. Drag the
  tail to make the tail longer or shorter (its **tail further**); drag an end of the widest place across the dart to make it
  wider, or towards the edge or away from it to move the widest place; drag the foot along the edge to move the dart. A
  seam over the edge it is measured from stays one seam, and a mirrored panel gets the dart on both
  halves.
  The Fitted shirt sample (File > Samples) is made with both kinds: a front and a back taken in
  to the waist by the side seams, a waist dart inside each half, measured from the hem, and a bust
  dart from each side seam of the front. Each has numbers of its own: `side_in` for the side seams,
  `front_waist_dart` and `front_dart_from_centre`, `back_waist_dart` and `back_dart_from_centre` for
  the waist darts (a wider dart is only a wider dart), `waist_height` for both, `bust_dart`, and `hem`
  for how wide it is at the hem. Its
  shoulders are `shoulder_width` apart, so the armholes lie round the arms; change `bust` and the
  panels, the side seams and the darts follow. It has long set-in sleeves with cuffs: `bicep`,
  `sleeve_length` (under the arm, down to the cuff), `cap_height`, `wrist` and `cuff`. The left sleeve
  and cuff are drawn, and the right ones are mirrored instances of them. Its collar is two panels: a stand (`collar` long, `collar_stand` high, its ends `collar_stand_curve` higher
  than its middle, so that its top is shorter than the neckline) sewn round the neckline, its two
  ends sewn to each other at the centre front as a buttoned collar's are, and a leaf
  sewn to the stand's top and turned down over it by that seam's fold of 95°, from where it rolls down by itself, open at the centre front, `collar_leaf` deep at the back and `collar_point` at
  its points. The leaf's sewn edge is curved, `collar_curve` deep at the back, so that its free edge is longer
  than the stand and it can lie down on the shoulders; with 0 it is cut straight and bunches up. Both have particles 1 cm apart, finer than the body's, and are cut from a fabric of
  their own, Interlined Poplin: a shirt's cloth with interlining fused to it, many times stiffer.
  The Fitted shirt and trousers sample wears it over the Trousers sample's: its hem is wider, to go round them.
- **A point on an edge**: the Point tool (P) puts a corner where an edge is clicked, in one
  Point layer; drag it with Select to move it, which changes the same layer. The layer keeps the
  point's place in cm from the corner of the edge it is nearer to (to a millimetre): a neck point
  8.3 cm from the centre front stays 8.3 cm from it when the front is made wider. Beside another
  point on the same edge it is measured from the corner on its other side, so each of the two can
  be moved without the other; the end of a line on an edge is kept the same way. To type its
  numbers, double-click the point: a card opens beside it on the table, the point is ringed, and
  its distance is drawn inside the panel as an arrow from the corner it is measured from, with the
  number on it (and a dashed line to the point, where it is moved off the edge). The number on the
  card is how far the point is from a corner of its edge, and the buttons beside it say how it is
  measured: two arrows for cm, each the way its distance runs along the edge (from the one corner or
  from the other), and % for a share of the edge, which keeps its share instead. After the number, in
  brackets, is the same place measured the other way: the share for cm, the cm for a share, "58 cm (49.4 %)". Choosing another
  leaves the point where it is and counts the number over. A distance typed or pulled past a corner
  stops a millimetre before it. Under it, **Moved** x and y say how far the point is from its place
  on the edge. Each number can be a formula (`= neck_width / 2`). The point can be dragged while
  its card is open: the card stays and shows the new numbers. Enter (or the tick) keeps what was
  set, Escape (the cross) takes back what was typed, a click elsewhere keeps it. With the Point
  tool the selected panel's corners stay drawn. A drag of a point never moves another point; points
  selected and dragged together each change their own layer. The
  layer in the Attribute Editor has the same numbers, and a **Measured** list.
- **Lines inside a panel**: the Line tool (L) draws between any two places. Click
  where it starts and where it ends: on a corner, on the end of another line, on an
  edge (a corner is made there, as the Point tool does), or anywhere inside the
  panel. A line can start where the one before it ended. Each end is a corner plus
  how far from it (x and y, zero on the corner), all in the line's layer. An end
  inside the panel is dragged with Select: let go near a corner, the end of another line or an edge
  (a ring shows it), it is on that one from then on and follows it; elsewhere it stays as far from
  its corner as you put it. An end that is on a corner is dragged in the edge mode: click the line,
  and its two ends are squares to drag. A drag of them with the panel selected moves the corner. The lines go with their corners when
  they move or the panel changes. A cut keeps the lines that are inside what is
  left, cuts short one that crosses it, and drops one that is outside; a split
  gives each piece its lines. Cut and Split are offered only the lines that go from
  one side to another.
- **Curved edges**: the Curve tool (V) bends an edge into an arc with a click: a little,
  outwards, with a small circle in its middle and how far it bulges written beside it. Drag
  that circle with Select to shape the arc (its layer, Curve, has the same number, **Bulge**,
  which can be a formula; then the circle is locked). On a symmetric panel the other half
  follows. The Free curve tool (Shift+V) makes an edge a free curve instead, with two
  handles to drag, a third of the way along it; an edge that is round already (a circle's) can only be made a free curve.
  A Free curve added from the layers list gets the same handles when its edge is chosen. A handle pulled
  close to its corner leaves the corner to be dragged: a press takes the handle only when it is nearer to it.
  A click on a line with the Cut tool cuts nothing yet: then click the piece that stays. While the
  pointer is on one side of the line that piece, which stays, lights up and the other is dimmed. Esc or a click
  off the panel cuts nothing. To keep both pieces, use Split.
- **Curved lines**: the Curve tool (V) takes a line too. A click bends it a little and
  shows a small circle in its middle; drag that circle with Select to shape the curve: how far it
  rises, and how far along the line it is highest, to a tenth of the way from either end. Both are written beside the
  circle ("8 cm at 25 %"; only the first when it is highest in the middle, where it is an arc of a circle). The line's layer has the same numbers,
  **Bulge** and **Bulge at**, which can be formulas. A cut along
  a curved line leaves a curved edge, and a split gives both pieces that curve: an
  armhole, a neckline or a curved hem. A line has to stay inside the panel: the handle stops
  where the arc would leave it, and a line that does leave (by a typed bulge, or a panel made
  smaller) shows a problem on its layer and is not drawn.
- **The width between two points**: draw a line from a point on one side of a panel to a point
  on the other (the Line tool clicks on edges), then click it with the Length tool, or double-click
  the length written beside it, and type the distance: a knee of 24 cm, or `knee`, a parameter. The
  two ends slide along the line until it is that long, and the sides bend there. The anchors (left,
  middle, right fixed) say which end stays, as for an edge. Every line shows its length. A line with
  an end inside the panel has nothing to move.
- **Pleats**: the Pleats tool (Draft tab) takes a straight edge, as a skirt's top, or the inner edge of a ring. A click
  spreads eight pleats evenly along it (fewer on an edge under 32 cm, about one every 4 cm), and a card by the edge sets them: how many,
  how deep (each pleat hides twice its depth of cloth), and which way they turn, an arrow for knife
  pleats laid each way along the edge, Box, or Inverted. A box pleat is two knife pleats laid away from
  each other: a box twice the depth wide stands in front, sewn to the band, and the cloth between two boxes
  lies behind. An inverted box pleat is the same two laid towards each other: the box lies behind and the
  cloth between two boxes is in front, so the part in front is the wide one when the pleats are shallow.
  The numbers are typed or pulled sideways. Enter, the
  tick or a click elsewhere keeps them, Escape or the cross takes them back, all as one undo step.
  The panel widens by what the pleats hide, and keeps its edges' names: a skirt front 33 cm wide with
  12 pleats 3 cm deep is 105 cm of cloth. The table shades the cloth each pleat hides darker, so
  the light strips are what shows and the dark ones go behind; the half that goes back under the face is darkest and
  the half that comes forward again less dark. It draws each pleat's two folds as creases are marked, in the creases'
  green with the angle by them: the fold that shows with dashes and dots and the inner fold, in the middle of the dark
  strip, with dashes; where the fold is laid is dotted, and a small arrow shows the way it turns. The pleats' layer in the Attribute Editor has the
  same numbers, which can be formulas, and the kind. Each pleat runs straight across the panel to
  the side across, which must be a straight edge parallel to the pleated one. Layers after the Pleats
  layer can still shape the panel: a hem cut on a slant or curved, or a side made shorter at the hem, and each
  pleat's lines run on to the new hem. With a hip line the hem is trued, as a pattern maker does with the
  pleats folded: worn, it is the line you drew from side to side, and every layer of a pleat ends on it,
  so on the table the hem zigzags across each pleat. A line drawn across the pleats below the hip line
  is trued the same way, for a ribbon or a band of trim sewn on before the pleats are pressed: worn, it is
  the line you drew, and on the table it zigzags so that every layer of a pleat is marked where the trim
  goes over it. The 3D view draws the lines of the selected panel in grey on its cloth, along the face over
  the pleats. To sew a piece of another cloth into the pleats, as a uniform's red pleat, draw a line
  where the seam goes with the Line tool and Split along it: each piece keeps all the pleats, so that the
  pieces fold as the whole did, and the table shows each piece only its own side of them. Sew the two
  cut edges together (Sew tool). A seam at a pleat's inner fold lies inside the pleat, where it does not
  show; the inner fold runs straight down even below a hip line, so a straight line from the top to the
  hem there follows it. Give that seam a **fold** of 180° on its card (see Seams), so that it folds the
  cloth as the inner fold did: the Pleated skirt sample's split has it. In 3D a pleat a split goes through is stitched down
  as the others are, from the piece with its fold to the piece with the line it is laid on, while the seam
  between the two pieces is on. A layer after them that would move the pleated edge is refused,
  and says to put it above the Pleats layer. A seam on the pleated
  edge sews only what shows: a 66 cm waistband sews to two pleated tops of 33 cm each, every pleat
  folded at the seam. In 3D the seam is sewn through each pleat, as a waistband is: the two layers of cloth
  inside it are sewn to the cloth they lie under, each a thickness of the fabric under the one above. The
  pleated edge lies 3 mm inside what it is sewn to, under it, as a skirt's top lies inside its waistband:
  the layers of the pleats are hidden there and no hole shows in the seam. In 3D a pleat is two creases folded right back, its fold and its inner fold, from
  the pleated edge to the side across: the cloth starts folded along them and keeps its folds as it
  hangs, free to open where something pulls it open.
  For a skirt, the card's second row, Hip line, fits the pleats to the hips: how far down the hip
  line is and how wide the panel is there with its pleats folded (half the hips, for a skirt of two
  panels). New pleats start with one as a skirt usually has it: 18 cm down (a third of the way across a
  shorter panel) and 1.25 times as wide as the pleated edge; pleats on a ring have none. The table draws the hip line in teal with that width, and the 3D view draws it in teal on
  the cloth while the panel is selected, to see whether it sits on the hips. The pleats grow shallower down to it,
  where the panel is that wide, and stay so to the hem; their lines bend there. A front 33 cm at the
  waist with 12 pleats 3 cm deep, 18 cm down and 45 cm wide there: each pleat hides (105 - 45) / 12 =
  5 cm there, 2.5 cm deep. The hip line only shapes the pattern: the cloth a pleat takes in above it is
  its dart, and the pleat is two creases that hang free from the band, as pleats pressed and sewn into
  a waistband are. **Stitched down** (on the card, and in the Attribute Editor) is how far down from
  the pleated edge each pleat is sewn shut in 3D: its fold is sewn to the line it is laid on, as
  pleats topstitched over the hips are. 0 cm sews nothing; as far as the hip line holds the pleats
  flat over the hips; longer than the panel is all the way to the hem. It needs no hip line. The table
  draws the stitches as a blue dashed thread along each pleat's fold, with a bar where they end. Under
  its stitches a pleat hangs free, so it opens where the hips or a step pull it open. In 3D the outside has the fabric's colour for
  its front, the inside the one for its back. At least 1 cm of cloth shows between two
  folds, at the edge and at the hip line, and a pleat is at least 0.5 cm deep: closer folds would make
  the cloth too fine to drape. A change that would break the pleats is not made; the help line says
  why and, where the depth can mend it, which depths fit: 12 box pleats on the sample's 36 cm front
  with its hip line fit only 0.9 to 1 cm deep. With none
  (0 cm down) the pleats are folded from the pleated edge to the side across
  and free all the way.
  The Pleated skirt sample (File > Samples) is made this way, with its pleats stitched down to the hip line: a front and a back, each half the
  waist with 12 knife pleats 3 cm deep, fitted to 110 cm hips 14 cm down, sewn at the sides, and one
  waistband sewn to both tops. The front at the wearer's left side is a piece of its own for red
  cloth: the front is split along one straight line down the inner fold of pleat `red_pleat` (2),
  counted from that side, and the two pieces are sewn back together along it. Its hem slants round the body: worn, the skirt is `skirt_length`
  (40 cm) long at the middle of the front and of the back, `hem_slant` (2.5 cm) shorter at the
  wearer's right side and as much longer at the left. Each half's hem is cut on a straight slant after
  the pleats, so it is trued. A ribbon `ribbon_width` (2 cm) wide goes round `ribbon_height` (4 cm)
  above the hem: two lines on each half, drawn after the pleats along the hem, mark its edges, and are
  trued too. Change `waist`, `pleats`, `pleat_depth`, `hips`, `hip_line`, `stitched_down`, `skirt_length`, `hem_slant`,
  `ribbon_height` or `ribbon_width` in Parameters and both halves and the band follow.
  **On a ring the pleats fan out.** Click the inner edge of a ring (the Ring tool, or the Circle skirt
  sample) with the Pleats tool: each pleat's lines run along the ring's radii from the waist to the hem,
  so a pleat is as deep as you typed at the waist and deeper the further down it is, and the ring goes
  further round by the cloth the pleats take, as much at either side. A ring of 36 cm at the waist with
  a sweep of 60 degrees and 12 pleats 2 cm deep is 84 cm of cloth at the waist and goes 140 degrees
  round; its hem is as much longer as it is further from the centre. The waist, folded, keeps its
  36 cm, and a seam on it sews only what shows. The cloth below hangs in folds that are pressed at the
  waist and soft and wide at the hem: the ring's sweep sets how far the skirt flares, the pleats add
  the cloth for its folds. Count, depth, kind and Stitched down are typed on the card as on a straight
  edge; the Hip line row cannot be typed, since the flare does what a hip line does. The pleats must
  leave the ring open: all together it goes at most 359 degrees round, and the card says so when it would not.
  The Flared pleated skirt sample (File > Samples) is made this way: a front and a back, each a ring
  sector half the `waist` long with `pleats` (12) pleats `pleat_depth` (2 cm) deep, sewn at the sides
  and to one waistband. `flare` (60 degrees) is each half's sweep before the pleats, `skirt_length`
  its length, and `stitched_down` how far the pleats are sewn shut from the waist. `fold_opens` opens
  every fold towards the hem (try 60 degrees).
  The School uniform sample (File > Samples) wears such a skirt over a fitted shirt, with a cropped jacket over
  both, each in its own fabric. The skirt's waistband is in two halves there, so that it starts outside the shirt.
  **How the folds are pressed.** The card's last row, Folds, has what a Crease has, for every fold of
  the layer: how far the cloth is **folded** at the pleated edge (180 degrees is flat, a pleat ironed so that it hardly shows; the samples have 140 and 145, which stand open a little),
  how firmly it **holds**, and how far it **opens**: that many degrees less at the other side than at
  the pleated edge. Pleats pressed at the waist and soft at the hem are 180 folded, opening 60. The same
  three numbers are in the Pleats layer in the Attribute Editor, and can be formulas. For one fold,
  take the Crease tool and click that fold on the table, the fold that shows or the inner one (it is lit
  under the pointer), or in the edge mode (3) double-click it: it gets a Crease layer of its own with the
  numbers it had, and a card opens beside it with them. What you type there (folded, hold, opens) presses
  that fold alone, whatever the Pleats layer says for the others; Enter keeps it, Esc takes it back, and
  the card's Delete gives the fold back to the Pleats layer. The table draws such a fold thicker, with its
  angle by it, and a double-click on it opens its card again. Switch the Crease layer off, or remove it,
  and the fold follows the Pleats layer again. The pleat keeps the way its folds turn. A fold is known by its pleat's number, counted from the
  edge's start: with fewer pleats, a crease on a pleat that is gone says so in its layer and waits until
  the pleat is back. In 3D pleats always start folded shut and open as far as their numbers let them.
  Where a fold is turned less than 30 degrees it fades out, and where it is not turned at all the cloth
  is plain there: no line holds it. The 3D view draws no crease as a sharp line: a fold has a round nose,
  as thick cloth has, rounded on its outside by about the fabric's thickness. It takes the last 1.25 times
  the thickness of each side, and no less than 3 mm, and is as round as the cloth is really folded there.
  A closed seam with a fold is lit round, without a nose; one with no fold, as a dart's or a side seam, is
  shaded across as cloth inside a panel, so that it shows no edge. A fold held less than all the way
  is round in the cloth itself: see Hold, under Creases.
- **Creases**: the Crease tool (Draft tab) takes an internal line, drawn with the Line tool: one click and the
  cloth is folded along it, flat onto itself towards the front of the panel, and a card opens beside the line
  with its numbers; a second click on the same line folds it the other way, towards the back. In the edge
  mode (3) a double-click on a crease opens its card again. On the table a crease is green, so that it is not taken for a plain
  line: a fold towards the front is drawn dashed and one
  towards the back dash and dot, as on a pattern, with its angle by it, -90° for a fold of a quarter turn towards the back. The card and the line's Crease layer in
  the Attribute Editor have the numbers, which can be formulas: **Angle**, from -180 to 180 degrees (180 folds the cloth flat
  onto itself, 90 is a right angle, 160 a lapel turned back, 0 no fold), **Hold**, from 0 to 100 % (100 % keeps the
  fold against the cloth's weight and the body and presses it sharp; less lets the cloth give and makes the
  fold round, a loop with a radius of 5 times the fabric's thickness times what is missing to 100 %, so 0.8 cm
  for 4 mm cloth held 60 %; 0 % makes no crease), and **Opens**,
  how many degrees less the cloth turns at the line's lower end than at its upper end, evenly between (a level
  line's left end counts as the upper; a negative number turns it further at the lower end). A crease that
  opens has on the table its angle by the end where it turns as its card says, and by the other end the sum, "180° − 20° = 160°", so that the angle there is read, not worked out. A crease
  changes no outline: the panel is cut and sewn as it was. A line that runs from one side of the panel to
  another starts folded in 3D, the cloth beyond it as seen from the panel's anchor turned over, and stays so;
  a line that ends inside the panel, or is curved, folds the cloth along it only as far as the cloth goes by
  itself. Two creases a little apart, one each way, make a knife pleat; what the creases of 160 degrees or
  more lay over itself is not sewn, as with the Pleats layer, so a top of 60 cm with three such pleats of 3 cm
  is sewn to a band of 42 cm. A crease is also in the layer list (Crease), added to the panel's latest line.
- **A pleated skirt from a plain rectangle**: pleats pressed shut at the waist that open towards the hem. Take
  a rectangle 216 cm wide and 45 cm high, draw upright lines from its bottom to its top in pairs 3 cm apart
  (at 3 and 6 cm, 12 and 15 cm, and so on every 9 cm: 24 knife pleats 3 cm deep), crease the first of each
  pair at -180 and the second at 180, and set **Opens** to 80 degrees on all of them. The folds are then shut
  at the waist, where the top is sewn to a band of 72 cm, and open to 100 degrees at the hem, which stands
  wide. The rectangle stays a rectangle: the width, the height and the opening can be changed at any time. A
  parameter in the Opens of every crease changes them together.
- **Parameters and formulas**: `waist / 4 + ease`, with limits per field, and
  the lengths measured on the body ("Measuring the body" above);
  an edit that would break something is refused and says why. **+** in Parameters
  asks what the new one is: a length in cm, or a share in % (a point's place along
  its edge, a pleat's fold). A share put alone where a length goes, or a length
  where a share goes, is a problem of the layer that says which it takes. A name too long
  for the Parameters dock shows its start, and whole in its tooltip. The button
  beside a parameter duplicates it (`neck_depth_copy`, with the same value or
  formula), and beside its value it says how many fields use it (`2 uses`, or `unused`).
  Right-click a field that holds a formula and choose **Formula to number** to leave
  the number it comes to now, or **Use another parameter** to put one of the same
  kind in its place; **Formulas to numbers** on the shelf does that to every field
  of the selected panel. The tooltip of a field holds its formula whole, on a card
  too where the field cuts it, and says when a number typed there changes a parameter. A number pulled sideways in a layer
  or on a card on the table stops at its limit, and a count (of pleats) moves in whole numbers.
  While a number is pulled the pointer is hidden and held still, so the pull meets no edge of
  any screen; let go, the pointer shows again where it was. Pulled past a limit, the way
  back starts at the limit.
- **Timeline**: every step of a panel can be changed, switched off, or looked
  back at. A layer switched off or on stays where it is on screen, to compare
  by clicking its eye again and again.
- **Why a change was not made**: a number that is refused, or a drag on the
  table that cannot be done (a corner a formula places), says why in red
  beside the field typed in, or on the table by the edge, corner or line it is
  about (by the pointer when it is about none), as well as in the help line. The
  words stay until the next thing is said; a click on them puts them away. A
  layer that cannot be done says why in red under its panel on the table, with
  the layer's name, for as long as it cannot.
- **What a layer does**: with the pointer on a layer's card in the Attribute
  Editor, the table lights what it does: the corner an Adjust point moves, the
  edge a Curve bends, the line a Line draws, a mirror's other half. A layer
  that names nothing, as Scale, lights its whole panel.
- **A layer's name**: the pencil on a layer's bar puts a box in the name's
  place, to call the layer for what it is for ("Neck point"). Enter or a click
  elsewhere takes it, Escape leaves it as it was. What kind of layer it is stays
  small beside the name where the bar has room, and in its tooltip. A layer that
  uses one of its edges or corners says the name too: "top edge of 1. Front block".
  An empty name calls the layer by its kind again. The T-shirt, the trousers and
  the fitted shirt samples name their layers so.
- **A layer's problem**: a step that cannot be done, as one whose edge an
  earlier step took away, has a red name and a warning sign. Pointing at it
  says why.
- **A broken seam**: when a step takes away an edge a seam sews, the seam's
  card in the Attribute Editor says "Broken", and pointing at it says why. The
  seam comes back if the edge does. A step that only makes the edge shorter,
  such as a cut across a side that a corner had split, leaves the seam sewing
  what is left of it. A seam on a whole edge follows it across a split: a side
  the split gives to the other piece is sewn there, an edge the split divides
  is sewn on both pieces, and with the cut switched off the seam is on the whole
  edge again. A part that a seam of its own sews is left to that seam.

### Seams

- **Seams** sew stretches of outline to stretches, and follow the edges
  through every edit. Every stretch has a start and an end: on each side of a
  seam the stretches follow each other in order, and the start of one side
  meets the start of the other, the end meets the end. Where a stretch ends is
  a share of its edge, so it keeps its place when the panel grows.
- **Seams are sewn straight**: every panel lies on the table front side up,
  so a seam without a twist has its two sides running opposite ways round
  their panels. Only the first edge you click chooses its way (from the end
  nearer the click); every other edge runs the way that sews the seam
  straight, wherever you click it. Edges of one panel that meet are sewn in
  the order round the outline, whatever order you click them in. To sew a
  piece the other way round (a lining, a facing), click the chosen edge again
  to turn it.
- **Sew (S)**, one edge to one edge: click an edge near the end where it
  starts, then the other edge. Before the second click dashed lines join the
  two starts and the two ends. Ctrl+Z takes the first edge back.
- **Sew several (Shift+S)**, edges to edges: click the edges of one side; on
  different panels, in order round the seam. A click on a chosen edge turns
  it round (with the pointer on it, the note by the pointer says so), Backspace or
  Ctrl+Z takes the last clicked back (Ctrl+Z undoes
  the pattern again once no edge is chosen). Enter, then the edges of the
  other side, starting where the first side starts, and Enter sews. The help
  line shows both sides' lengths and how much is gathered; Esc drops it. A
  collar: the band's edge, Enter, then the four neck edges in turn round the
  neck, Enter.
- **The seam being made**, in both tools, shows its first side in blue and its
  second in green, on the table and in the 3D view. In 3D, thin lines join the
  places that will meet, on the panels where they are arranged or draped:
  lines that cross mean a twist.
- **Part of an edge**, in both tools: press on the outline and drag along it.
  Only what you drag over is taken, past corners too, the way you drag: from
  20 % of one edge to half of the next. Its ends snap to corners and the
  middles of edges, and its length shows by the pointer.
- **Seams are quiet**: a seam is drawn in blue, with its notches, only while
  it touches a selected panel, is selected or under the pointer, or in the
  seam mode and while sewing; the others are plain white edges, so that a
  whole outfit's seams do not cover the panels. The dashed lines from one side
  of a seam to the other show only for the selected seams and the one under
  the pointer. View > Every seam in full draws all of it for every seam.
- **An uneven seam says which side is longer**: a seam in blue whose two sides
  differ in length by half a millimetre or more says by its longer side, in
  orange, how much longer it is ("+2 cm"): that side is gathered onto the
  other.
- **Which way a seam runs**: a short notch across each sewn edge, a fifth of
  the way from where it starts. The seam under the pointer and
  the selected seams show their second side in green; a selected seam's dashed
  lines are amber. A dashed line goes from the start and the
  end of each sewn edge to the place on the other side it meets: where two
  edges of a side lie apart, as on a front and a back, each has its own.
- **Which pieces are sewn together**: the seam under the pointer, the selected
  seams and the one being made are cut into pieces wherever either side goes
  on to its next edge. Every other piece is darker, and each piece has its
  number on both sides: one edge sewn to three shows three pieces, 1, 2 and 3,
  across from the three edges. View > Every seam in full
  shows a stitch line about every 2 cm of every seam (at the same share of both
  sides, as the cloth is stitched), to find what is wrong.
- **Changing a seam**: in the seam mode (key 4), select one seam. A click on
  one of its notches turns that stretch round. A short bar lies across the edge
  at each stretch's start and end: point at it and two arrows show the ways it
  goes, with the stretch's length, and dragged along the outline it moves that
  end. Shift+S opens the seam in Sew
  several with both sides chosen: click a sewn edge to turn its stretch round,
  other edges to add them, Backspace or Ctrl+Z to take the last off; Enter puts the
  changed seam in its place, Esc leaves it as it was. Each change is one undo
  step. The twist button on a seam's card turns its second side round, and the
  card's bin removes the seam. The card's tooltip lists each side's stretches.
- **A point on a sewn edge** (the Point tool, or a line's end) leaves the seam
  one seam, sewing what it sewed, so a knee can be added on a sewn leg and
  moved, and a front and a back stay sewn 30 cm to 30 cm. When a line across
  the side seams is then used to cut, the seam sews what is left. To leave part
  of a seam open (a slit, a leg draped before it is closed below the knee),
  drag the bar at the seam's end up to where it should stop, and back again to
  close it.
- **A seam's fold**, **Fold** on its open card, is how far the cloth is turned at the seam, as a
  Crease turns it at its line: 180° is one side folded flat onto the other towards the front, -180° towards
  the back, 0° (what a new seam has) lets the cloth go round at the seam as it does beside it. It is for a seam that
  runs down a fold, as a split down a pleat's inner fold or a collar's leaf over its stand. A seam sewn
  start to start, whose two panels' fronts face opposite ways, folds towards the front of its first side
  for a positive angle. The table marks a seam that folds as it marks a
  crease, over the seam's blue in the creases' green: dashes for a fold towards the front, dashes and dots
  for one towards the back, with the angle by it. Under it on the card are **Opens** and **Hold**, as a
  Crease has them: opens is how many degrees less the cloth is turned at the seam's lower end than at its
  upper end, and hold how firmly the fold is kept, from 0 to 100 %. A fold of -180° that opens 180° is folded
  right back at the waist and not at all at the hem, as a pleat that opens is: use it on the side seams of
  a pleated skirt whose pleats open, so that the seam hangs as one of the folds. Where the fold has opened
  to nothing the cloth goes round at the seam as it does inside a panel.
- **A seam switched off** with the button at the right of its card sews
  nothing: the cloth comes apart there when it plays, so you can see the drape
  without it, or sew a garment one seam at a time. It is kept: faded on the
  table, "off" on its card, marked on its row, saved with the file, and chosen
  like any other seam. Panels still grow away from it, and an instance gets it switched
  off.
- **Split at the mirror**: a panel drafted whole with a mirror (a shirt
  front) becomes two halves that open at the middle, as a jacket or a shirt
  with a placket needs. Select it and press "Split at the mirror" (Draft tab,
  beside "Mirrored instance"): its mirror is switched off, and a mirrored
  instance lies where the mirrored half was, on the table and in the 3D view.
  What was sewn to the mirrored half is sewn to the instance; a seam over both
  halves, as a back neck sewn to a collar, is sewn to both. The middle is sewn
  to nothing. The instance follows every change of the half; undo makes the
  panel whole again.
- **An instance drafted further, or an exact copy**: a new instance can be drafted
  further like any panel: its corners are dragged, and points, darts and lines
  added, even where its source is shaped by formulas. Tick **Exact copy** in its
  Instance layer (Attribute Editor) to keep it as its source is: a change of its
  shape is then refused, saying to change the source, and its corners are
  locked. It is still moved, turned and sewn.
- **Instances lie as their sources**: an instance is turned on the table as its
  source is, a mirrored instance the mirrored way, and laid just right of the
  sources, clear of them. When the source is scaled with the gizmo, its
  instances grow with it about the middle of their own box, on the table and in
  space, as the source does.
- **Instances come sewn**: an instance (or mirrored instance) is sewn as its
  source is, in the same undo step: a seam within the source is made within
  the instance, and a seam to a neighbour is made once the neighbour has an
  instance of the same kind too, whichever of the two is made first. Select a
  front and a back sewn together and press "Mirrored instance": the other leg
  comes with its seams, laid out on the table as the mirror image of the two.
  The centre seams, between a panel and its own instance, you sew by hand.
  For seams made on a source after its instance, select the instances and
  press "Sew as source" (Sew tab). The copies are ordinary seams that you can
  reverse or delete. The Trousers sample (File > Samples) is made this way:
  a front and a back for one leg, the other leg a mirrored instance of both.
  The Thigh-high stockings sample is a single panel for a leg, wrapped round it. Its widths and
  heights are measurements made on the avatar with the tape (ankle, calf, knee, thigh, and the way along
  the skin between them, in the Parameters dock), each girth with an ease of -3 %, so it fits the body it is
  on; the width at the calf and the knee is a line from one side to the other given a length ("The
  width between two points" above), and the sides are arcs that follow the leg. Change an ease, or
  measure again on another body, and the stocking follows, the other leg with it. It has no foot yet
  (see the known limits).
- **The other side stands in place**: a mirrored instance of a panel that
  stands at one side of the body is put in space as its mirror image (across
  the body's middle, with the same wrap), so a second leg drapes without
  arranging it by hand. This is its first place only: moving the source later
  leaves it where it is.

### 3D and cloth

- **3D**: panels arranged around a body (each sample opens on the avatar in
  `assets/`; Body > Avatar from OBJ… puts another into the pattern, in the
  file's own unit and axes, as one undo step), meshed and simulated: gravity,
  seams drawing closed, cloth against body, floor and cloth. Another avatar
  starts the cloth again; undo and redo go back to the avatar before, with the
  cloth that hung on it.
- **Play is an undo step**: Ctrl+Z puts the cloth back as it hung before you
  pressed Play (or takes it off, if there was none yet), and the change you
  made before it stays: sew, play to see the seam close, Ctrl+Z, and the seam
  is there with the cloth as it was; Ctrl+Z again takes the seam away. Paused
  and played again with nothing done between, it is still the same step.
- **Reset** drops the cloth: the panels are back where they are arranged. It
  is an undo step: Ctrl+Z brings the drape back as it hung, and redo takes it
  off again. Undo and redo show the cloth as it was at that point of the
  history, so going back to a change made right after a Reset shows no cloth.
  **Reset the selected panels** (beside Reset, while a panel is selected) drops
  the cloth of the selected panels only: they are back where they are arranged,
  and the other panels keep their drape, at rest. The seams between them are
  drawn closed again. It is an undo step too. Select every panel and it is a
  Reset of all.
- **Which cloth is worn over which**: when a garment is sewn, the cloth works out
  by itself which one is worn over the other: the one laid outside, or, where
  they are laid partly through each other, the one put on later. It keeps them so
  as they drape. To start a garment outside another without moving it,
  a panel's **Worn > Order** in the
  Attribute Editor says which cloth it is worn over: 0 next to the body (the
  default), 1 over that, and so on up to 9. Select a jacket's panels, type 1,
  and all of them are worn over the shirt's 0; one undo step. A panel starts
  outside the cloth of every lower order: in 3D, before Play and after Reset,
  it stands two layers of cloth out from the shirt it was arranged inside:
  each part of it moved only as far as it needs, out of the cloth under it,
  and the panel bent a little to follow. Its place in space (In space) stays
  as you set it.
  A draped panel keeps its drape: Reset it to start it outside. An instance
  or a copy is worn as its source is. The order is saved with the file.
- **Live link**: edit the pattern while the cloth is draped and it stays
  draped. Its seams and creases stay where they hang and the cloth between
  them gets wider or narrower; a free hem grows downwards. A line, a point or a
  cut leaves the cloth where it hangs, and new pleats are laid folded on it. A panel that cannot
  be made into cloth for a while (its creases
  cross, say) comes back as it hung when the shape is put right.
  The pieces of a split panel are one cloth to this: switch the cut off and
  the whole panel hangs where its pieces did; switch it on again and the
  pieces hang where the whole did, with their pleats folded as before.
- **A change pauses the cloth**: any change on the table, in 3D or in a dock,
  undo and redo, deactivating, activating or freezing a panel and hiding or showing the
  body stop a playing cloth, a drag as soon as it begins. The help line says
  so; press Space to play it again. What does not pause it: the camera,
  selecting, what is only looked at (hiding a panel or a seam, a see-through
  body) and pulling the cloth.
- **Sewing in stages**: draped cloth keeps its weight and its friction while a
  new seam is drawn closed, so what hangs stays where it is. Sew a part, play
  until it rests, add the next seam and play again: for a long edge, sew it
  in parts, each dragged along the outline with a Sew tool. Cloth that has
  not been sewn yet is held up where it is arranged until its threads are drawn in, at
  most a third of a second; then it has its weight.
- **Under the floor, or in the body**: a panel arranged or moved under the
  floor is lifted as a whole to stand on it when the cloth next plays. Cloth
  moved into the body is put outside it. Neither throws it into the air.
- **Dragging cloth in 3D**: while the cloth plays, a drag pulls it by the
  particle under the mouse, whatever the tool. Each pull is an undo step:
  Ctrl+Z puts the cloth back as it was before it. Paused, it stands still: with
  Move (W) a drag on the selected panel moves it in space, drape and all, and
  Select (Q) only selects. The help line says which happens. Escape while the
  cloth is held takes the pull back. The cloth under the hand passes through
  other cloth while you hold it: where a piece lies on the wrong side of
  another, or sticks through it, take hold of it there, lead it to the right
  side and let go. Let go, it keeps clear of cloth again. A draped panel whose wrap you change bends
  with it and keeps how it hangs.
- **Where you pressed the cloth**: a press on the cloth in 3D, with any tool
  but Measure, puts a blue dot on that spot, on the cloth and on the same
  spot of the flat panel on the table, playing or paused, with no need to
  pull. The table shows a panel's front, so the dot says which side of the
  panel you are looking at. It moves with the cloth and stays until you
  press the cloth somewhere else.
- **Wrap** (Attribute Editor, In space) bends a panel round an upright axis
  behind it. A panel that tapers gently, such as a stocking or a straight skirt
  narrow at the waist, is bent at each height by its width there, so that
  wrapped all the way round its sides meet all the way down. One whose width
  changes by more than a centimetre in each centimetre of height, as at a
  neckline, a sleeve's cap, a slanted edge or round a circle or a ring, is bent
  about one radius, from its widest part.
- **Front and back**: a panel's front is the side the table shows, drawn in
  the colour its fabric has for the front; its back has the fabric's colour for the
  back, a darker, cooler shade of the front's until one is chosen. A panel that has not been
  turned in space has its front towards +z, where the body faces.
- **Instances in violet**: in 3D an instance looks like other cloth. View >
  Instances in violet draws instances violet, as the table always does. The
  program remembers the choice; it is not part of the pattern.
- **Seams in 3D**: while a seam is open, both its edges are lined in blue and
  a thin line runs from each point to the point it is sewn to, so you see which
  end meets which: the lines of a twisted seam cross. Once the seam has closed
  its lines are gone. A selected seam, chosen on the table or by its row in the
  Outliner, is amber in 3D, open or closed, and on the table. The eye on a
  seam's row hides its lines; the eye on "Seams" hides or shows all of them.
- **A seam left open**: if a seam is still open 3 seconds after its thread is
  drawn in, its lines in 3D turn red and its card in the Attribute Editor says
  "4 cm open". Point at the card for what to do: "Left open: 4 cm apart. Move
  the panels closer, then Reset." Both go once it closes.
- **Smooth across seams**: where a seam has closed, the cloth on both sides is
  shaded as one piece.
- **Hide and deactivate panels**: each panel's row in the Outliner has an eye,
  which hides it in the 3D view only (it is still simulated), and a button that
  deactivates it: it stays where it is, seen through,
  nothing touches it and its seams hold nothing, until it is activated again.
  Both are saved with the file; deactivating is an undo step, hiding is not,
  so a part of a garment simulated and then deactivated stays as it was.
  With several panels selected, the eye or the button of one of them does the
  same to them all: select a jacket's panels and hide them with one click.
  H does it from the keyboard: it hides the selected panels in 3D, and when
  all of them are hidden, shows them again. Shift+H deactivates the selected
  panels, and activates them again when all of them are deactivated. The table
  draws a deactivated panel faded.
- **Freeze a panel**: the snowflake on a panel's row in the Outliner, or Shift+F
  for the selected panels. A frozen panel keeps still, and other cloth rests on
  it and hangs from its seams. Use it to dress an avatar a garment at a time:
  drape the shirt, freeze it, then sew the skirt over it. Changing what is sewn to
  it leaves it exactly as it is. The same button or key
  unfreezes it, and it moves again from where it is. A frozen panel is drawn
  pale blue in 3D and on the table, whatever its fabric's colour, with a snowflake beside its name there. It is
  an undo step and is saved with the file. A panel is either frozen or
  deactivated: freezing a deactivated one activates it. For cloth that other
  cloth lies on, freeze it: deactivated, even for a moment, it lets that cloth
  through.
- **See-through body**: View > See-through body, or the button beside the eye
  on the body's row in the Outliner, draws the body as one sheet of dark glass.
  Cloth that has gone into the body, or is behind it, shows through, and can be
  clicked and dragged through it. The body is still in the simulation.
- **Simulation**: the first row of the Outliner. Choose it and the Attribute
  Editor shows how the cloth behaves: **Ground** and **Ground height**. The ground is
  on by default, at 0 cm, where the avatar stands, and the cloth rests on
  it. Switched off, the cloth goes through it, as for a sock that goes under
  a foot; it still stops 10 m below, so that it cannot fall for
  ever. Like the body's looks it is saved with the file, is no undo step, and
  pauses the cloth when it is changed. Choosing a panel or a seam shows that
  instead.
- **Cloth keeps off cloth**: two layers lie as far apart as those two are thick, half a
  millimetre more, whatever the particles' distance. Cloth that is not through
  cloth does not go through it, and cloth that is through cloth is moved back
  out where no seam holds it there. Cloth lying on cloth is held by friction and
  comes to rest, and a hand that pulls cloth against other cloth is stopped by
  it. What it cannot do yet is in the [known limits](known-limits.md#sol-cloth-solver).
- **How fine the cloth is**: **Particles > Distance** in the Attribute Editor
  says how far apart a panel's particles are, 0.5 to 5 cm; 2 cm if none is set.
  Smaller is finer and slower. Select several panels, or all of them with a box
  on the table, and the number is given to them all in one undo step: 3 for a
  fast look, 1 for a fine drape. Under it stand the counts of the selected
  panels together. While the number is pulled the
  cloth stays as it was; it is made again when the number stands still or is let
  go. An instance has a distance of its own and does not follow its source's; a
  copy starts with that of the panel it was made from.
- **Several panels whose numbers differ**: the particle distance, the grain and
  the wear order of the selected panels then show as a range, "1 to 2 cm", in a
  lemon border, with a line under the field. The line has a dot at each number
  in use, larger where more panels have it; point at one to read it and the
  panels' names. Click a dot to give its number to all of them (the first is the
  smallest, the last the largest), pull along the line for a number between, or
  type one. Each is one undo step.
- The cloth's particles are spread evenly over each panel, not in rows across
  it: the triangles between them are all about as large, and none of them lies
  the way the panel is cut, so a fold falls where the cloth folds and not along
  a row. Along the outline and along every crease and pleat line the particles
  stand in rows, so that an edge, a seam and a fold are straight.
- **Fabrics**: the cloths the panels are cut from, listed under the body in the
  Outliner, each with its colour and how many panels are cut from it. A new
  pattern has one, Cotton Poplin. The plus on **Fabrics** adds a ready one by
  name: Cotton Poplin, Wool Suiting, Silk Satin, Classic Cotton Denim or Cotton
  Single Jersey. It is copied into the pattern, so changing it changes no other
  file. Double-click a fabric to rename it; right-click it to copy or delete it.
  - **Give panels a fabric**: select one or more panels and choose it under
    **Fabric** in the Attribute Editor. A panel with no choice is cut from the
    first fabric in the list; an instance, or a piece split off a panel, from
    what the panel it comes from is cut from, until you choose another.
  - **Grain**, under the panel's fabric: which way the fabric's warp, its lengthwise
    threads, runs in the panel. 0° is straight up in the panel, 90° across it (as
    in a waistband, a cuff or a collar), 45° on the bias. An instance or a piece
    split off follows its source, and a mirrored one is turned the other way.
    View > Grain on the table, off until you ask for it, draws an arrow on every
    panel along its warp: select a panel and drag an end of its arrow to turn it;
    Ctrl holds it to every 15°, Esc drops it.
  - **Look**: choose the fabric's row. **Front** and **Back** are its colours;
    the back is a darker shade of the front until you pick one. Click a colour
    to pick another: the cloth changes in 3D and on the table while you move
    through the colours. OK keeps the new one, one undo step; Cancel brings the
    old one back. The arrow beside **Back** makes it the darker shade again.
    Panels have the front's colour in 3D and on the table, where thin lines are
    drawn darker on a pale cloth, and creases keep their colour. A selected panel is
    amber in 3D, and a frozen one that is selected is a pale sand colour.
  - The Pleated skirt sample (File > Samples) has two: navy, and red for one
    pleat. In Fitted shirt and trousers the shirt is poplin, the
    trousers denim, and the Thigh-high stockings are jersey.
- **Physics** of a fabric, in the same place: the numbers that say how it
  falls. Type one, or pull it sideways; point at its name to read what is usual.
  Each panel falls by the numbers of its own fabric, and the cloth carries on
  from its drape. They are part of the pattern: saved with it, and undone with
  Ctrl+Z. The numbers of the ready fabrics:

  | Fabric | Thickness | Weight | Stiffness: warp | weft | Friction | Stretch: warp | weft | bias | Damping |
  | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
  | Cotton Poplin | 0.1 cm | 200 g/m² | 5 µN·m | 5 µN·m | 0.35 | 1 % | 2 % | 1.2 % | 30 % |
  | Wool Suiting | 0.06 cm | 210 g/m² | 10.6 µN·m | 7.6 µN·m | 0.35 | 2 % | 3 % | 4 % | 20 % |
  | Silk Satin | 0.02 cm | 70 g/m² | 1.2 µN·m | 0.8 µN·m | 0.2 | 1 % | 2 % | 5 % | 20 % |
  | Classic Cotton Denim | 0.08 cm | 350 g/m² | 36 µN·m | 18 µN·m | 0.4 | 1.5 % | 3 % | 0.6 % | 40 % |
  | Cotton Single Jersey | 0.07 cm | 145 g/m² | 0.8 µN·m | 0.5 µN·m | 0.4 | 15 % | 30 % | 6 % | 50 % |

- **Weight** is what a square metre weighs, and **Stiffness** how hard the
  fabric is to bend, as textile laboratories measure it (bending rigidity). A
  fabric that is stiff for its weight, as denim, falls in few wide folds; a soft
  one, as jersey, in many small ones. Twice as heavy and twice as stiff it falls
  the same. It has two numbers, B-1 and B-2 on a data sheet of the FAST test: along the **warp** is how hard it
  is to bend so that the warp threads curve, and along the **weft** so that the weft's do. A woven fabric is mostly
  stiffer along its warp, so turning a panel's grain changes how its hem falls.
- **Stretch** is how much longer the fabric gets when it is pulled, as the FAST
  laboratory test measures it. Along the **warp** and the **weft** it is pulled by
  100 gf for each cm of width (E100 on a data sheet); on the **bias**, halfway
  between them, by 5 gf (EB5). Pulled half as hard it gets half as much longer;
  at 0 it does not stretch. A woven fabric gives little along its threads and
  much on the bias, which is why a skirt cut on the bias clings and falls softly.
  A pattern saved before version 0.3 has fabrics that do not stretch, so it
  falls as it did.
- **Damping** is how fast the fabric stops swinging by itself, as its threads rub
  on each other where it bends: at 0 only the air stops it. It does not change
  how far cloth sags at rest. Cloth whose seams are still closing is not slowed. A pattern
  saved before version 0.3 has 0.
- **Friction** is how firmly it holds on the body, the floor and other cloth: at
  0 it slides freely. Where two fabrics touch, it is halfway between theirs.
- **Thickness** can be from 0.1 mm to 1 cm. The 3D view draws the cloth this thick: its front and back
  lie the thickness apart, joined by a band along every edge of a panel, so a
  hem in wool shows a thicker edge than one in silk. Layers of cloth that touch
  rest further apart in a thicker fabric, by as much as it is thicker. It does
  not change how stiff the fabric is: that is a number of its own. A pattern
  saved before version 0.3 keeps the stiffness its thickness gave it.
- **Body wireframe**: View > Body wireframe draws the avatar's triangles over it
  in 3D, also while you choose an avatar, to see how fine and how even its mesh is. It is only
  a view, and is not saved. A very detailed avatar looks nearly black until you come closer.
- **Floor grid**: View > Floor grid draws or hides the floor's grid in 3D. It
  is only a view: it changes nothing in the simulation, and is not saved.
- **What is slow**: View > Developer (Ctrl+Shift+D) opens a dock with the
  frames of the two views and the cloth's steps of the last five seconds,
  each split into its parts, such as the search for cloth near cloth and the
  edges. A part that is a group of smaller ones, such as the search, is one
  line with one colour; a click on it shows its own parts, in the table and in
  the bars, and another makes it one again. Copy as text puts the numbers on the clipboard, to add to a report
  that something is slow ([benchmarks](benchmarks.md) says what each number is).
  A white line marked "new cloth" shows where another cloth starts: another
  sample, the cloth dropped and draped again, or carried over an edit. Reset
  forgets what was kept, to time a new case from nothing.
  "Colour the cloth by" colours the cloth in 3D by what it is doing: how much longer or shorter its threads are, how far it is
  sheared or bent, how fast it goes, what presses on it, or how its **seams** are doing: green where a seam is shut and the two
  panels are one cloth, light blue where it is still being drawn together, red where it waits because both sides are held or
  frozen. The text beside it counts those stitches. It works while the simulation is
  paused too: then it shows the latest step, so that one moment can be looked
  at in each way.

### Selecting and editing

- **F frames the selection**, as in Maya, in the view that has the keys. On
  the table: the selected corners, else the selected edges and lines, else
  the selected seams, else the selected panels. In 3D: the selected panels
  and seams, and the camera then turns about them. With nothing selected, and
  with View > Frame everything, the whole pattern or garment is framed.
- **Gizmos as in Maya**, in the 3D view and on the table alike: Q selects
  only, W moves (in 3D an arrow per axis, a square per plane, the middle across
  the view; on the table no gizmo: the panel itself is dragged), E turns (a ring per axis, one about the line of sight, and
  between them a ball that turns it freely, as Maya's trackball; on the
  table one ring), R scales along the panel's own x and y, or evenly by
  the square between them or the middle; its z is grey, since a panel has no
  thickness. In 3D they are drawn in flat colours, in front of everything.
  Ctrl: whole centimetres, steps of 15°, steps of 10 %.
  Once there is cloth, the 3D gizmo stands on the selected panel's cloth and
  follows it; turning is about where it stands.
  Moving and turning only place a panel; scaling changes its shape. A panel
  that starts with a rectangle, a circle or a ring of plain numbers is scaled
  by those numbers, with no layer added; if a formula sets a length, or the
  panel starts with an instance, the scale is a Scale layer, which can be
  edited, switched off or undone like any other. A Scale layer you add by hand
  stays yours: the gizmo changes it. Whichever way, the middle of the panel's
  box, where the table's gizmo stands, stays where it was on the table and in
  space. Several selected panels
  scale together (evenly): on the table about the middle of the group, in 3D
  each about its own place.
- **Selection modes**: below the tools in the toolbox, what a click or a box
  takes on the table: **panels** (key 1, as the program starts), **corners**
  (key 2), **edges** (key 3) or **seams** (key 4). In the corner mode every
  panel shows its corners: one is clicked or dragged without choosing its panel
  first, and corners of several panels are selected, dragged and deleted
  together, each drag or Delete one undo step. An instance's corner dragged with
  the same one of its source only follows it. The docks show the panel of the
  corner picked last, and the table its lengths, also while a corner is
  dragged; a double-click on one types it. Delete on a corner that a shape made (a rectangle's)
  takes nothing away: it says which layer the corner belongs to and opens that
  layer in the Attribute Editor. In the edge mode a click on an edge
  selects it, and so does a click on a line inside a panel or on a pleat's fold, which are lit under the
  pointer as edges are; a box takes lines with edges. With one line selected, the Crease, Curve, Length and
  Split tools act on it as soon as they are chosen. A double-click on a crease or on a pleat's fold opens
  the card of its crease; on any other line it types its length. In the seam mode a click on a sewn edge, or on the dotted link
  between the ends of a seam, selects the seam; a box takes the seams by their
  sewn edges, not by their links. In these three, Shift or Ctrl adds one or, on
  a selected one, takes it out, and what a click would take is ringed or lit
  under the pointer.
  Escape, with nothing held, goes back to panels, and so do Move, Rotate and
  Scale, and the Curve tool once there are handles to drag. The Point tool does
  too, except in the corner mode, where the new corner is selected. Curve
  handles and typing a length on the table are in the panel mode. The drawing
  tools pick what they need in every mode, and the 3D view selects panels in
  every one.
- **A box takes what it touches**, in every mode: a panel it reaches into, an
  edge or a seam's edge it holds or crosses, a corner inside it. While it is
  dragged, what letting go would select shows: panels filled, edges lit, corners
  ringed. What is selected
  stays marked only if it will stay selected, as with Shift or Ctrl.
- **Selected edges** are thick and amber on the table, on one panel or on
  several. With two selected, the Sew tool's key (S) sews them as pieces lying
  side by side meet; if the wrong ends meet, twist the seam on its card. With
  one selected, V bends it and shows the circle in its middle, M mirrors the panel across
  it (a straight edge), and the Length tool on the shelf opens its length to
  type. Delete does not remove an edge.
- **Selected seams** are wider on the table, their second side green, with amber dashed lines and rings, and amber in 3D; their rows are marked in
  the Outliner, and the Attribute Editor shows their cards, where each can be
  twisted, switched off or removed. A card is one line, saying what it sews and how long. A click on it opens its
  numbers (**Fold**, **Opens**, **Hold**), to type or pull them, and closes it again; its tooltip says
  them too. While the pointer is on a seam's card, its two edges
  are lit on the table.
- **Editing on the table**, and in 3D on the selected panels: Delete removes
  the selected seams, or the selected panels, or, with corners selected, the
  ones added with the Point tool; Ctrl+C remembers the panels, Ctrl+V pastes
  copies with their
  middle under the pointer, each in its place in the group (a copy follows the
  same parameters and is turned on the table as its panel is); on the table they follow the pointer until a
  click puts them down, and Escape takes them back. Ctrl+D
  duplicates the selected panels just right of them. Copies come sewn to each
  other as their originals are (a front and a back, a dart's legs); a seam to a
  panel that was not copied is not.
  Each is one undo step. The table's origin is drawn
  with its grid: the x axis in red, the y axis in green. The keys work while
  the table (or the 3D view) has the focus, so typing in a field or in the
  Outliner is left alone.
- **Selecting several panels**: Shift- or Ctrl-click adds a panel to the
  selection or, on a selected one, takes it out; a box dragged on empty table
  selects the panels it touches (Shift or Ctrl adds them to the ones
  selected). Dragging one of the selected panels moves
  them all, and the rotate gizmo turns them all about the middle of the group;
  each is one undo step. A click on one of them selects it alone. The last one
  added is the one the docks show; the others are drawn as selected, and the
  gizmo stands at the middle of the group. Every selected panel is amber
  in the 3D view and has a lit row in the Outliner, and panels are picked there
  too: Shift- or Ctrl-click on a panel in 3D adds it or takes it out, Ctrl-click
  on a row of the Outliner does the same, and Shift-click on a row adds every
  row from the current one to it.
- **Selecting corners** in the panel mode: with one panel chosen, a box dragged
  on empty table that touches only that panel selects its corners inside it
  (Shift adds them to the ones already selected; Shift-click on a corner adds or
  takes it out); a click on empty table, or a box over nothing, chooses nothing.
  The corner mode, above, takes the corners of any panels.
- **Along one axis**: Shift held while a corner (or the selected corners), a
  curve handle, or a panel (or the selected panels) is dragged keeps it on the table's x or y,
  whichever the pointer moved furthest along first; a dashed line in that
  axis's colour shows it, and the numbers beside the pointer end in "x only"
  or "y only". The other coordinate does not change at all. With Ctrl as well,
  the free one is put on the grid.
- **Taking a drag back**: Escape while something is held, on the table or in
  3D (a panel, corners, a handle, a gizmo), puts it back where the drag began,
  and so does choosing a tool; the drag leaves no undo step. In 3D another
  mouse button pressed meanwhile changes nothing.

### Files and keeping your work

- **Files**: save and open (`.twintail`, plain text), undo. One file holds
  the whole scene, so it opens the same on another computer: the pattern, where
  its panels stand, the avatar itself (its points and triangles, not a path to
  the OBJ file, and how that file was read), and the scene as you left it: the
  draped cloth, particle by particle, the panels deactivated and frozen, the panels and
  seams hidden, and the body hidden or see-through. An opened file stands still, as it was saved; Play
  carries on from there. A new pattern, or a file saved without an avatar,
  takes the body that is shown. With the shipped avatar a file is about 650 kB,
  about 950 kB with the trousers draped. Names of files and folders may use any
  letters. Files saved by 0.1 open in every later version; 0.1 does not open
  files saved by a later one. A file with a line that cannot be right (a number
  that is not one, a particle distance outside 0.5 to 5 cm) is not opened, and
  the line is named. Neither is a file that lost its end, as after a copy or a
  download that broke off. An avatar holds at most 10 million points and 10
  million triangles: a larger one is refused when it is put on.
- **Unsaved work is not lost by accident**: the title shows "*" while the
  file differs from what you see, and closing the window, New, Open and a
  sample ask first (Save, Don't Save, Cancel). Whatever the file holds counts,
  the cloth too: playing or pulling it shows "*". Undone, or put back, counts
  as saved. Hiding a panel and seeing through the body are not undo steps; hiding the body is. Not
  in the file, so no "*": the selection, the tool, the cameras and which views
  are shown. Save first takes what is typed in a field, as a click anywhere
  else does, and writes the new file beside the old one and puts it on the disk
  before it takes the old one's place, so that a power cut leaves the one or the
  other. If another program holds the
  old file, Save and Export OBJ try again for about half a second; then they say
  that the file could not be written, and the old one is as it was.
- **After a crash**: while there are unsaved changes, a recovery copy is
  written after every change (on Windows in
  `%LOCALAPPDATA%\Twintailor\recovery`); your file changes only when you save.
  A change here is a finished drag or typed value, undo and redo, hiding,
  deactivating or freezing, and the cloth as it comes to rest: hanging still while it
  plays, Pause (a change pauses it), the end of a pull, Reset. While the cloth
  moves or is pulled nothing of its motion is copied, nor the undo step Play
  makes, so after a crash the cloth is as it was before Play; it is copied
  when it hangs still or is stopped. A drag or a typing that goes on for half a minute is
  copied too. If the program stopped before
  the work was saved, the next start offers the copy: Open (Save then writes it
  to the pattern's own file), Delete, or Not Now, which asks again at the next
  start. The undo history does not come back.
- **A crash report**: if the program did not close properly (a crash, an error
  it cannot go on from, or an end from outside), the next start puts a report
  into `%LOCALAPPDATA%\Twintailor\crash-reports`, a folder for each, and says
  where. `actions.log` lists the last things the program did, and the error if
  it raised one; `pattern.twintail` is the pattern as last copied, without its
  avatar, if there was unsaved work; and `crash.dmp`, if it crashed without
  raising an error, which shows where it was to someone with that release's
  debug symbols ([building](building.md#reading-a-crash-dump)). The last five
  reports are kept. Nothing is sent anywhere. The log holds no names of panels
  or of your files, though an error's words may name a file; the pattern is
  your work; and the dump holds pieces of the program's memory, such as parts
  of your work and your user name. Look at a report before you share it.
- **Not enough memory**: a change, undo or redo, opening or saving a pattern,
  or reading an avatar that there is not enough memory for does nothing, and
  the help line says so.
- **After an error**: if the program meets an error it cannot go on from, it
  writes the recovery copy at once, says what happened and where the work is,
  and closes. If what fails is making the avatar ready for the cloth, the cloth
  mesh, the cloth or a recovery copy, the help line says so and the program goes
  on. A mesh that cannot be made as a panel is removed leaves the other panels'
  cloth as it was.

### The window

- **The window** is laid out as Maya is: a row of actions under the menu
  (new, open, save, undo, redo, play and pause, reset, reset the selected panels, cloth mesh), a shelf of tools to make
  things (Draft, Sew; Draft in groups: shapes, what changes an edge
  or a line, the folds, what repeats a whole panel, measuring the body, and
  the panel's formulas and place), a toolbox at the left edge (Select, Move,
  Rotate, Scale, the selection modes, and the view layouts), the 3D
  view and the table side by side (or stacked, or either one alone), and dockable panels
  that fold and stack as tabs (tabs on top): the Outliner (which also shows
  or hides the body, or makes it see-through) and Parameters on the left, the Attribute
  Editor on the right (a panel's operations as layers, and how fine its cloth is; or the
  simulation's or a fabric's settings).
  Its 3D view is drawn by the graphics card, with Vulkan.
- **In a terminal** `twintailor-cli --version`, beside the program, says which version it is, as
  Help > About does: `Twintailor 0.2.0+90 (702127cc), built 27-12-2026 17:08` is 90 commits
  after the release 0.2.0. A release has no `+`.

## Export

File > Export OBJ… (Ctrl+E) writes the garment to a Wavefront OBJ file, for
Blender, Maya or any other 3D program:

- **The cloth as it hangs.** Before Play, or after Reset, the panels flat (or
  wrapped) where they are arranged in space. It is always the pattern as it is
  now, also with only the table shown. Exporting does not step the cloth,
  change the pattern or clear the "*".
- **In the units and axes of the avatar's file**, so it lines up with the
  character it was draped on: an avatar loaded in metres with Z up gets its
  garment in metres with Z up, and one given a height of its own gets it in the
  numbers of its file again. The first line names the unit. The shipped avatar
  is in cm, Y up. The body is not in the file: load your own avatar file beside
  it.
- **One group per panel**, named after it (spaces become `_`; a name used
  twice gets a number). Hidden panels are left out, and the help line says how
  many; deactivated panels are written where they stand.
- **Closed seams are joined**: the two sides of a seam sewn edge to edge share
  their points, so the garment is one surface there. A pleated edge stays a
  layer of its own under what it is sewn to.
- **UVs are the pattern as it lies on the table**: each panel turned and placed
  as there, all of it in the square from 0 to 1 with one scale both ways. Move
  panels apart on the table to keep their UVs apart. Hiding a panel does not
  move the others' UVs.
- **Normals** are smooth across closed seams, as the 3D view shades them, and
  each panel's front (the side the table shows) is the front of its faces. On a
  fold the cloth faces out of the fold, so it is shaded round it.

In Blender, File > Import > Wavefront (.obj) brings the garment in as one
object; switch on "Split by Group" for one object per panel. Give the garment
and the avatar the same Scale and axes there. Blender reads one unit as a
metre, so files in cm need Scale 0.01 to get their real size.
