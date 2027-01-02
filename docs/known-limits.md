# Known limits

The limits are grouped by [module](architecture.md#modules), whose codes are also the labels on GitHub. What is planned is in its
[milestones](https://github.com/sstarosz/Twintailor/milestones).

## PAR: parameters and formulas

- A parameter's kind (a length or a share) is chosen when it is made and cannot be changed; make a new
  one. Only a parameter alone in a field is checked for its kind: a formula such as `hem / waist` is taken
  as it is. Angles and plain numbers are not told apart from lengths: they come only with the samples.
- A typed formula may hold at most 200 numbers, names, brackets and minus
  signs. Put a part of a longer one in a parameter of its own.
- A length is named one edge at a time (Measure with one edge selected); a line inside a panel is not
  named this way, though one whose length is typed as a parameter's name is typed as that parameter. The
  name is asked for in a bar on the table, `length1` and on if it is kept. An edge whose
  length was typed as a parameter's name by hand (a rectangle's width `= width`) is named already, on both
  sides that share it; to name one side alone, give it "Edge only" first.
- A length that is a parameter's name is changed only as that parameter: on the table it cannot be given a
  plain number again (do it in its layer, in the Attribute Editor). The corners at its ends are not dragged.
- One panel cannot yet follow another panel's edges (a collar as long as the neckline, a sleeve's cap as long
  as the armholes); that comes with the band along an edge.

## SHP: shapes and lines

- A point's distance from its corner is drawn on the table only while its card is open (a
  double-click on the point); on a curved edge the arrow is drawn straight. A drag of a point
  changes its Point layer's offset only while no later layer moves corners or depends on it: after
  a Scale, a Set length, a cut, pleats or a mirror in place, and where another point was put later
  on an edge this point ends and is not dragged with it, it adds an Adjust point, as a drag of any
  other corner does; the
  card's **Moved** does not show that Adjust point. A point, or a line's end, put beside another point on
  one edge is measured from the corner on its other side, so that it stays where it is when the first is moved.
  Put between two such points it is measured from the nearer one, and moves with it. A point cannot
  be moved past another on its edge: the layer of the one behind then says that it is past the edge, until either
  is moved back. A point in a file saved before is a share of its edge until its measure is changed.
- Lines inside a panel: they are straight or have one bulge (no S-shaped curve yet), and a line cannot be
  sewn to yet. A line highest nearer one end is not trued
  across pressed pleats, as an arc is. The point an end of a line leaves when it is dragged elsewhere stays
  on its edge, since something else may use it: delete it if it is not wanted. A line must stay inside the
  panel as it is where the line is drawn: one that leaves it is a problem of its layer. A mirrored panel (a mirror applied last) takes no line end inside it
  yet; its corners and edges take lines. Mirror does not copy lines. A line made with
  Line (an angle) stays where it was drawn when a corner moves. Files written before
  this form of LineBetween are not read.
- A line's length (the distance between its ends) works for a line whose two ends are corners of the outline; a distance between a point inside the panel and another, one measured along a curve, and one that places a point from a distance are not there yet.
- Set length moves the two corners of an edge along the edge until it has
  the length; the edges beside it slant. It keeps both ends moving evenly, or
  the start or the end where it is (the anchors on the table, or the layer's
  "Keeps" list; on a half panel the table keeps the corner on the mirror
  itself). It works on straight edges and circular
  arcs (an arc keeps its angle) and free curves (their handles move with their
  corners); a free curve whose handles alone are longer than asked, a whole
  circle and a full ring's closing slit cannot be given a length, and the
  layer says so. Lines
  drawn before it follow the corners they end on, as they do for a moved corner. The ends
  of an edge whose length a formula sets cannot be dragged.
  On a rectangle, a double-click on its top types the width, which the
  bottom shares, until "Edge only" is chosen. Scaling a
  panel that has a Set length adds a Scale layer instead of changing the
  rectangle's numbers.
- A shape's card opens again only by a double-click inside the shape in the panel mode, and only on the
  panel it was drawn as: an instance or a copy shows its numbers in its source's or its own layer. Numbers
  cannot be typed during the drag, only once it ends, and a click with the Rectangle, Circle or Ring tool,
  with no drag, makes nothing. A ring's drag sets only its outer radius: its inner edge is a quarter of the
  way out, and it is always half a turn until the card changes it. The card stays where it opened: a shape
  typed much bigger can grow under it.

## OPS: operations

### Darts

- A dart inside a panel divides the edge it is measured from at its foot: the edge has a corner
  there, its length is written in two parts, and a new seam over it is sewn along both parts (the
  Sew tool with several edges). A seam that was there before the dart stays one seam.
- A dart inside a panel is measured from one edge, chosen when it is made (the one it stands
  most upright on, or for one drawn by hand the one it is most nearly square to). It cannot be
  measured from a line, from a corner or from two edges at once. It leans up to 80 degrees from
  square to that edge. Ctrl squares it, or leans it 45 degrees, only while it is drawn: its tip
  dragged afterwards turns it freely.
- Only the four corners of a dart inside a panel are checked against the outline: one whose legs
  reach over an armhole, a line or another dart is not refused.
- A corner of the mirrored image of a dart cannot be dragged; drag the dart on the drawn half.
- The corners of a dart are not moved one by one: a drag of one changes the dart's numbers (its
  depth, width, tail, lean), so the dart stays symmetric about its middle line. A dart with one leg
  longer, or with its widest place off the middle, cannot be made yet.
- A dart deleted or switched off in the layers leaves the seam over its edge as the two seams the
  dart divided it into, side by side on the whole edge; they are not made one seam again. A dart
  switched off keeps the seam of its legs: it stays in the Seams list, grey, and sews nothing until
  the dart is switched on. Where that seam was deleted by hand, the dart switched on gets it anew.
- The numbers of a dragged dart are whole millimetres; Ctrl, which snaps a dragged corner to the
  grid, does not make them rounder than that.
- A Cut or a Split through a dart inside a panel is refused: neither piece could keep its part of
  the dart. Keep the line clear of the dart.
- A dart into an edge is square to its edge: it cannot lean, because its two legs would not be the
  same length, and a real one that leans has its edge trued for that. Only a dart inside a panel leans. Its tip
  can be moved off by an Adjust point added in the layers by hand; the legs are then sewn at the same
  share of each.
- The dart is cut out of the pattern, a dart inside a panel as a hole. Its cloth is not kept folded inside the garment, as a sewn
  dart's is, and there is no choice of which way it is pressed.
- A dart's place is measured from the corner of its edge that was nearer when it was made. The card
  does not change that, or type the place: drag the tip, or type "From the start" in the Attribute
  Editor.
- Only the tip is checked against the outline: a dart whose legs reach over another edge, or over
  another dart, is not refused.
- Concave legs can bow only as far as lets them meet at the tip without crossing; the card makes a
  larger bow that much. A bow given by a formula that is too large is a problem of the layer.
- A seam that a dart divided stays in two when the dart is switched off or removed. Undo takes the
  dart back whole.
- A dart added to a panel does not sew itself in the panel's instances: sew the legs there by hand.
- In 3D a dart is drawn as a seam like any other.

### Creases

- Only creases of 160 degrees or more that run across the edge (within about 12 degrees of a right angle) are
  counted as laying cloth over itself when a seam is sewn. A fold of
  90 degrees, one at a slant, or a crease that has opened past that where it meets the edge (a seam across the
  middle of a skirt) is sewn at the edge's flat length, so the edge is pulled to a band as short as what shows.
  A fold parallel to the seam (a collar over its stand, a cuff folded in half) is not affected.
- A seam across a turned up hem is sewn right only if both of its sides have the crease, at heights that differ by less than
  0.5 cm, and nothing else is folded on one side only (a tuck in the front alone): with one side turned up and the other flat, the turned up part is left out of the seam on one side. While such a
  seam is being sewn, the Sew tool still gives the length of the part that shows for each side.
- Cloth pressed by creases stretches a little by itself, up to 6 % in a pleat pinned by its top, and up to
  10 % at the edge of one sewn to a band.
- A skirt of creases that stay shut the whole height is as narrow at the hem as at the waist: on the avatar a
  72 cm tube does not hang on the hips whatever the hold, and ends between the thighs. A skirt needs creases
  that open towards the hem (**Opens**).
- Creases are made one at a time: the Crease tool makes one that does not open, and a school skirt of 24 knife
  pleats is 48 lines and 48 creases, each with its Opens set on its card or in the Attribute Editor.
- A crease opens evenly over its whole line: it cannot stay shut down to the hips and open below. A cut that
  shortens the line fits the whole opening into what is left of it.
- A skirt of opening creases on a band settles from the waist onto the hips on the avatar, as the skirt of the
  Pleats layer does, and its hem is uneven by the closing seam.
- Creases that cross each other, or a crease crossing a pleat's line, are not meshed: the panel shows "no mesh",
  until they are put right.
- A crease laid folded in 3D must run from one side of the panel to another and be straight. One that ends inside
  or is curved is held by the cloth alone, and a crease put on cloth that is draped already turns it only as
  far as the cloth lets it. A pleated panel (a Pleats layer) is not laid folded along its creases.
- Folds pressed by creases come to rest when each fold is two particle distances wide or more. A narrower
  fold can twitch: a knife pleat of 3 cm folds at 2 cm goes on moving at up to 12 cm/s. A smaller particle
  distance on that panel lets it rest.
- The cloth beyond a crease holds its shape as the cloth does: a long flap of soft cloth sags beyond a crease
  turned 90 degrees, as the cloth does anywhere. Nothing stiffens it yet (an interlining).
- Which way a crease folds is by the panel's front and back, and a click on the table folds towards the front;
  the table cannot show the back, so a fold towards the back is told by its dash and dot.
- A fold of 180 degrees stops 7 to 13 degrees short of the full turn, more with finer particles, so that its two
  layers lie as far apart as cloth keeps from cloth with the crease between them. Any other angle is turned as
  asked.
- Pleats folded 180 degrees lie flat and hardly show, and a step of the Pleated skirt takes about three times as long with
  them. The pleated samples fold theirs 140 and 145 degrees.

### Pleats

- A pleat's stitch-down, which holds a fold in front of the cloth on its hip
  line, holds it no further off than the layers between are thick, but lets it
  lie aside by as much, about 4 mm: held straight across the cloth like the
  band's stitches, the folds of knife pleats, all laid one way, turn the skirt
  round the waist.
- A pleated skirt whose hem is cut on a slant after the pleats does not hang
  still: its pleats twitch now and then, up to about 7 cm/s for a moment.
- Pleats on a straight edge need the side across to be, where the Pleats layer comes, a straight edge
  parallel to it: a panel is pleated before its hem is curved or cut, not after. Layers after the pleats
  may shape the hem and the sides, and each pleat's lines then run on, square to the pleated edge, to the
  first edge they meet. A layer after the pleats that moves the pleated edge itself, as a curve on it or
  a length that moves one of its corners, is refused: put it above the Pleats layer. A cut leaves every
  pleat to what is left, with the lines on its side, so that the pieces of a split fold as the whole did.
- A hem shaped after pressed pleats is trued: the line drawn is the line the hem has with the pleats
  folded, so on the flat pattern the face's hem is steeper than the line between its ends, and so is a line drawn
  across them below the hip line.
  Not trued: a hem made a free curve, a cut or a line that crosses a pleat above its hip line, and the
  piece a cut removes, which keeps the drawn line and so does not fit the trued hem exactly. A trued
  line's handle, in its middle, stays on the line as drawn: on the sample's skirt that is on its zigzag,
  but across a few wide pleats it can be off it by as much as the zigzag rises across one pleat. A line is only a mark: a ribbon on it is not cloth of its own yet, and it gives the
  pleats no stiffness. An edge is trued to the straight line or the
  arc between its ends, so a hem that rises smoothly round the body, as the Pleated skirt sample's from
  the wearer's left side to the right, is a straight slant on each half: up to 5 mm off a smooth wave,
  with a slight point at each side seam.
- After a split of a pleated panel the two cut edges are sewn back by hand with the Sew tool. A seam follows
  a whole edge across a split. A point the Point or Line tool puts on a sewn edge leaves the seam whole; one that other means put (a sample written
  in code) leaves it sewing only the part before the point. A seam that ends part way along an edge, past a
  point on it, keeps that end as a share of the part after the point, so moving the point moves the seam's end
  too. A seam is not broken in two at a point: to leave part of it open, its end is dragged, and a second part
  is sewn by hand. The ends of two lines that meet across a seam are not held together. A pleat a split
  goes through is stitched down and sewn through at a seam on the pleated edge only while a seam that is
  on sews its two pieces to each other, and it lies as its neighbours do only if that seam folds the cloth
  (its fold, 180°). A split that is not down the pleat's inner fold cuts one of its layers in two: that
  layer is not sewn through at the seam on the pleated edge. The two pieces are laid one by one, not folded
  into each other, so the cloth starts with some triangles through each other there. In cloth 5 mm thick
  the hems of pleats twitch now and then, a few cm/s.
- Every pleat of a layer has the same depth and turns the same way, spread evenly along the whole
  edge. Pleats on part of an edge, or of different depths, are separate panels sewn together.
- In 3D a pleat is two creases folded right back, and the cloth folds along them as along any crease:
  it keeps its folds, about 85 % of a full turn, and is otherwise free, so the pleats open where
  something pulls them open. With a hip line the fold is also sewn to the line it is laid on, from the
  pleated edge to the hip line. Box pleats can still pass through themselves near the pleated edge, and one
  box can end up through the next along its whole length.
- A few particles of cloth wedged in a fold at the armpit can tremble: the T-shirt over trousers can still move at a little
  more than 1 cm/s after 6 seconds, at some particle distances. A particle pressed between the
  arm and the next layer is stopped by the room it has, which grows and shrinks as the fold beside it moves.
- A pleated skirt whose pleats are stitched down can, seldom, go on trembling beside its waistband: the Flared pleated skirt
  sample did in 1 of 80 starts, at 1 cm a second after 12 seconds.
- Where a cuff closes round the wrist one particle at its seam can go on jumping by a quarter of a millimetre: the
  body's nearest side changes under it. The Fitted shirt and trousers sample does so in 1 of 24 trials.
- A skirt with stitched-down pleats takes some seconds to rest: the Pleated skirt sample moves 1 cm a second
  after 3 seconds and is still after 6. It shows a ridge across it at the hip line,
  where the stitches end. Box pleats stitched down still pass through themselves (see above).
- A seam on a pleated edge is sewn through each pleat only at that edge. Beside the
  stitches the layers are kept in their order, the cloth that shows in front, two triangles from each
  stitch; further from it they are kept apart as all cloth is, by more than the fabric is thick, so a
  pleat is a little thicker there than at the seam. Keeping that order costs time: about an eighth of a step of the
  Pleated skirt sample. A fold that is stitched down is held two layers in front of
  the cloth it lies on, but no more than 3 mm: in a thicker fabric it lies nearer than its layers are thick. A pleat near the side of its panel is sewn on under the
  next panel only where one seam sews both to the band: with a seam to the band for each panel it is sewn as far as its own panel goes. The last few millimetres of a pleat's layers can be left unsewn, where they
  end too near another particle of the edge for one of their own. A corner of a panel that lies inside a
  pleat is held two thicknesses under the cloth that shows, so a side seam that ends there is that far open
  at the band. In cloth 5 mm thick with a hip line near the band, a few of these stitches can stay open.
- The stitches that hold a pleat down are not seams: the table draws them, but they are not listed, the
  3D view does not draw them, and one that stays open is not marked. They start at the pleated edge and every pleat of a layer is stitched as far:
  stitches that start lower, or differ from pleat to pleat, need the stitch tool, which is to come.
- Pleats in a file saved before Stitched down was a number are opened stitched down to their hip line,
  as they draped then.
- A round fold (Hold less than 100 %, in thick cloth) is as smooth as the mesh is fine: a loop with a radius of
  0.8 cm is bumpy with particles 1 cm apart, and wants 0.7 cm or less, which makes the cloth slower. Hold
  sets how round a fold is and how firmly it is kept together; the radius has no number of its own. In
  thin cloth, or with particles far apart, a fold held less is sharp as one held all the way: its radius
  is under half the distance the layers keep. At an end on a sewn edge a fold is sharp, also where nothing
  is sewn across it there.
- A pleated panel's particles are as far apart as any other panel's. A pleat shallower than that has
  no particle between its folds and folds badly: give the panel a smaller particle distance.
- A pleated panel is arranged with its pleats folded all the way: as wide as its pleated edge from top
  to bottom with no hip line, as wide as its hips with one, until its stitches draw the top in. Wrapped all the way round a body that is wider than that, as a 72 cm skirt round
  the hips, it starts inside the body and the cloth can be thrown about. Wrap it less, so that it stands
  clear, and let its seam draw it shut.
- Pleats fan out only on an arc that curves into its panel and has, across the panel, an arc about the
  same centre, as the inner edge of a ring has its hem. Not on the hem of a ring, not on a free
  curve, and not on a straight top of a panel that is wider at the hem: such a skirt is drawn as a ring.
  Where the hem was cut or curved before the Pleats layer, the layer is refused and says why.
- Pleats that fan out have no hip line: the ring's sweep sets how wide the skirt is at the hips.
- A ring with its pleats goes at most 359 degrees round, so a full circle cannot be pleated: make it of
  two halves, as the Flared pleated skirt sample is.
- A hem or a line shaped after pleats that fan out is not trued: worn, the hem of a ring cut on a slant
  after its pleats is not the line drawn.
- A very full fan (the Flared pleated skirt sample with `flare` at 120 degrees) stands out stiffly while
  its folds are pressed flat all the way, and its layers cross here and there; so they do with pleats
  deeper than about 3 cm. Opens on the Pleats layer lets the folds open towards the hem.
- How a pleat's folds are pressed (Angle, Hold, Opens on the Pleats layer, or a Crease on one fold):
  - The seam on the pleated edge sews the pleats folded flat whatever the Angle is. An Angle much under
    180 pulls against it: on the Flared pleated skirt sample 150 degrees is fine, at 120 the waist is
    stretched (54 %) and layers cross, at 90 a seam stays a little open. Use Opens for folds that are
    pressed at the waist and soft below: 60 degrees hangs clean, 120 with a few crossings, 180 restless.
  - A Hold under 1 lets the layers of a pleat pass through each other: about 400 crossings on that
    sample at 0.5 and under, against none at 1.
  - A Crease on a fold cannot turn it the other way, and has no card on the table: its numbers are typed
    in the Attribute Editor. The first click only makes the layer, with the numbers the fold had.
  - A fold is named by its pleat's number from the edge's start. With fewer pleats a Crease on a pleat
    that is gone shows a problem and does nothing; pleats are not renumbered to keep it.
  - The line a fold is laid on has no name, and stitches are one number for all pleats of a layer.
  - Pleats always start folded shut in 3D and open in the first moments, also ones not pressed at all.
- A fanned skirt narrower at the hips than the body is not pushed out before it is sewn: the Flared
  pleated skirt sample with `flare` under about 40 degrees starts inside the hips, one side seam stays
  a little open and layers cross. Give it more flare.
- A fanned panel, and a piece of a ring with no pleats, is laid as a cone round the body only when it is
  wrapped further than its (folded) cloth goes round; wrapped less it is laid flat and folded, and between the two the shapes are mixed, so a
  small change of Wrap near that point changes how the panel starts.
- The Flared pleated skirt sample slides from the waist onto the hips as the Pleated skirt sample does,
  and its waist is stretched there.
- From the pleated edge to the hip line the pleats widen in a straight line. A body that bulges out
  over that line, as a belly and hips do between the waist and their widest, pushes the skirt up into
  ridges: put the hip line higher, or make the width there larger.
- At least 1 cm of cloth shows between two folds, at the pleated edge and at the hip line, and a pleat
  is at least 0.5 cm deep, box pleats included: their boxes cannot touch. An inverted box pleat is at most a
  quarter of the room each pleat has deep: deeper, the folds of two neighbours would lie on each other under
  the cloth in front, and that does not drape. Folds closer than that need
  particles a few millimetres apart all over the panel, and draping that took minutes.
- A pleated panel is placed by the middle of its width at each height; its anchor sets only the height.

### Split and scale

- A Scale layer scales about the middle of the outline's box as it is at
  that layer. On a symmetric panel it scales the drawn half, before the
  mirror: the whole stays symmetric, and the gizmo moves the panel so that its
  middle stays where it was on the table. An
  arc stretched more one way than the other stays a circular arc between its
  moved ends, and a whole circle can only be scaled evenly. A Scale set by a
  formula is not dragged (the gizmo says so); type it in the Attribute
  Editor.
- A panel made by Split is empty while the cut it comes from is switched off.
  Switched on again, its cloth starts anew where the panel is arranged; Undo
  brings the old drape back.

## SYM: symmetry and instances

- An exact copy refuses only new layers of its own: the layers it had when Exact copy was ticked stay,
  and are changed or removed in the Attribute Editor. Exact copy is set only there, not on the table.
- An instance's seams are copied when it is made, or by "Sew as source"; they
  do not follow later changes: a seam removed, reversed, switched off or moved on the source
  stays as it was on the instances. A plain and a mirrored instance are never
  sewn together this way. An instance's seam is found only towards instances
  of the panels its own source is sewn to (a back right that follows the front
  left, not the front right, is not found). Of several instances still free,
  the newest is taken. An edge of an instance that you have sewn by hand to
  something else does not get the source's seam (the help line says how many
  were left out), even where the two seams sew different parts of the edge. Ticking "Mirrored" on one of
  two sewn instances later twists their seams (reverse them). A panel made an
  instance by adding the layer, or given another source, is not sewn by itself:
  press "Sew as source". A seam over more than two panels (a collar round a
  front and a back) is not copied to instances: sew theirs by hand.
- "Split at the mirror" splits at the panel's last mirror only. In the 3D view the instance stands as the half's
  mirror image across the body's middle (x = 0): exact for a front whose mirror line is at the middle; a panel
  mirrored along another line gets its instance away from it, to be placed by hand. Instances of the split panel lose its mirror with it.
- A mirror folds along the whole straight side its edge is part of, not along
  one piece of it. The corners between the pieces go, and a seam or layer that
  used one of them or one of the pieces shows a problem.
- A corner on the line a panel is mirrored across moves only along it, by a drag or by a typed
  number, while the mirror is applied last. Any other corner of the panel does not cross the line,
  which goes on past the mirrored edge both ways: a drag stops 0.1 cm before it, and a typed number
  that would take the corner over it is refused. With "Applied last" off the corner belongs to the
  whole panel and moves any way. The help line does not name the line while the corner is dragged.
  Only a move of a corner is held: a length set on an edge may still turn the line or carry a corner
  over it, a curve may bulge over it, and a shape may be drawn over it.

## LAY: layers

- A typed value or a drag that would break a panel or parameter that works is
  refused. In a panel that already has a problem, a change that mends one step
  and breaks another is taken, if there are no more problems than before.
- Why a layer has a problem is written under its panel on the table, not at the edge or corner it is
  about: core says only which layer it is. Why a seam is broken or left open is said only in its card's
  tooltip. A refusal is said by its edge, corner or line only when the gesture named one; a drag of a
  panel, a seam or several corners is said by the pointer.

## SEAM: seams

- A pleated edge lies 3 mm inside the cloth its seam sews it to, under it. How far is not a number of
  the seam and is not drawn on the table; nor is the sewing through a pleat's layers, of which the table
  shows only the parts of the edge that show. Other seams are sewn edge to edge: no seam has an
  allowance. Which side lies under is told by the pleats: with pleats on both sides the seam is edge to
  edge. Where a fold and the cloth it lies on meet at one place of the band, in cloth 3 mm thick or more,
  one of the two can be less than a millimetre in.
- Where a stretch of a seam starts and ends is a share of an edge (shown as
  %): not a distance in cm from a corner, a notch, or a formula.
- A seam sews the outline: not an internal line (a pocket on a front, a yoke
  line).
- Which way a seam runs, the numbers of its pieces and its stitch lines are
  drawn on the table only; the 3D view shows a seam's lines while it is open,
  and the seam being sewn with its threads.
- Only edges of one panel that meet are put in the order round the outline.
  Edges on different panels are sewn in the order clicked, so the edges of a
  side that goes across panels are clicked in order round the seam.
- A seam is sewn straight on the rule that every panel lies on the table
  front side up. A panel meant to be seen from its back (a lining, a facing)
  has no mark that says so: its edges are turned by hand, with a click on a
  chosen edge (the edges added after the first of a side follow that first).
- The 3D view shows the seam being sewn on the panels as they are now:
  arranged flat, or draped. Panels not yet arranged round the body may lie
  so that a straight seam's threads cross all the same.
- A seam's card lists its stretches in its tooltip only, and has no button to
  open it for changing: Shift+S on the table does that. A seam is changed on
  the table only when it is the one seam selected.
- The bar at a stretch's end moves that end along its own panel's outline
  only. Where two stretches of a side meet, the bar taken is the end of the
  first; the start of the next is taken after it has been moved off.
- A band is not made and sewn in one go: draw it, then sew it (#233).
- There is no zip, button stand or other closure: a garment is sewn shut where it would open, as the
  Pleated skirt sample is at the wearer's right side. A waistband has no overlap for a hook or a
  button: add it to the band's length by hand.
- A seam's fold opens from the seam's upper end on the table to its lower end, never the other way, and
  along a seam of several stretches on different panels by the count of its stitches. A seam cut in two by
  a line's end opens over each piece anew. A seam sewn start to start, whose two
  fronts face opposite ways, folds towards the front of its first side; the table and the seam's card do
  not say which side that is. The table marks a seam that folds; the 3D view does not, and the
  arrangement does not lay panels folded at a seam.
- Where three or more panel corners are sewn into one point (a band's side
  seam meeting a skirt), the stitches there pull against each other and that
  corner stays up to about 0.8 cm open. Pulling such a corner shut at once
  was tried and taken back: it held a band that a seam had pulled through
  the body in that wrong place, instead of letting it slide free.
- A seam is clicked on the table, in the seam mode, but not in 3D. Pointing at
  a seam's card lights its edges on the table, not in 3D. Where an edge is sewn
  in two seams, a click on it takes the one made first; the other is clicked on
  its other edge or its link.

## TBL: the table

- Edges are selected on the table only: the 3D view neither selects nor shows
  them. Where two edges lie on one another, as of panels that touch on the
  table, a click takes one of them; a box takes both, and moving a panel
  reaches the other.
- Delete on a corner works only for corners added with the Point tool; any
  other corner is part of a shape, and the help line names the layer to
  change or remove. Deleting a panel that an instance or a seam uses
  is allowed: they show a problem until it is put right, and undo brings the
  panel back. In 3D, Delete takes whole panels and Paste has no place on
  the table, so the copies go beside the originals.
- Several selected panels are selected, moved, turned, scaled evenly, copied,
  pasted, duplicated and deleted together, and take a fabric, a grain, a wear
  order and a particle distance together, but the rest of the docks, corners and lengths
  work on one panel only: the shown one, or the single panel selected. They
  cannot be stretched one way together (the help line says so). In the 3D
  view a gizmo carries the shown panel only. The instance buttons and "Sew as
  source" work on all the selected panels. A paste or Ctrl+D copies the seams
  among the copied panels only: a seam to a panel left out is not copied. It does
  not copy a panel's place and wrap in space. An instance is turned on the
  table as its source is when it is made; it does not follow a later turn of
  the source.
- The lengths of every edge are drawn for all panels at rest; with very many edges they may crowd, and one
  that would lie over another label is left out. They are left out while a drag moves something. A line's
  length is shown for the chosen panel only. Painting them makes the table about half a millisecond slower
  on the T-shirt (benchmark "phase (T-shirt): the table paints itself"); View > Lengths on the table turns them off.

## AVT: avatar

- The avatar must be one closed surface.
- How an avatar's file was read (unit, scale, axes) is chosen when it is
  loaded: to change it, load the file again. The guess of which way the body
  faces is only a convention.
- A very detailed avatar is heavy. With models of 1.5 to 2 million triangles
  the dialog opens after 0.3 to 0.8 s (longer the first time a file is read
  from disk), each change in it takes 0.1 to 0.2 s, the cloth can collide with
  the body 1 to 2 s after OK, and the pattern's file is 80 to 155 MB and takes
  a second or two to save or open. A model reduced to some tens of thousands
  of triangles avoids all of it.
- The body is always an avatar read from an OBJ file. A pattern keeps its
  points and triangles, not its materials or textures, and does not follow
  later changes of the OBJ file: load it again. The samples read the avatar
  beside the program; without it a sample opens on the body that is shown,
  and with no body the cloth falls to the floor. Working out how to collide
  with another avatar takes about a tenth of a second for one like the shipped
  one and a second or two for millions of triangles, after loading it and after
  undo; it uses all of the processor's cores but one.
  The avatar that comes with the program was generated by AI, and its mesh
  is uneven.
- After an avatar could not be made ready for the cloth (out of memory), the
  cloth waits until another avatar is put on or the program is started again.

## MEA: measuring

- A measurement is the way round, or along the skin: no straight distance
  between two spots.
- A tape along the skin takes the shortest way over the surface, wherever it
  joins: between the thighs or under an arm it can cross from one limb to the
  other if the mesh is joined there. Click a spot on the way to keep it on one.
- A tape along the skin is as short as it can be inside the strip of triangles it
  first runs through, which is within a small part of a per cent on a fine
  mesh, and a little more on a coarse one.
- A measurement that is to be placed again on a new body is used in formulas
  with the length it had, until it is placed.
- The lengths and the dots on the body are drawn in front of everything, so
  where cloth lies over a tape the number and the dots still show over the
  cloth, as strong as elsewhere (the line itself is faint there). They are left out only where the
  body itself faces away. It reads in centimetres, to a
  millimetre.
- The tapes and their lengths are drawn in the 3D view only; the 2D table has
  no body to lay them on.
- A level tape near the armpits goes round the arms too, where they join the
  body.
- A tape laid across takes the shortest way round through the spot: on the
  trunk it may run aslant. Click level there.
- Which spot a measurement is on cannot be changed except by Place, which only
  a measurement that has none offers; else remove it and measure again.
- On an avatar of 2 million triangles a tape along the skin takes about a
  second; a tape across takes about half a second
  to lay, and as long again for each measurement the first time they are drawn
  after the file is opened.

## PLC: placing on the body

- A panel under the floor is lifted by itself: panels sewn to it are not lifted
  with it, and its seams draw it to them again.
- Only a panel that tapers gently is wrapped by its width at each height. A
  stocking with a slanted top, or any panel whose width somewhere changes by
  more than a centimetre in each centimetre, is wrapped about one radius from its
  widest part: its narrow parts go less far round. Level top and bottom edges
  keep a stocking tapered.
- The move and rotate gizmos work along the axes of space (or of the table),
  not the panel's own; only the scale gizmo follows the panel's own axes.
  On draped cloth the 3D gizmo stands at one spot of the panel (its anchor's,
  which on a ring or a cut panel may be near an edge), and the scale gizmo's
  handles keep the directions the panel is arranged in, not the drape's. The scale gizmo's z handle does nothing; seen from the
  front it points at the eye and is too short to show.
- Only a mirrored instance made by the button (or "Add beside") is placed in
  space from its source, and only once. A plain instance, a copy, a panel made
  an instance by adding the layer and a mirrored instance of a panel on the
  body's middle (its anchor less than a quarter of its width, as it is bent, to a side) stand
  where the table has them.
- A panel grows away from its sewn edges that kept their length. If every
  sewn edge changed (only side seams, and the panel got longer) it grows about
  the middle of those edges; a turn of the outline itself is not followed.
- A panel with a wear order is put over all cloth of a lower order, that of its own garment too: with an order on a
  shirt's front alone, the front moves away when a sleeve is moved towards it, before Play too. Give the whole garment
  one order.
- The sleeves of the Fitted shirt samples start a little inside the arms, and the first step pushes them out.
- A wear order (Worn > Order) only puts cloth in order where it starts. Which garment is over which while it drapes the
  cloth works out for itself, when it begins to be sewn:
  - The one laid outside is worn over the other; where they are laid through each other, the one put on later is. Two
    garments laid through each other and both sewn for the first time have no order, and can stay through each other.
  - A garment is over another as a whole. A shirt tucked in at the front and out at the back is not held so.
  - Cloth taken by the hand can be led to either side of other cloth, so from then until cloth is sewn again or the
    pattern changes there is no order, and cloth is moved out of cloth as the crossing itself tells.
  - The order is not kept with the drape. For a project that is opened, and after a change of the pattern, it is worked out
    anew from how the cloth hangs. Two garments that by then lie through each other for more than about a fifth of where they
    lie over each other have none. An end turned back on purpose, as a cuff, can be drawn in under the other
    in part.
  - A panel activated over cloth that is still being sewn has no order where it lies through it, as two sewn at once.
  - A panel activated over draped cloth is sewn over it, but not one that hung before: activated for a moment, deactivated,
    and activated again after the project was opened, it has no order where it lies through the other.
  - Cloth pinned right through a frozen piece can shake there for good, at some particle distances.
  - What is much wider than the garment over it goes inside, but crumples there and can go through itself. A sleeve put on
    under a worn one that is hardly wider leaves the worn one through itself beside its seam, where it folds: at a few places
    at one particle distance in ten, and at some thirty places at one start of thirty.
- A panel worn over other cloth starts with each particle moved out as far
  as it needs, along the way the cloth under it faces, and the moves smoothed
  over the panel: so the panel is bent a little at the start (a front moved
  12 cm out of a shirt is no longer flat beside its sleeve's seam). Panels
  sewn together are smoothed each on its own, so a seam between two outer
  panels can start a little open. Cloth more than 15 cm under the other is
  taken as cloth on the other side of the body and left where it is, and no
  particle is moved further than 15 cm and two layer gaps.
- Which side of the cloth underneath is "out" is guessed: the side that
  faces away from the upright line through x = 0, z = 0 (the middle of a body
  made on the program's axes), or up for cloth lying level. On an avatar that
  stands elsewhere, or for cloth on a raised arm, the guess can be wrong.
- A wrapped panel worn over other cloth is moved out all round, and so is
  wider round at the start than its outline. Its seams pull it back in, and
  while they do it can go through the cloth it was moved outside. Arrange
  outer cloth near where it is worn.
- An instance takes its source's wear order when it is made; a later change of
  the source's is not followed. Select both to change them together.
- A new panel stands where the table has it only within ±100 cm across and
  0-200 cm up around the body; further out it wraps round, a step further
  forward each time, and may then stand in front of another panel.

## MSH: cloth mesh

- After a panel grows by much (about a third), the new strip of its cloth can
  look jagged, with sides several times too long, until the cloth is played; it
  settles within a second.
- A particle distance is set for the panels selected, not for the pattern: a panel added later has the default, 2 cm.
- Particles are no finer near a crease than elsewhere, so the curve of the cloth beside a fold is as coarse as the mesh. To be done
  with the solver's refactor.
- While a corner is dragged, the 3D view shows the mesh a frame or a few
  behind the outline (more with fine particles).
- A panel far too large for its particle distance (a mistyped width) has no
  cloth: it is not shown in 3D, and the table says why only with Cloth mesh
  switched on.

## SOL: cloth solver

- Cloth that starts with an arm through it, near its edge, comes off the arm in the first 1.5 seconds. Of 960 hung sheets with an
  arm of 4 to 12 cm through each, at random places, 9 stay caught, their triangles pulled long. With an arm of exactly 3, 5 or 7 cm
  they all do, and with one a fifth of a millimetre thicker or thinner they do not. An arm through the middle of a panel is led to
  the nearest edge too.
- A shirt laid 2 to 4 cm to one side can stay caught in a shoulder or an armpit, stretched to twice its length and more. Lay it
  nearer to the middle, or pull it out by hand.
- Cloth stretched over a body, a tight tube on a cone, can slip when a change makes it again as it was: by more than a millimetre at
  15 of 384 starts, at some of them by more than a centimetre.
- Cloth that starts inside an arm can end through itself once it is off: a sheet rolled up at 12 of 60 particle distances, one in
  loose folds at 9, a flat one at 3, a pleated one at 8. Sleeves that are too tight never did.
- The avatar's skin can show through the cloth until every seam is nearly shut, 0.3 to 0.6 seconds after Play; after that planes keep
  it under. An edge, a corner or a thin rod of the body between the particles is held under the cloth too. What of it can still
  show:
  - For one or two steps as cloth lands, up to 1 mm, and up to 2 mm where it flies at the body at 3 m/s and more.
  - A wire 4 mm thick or thinner that cloth flies at with 10 m/s and with 2 cm between its particles: it can stay halfway through.
    With 1 cm it does not.
  - A wire or a plate that is through the cloth at Play, deeper than about 1 cm. Its two sides are as near, so no side is the right
    one. It stays so, or the cloth falls off. Cloth that is no more than 5 mm over its edge comes out.
  - The rim of a body that is open, and an edge where three of its triangles meet: they are not taken for edges. Close the body
    before it is read.
  Skin can also show in a fold of cloth pressed hard against the body. Among the samples, about
  ten triangles do at the thumbs, inside the cuffs, of each of the Fitted shirt, the Fitted shirt and trousers and the School
  uniform, and one of the Thigh-high stockings. The planes do not
  free cloth that was caught between the arm and the side.
- What keeps cloth from cloth has these limits:
  - Loose cloth that falls fast, as a garment does whose body is taken away, takes up to twice the time of cloth that lies
    still: what it may meet is looked for as far ahead as it goes.
  - While a garment is sewn a step can take longer than the screen's 60 a second
    allow: over the first two seconds of cloth, at particles 2 cm apart, it takes
    10 ms on average for the T-shirt, 15 ms for the T-shirt and trousers, 12 ms for the pleated skirt, 56 ms for
    the fitted shirt and trousers and 94 ms for the School uniform, on a processor with 8 cores. Finer particles and a fabric
    5 mm thick take longer.
  - A step takes longer than before cloth had room along its way: over
    the first two seconds of the T-shirt by a third (10.5 ms, before 7.9), of the Shared base by 23 %, of the fitted shirt and
    trousers by 13 %. From the fourth to the fifth second it is 6, 8 and 15 %, and 1 % for the School uniform; for the other samples
    within about 9 %, some of them faster. In the T-shirt the cause is that cloth now goes at its real speed: it swings
    faster after Play, so near cloth is searched for at more steps. What the other two lose has not been traced.
  - Where a garment stays through another, as the School uniform's shirt through its jacket at a shoulder, it is pushed out
    by 4 mm and drawn back again and again. Each push has all near cloth searched anew, up to four times a step, and the step
    then takes about twice as long. At other particle distances nothing is caught there, and it does not.
  - Cloth held by one row of particles bends too easily right there, as the held row resists only half of the bend: a flap 4 cm
    long hangs 1.1 to 1.3 times as far as a beam of its stiffness, and 1.7 times with particles 2 cm apart (13 mm, where the beam
    hangs 8). It is so where cloth is pinned along a line, or beside a frozen panel's edge. Held further in, it is right. The
    cure is that the held row resists the whole bend.
  - A fabric 5 mm thick can stay restless: the pleated skirt sample did at
    particles 3 cm apart, and at 1.2 cm it did not sew shut and a step took
    about a second (measured before the particles were spread evenly).
  - Cloth that goes through cloth is moved back out, but not where a seam
    holds it there, pulled tight: within two triangles of a seam it stays.
    After four seconds at particles 2 cm apart the T-shirt sample keeps 37
    crossings, most of them because its sleeves start through its body, the fitted shirt and trousers 30, the
    School uniform 29, the fitted shirt 6, the T-shirt body, the trousers, and the T-shirt and trousers none.
  - A lining sewn to the same edge as its skirt comes through it at a few places where both are gathered: at 10 when they are 1.4
    times as wide as the band, at 17 when 1.5 times. A narrow piece sewn along the edge of another, as a facing or an elastic, still
    goes through it: beside a seam nothing keeps the two apart. So does the corner of a waistband that folds down on its skirt
    where the side seam meets it.
  - The pleated skirt sample ends with no crossings but 78 at its lapped seams, where its top comes through the
    waistband, mostly by less than 1 mm, and the School uniform with 70 there. Strips pleated and sewn to a band
    in the air have none. A few small places show a pleat's inner layer just under the band, or cloth
    through cloth at a side seam's top, where the band's seam is sewn through
    the pleat's layers. At particles 1.2 cm apart the pleated skirt was arranged with 145 to
    277 crossings and draped badly (measured before the particles were spread
    evenly).
  - The number of crossings changes much with small changes: the order in which
    pairs are pushed apart, how often near cloth is looked for. The same
    pleated skirt ended with 5 to 160 crossings in such trials.
  - While seams are drawn shut cloth is held back from cloth, but not cloth that already goes
    through other cloth, and not close to a seam, so it can still go through then. A particle and the cloth
    beside what it is sewn to pass each other by. So a narrow piece sewn onto other cloth, as a placket or an
    elastic, can go through it: all of it lies near its seam. The same goes for the cloth close to a pressed
    crease and that just across it: whatever is pressed with creases, pleats or a creased sheet in a heap, can go
    through itself at its folds, also where the crease is a gentle one.
    A seam that folds the cloth right back is not looked at across.
  - A pleated skirt sewn to its band still goes through itself at 6 of 40 particle distances from 0.97 to 1.8 cm.
  - A side seam of a circle skirt can fold shut along its length like a fin, its two sides lying on each other, and stay so:
    at 8 of 36 particle distances. No cloth goes through cloth there, but a step takes about a tenth longer.
  - Loose pieces that are pressed through each other, and cannot come apart where they are, tremble for 3 seconds before they
    are left alone: three sheets hung in a gap of 5 mm between two arms, at up to 70 cm a second.
  - Cloth that nearly touches other cloth moves towards it slowly.
  - Cloth that is through cloth goes back by its smaller part.
    That is a guess: if more than half of a piece is through, the rest follows it. A sheet crumpled through its own folds
    stays so, as no part of it is on the wrong side, and a caught pleat comes free at 16 of 24 particle distances
    ([the tests](cloth-physics.md), `tangled`). Pull these out by hand.
  - A tangle can spread instead of coming out: a plain skirt with no waistband, hung over the top of a body, goes from
    15 tangled particles to 1100 in four seconds, and a step from 20 to 130 ms. None of the samples does so.
  - Where a garment comes to rest can depend on a centimetre of its start: in the Fitted shirt and trousers one side of
    the collar can turn up. Reset the cloth, move the collar a little and press Play again.
  - A loose cloth that lies on a body slides off it when the body rises, as an arm lifted 15 cm in a second.
  - Cloth drawn very fast (300 cm a second) over itself, or into other cloth, can stay tangled: a curtain pushed into
    another so in 4 of 12 trials with 1 to 2 cm between particles, at one to twenty places, and a sheet drawn over itself in 3.
  - A loose sheet pulled to many times its size and let go draws itself together slowly: pulled to 12 times in 0.6 to 0.7 s, where
    it would in 0.1 s if it did not look out for itself, and it took 0.4 s before cloth had room along its way. Until
    then it also falls at a third to a half of its speed. Each particle has room for so much way at once, and the pull uses it
    up. Stretched by a tenth, as cloth in use is, it is back in 0.02 s.
  - A loose sheet that a hand draws by one place at 2 to 3 m a second can leave a part behind, stretched to twice its length and
    more, where it folds onto itself behind the hand: at 4 of 48 speeds. Below 2 m a second it did at none.
  - A draped piece made much longer at once starts with its new cloth through itself, and can stay so: a skirt made 20 cm
    longer so in 4 of 48 trials, at 14 to 63 places. Made 5 cm longer, it did in none.
  - A crease that shuts fast on a loose sheet can go through it: in 3 of 12 starts, with the sheet 2 mm from its edges
    ("a crease that shuts on a loose sheet leaves no cloth through cloth" in ConservationTests.cpp, a test known to fail).
  - Cloth that starts pressed together by a fifth springs out at 5 to 6 m a second in the first step, and can go through
    itself beside a seam: a sleeve pushed up an arm so in 4 of 48 trials, at 8 to 19 places.
  - Loose cloth that touches other cloth close to a third piece that hangs from something can lose speed as if the third one
    held it: in 1 of 20 trials 91 cm a second.
  - After a hand has led cloth through cloth and let go while it was half
    through, a few crossings can stay where the two meet.
  - The body and the floor still win over cloth: cloth pressed between the
    body and other cloth can be pushed through that cloth.
  - Layers rest half a millimetre further apart than they are thick, and a seam
    sewn through layers holds them as far apart. Nearer than that, garments worn
    over each other go through each other on the arms and the back, where the
    body pushes the inner one out.
  - Garments of thin fabrics worn over each other (the School uniform sample) can keep crossings, at the armholes and the
    shoulders, where the inner one is pressed between the body and the outer one. A pull by hand brings it back under.
  - Under the arms the School uniform's jacket goes through its own sleeves, and in some runs at more places than before cloth had
    room along its way: 44 and 39 after 8 seconds in two, 13 to 26 in four others, where it was 16. Over 24 sizes of particles
    it is fewer after 4 seconds, 26 on average where it was 32. The cloth is pinched there between the arm and the side.
- A seam that can close only through the body is drawn through it: a skirt sewn to a band the wrong way round, the
  band's left to the skirt's right, with the body between. Its cloth stays in the body while it is sewn, jumps out up
  to 15 cm when the sewing is over, and stitches can stay open. Nothing says that the seam is the wrong way round but
  its marks on the table.
- What joins panels (stitches, the folds of seams, layers, cloth off cloth) is worked out on one of the processor's
  cores; the rest of a step is spread over them.
- Finer cloth is slower than its count of particles says: so that it stretches as little as cloth at 2 cm,
  a step takes more sub-steps, twice as many at 1 cm and four times at 0.5 cm. The T-shirt and trousers
  sample takes about nine times as long a step at 1 cm as at 2 cm while it is sewn. A small finer
  panel, such as a collar, sets them for the whole cloth: a worn Fitted shirt takes about 24 ms a step, against
  15 with 30 sub-steps.
- Fine cloth moves at once after Play only if its first step was ready. That is begun half a second after the last change,
  uses all of the processor's cores, and takes as long as Play took to show anything before: some seconds for a garment at 0.5 cm. Only a cloth that is
  not there yet is made ready so. One that hangs already, also after a change or in a file just opened, works its next step out after Play.
- A small piece held along one edge and pulled very far by a corner can stay drawn out in the air, still, after it is let
  go: a sheet of 20 cm in Cotton Poplin did, led 28 to 100 cm away in a second, at particles of 0.9 to 2 cm.
  Reset the cloth. Two samples on the avatar, pulled 40 to 60 cm, came back.
- Cloth still gives more than its fabric does: a strip of wool 60 cm long that should hang 0.013 % longer than it was
  cut hangs 0.03 % longer at 60 sub-steps and 0.09 % at 30. Round a waist, pulled much harder, that is a few
  millimetres of the waistband.
- A cloth that ends a second no further than half a millimetre from where it began it rests: it is not
  stepped until something is done to it (an edit, a pull, another body, Play pressed again).
  Cloth that creeps slower than that, a garment slipping down a few centimetres a minute, stops where it
  is; a pull or Play sets it going. Some cloth never rests and is stepped all the time.
- While seams are drawn shut a garment loses a quarter of its turn round its upright axis each step, so
  that it does not go on turning round the body: the body's friction does not hold it then. A garment
  is the panels its seams join; one with cloth that is draped already is left alone. A garment sewn
  lying down, or one meant to turn while it is sewn, is slowed about the upright axis all the same.
- A particle that two things push to and fro between the parts of a step (a stitch and the body, say)
  moves about 2 mm there and back, 30 times a step. It is not seen and not counted as moving: how fast
  the cloth moves is measured over a whole step.
- Cloth thicker than 6 mm keeps half its thickness from the body; thinner
  cloth keeps 3 mm.
- Keeping flat cloth stiff costs about a sixth of a step's time. Some garments
  on the body cross themselves in more places than they would without it (the
  T-shirt samples most).
- A piece that is held up for its seams and starts inside the body is pushed out of it at once, as is cloth that a panel's
  growing puts there. Stretched cloth springs back.
- Cloth comes out of the body by the nearest skin. A piece laid past the middle of an arm or a leg comes out on its other
  side: a sleeve laid beside the arm, so that the arm's middle is outside it, does not go round the arm, and trousers
  that stand some 3 cm or more to one side can close a leg's outer seam between the legs, where it stays pulled long and shakes. A T-shirt laid 5 to 11 cm forward, its back
  past the middle of the trunk, leaves through the chest, slips off the shoulders and stays pulled long. Move the piece so that the
  middle of the arm, leg or trunk is inside it.
- A body with a second skin inside it, as a bone or a mouth, counts as open there: cloth that starts that deep can still come out
  crumpled.
- With the ground off, cloth stops at 10 m below y = 0, not at once, and
  nothing is lifted to stand above the ground.
- Cloth bends across a seam as it does beside it: the seam's allowance does not make it stiffer. A pressed seam
  is shaded round like any other fold.
- A seam closes and is then one cloth for good. What that leaves out:
  - Everything a seam sews lies in one place there: the layers of a pleat, or a seam sewn over another, are not a thickness
    apart at the seam's own line.
  - Hold changes nothing about a fold yet. A box of soft cloth sewn from flat walls ends crumpled at a corner: its walls go
    through themselves while they are drawn together, and nothing stops cloth from doing so yet. So does cloth that the hand
    snatches away while its seam closes.
  - Cloth that lies in its own fold while a seam closes slows the seam down: cloth of a five-hundredth of a cotton's stiffness takes
    up to 2 seconds, and about 1 start in 4 more than one.
  - Other cloth that stands in a fold between the two edges is pressed down by the seam's threads, and the edges shut over it.
    Where the edges cannot reach over the fold, they stay apart and go through nothing, but they do not lie still: with a fold
    3 cm high that nothing moves and 1 cm of free cloth on each side of it, the cloth at the seam's two ends jumps by up to
    6 mm a step for as long as it is held so, and its middle by less than 0.1 mm. Time steps 8 times as fine do not change that.
    What a thread pulls a fold along by, towards one of the edges, is left out.
  - Loose cloth in sharp folds can go on moving beside a seam that is shut: a tube 1.3 or 1.5 times as wide as the belt sewn
    over it keeps a fold that moves at 5 to 32 cm a second in 9 of 64 starts. Which way two places press on each other is asked
    once a step, and their pressures are not settled after the 12 rounds there are (`SolverSettings::mostPressureRounds`); with
    40 rounds it lay still in the 4 starts that were tried, and the steps took longer.
  - A band sewn 1 cm shorter than the way round a tube shuts, and then slides 5.6 cm down on it.
  - An edge gathered onto a shorter one is taken up along the seam itself, over 2 cm: the folds right at the seam are finer than the
    particles show, and the cloth there is drawn smaller than it was cut. What it is drawn in by at the seam is about two fifths of
    that from 0.5 to 1 cm beside it, a quarter to 1.5 cm and a tenth to 2 cm. Farther down it is as it was cut. How hard a fabric is
    to gather is worked out for folds 1 cm wide (`SolverSettings::gatherWidth`); finer ones would be harder.
  - A seam that starts straight through the middle of an arm, to a few millimetres, can stay there, its two sides pressed on the
    arm. Pull one side a little by hand.
  - While a garment is being sewn on an avatar, and until it hangs still, the solver stops at Most iterations in many steps: those
    steps are slow.
- Cloth grips cloth with the friction of both (the root of the one times the other). What that leaves out:
  - Cloth lets go of a sharp open edge of cloth later than it should: a sheet with 12 of its 20 cm over such an edge is off after
    19 to 27 steps, the finer the particles the later, and 13 to 14 are right (14 without friction, and 12 are right). What is left
    comes from the length of a step: with steps and their parts as short as 1/960 s it is off after 15 to 16. In one part of a step cloth goes
    several millimetres past the edge, still pressed on the way it was pressed as the part began. Round a bar it slides and holds
    within 5 % of the right answer.
    Where a cloth whose seam is still being shut lies over its own edge, it lets go later, after 24 to 49 steps.
  - Round cloth is a ring of flat pieces. A sleeve that fits closely over another brakes where the particles are so far apart that
    those pieces stand farther from round than the two sleeves are from each other: with half a millimetre of room round an arm of
    4 cm it slides 0.9 of the right way with 0.7 cm between particles, 0.6 with 1 cm, and hangs with 2 cm.
  - Two places grip each other until one of them comes to the next triangle's side; of two sides that cross each other, the grip starts
    anew there.
  - Two sheets that slide over each other lose about 3 % more speed than they should.
- Cloth grips the floor and the avatar the same way, with the friction of both. The avatar and the floor are as rough as cotton (0.35)
  and nobody can set it yet, so silk (0.2) slides with 0.26 on them and jersey (0.4) with 0.37.
- The avatar keeps the cloth's particles out, and not what is straight between them: the edge of a box stands out of the cloth by up
  to 4 mm with 2 cm between particles, a rod 1 cm thick shows through, and a tip 2 cm thick pokes through a sheet. Finer particles
  help. To keep points of the triangles off the skin as well was tried: the skin's distances, known every 1 cm, are too coarse
  for such thin shapes, and the cloth shook or was thrown off. It takes the avatar's own points and edges against the cloth.
- Where two parts of the skin, or the skin and the floor, leave less than 1.2 cm between them, cloth keeps a quarter of that
  room from each of them, and fabrics there are as thin as five layers need. Where the two parts go into each other there is no
  room at all, and the layers share one place.
- Cloth that starts in the avatar comes out with the speed it is brought out at, so on a ball or a rod it swings a little longer.
- A body takes cloth along only where it keeps its shape and its new place comes as the `pose` of its `Collider`. Given as another
  geometry, as a body that bends at a joint is, it does not say which point of its skin went where: the cloth is kept out of it and
  slips on it, by up to 1 cm on an arm that is lifted by 15.
- Two ends of a stitch that have met stay two where becoming one would put cloth through cloth. The thread between them goes on
  pulling, and cloth beside it can tremble by some cm a second without end: 1 of 12 sleeves pushed up an arm did.
- Cloth that lies still can move to and fro by up to a hundredth of a millimetre from step to step and go nowhere: as exact as
  the solve of the lengths is (`SolverSettings::lengthTolerance`).
- A sleeve whose two edges start exactly beside each other, on another sleeve, has a slow start with fine cloth: its second step takes
  1 second with particles 1 cm apart, most of it for the cloth's stretch, and 4 seconds with 0.5 cm.
- Cloth that flies at cloth at 4 m a second hands on all but 1 or 2 % of what it had; the rest is lost where its way is cut short so that
  it does not go through.
- Cloth that turns freely slows down by itself: once round in 1.3 s, it turns 16 % more slowly after 2 s. The time steps take it,
  more the faster it turns. Cloth that hangs or is worn hardly turns.
  Two sheets that collide at 6 m/s while they turn keep 46 % of their turning.
- A seam that shuts can make the cloth begin to turn as a whole, most where its two edges lie askew or one side is far stiffer.
  A thread holds its ends back across it with the pull it has as a part of a step begins, and by the end of the part that pull is
  nearly gone. Held by what is left, two sheets in empty space make 3 in 1000 of that turning. But then gathers go on moving for
  seconds, and tucks of limp heavy cloth do not shut. Time steps 16 times as fine nearly end it too.
- A loop of cotton, 40 cm round, that is dropped on the floor crumples as it lands and stays so, its halves 7 to 19 mm apart. Its shape
  of least energy is flat, 1 mm apart and 19.1 cm wide, and laid so it stays so. Time steps 4 to 64 times as fine crumple it as well.
- A tuck over a seam waits until that seam is shut. Where something holds the seam open for good, the tuck stays open too.
- Where a particle flies faster than about 30 m a second away from those beside it, the next one to three steps take seconds each:
  cloth near cloth is looked for as far as it flies.
- Cloth that begins through other cloth or through itself is brought apart. Where its sides were right before, as in cloth that is being
  sewn, it goes back to them; cloth that was laid crossed comes back from the side that less of it is on. What that leaves out:
  - Cloth that is held so that it cannot come apart is pulled for a second and then held where it is, at rest. It is tried again when it
    moves again after it lay still, when it is taken in hand, pinned or sewn, and when the scene is another. Each crossing by itself.
  - Of cloth that is laid crossed the right side is told from the cloth beside the crossing alone. Two sheets that stand half through each
    other come apart to either side, and a jacket that is more than half under its shirt would end under it: the order of garments is
    not asked, and neither is which part of a sheet is pinned. Cloth that is laid anew, or whose pattern is changed while it is
    crossed, is such cloth again.
  - Each crossing goes one straight way. Cloth that is wound round other cloth comes apart only as far as such ways undo it.
  - A rolled up edge can come free crumpled, and friction can then hold it so: 1 of about 20 tries.
  - Cloth that weighs hundreds of times what cloth weighs is drawn through other cloth beside a crossing, and crosses it in more places.

## FAB: fabrics

- A fabric stretches in proportion to the pull, however far: a real one gets
  stiffer the further it is stretched, and stops. Sheared, every fabric locks at 40
  degrees; real weaves do at 30 to 60, and a knit hardly does.
- On the bias cloth gives less than its number says: a strip of a fabric of 4 %
  gets 2.7 % longer at 1 and at 2 cm between particles. Along the warp and the
  weft it is as measured.
- The ready fabrics' stretch along warp and weft is an estimate, and so is Silk
  Satin's on the bias; the others' bias stretch is near a measured one.
- A real fabric gets easier to bend once it has folded; here its stiffness stays the same.
- The ready fabrics' damping is an estimate. It slows bending alone, not
  stretching, and not the fold of a seam. A real fabric also keeps a little of a
  bend for good; here it goes back all the way.
- Cloth on particles 2 cm apart is a little too stiff where it curves tighter than about 5 cm: a strip that should point
  75 degrees down from an edge points 65 down. With 1 cm it points 72 down.
- Particles 2 cm apart cannot show the small folds of a soft fabric: a silk and a
  poplin look alike in a pleated skirt. Finer particles show more, and are slower.
- The ready fabrics' weight, thickness and stiffness are near measured ones, but for the silk's, the denim's and the
  jersey's difference between warp and weft, which is an estimate; their friction is an estimate, and Cotton Poplin's thickness and weight are those the
  program has always had, a heavy one.
- A frozen or selected panel in 3D does not show its fabric's colour, and the selection shows less on cloth that is amber
  itself. The panel's row in the Outliner is lit all the same. To look at again when fabrics get better materials. A fabric has no texture. Picking a colour pauses the cloth, as every change of the pattern does.
- No pins in the window.
- The simulation's settings hold the ground only: gravity and the collision with
  itself are fixed. Hiding the body in the Outliner also takes it
  out of the simulation; that will become a setting of its own.

## DRP: working with the drape

- Pulling the cloth holds one particle; the cloth runs while it is held and
  stops again when it is let go, if it was paused.
- The cloth under the hand, 4 cm round that particle along the cloth and
  across its seams, passes through other cloth while it is held. The 4 cm
  cannot be set and are not drawn. Cloth further from the hand does not pass:
  a piece larger than that is brought over in several pulls, and a hand that
  leads far stretches the cloth it holds. The hand cannot push other cloth
  aside. The body still stops the cloth under the hand.
  Cloth pushed into other cloth at 3 m a second can stay tangled with it after the hand lets go; at 1 m a second it does not.
- Reset the selected panels drops their cloth and leaves the others' drape, at
  rest. The seams between a reset panel and the others are drawn closed again
  from where the panels are, so a reset panel arranged far from them may pull
  the draped ones a little before it settles.
- Every change pauses the cloth, also one it does not see, such as a new name
  for a panel or a new parameter.
- A frozen panel does not give way: cloth that goes through it when it is
  frozen stays so until something is sewn. A garment sewn over a frozen one that
  it starts partly through comes out of it.
- Two frozen panels are not drawn together by the seam between them (it is red in 3D), and cloth
  through cloth between them stays. Unfreeze one of them.
- A frozen panel cannot be pulled. Moving it on the table or with Move in 3D
  carries it, as a deactivated one.
- A frozen panel keeps its particles, so the edges sewn to it are cut where its
  own edge is, however fine or long they are: finer cloth beside it stays coarse
  along the seam, and a much longer edge gets long triangles there. A corner of
  the other cloth, or a new seam, meets the nearest particle of the frozen edge,
  up to half the particle distance off. Once it is unfrozen both are cut anew. A
  frozen panel whose own outline, creases or pleats are changed so that its edge
  needs other particles, or whose particle distance is, is meshed anew.
- Where the pleats sewn to a frozen edge are changed and its particles are coarser
  than the pleats, some of its particles are sewn to nothing.
- Moving a draped panel's place carries its drape rigidly. A change of its
  wrap bends it, each particle keeping its distance from where the panel was
  arranged; cloth that hangs far from there may go into the body or other
  cloth until the simulation runs (press Reset to start flat on the curve).
- A panel made much wider at once while it is draped has all its new cloth squeezed into the old drape, and some of it
  goes through itself as it springs out: a skirt with 2.6 instead of 1.6 times the cloth in its gathers, or trousers
  twice as wide at the ankle. Up to about 1.3 times the width it comes out nearly as clean as it was.
- Pleats folded into a panel while it is draped go through each other here and there as they come to rest: in a small plain
  skirt at about 95 places, where it has about 35 when it is draped anew with its pleats, and in a gathered one at about
  190, where it has about 120. Half a centimetre of length changes that by half either way. In a skirt gathered a lot, as
  the Waistband and skirt sample, it is 600 to 1000: Reset the panel there.
- The side seam of a draped pleated panel bent to a curve leaves some of its pleats through each other: about 170 places
  in the Pleated skirt sample.
- A mirror switched off and on again does not bring back how its other half hung: that half starts from the half that is
  drawn, up to 30 cm from where it was, and settles from there. Undo brings the drape back as it was.
- Splitting a panel that another panel is a mirrored copy of leaves the copy without the part split off. What was sewn to
  that part of the copy is drawn to what is left of it: in the Trousers sample, a split right back tangles the left leg.
- The piece that a split across pleats takes off below the pleated edge has no pleat lines: its layers go through each
  other where they were folded, at about 50 places in the Pleated skirt sample after it is sewn back.
- Cloth stretched tight on a slanting part of the body, and held there by friction alone, slips a little when its mesh
  changes, as it does with a new line: a tube stretched by half on a cone climbs 0.5 to 2.7 cm. It does so when only the
  order of its triangles is another. The lengths of cloth are not worked out to the end in a step, and the order decides
  what is left; worked through twelve times as often, the tube moves 0.1 cm by the mean, but a step takes far longer.
- A drape opened from a file and played goes on as it would have, to the last digit, in 12 of the 15 samples. The Fitted
  shirt, alone and with trousers, and the School uniform jump somewhere in the first step, by 1.4, 0.7 and 2.8 cm at most;
  the two shirts do so at a cuff on a hand. The likely cause: what is caught on the body and led off it is not saved.
- A tight seam goes to and fro by half a centimetre within a step, and is held back there as far as the latest search
  for near cloth looked, though nothing is near. So a tight skirt may slip by up to 2.3 cm when that search is made
  again. With a look further round the particles that go so far, no skirt slipped so, and 9 of 15 tight ones that slide
  by 1.2 to 10.8 cm in 2 s went 0.4 cm at most; but steps took 4 to 5 times as long.
- Cloth that goes through cloth, and that the solver gave up on pushing out, is not tried again because the project is
  opened, or by undo and redo. A change of the pattern or a pull tries again.
- Cloth that goes through cloth when a panel is changed still does so after the change: the T-shirt sample keeps the
  places where its sleeves go through its body.
- A draped panel made longer grows on at its free edge without looking what is there: a shirt made longer over
  trousers starts partly inside them and keeps crossings.
- A skirt made much longer at once (20 cm on 40) starts with some cloth through itself beside its side seams, where the
  folds of the front and the back run into each other. It comes out within a second.
- Play is an undo step, so Play after an undo ends what could be redone, as
  any change does: to look at the cloth and then redo, redo first.
- A panel that has no cloth for a while (its creases cross, say) keeps its
  drape waiting until the shape is put right, but the waiting drape is not saved
  with the file, and after an undo or redo to a state where the panel has no
  cloth it starts flat when mended. A wrap changed while the panel has no cloth
  is not bent into the waiting drape.
- Hiding is not an undo step; a panel or seam deleted and brought back by undo is shown.
  A panel activated again where cloth has moved into it is pushed apart from it
  at once, which can jolt.

## V3D: the 3D view

- In 3D the cloth's two sides are drawn half its thickness out from its
  particles, along the cloth's normals; nothing keeps them apart. Where cloth
  folds tighter than it is thick, the sides of the fold cross. The band along
  a panel's edges is drawn at seams too, inside the seam. Clicking the cloth
  finds its particles whichever side is clicked.
- The blue dot of the spot of the cloth pressed last is drawn over everything
  in 3D, also where other cloth or the body is in front of it. A click on the
  table does not move it, and nothing takes it away but a press elsewhere on
  the cloth or its panel deleted.
- A closed seam shows nothing on the cloth in the 3D view but its fold: there is no stitching along a
  seam, beside it or along a hem. A line drawn inside a panel shows on the cloth only while its panel is
  selected.
- Where the graphics card draws no wide lines, the seams' lines in 3D are one
  pixel wide.
- The round nose of a fold pressed sharp is only drawn, in the 3D view: the simulation turns the cloth along one line of
  particles, and Export OBJ writes it so, which another program shows as a sharp edge. A closed seam has no
  nose, only the light turns round it. Where particles lie close beside a fold, its nose can be a little
  uneven.
- F in 3D frames the selected panels and seams. Edges and lines selected on the
  table are not shown in 3D, so with only those selected it frames everything.
- The see-through body shows cloth inside or behind it, not the body inside
  the cloth: draped cloth hides what it covers. Only the body's nearest side
  shows (not the torso behind an arm). A deactivated panel and the body are
  tinted as if the body were in front, whichever is. Like hiding the body, it
  is saved in the file and is not an undo step.
- The 3D view draws without smoothing of edges (no multisampling) and one
  picture at a time (the processor waits for each before the next). The tests
  draw into a window only on Windows with a graphics card, and into one that is
  never shown: what appears on a screen is checked by hand.

## UI: the window

- On Linux the window is drawn with the system's font, which is wider than Windows': numbers and cards take
  more room. In a window 1700 pixels wide a dart's card is a few pixels wider than the table and is cut at
  its edge; the test of the cards fails there for that, and CI, whose font is as wide as Arial, does not show it. Under Wayland a few pixels at the edge of the
  window's icon have a false colour. There is no
  package for Linux: the program is built from the source ([building](building.md#on-linux)).
- A number pulled is followed by holding the hidden pointer still. Over remote desktop, or
  where the system does not let a program move the pointer, the pull stops at the edge of
  the screen.
- Q, W, E and R replace the Rectangle tool's old key R; Rectangle is chosen
  from the shelf.
- A number pulled sideways in a layer's field or on a card stops at the limits the field has of
  itself (a Hold at 100 %, a fold at 180°). Past what depends on the rest of the pattern (a point farther along an edge than the edge is
  long), past a limit it may not be (a length of 0) and, for a parameter, past what a layer using it
  allows, the change is refused or the layer shows a problem.

## FIL: files and safety

- Undo and redo bring back the drape of the newest 64 states that they can
  come to.
- A drag taken back with Escape (or a typed length, taken back) does not bring
  back what could be redone before it began.
- The saved cloth is the one drape that is shown. The drapes kept for undo are
  not saved, nor is the undo history. If a later
  version meshes a panel differently, its cloth is carried over, as after a
  change of the pattern, and may move a little.
- Because the cloth is part of the file, a running simulation always shows
  "*", also when it has come to rest.
- Running out of memory is not told everywhere. While an OBJ file is exported,
  while the cloth of an opened file is hung on its panels, and while the cloth
  or the views follow a change, the program still writes the recovery copy and
  closes.
- A crash can still lose the change that is being made or copied, and the
  motion of cloth that was playing or being pulled. With a very detailed avatar
  the first copy after it is put on, and after each save, takes a second or two.
- A recovery copy is offered when the program starts, one at a time.
- A crash that is not an error the program raises (memory used wrongly, a
  fault in a driver, a power cut) still ends it without a word: there is the
  recovery copy of the last change, and a crash report.
- Not every crash leaves a dump in its report: none for a program ended from
  outside (Task Manager, a power cut), nor where Windows ends it at once, as for
  some kinds of damaged memory, nor if a driver takes over the catching of
  crashes.
- A program ended from outside gets a crash report all the same. One that stops
  while it starts, before its recovery folder is there, gets none.
- A file saved by 0.1 that was cut short between two lines (a copy or a
  download that broke off) opens with what is left in it, without a word, unless
  the cut is inside the avatar or the draped cloth.

## IO: import and export

- An exported file has one normal for each particle: on a crease it faces out of the fold, so another
  program shades the cloth round the fold across the uneven triangles beside it, which can show as teeth
  along a pressed fold, where the 3D view draws it round with points of its own.
- The exported OBJ is the cloth alone, without thickness or seam allowance,
  and with no materials file (`.mtl`). The two sides of a closed
  seam share their points, but a pleated edge does not share them with what it is sewn to, a skirt's top with its
  waistband: it lies 3 mm under it as a layer of its own. Nor do the two legs of a dart in its last triangle, at the tip. A
  panel that shows its back on the outside in the 3D view is inside out in the
  file too. Panels that overlap on the table overlap in the UVs. All panels
  shown are written; a selection cannot be exported on its own.

## SMP: samples and guide

- The Circle skirt sample hangs from the waist with `fullness` from 0.25 to about 0.65. Fuller, its two
  halves cannot start as cones round the body without lying over each other: they start through the
  avatar's hands and the skirt hangs on them. The waistbands of this sample and of the Waistband and
  skirt sample are 70 cm, longer than the avatar's waist, and sit a few centimetres under it.
- Cloth goes into the narrow gap between the arm and the side now, where before it was pushed down out of it. A sleeve and
  the front beside it lie close there, and go through each other in some 8 places more on the School uniform's jacket.
- Three layers in a gap of 5 mm between two parts of the body, where they just fit, go through each other and shake: the
  rating's "three sheets hung between two arms 5 mm apart". In a gap of 8 mm they rest.
- The avatar's armpits pinch a top without sleeves (sample 6) at its
  underarm points: a few edges there stretch up to about 30 %. The T-shirt
  with sleeves (sample 9) is pinched there too. At the top of an armpit, where the gap is under 6 mm, a particle can be
  pushed to and fro between the two skins for good, by up to half a millimetre a step: at 3 of 10 starts of sample 6 and at 1 in 20 of
  sample 9. The cloth counts as at rest all the same, and the simulation stops.
- The Fitted shirt sample (12) has no placket, and each half is a
  mirrored piece, not two fronts ("Split at the mirror" makes two of it, without the placket). Its collar is as long as its number `collar` says, not as the neckline is:
  after a change of `neck_width`, `front_neck_drop` or `back_neck_drop`, type the new length. A collar 1 cm longer than
  the neckline goes through itself where it is folded. The stand's ends are sewn to each other at the centre front, where the shirt does not
  open: the collar cannot be worn open. The stand and the leaf start as rings round the sample's avatar's
  neck. The leaf rolls over the stand as interlined cloth does and lies on the shoulders; it is not pressed flat
  onto the stand. The
  collar is sewn on in the same second as the rest of the shirt, which pulls at it from the front and the
  back. So in some drapes a part of the collar goes through the shirt or itself, in the School uniform most of all. To avoid it, deactivate the panel `collar` until the shirt is sewn, then activate it again. With other numbers than the sample's (a lower stand, shorter or longer points, a wider neck, less
  `collar_curve`) one side of the leaf can end rolled or with its point tucked under, in about one change
  of a number in three. Pull the point out by hand, or simulate again. With more than about 5 cm of
  `collar_curve` the leaf stands off the back of the neck. The stand's ends can twist a little where they
  meet. With particles finer than 1 cm the collar is crisper but does not always come to rest. Its sleeve caps are not measured from the armholes: with the sample's
  numbers each cap is 1.5 cm longer than its two armholes, and after a change of `bust`, `armhole_depth`,
  `shoulder_width`, `shoulder_drop`, `bicep` or `cap_height` the two differ by another amount, which the
  seam eases in. The sleeve's hem is as wide as the cuff: it is not gathered or pleated into it, and the
  cuff is a closed ring with no opening. The sleeves and cuffs are placed for the sample's avatar; on a
  body whose arms hang another way they must be placed again by hand. Its shoulder is a drop in cm, not an angle: a formula has no tangent.
  It has no `waist` to type: the cloth round the waist is what the side seams (`side_in`) and the four
  waist darts leave of the bust. The avatar's arms lie against its body, so the cloth at the armholes is
  pinched harder than the T-shirt's: about 130 sides of triangles are stretched more than 15 %, the worst
  about 50 %.
  A little of the back's cloth stands away from the body under each arm: the armhole is one arc, not
  the deeper curve with a flat foot that a drafted armhole has. Its bust dart is square to the side seam (a dart into an edge does not lean), and the
  front's side seam is up to 4 mm shorter than the back's, which the seam eases. It does not
  drape well at every size: with some values the cloth goes through itself or does not come to rest
  (seen with `bust` 94, `length` 58, `hem` 74, and a little with `bust_dart` 5 and `shoulder_width` 36),
  and with a `length` of 46 or less the bust dart has no room on the side seam above the waist.
- The sleeve caps of sample 9 are not measured from the armholes: after a
  change of `armhole_depth`, `shoulder_drop` or the sleeve's `bicep` or
  `cap_height`, the two may differ in length, and one is eased onto the other.
  Draped from the start with a `sleeve_length` of 14 or 16 cm, its cloth does
  not come to rest.
- The Thigh-high stockings sample stays up on the avatar with a negative ease of 3 %; at 9 %, which a real stocking has, it slides down 4 cm and some edges stretch to more than double (tried again in a jersey that stretches: it still slides 4 cm, over the heel). Its tilt is one for the whole leg, which leans forward above the knee.
- The Thigh-high stockings sample has no foot. A foot can be drafted (the heel and the toe are corners cut off along curved lines, the instep and the sides are arcs: a test drafts it as two flat pieces, each the mirror of the other, sewn all round), but it cannot be put on: a foot is a tube that bends a right angle at the ankle, and a panel can only be bent round one vertical axis. Flat in the plane at each side of the leg, the pieces do not wrap round it and stretch several times over. It needs a way to place a panel round a bent limb (arrangement points as Marvelous Designer has them, or a panel placed along the limb's axis), or a leg and a foot as two tubes sewn at the ankle with a hole in the leg's panel for the other.
