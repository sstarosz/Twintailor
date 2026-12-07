#pragma once
// Where a panel is, for the library's own use: a point of it on the table, its
// particles put where an arrangement says (for sim::arranged and for carrying a
// drape over to a new wrap), and where a pleat is at a height of the panel (for
// laying it and for pressing it), and where a point lies with the pleats folded.
//
//   const Vec2 there = onTable(panel, point);
//   const std::vector<Vec3> at = arrangedPanel(was, panelMesh);
//   const PleatHere here = pleatHere(pleat, point);
//   const Laid laid = laidFolded(panelMesh.pleats, point, panelMesh.layerGap, panelMesh.thickness);

#include <span>
#include <vector>

#include "twintailor/sim/Layout.h"

namespace twintailor::sim {

// Where the table has a point of a panel: turned about the panel's origin,
// then moved there.
Vec2 onTable(const Panel& panel, Vec2 own);

// A position for each of the mesh's points: the panel flat about its anchor, its
// pleats pressed under their faces at the pleated edge and opening towards the side
// across, bent by the wrap, rolled, tilted, turned and put at the arrangement's place.
// Each height of a pleated panel is laid about its own middle, its pleats opening to both sides.
std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& flat);

// A flat point of a panel with creases as the panel is laid with them folded: the cloth on the far side of
// each crease that runs across the panel, as seen from `root` (the panel's anchor), turned about it by its
// angle, positive towards the front, and lifted off the cloth it lies on by half a layer `gap` at each
// fold, so that the layers lie apart. A point on a crease lies on its fold. `at.z` is out of the panel's
// front. A panel with no crease that runs across it is as it is flat.
Vec3 laidAlongCreases(std::span<const CreaseLine> creases, Vec2 root, Vec2 flat, double gap);

// A pleat at the height of a point of the flat panel: which way along the pleated
// edge it runs, how wide its cloth is there (twice its depth), and where the point
// is from where its cloth begins (inside it from 0 to `wide`). Between the pleated
// edge and the hip line its lines run from one to the other; `share` says how far
// along that way the height is, 1 from the hip line on or with no hip line.
struct PleatHere {
    Vec2 along;
    double wide = 0.0;
    double from = 0.0;
    double share = 1.0;
    double down = 0.0;   // how far the point is from the pleated edge
    double reach = 0.0;  // how far the side across is from it
    bool fitted = false; // it has a hip line
    bool opening = false; // it opens (Pleats::opens)
    double opened = 0.0;  // radians its folds turn less here than at the pleated edge, if it opens: more quickly near the edge
    // Whether the cloth it hides is held under the face and not folded by itself: one fitted by a hip line,
    // and one that opens.
    bool held() const { return fitted || opening; }
};
PleatHere pleatHere(const Pleat& pleat, Vec2 point);

inline constexpr double onALine = 1e-4;  // cm: a point this near a pleat's line is on it

// A flat point as the panel is worn with its pleats in: where it lies, and how far
// behind the face. Each pleat is pressed at the pleated edge, its cloth laid back
// under the face a layer `gap` behind it and forward again two layers behind; it
// opens evenly towards the side across, where it lies flat. In between its cloth
// stands behind the face: from the visible fold to the inner fold, which is as deep
// as the pleat's cloth lets it be, and on to where the fold is laid on, which comes
// forward to the face as the pleat opens. Pleats fitted to the hips by a hip line
// are pressed shut all the way down, at each height as deep as they are there,
// their layers `pressed` apart, as thick as the cloth is, and flat (acrossPressed). A pleat that opens
// (Pleats::opens) is held the same way, pressed shut at the pleated edge; lower down the cloth comes out
// as far from the visible fold as its folds have turned open, the inner fold between the two. What lies past a pleat closes
// up by as much as the pleat hides there. The last pleat is folded first, so each
// earlier one finds the point where the flat panel has it.
struct Laid {
    Vec2 at;
    double behind = 0.0;
};
Laid laidFolded(std::span<const Pleat> pleats, Vec2 flat, double gap, double pressed);

// How the cloth of a pressed pleat `depth` deep lies across it, in layers `pressed` apart: from its visible
// fold it turns round, half a circle as wide as the layers are apart, to lie flat one layer behind the
// face; at the inner fold it turns round again, to lie flat two layers behind, and goes forward to where it
// comes out under the fold. A pleat too shallow for that turns tighter, and one shallower than a layer has
// its layers nearer.
struct PressedFold {
    double layer = 0.0;   // how far apart its layers lie
    double radius = 0.0;  // of each turn's round
    double turn = 0.0;    // how much cloth each turn takes
    double flat = 0.0;    // how much lies flat in each layer
};
PressedFold pressedFold(double depth, double pressed);
// Where the cloth `fromFold` along the pleat from its visible fold lies, as if its fold were at its start:
// along the face (below zero back under it) and behind it (below zero).
Vec2 acrossPressed(const PressedFold& fold, double fromFold);
// cm: how far apart a pressed pleat's layers lie at least as the cloth is shown, so that each fold stands out
// over the cloth under it as a pressed wool skirt's does; a thicker fabric's lie as far apart as it is thick.
// The fold stands out two layers over the cloth that comes out under it, and what it hides fits between.
inline constexpr double shownLayer = 0.225;
// cm: how far down from the pleated edge the pleats, sewn flat into what holds them there, rise to
// their thickness as they are shown.
inline constexpr double flatAtTheEdge = 2.0;

} // namespace twintailor::sim
