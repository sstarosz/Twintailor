# Decisions

Each file records one choice: what was decided, why, and what it cost. They
are short on purpose. Most choices need no file here: a rule goes in
[`architecture.md`](../architecture.md) or [`conventions.md`](../conventions.md).
A new file is only for a large choice whose reasons do not fit there; a choice that is replaced keeps its file, with a line at the
top saying which one replaced it.

## Template

    # NNNN. A sentence that says the decision

    **Date:** the day it was decided (and when it landed, if later)
    **Issues/PRs:** #N, PR #M (or none)

    ## Context
    What made a choice necessary. (Leave out if the decision says it.)

    ## Decision
    What was chosen, in present tense, with the names in the code.

    ## Why
    The reasons. If they were not written down anywhere: "not recorded".

    ## What we gave up
    The cost, and when to look at it again.

Write "reason not recorded" rather than guessing one.

## The list

| # | Decision | Date |
| --- | --- | --- |
| 0001 | [Start again, with a small typed API that reads like a DSL](0001-restart-with-a-typed-api.md) | about 10 November 2026 |
| 0002 | [The document is a value; undo is a copy](0002-the-document-is-a-value.md) | 12 November 2026 |
| 0003 | [`core` recomputes from scratch; `session` keeps results by version](0003-core-recomputes-from-scratch.md) | 12 November 2026 |
| 0004 | [Qt 6 Widgets instead of Dear ImGui, laid out as Maya is](0004-qt-widgets-maya-layout.md) | 16 November 2026 |
| 0005 | [Our own Vulkan renderer, with Vulkan-Hpp](0005-own-vulkan-renderer.md) | 16 November 2026 |
| 0006 | [C++23; errors a caller must handle are `std::expected`](0006-cpp23-and-expected.md) | 16 November 2026 |
| 0007 | [Dependencies from vcpkg; Qt from the owner's install](0007-vcpkg-for-dependencies.md) | 16 November 2026 |
| 0008 | [Catch2, one test file per source file, tests as sentences](0008-catch2-and-test-layout.md) | 16 November 2026 |
| 0009 | [The table and space are separate after a panel's first place](0009-the-table-and-space-are-separate.md) | 16 November 2026 |
| 0010 | [Panels grow away from their seams](0010-panels-grow-away-from-seams.md) | 16 November 2026 |
| 0011 | [One file holds the whole scene](0011-one-file-holds-the-scene.md) | 26 November 2026 |
| 0012 | [Files that were saved keep opening](0012-saved-files-keep-opening.md) | 26 November 2026 |
| 0013 | [The drape is carried through edits](0013-the-drape-is-carried.md) | 26 November 2026 |
| 0014 | [The cloth runs on its own thread, at most 60 steps a second](0014-the-cloth-runs-on-its-own-thread.md) | 16 November 2026 |
| 0015 | [The simulation is deterministic, in cm, seconds and grams](0015-deterministic-simulation.md) | 15 November 2026 |
| 0016 | [Rejected: ordering the cloth's edges by graph colouring](0016-rejected-edge-reordering.md) | 26 November 2026 |
| 0017 | [Benchmarks against baselines, run on the owner's machine](0017-benchmarks-and-baselines.md) | 15 November 2026 |
| 0018 | [The MIT licence](0018-mit-licence.md) | 26 November 2026 |
| 0019 | [A release is made from a tag, as a draft](0019-releases-from-a-tag.md) | 26 November 2026 |
| 0020 | [GitHub issues are the list of follow-ups](0020-github-issues-are-the-follow-ups.md) | 24 November 2026 |
| 0021 | [CI and releases use pinned tools](0021-pinned-build-tools.md) | 27 November 2026 |
| 0022 | [The program is called Twintailor](0022-the-name-twintailor.md) | 27 November 2026 |
| 0023 | [Two kinds of internal line stay two operations](0023-two-kinds-of-internal-line.md) | 27 November 2026 |
| 0024 | [Housekeeping before the 0.1 tag; breaking changes after it](0024-housekeeping-before-the-tag.md) | 27 November 2026 |
| 0025 | [The work happens in the views, not in forms](0025-viewport-driven-interface.md) | 14 November 2026 |
| 0026 | [What wins when goals clash; the drape is the artist's work](0026-what-wins-and-whose-the-drape-is.md) | 27 November 2026 |
| 0027 | [Every change is a command; undo is a copy](0027-every-change-is-a-command.md) | 27 November 2026 |
| 0028 | [After a crash the work comes back from a copy written after every change](0028-recovery-copy-after-every-change.md) | 28 November 2026 |
| 0029 | [Core is checked by clang-tidy as it is built](0029-clang-tidy-on-core.md) | 28 November 2026 |
| 0030 | [The piece a cut removes needs its cut](0030-a-piece-needs-its-cut.md) | 28 November 2026 |
| 0031 | [Until 0.1 is released, no earlier file is promised to open](0031-no-earlier-file-before-0-1.md) | 28 November 2026 |
| 0032 | [A body is a surface, and there is one type for it](0032-a-body-is-a-surface.md) | 28 November 2026 |
| 0033 | [Sim is checked too, and const and constexpr are asked for](0033-clang-tidy-on-sim-and-const.md) | 28 November 2026 |
| 0034 | [A drag that was cut off is over, and what editing keeps](0034-a-drag-cut-off-is-over.md) | 29 November 2026 |
| 0035 | [A mirror folds along the whole straight side](0035-a-mirror-folds-along-the-whole-side.md) | 29 November 2026 |
| 0036 | [Session is checked by clang-tidy too](0036-clang-tidy-on-session.md) | 29 November 2026 |
| 0037 | [The 3D view's scene is kept apart from how it is seen](0037-the-scene-and-the-view-are-apart.md) | 29 November 2026 |
| 0038 | [Render is checked by clang-tidy too](0038-clang-tidy-on-render.md) | 29 November 2026 |
| 0039 | [The window is a library, and the program only starts it](0039-the-window-is-a-library.md) | 29 November 2026 |
| 0040 | [A drag can be taken back, and what is typed is taken first](0040-a-drag-is-taken-back-and-typing-is-taken-first.md) | 29 November 2026 |
| 0041 | [The window's library is checked by clang-tidy too](0041-clang-tidy-on-the-window.md) | 29 November 2026 |
| 0042 | [0.2 is about drafting on the table; placing and cloth wait for 0.3](0042-0-2-is-about-drafting-on-the-table.md) | 30 November 2026 |
| 0043 | [A change pauses the cloth](0043-a-change-pauses-the-cloth.md) | 30 November 2026 |
| 0044 | [The Attribute Editor holds still](0044-the-attribute-editor-holds-still.md) | 30 November 2026 |
| 0045 | [Claude opens pull requests, the owner merges](0045-claude-opens-pull-requests-the-owner-merges.md) | 30 November 2026 |
| 0046 | [A saved file is whole, and on the disk](0046-a-saved-file-is-whole-and-on-the-disk.md) | 30 November 2026 |
| 0047 | [Selection modes on the table](0047-selection-modes-on-the-table.md) | 1 December 2026 |
| 0048 | [A measurement of the body is kept, and placed again on another shape](0048-measurements-are-kept-and-placed-again.md) | 1 December 2026 |
| 0049 | [clang-tidy has a build of its own](0049-clang-tidy-has-a-build-of-its-own.md) | 1 December 2026 |
| 0050 | [Tests run side by side, and CI keeps its compiled objects](0050-tests-run-side-by-side-and-ci-keeps-its-objects.md) | 2 December 2026 |
| 0051 | [The static analyzer reads what a change touched](0051-the-static-analyzer-reads-what-a-change-touched.md) | 2 December 2026 |
| 0052 | [The simulation's settings are in the Outliner, not in the View menu](0052-the-simulations-settings-are-in-the-outliner.md) | 2 December 2026 |
| 0055 | [An internal line has two ends, each a corner and an offset](0055-an-internal-line-has-two-ends-each-a-corner-and-an-offset.md) | 3 December 2026 |
| 0056 | [A curved internal line is a bulge in its layer, and a cut along it leaves its curve](0056-a-curved-internal-line-is-a-bulge-in-its-layer.md) | 3 December 2026 |
| 0058 | [The distance between two points of the outline is a layer of its own](0058-the-distance-between-two-points-is-a-layer-of-its-own.md) | 3 December 2026 |
| 0059 | [A measurement has an ease](0059-a-measurement-has-an-ease.md) | 3 December 2026 |
| 0060 | [An edge's length can be named](0060-an-edge-length-can-be-named.md) | 3 December 2026 |
| 0061 | [Which way a seam runs is chosen, not guessed](0061-which-way-a-seam-runs-is-chosen-not-guessed.md) | 3 December 2026 |
| 0062 | [Play is an undo step](0062-play-is-an-undo-step.md) | 3 December 2026 |
| 0063 | [A seam is sewn straight unless turned](0063-a-seam-is-sewn-straight-unless-turned.md) | 3 December 2026 |
| 0064 | [Pleats widen a panel along a straight edge](0064-pleats-widen-a-panel-along-a-straight-edge.md) | 4 December 2026 |
| 0065 | [A hem shaped after pressed pleats is trued](0065-a-hem-shaped-after-pressed-pleats-is-trued.md) | 5 December 2026 |
| 0066 | [A line drawn after pressed pleats is trued](0066-a-line-drawn-after-pressed-pleats-is-trued.md) | 5 December 2026 |
| 0067 | [A split through pleats leaves them to both pieces](0067-a-split-through-pleats-leaves-them-to-both-pieces.md) | 6 December 2026 |
| 0068 | [A point on a sewn edge divides its seam](0068-a-point-on-a-sewn-edge-divides-its-seam.md) | 6 December 2026 |
| 0069 | [0.2 follows the uniform drafted by hand](0069-0-2-follows-the-uniform-drafted-by-hand.md) | 6 December 2026 |
| 0070 | [A line divides a seam once, and a cut takes the cloth of a seam with it](0070-a-line-divides-a-seam-once-and-a-cut-takes-its-cloth-with-it.md) | 7 December 2026 |
| 0072 | [A crease is a line the cloth is pressed along](0072-a-crease-is-a-line-the-cloth-is-pressed-along.md) | 7 December 2026 |
| 0073 | [A seam over creased cloth is as long as the cloth shows](0073-a-seam-over-creased-cloth-is-as-long-as-the-cloth-shows.md) | 7 December 2026 |
| 0074 | [A crease can open along its line](0074-a-crease-can-open-along-its-line.md) | 7 December 2026 |
| 0075 | [One header, one source, one test file](0075-one-header-one-source-one-test-file.md) | 8 December 2026 |
| 0076 | [A header declares what it only names](0076-a-header-declares-what-it-only-names.md) | 8 December 2026 |
| 0077 | [A pleat is creases and stitches to the cloth](0077-a-pleat-is-creases-and-stitches-to-the-cloth.md) | 9 December 2026 |
| 0078 | [A seam on a pleated edge is sewn through the pleats](0078-a-seam-on-a-pleated-edge-is-sewn-through-the-pleats.md) | 9 December 2026 |
| 0079 | [A seam can fold the cloth](0079-a-seam-can-fold-the-cloth.md) | 9 December 2026 |
| 0080 | [How far down pleats are stitched is a number of its own](0080-how-far-down-pleats-are-stitched.md) | 9 December 2026 |
| 0081 | [A number that shapes the garment shows on the table](0081-a-number-shows-on-the-table.md) | 9 December 2026 |
| 0082 | [A pleat a split goes through is stitched and sewn across its two pieces](0082-a-pleat-a-split-goes-through-is-stitched-across-its-pieces.md) | 9 December 2026 |
| 0083 | [A second solver beside the first, chosen from a list](0083-a-second-solver-beside-the-first.md) | 9 December 2026 |
| 0084 | [The hand leads cloth through cloth](0084-the-hand-leads-cloth-through-cloth.md) | 10 December 2026 |
| 0085 | [A garment being sewn does not go on turning round the body](0085-a-garment-being-sewn-does-not-go-on-turning.md) | 10 December 2026 |
| 0086 | [A cloth that hangs still is not stepped](0086-a-cloth-that-hangs-still-is-not-stepped.md) | 10 December 2026 |
| 0087 | [A pleated edge laps under what it is sewn to](0087-a-pleated-edge-laps-under-what-it-is-sewn-to.md) | 10 December 2026 |
| 0088 | [The solver may break the rules for speed](0088-the-solver-may-break-the-rules-for-speed.md) | 10 December 2026 |
| 0089 | [A point is one layer: its place in cm or as a share, and its offset](0089-a-point-is-one-layer.md) | 10 December 2026 |
| 0090 | [A corner on the mirror line moves only along it](0090-a-corner-on-the-mirror-line-moves-only-along-it.md) | 11 December 2026 |
| 0091 | [A dart is one layer, cut out of its edge and sewn shut](0091-a-dart-is-one-layer.md) | 11 December 2026 |
| 0092 | [A dart inside a panel is the same layer, a hole the outline goes in to by a slit](0092-a-dart-inside-a-panel.md) | 11 December 2026 |
| 0093 | [Pleats on an arc fan out along its radii](0093-pleats-on-an-arc-fan-out.md) | 11 December 2026 |
| 0094 | [A pleat's folds are lines, and a Crease on one presses that fold its own way](0094-a-pleats-folds-are-lines-a-crease-can-take.md) | 11 December 2026 |
| 0095 | [A seam's fold opens and holds as a crease's does](0095-a-seams-fold-opens-and-holds-as-a-creases.md) | 12 December 2026 |
| 0096 | [A line is selected as an edge is, and a crease is set on a card](0096-a-line-is-selected-as-an-edge-and-a-crease-set-on-a-card.md) | 12 December 2026 |
| 0097 | [A point leaves a seam whole](0097-a-point-leaves-a-seam-whole.md) | 12 December 2026 |
| 0098 | [Flat cloth is as hard to bend as its fabric](0098-flat-cloth-is-as-hard-to-bend-as-its-fabric.md) | 12 December 2026 |
| 0099 | [A fold held less is round](0099-a-fold-held-less-is-round.md) | 13 December 2026 |
| 0100 | [A seam sewn start to start folds towards its first side's front](0100-a-seam-sewn-start-to-start-folds-towards-its-first-side.md) | 13 December 2026 |
| 0101 | [A crease alone keeps its two sides apart](0101-a-crease-alone-keeps-its-sides-apart.md) | 14 December 2026 (proposed) |
| 0102 | [A wear order says which cloth starts outside](0102-a-wear-order-says-which-cloth-starts-outside.md) | 14 December 2026 (proposed) |
| 0103 | [Particles spread evenly, and cloth kept from cloth by triangles](0103-even-particles-and-cloth-kept-from-cloth-by-triangles.md) | 15 December 2026 |
| 0104 | [An instance is drafted further, unless it is an exact copy](0104-an-instance-is-drafted-further-unless-an-exact-copy.md) | 18 December 2026 |
| 0105 | [Modules have codes, and each has a meta issue](0105-modules-have-codes.md) | 19 December 2026 |
| 0106 | [Each panel is cut from a fabric of the pattern's list](0106-each-panel-is-cut-from-a-fabric.md) | 19 December 2026 |
| 0107 | [A fabric has weight, stiffness and friction in the units they are measured in](0107-a-fabric-has-measured-physics.md) | 19 December 2026 |
| 0108 | [Cloth stretches by its warp, weft and bias, and each panel has a grain](0108-cloth-stretches-along-its-grain.md) | 19 December 2026 |
| 0109 | [Cloth loses its swing as it bends](0109-cloth-loses-its-swing-as-it-bends.md) | 19 December 2026 |
| 0110 | [Cloth bends by its warp and its weft](0110-cloth-bends-by-its-warp-and-its-weft.md) | 20 December 2026 |
| 0111 | [The cloth's panels are worked on side by side](0111-the-cloth-s-panels-are-worked-on-side-by-side.md) | 20 December 2026 |
| 0112 | [The Particles solver is gone, and each solver has a place of its own](0112-each-solver-has-a-place-of-its-own.md) | 20 December 2026 |
| 0113 | [The search for cloth near cloth knows each piece's neighbours beforehand](0113-the-search-knows-each-piece-s-neighbours.md) | 20 December 2026 |
| 0114 | [Large panels are worked on in strips, and each part of a step can be timed alone](0114-large-panels-are-worked-on-in-strips.md) | 20 December 2026 |
| 0115 | [A fine panel takes more sub-steps only while it is sewn or tangled](0115-a-fine-panel-takes-more-sub-steps-only-while-it-is-sewn.md) | 20 December 2026 |
| 0116 | [Seams pull hard from the first step, and planes keep cloth from cloth](0116-seams-pull-hard-and-planes-keep-cloth-apart.md) | 21 December 2026 |
| 0117 | [The solver is rated on physics with a known answer, not on garments](0117-the-solver-is-rated-on-physics.md) | 21 December 2026 |
| 0118 | [A fold turns as far as it is asked, at a seam as at a crease](0118-a-fold-turns-as-far-as-it-is-asked.md) | 21 December 2026 |
| 0119 | [Every seam is pulled by one steady force](0119-every-seam-is-pulled-by-one-force.md) | 21 December 2026 |
| 0120 | [Planes keep the skin from showing through between the cloth's particles](0120-planes-keep-the-skin-from-showing-through.md) | 21 December 2026 |
| 0121 | [Only pieces being sewn to each other are held up; all other cloth has its weight](0121-only-pieces-being-sewn-are-held-up.md) | 22 December 2026 |
| 0122 | [A set-up's score counts every answer and the time of a step](0122-the-score-counts-every-answer-and-the-time.md) | 22 December 2026 |
| 0123 | [A change of the solver is rated beside `main`, and each merge is kept](0123-a-change-of-the-solver-is-rated-beside-main.md) | 22 December 2026 |
| 0124 | [Set-ups for the next milestone have a score of their own](0124-set-ups-for-the-next-milestone-have-their-own-score.md) | 22 December 2026 |
| 0125 | [Two layers lie as far apart as those two are thick](0125-two-layers-lie-as-far-apart-as-those-two-are-thick.md) | 22 December 2026 |
| 0126 | [A closed seam is one row of points](0126-a-closed-seam-is-one-row-of-points.md) | 22 December 2026 |
| 0127 | [A cloth keeps its sub-steps from first to last](0127-a-cloth-keeps-its-sub-steps-from-first-to-last.md) | 22 December 2026 |
| 0128 | [Speed never changes the result](0128-speed-never-changes-the-result.md) | 22 December 2026 |
| 0129 | [The help line gets nothing new](0129-the-help-line-gets-nothing-new.md) | 22 December 2026 |
| 0130 | [One field for several values](0130-one-field-for-several-values.md) | 23 December 2026 |
| 0131 | [The cloth knows which garment is worn over which](0131-the-cloth-knows-which-garment-is-worn-over-which.md) | 23 December 2026 |
| 0132 | [Cloth has its room along its way, and a touch changes both pieces](0132-cloth-has-room-along-its-way.md) | 22 December 2026 |
| 0133 | [Each garment is sewn by itself](0133-each-garment-is-sewn-by-itself.md) | 23 December 2026 |
| 0134 | [Cloth bends across a seam as beside it](0134-cloth-bends-across-a-seam-as-beside-it.md) | 23 December 2026 |
| 0135 | [A frozen panel keeps still and is touched](0135-a-frozen-panel-keeps-still-and-is-touched.md) | 23 December 2026 |
| 0141 | [Beside a crease cloth keeps the room its fold leaves](0141-beside-a-crease-cloth-keeps-the-room-of-its-fold.md) | 23 December 2026 |
| 0142 | [A bend has its fabric's stiffness](0142-a-bend-has-its-fabric-s-stiffness.md) | 23 December 2026 |
| 0143 | [Cloth rests in a narrow gap of the body, and comes out of the body calmly](0143-cloth-in-a-narrow-gap-and-out-of-the-body.md) | 23 December 2026 |
| 0144 | [Cloth with an arm right through it is led off the arm](0144-cloth-with-an-arm-through-it-is-led-off.md) | 23 December 2026 |
| 0150 | [Neighbours in a panel are passed by only while the cloth is flat between them](0150-neighbours-are-passed-by-while-flat.md) | 24 December 2026 |
| 0153 | [The particles of a panel are numbered along it](0153-the-particles-of-a-panel-are-numbered-along-it.md) | 24 December 2026 |
| 0158 | [Scenes to open are kept in the repository and played by a test](0158-scenes-to-open-are-kept-as-tests.md) | 24 December 2026 |
| 0160 | [The cloth finds which part of it is on the wrong side](0160-the-cloth-finds-which-part-is-on-the-wrong-side.md) | 25 December 2026 |
| 0161 | [The way out of the body is known at any depth](0161-the-way-out-is-known-at-any-depth.md) | 25 December 2026 |
