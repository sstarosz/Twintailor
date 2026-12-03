#pragma once
// The seams as they lie on the table: their sewn edges, the links between the
// ends that meet, and which of them a click or a box takes.
//
//   const std::vector<TableSeam> seams = tableSeams(doc, shapes);
//   if (const std::optional<SeamId> seam = seamAt(seams, pointer, reach)) drafting.handle(session, SelectSeams{{*seam}});

#include <array>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"

namespace twintailor::session {

struct TableSeam {
    // A sewn edge where the table has it, as points from its start to its end. A seam's sides come in the order of its
    // lists: the edges of its first side, then those of its second.
    struct Side {
        PanelId panel;
        std::vector<Vec2> along;
        friend bool operator==(const Side&, const Side&) = default;
    };
    SeamId seam;
    std::vector<Side> sides;  // those whose edge is there: a broken seam may have one, or none
    // Two between the ends that meet, and one for each place where an edge ends on a side that has several: each from
    // that place to the place on the other side that meets it; none while the seam is broken.
    std::vector<std::pair<Vec2, Vec2>> links;
    bool on = true;                            // Seam::on
    friend bool operator==(const TableSeam&, const TableSeam&) = default;
};

// Every seam of the document, in its order.
std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes);

// An edge as the table has it: as points from its start to its end, and its length.
struct PlacedEdge {
    PanelEdge edge;
    std::vector<Vec2> along;
    double length = 0.0;
};

// The seam that sewing these edges would make, and its links, worked out from where the edges lie on the
// table. Each side runs in the order its edges are given. An edge by itself on both sides is sewn at the ends
// the clicks were near (`aAlong`, `bAlong`: 0 at its start, 1 at its end, see sewsReversed). Otherwise a side
// runs from the middle of its first edge to the middle of its last (an edge by itself, as it runs), each edge is
// walked the way its side runs, and the sides are sewn start to end unless they run the same way: how the
// panels lie on the table decides, not where the edges were clicked. A view draws the links before the click; the Sew tool makes the seam. Each side needs
// an edge, and each edge two points or more.
struct SewingPlan {
    Seam seam;
    std::vector<std::pair<Vec2, Vec2>> links;
};
SewingPlan planSewing(const std::vector<PlacedEdge>& a, const std::vector<PlacedEdge>& b, double aAlong, double bAlong);

// Which ends of two sewn edges meet, each edge as points from its start to its
// end: the start of one goes to the end of the other, unless it is reversed.
std::array<std::pair<Vec2, Vec2>, 2> linksBetween(const std::vector<Vec2>& a, const std::vector<Vec2>& b, bool reversed);

// The seam a click at `at` takes, within `reach` cm: the one with the nearest
// sewn edge, or, where no edge is that close, with the nearest link.
std::optional<SeamId> seamAt(std::span<const TableSeam> seams, Vec2 at, double reach);

// The seams a box between two opposite corners takes: those with a sewn edge in
// it or crossing it. Links, which may cross the whole table, do not count.
std::vector<SeamId> seamsIn(std::span<const TableSeam> seams, Vec2 corner, Vec2 opposite);

} // namespace twintailor::session
