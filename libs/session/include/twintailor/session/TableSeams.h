#pragma once
// The seams as they lie on the table: their sewn parts, the links between the
// places that meet, the stitch lines between the places sewn together, and
// which of them a click or a box takes.
//
//   const std::vector<TableSeam> seams = tableSeams(doc, shapes);
//   if (const std::optional<SeamId> seam = seamAt(seams, pointer, reach, Links::Drawn)) drafting.handle(session, SelectSeams{{*seam}});

#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor {
class Document;
struct Result;
struct SewnPart;
}  // namespace twintailor

namespace twintailor::session {

struct TableSeam {
    // A sewn part of an edge where the table has it, as points in the order the
    // seam walks it: from where it starts to where it ends.
    struct Part {
        PanelId panel;
        std::vector<Vec2> along;
        bool sideB = false;  // on the seam's second side
        std::size_t stretch = 0;  // which of its side's stretches it is a piece of, counted from 0
        friend bool operator==(const Part&, const Part&) = default;
    };
    SeamId seam;
    std::vector<Part> parts;  // the first side's in order, then the second's: those whose edge is there
    // Between the places that meet: the two starts, the two ends, and where a
    // part ends and where the next starts on either side, to its place on the
    // other; one link where those two are one place on the table. None while the
    // seam is broken. A seam sewn from one place has no links, and no seam has
    // a link to an end of the opening that such a seam closes, nor to the foot
    // of a dart inside a panel: the dart there shows what meets.
    std::vector<std::pair<Vec2, Vec2>> links;
    // Stitch lines: between the places of the two sides that are sewn together,
    // about every 2 cm along the longer side, each at the same share of both
    // sides' lengths, as the cloth is stitched. None while the seam is broken.
    std::vector<std::pair<Vec2, Vec2>> stitches;
    bool on = true;  // Seam::on
    double fold = 0.0;  // Seam::fold, in degrees
    double opens = 0.0;  // Seam::opens, in degrees
    // How much longer its first side is than its second, in cm, when it is uneven (SeamResult::uneven):
    // negative when the second is longer. 0 for an even seam and a broken one.
    double longerBy = 0.0;
    // Sewn from one place: its two sides start, or end, at one place on the
    // table, as a dart's legs at its tip. Which way they run shows without marks.
    bool fromOnePlace = false;
    friend bool operator==(const TableSeam&, const TableSeam&) = default;
};

// Every seam of the document, in its order.
std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes);

// Where an edge lies on the table, as points from its start to its end; none
// if it is not there.
using EdgeOnTable = std::function<std::vector<Vec2>(const PanelEdge&)>;

// The parts of two sides as the table has them, and the links and stitch lines
// between them: a seam that is being made, which the Sew tools show before it
// is there. Parts whose edge is not there are left out; links and stitch lines
// come when every part is there.
TableSeam tableSeamOf(const EdgeOnTable& edgeAt, const std::vector<SewnPart>& a, const std::vector<SewnPart>& b);

// The seam a click at `at` takes, within `reach` cm: the one with the nearest
// sewn part, or, where no part is that close and the links are drawn, with the
// nearest link. A link that is not drawn takes nothing.
enum class Links { Drawn, NotDrawn };
std::optional<SeamId> seamAt(std::span<const TableSeam> seams, Vec2 at, double reach, Links links);

// The seams a box between two opposite corners takes: those with a sewn part in
// it or crossing it. Links, which may cross the whole table, do not count.
std::vector<SeamId> seamsIn(std::span<const TableSeam> seams, Vec2 corner, Vec2 opposite);

} // namespace twintailor::session
