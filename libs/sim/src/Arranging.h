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
// their layers `pressed` apart: as thick as the cloth is. What lies past a pleat closes
// up by as much as the pleat hides there. The last pleat is folded first, so each
// earlier one finds the point where the flat panel has it.
struct Laid {
    Vec2 at;
    double behind = 0.0;
};
Laid laidFolded(std::span<const Pleat> pleats, Vec2 flat, double gap, double pressed);
// cm: a pressed pleat's layer as the cloth is shown, so that each fold stands out over the cloth under it
// as a pressed wool skirt's does. The same in every fabric: a fold standing out as far as a thick fabric's
// three layers would leaves a step the cloth below the hip line cannot hang from, and its pleats splay;
// the 3D view draws the cloth as thick as it is instead.
inline constexpr double shownLayer = 0.15;
// cm: how far down from the pleated edge the pleats, sewn flat into what holds them there, rise to
// their thickness as they are shown.
inline constexpr double flatAtTheEdge = 2.0;

} // namespace twintailor::sim
