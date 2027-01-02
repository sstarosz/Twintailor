# What must hold

What Twintailor has to be like, whatever the code looks like inside: a change is checked against these lines. How it is done is in
[architecture](architecture.md), what wins when two of these clash is in [`CLAUDE.md`](../CLAUDE.md#what-wins-when-goals-clash).
Where a line does not hold yet, [known limits](known-limits.md) says so. This is a first version: the owner adds to it.

## The window and the table

- Work is done on the table and in the 3D view, with a small shelf. The docks show and fine-tune.
- The common way is simple and takes few clicks. What is complex, or for the advanced as the grain arrows, is off until asked for.
- What there is to tell is shown where the user is looking. The help line at the bottom gets nothing new.
- An error is shown at the place of the error, in one short sentence that says what to do next. More is in the tooltip.
- A state is seen at a glance, by colour on lines and borders, not by filled areas or italics.
- A colour has one meaning everywhere: amber is selected, red is wrong, teal is driven by a formula, violet an instance, pink
  symmetry, blue a seam, a lemon border several values in one field. X is red, y green, z blue.
- A number that changes the pattern or the drape is drawn on the table where it acts. Every number has its unit.
- One thing has one control, and the same data is not shown in two: a bar with its numbers on it, not a bar and a row of buttons.
  Several selected things are changed together in one field, the same one everywhere.
- One action has one name everywhere: menu, shelf, card, tooltip, message.
- A gesture follows the pointer. Snapping is asked for, with Ctrl.
- Nothing moves under the pointer because of what a click changed.

## The pattern

- Every step stays editable, and what comes after it follows. A step that no longer works says why, and the others go on.
- Nothing is guessed that the user can see and choose, as which way a seam runs.
- An operation is for any garment, not a tool for one kind of skirt or collar.
- What is drawn could be cut from real cloth and sewn. A pattern that is right drapes right.

## Fabrics

- A fabric is a real one: its numbers are those a laboratory measures, in their units. An estimated number is called one.
- Its colour is shown as it is, on the table and in 3D.

## The drape

- The user's patterns and avatar may have errors. The program gives tools to mend a drape by hand: pull, freeze, reset a part.
- The pull is strong enough to bring cloth out from where it is caught.
- A garment can be built piece by piece: what hangs already stays while the next piece is sewn.
- A garment may start partly inside the body. It is brought outside, and nothing breaks.

## The solver

- It is true cloth physics, not a cure for one garment. Every rule in it holds for any cloth.
- A pattern or an avatar that is wrong stays wrong in the drape. The solver shows the fault and does not make up for it.
- Nothing in it is made or tuned for one garment or one avatar. A garment that goes wrong is made again as the smallest set-up
  with a known answer, and only that decides whether the solver is changed.
- Garments are no part of the physics rating or of the comparisons of speed. They are run now and then, to find physics that no
  test asks for yet.
- The same start gives the same drape, every time.
- A start moved by a hair, or particles a little nearer together, give nearly the same drape.
- How fast the computer is never changes the drape. A slow one shows slow motion and skips no step. Two computers end about 98 %
  alike.
- The size of the particles changes how fine the drape is, not how the cloth behaves.
- Cloth does not break at any thickness and particle size the program allows. A crease that cannot be made gives way.
- Seams pull as a real force does, not in a slow even creep.
- A number that is not physics, as how fast a seam closes, is a setting of the solver with a default, never a constant inside it.
- Cloth that is pinned or frozen is not moved, by a seam neither. A seam between cloth that cannot move stays open and costs no
  work; it pulls again when a pin or a freeze changes.
- A seam that is shut is one cloth. It never opens, whatever pulls at it: a pull that is too strong makes the cloth longer.
- A crease turns the cloth as far as it is asked and the cloth allows. 180 degrees means pressed flat: the two layers lie one
  thickness apart, never in each other, and the solver gives up the rest. A positive angle folds forward, a negative one backward.
- A crease keeps the angle it is asked for at any particle size. One that is pressed is sharp at its line; one that is held less
  turns in a round fold, rounder in thick cloth. Beside it the cloth curves as its stiffness and weight say.
- Cloth comes to rest, and then nothing trembles, creeps or turns.
- At rest no cloth goes through cloth, and no skin shows through. Crossings on the way there are not a fault.
- A piece laid further out stays outside.
- It is judged by physics with a known answer. Samples show faults, but do not decide what is better.
- It is for cloth that looks right and answers at once, not for measuring. A length is right within half a millimetre or 5 % of
  the answer, whichever is more. Nearer is better, but is not paid for with speed, and a difference nobody can see is not looked
  into.
- A step asks for no memory and copies no particle data. What it needs is made before, kept, and swapped.
- A step goes over the same data once where once is enough. Each pass of it says in the code what it goes over and what it costs
  (as O(particles), O(triangles)), and why a second one is needed where there is one.
- It is made fast first by the right algorithm, the right data structure and by doing no work twice. Code written for one kind of
  processor, as instructions for two numbers at once written by hand, comes after that, and on the owner's word.
- A solver has its own place and knows of no other.
- What a fabric is like is worked out from the fabric alone, apart from the solver (`cloth/Material.h`).
- A pin and a hand that holds cloth are two things, and stay two.
- No number of the solver is saved with the garment.
- The program has two threads, the window's and the simulation's, and no more.

## Files and export

- A file has everything the garment needs, and opens on another computer as it was left. One that was saved keeps opening.
- An exported garment is whole in another program: its closed seams are joined, and its flat pattern is its UVs.

## Tests

- A test of physics is a question of its own, with an answer known from outside the program: geometry, energy, a measured fabric.

## Systems

- Windows and Linux both build, with no code for one of them unless there is no other way. Step times are judged on Windows.
