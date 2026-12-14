#include "twintailor/sim/Mesh.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <new>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <CDT.h>

#include "twintailor/core/Drawing.h"
#include "Arranging.h"

namespace twintailor::sim {

namespace {

constexpr double weld = 1e-6;         // points closer than this are one point
constexpr std::size_t mostPoints = 400000;
constexpr std::size_t mostAlongTheOutline = 20000;
constexpr std::size_t fewestRoundALoop = 3;  // pieces of an edge that ends where it starts: fewer enclose nothing
constexpr const char* panelTooLarge = "the particle distance is too small for a panel this large";
constexpr const char* outlineCrosses = "the outline crosses itself, so it cannot be meshed";

double lengthOf(const std::vector<Vec2>& line) {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) sum += length(line[i] - line[i - 1]);
    return sum;
}

// How many pieces a length is cut into with particles `distance` apart. Any
// number above what an outline may have (and a length that is no number) comes
// out as one more than that: a mistyped size must not be made particle by
// particle, nor overflow the count.
std::size_t piecesOf(double length, double distance) {
    const double pieces = std::round(length / distance);
    if (!(pieces <= static_cast<double>(mostAlongTheOutline))) return mostAlongTheOutline + 1;
    return pieces > 1.0 ? static_cast<std::size_t>(pieces) : 1;
}

// The point a fraction of the line's length along it.
Vec2 pointAlong(const std::vector<Vec2>& line, double fraction) {
    const double target = lengthOf(line) * fraction;
    double before = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]);
        if (before + span >= target && span > 0.0) return line[i - 1] + (line[i] - line[i - 1]) * std::clamp((target - before) / span, 0.0, 1.0);
        before += span;
    }
    return line.back();
}

// An edge of an outline that gets particles, as straight pieces.
struct OutlineEdge {
    const Edge* edge;
    std::vector<Vec2> line;
    double length;
    bool closed;  // it ends where it starts
};

// A panel's outline as it is meshed: how far apart its particles are, and its
// edges, close enough to their curves for particles that far apart. A full
// ring's closing slit and an edge squeezed to nothing get none.
struct Outline {
    double distance;
    std::vector<OutlineEdge> edges;
};

Outline outlineOf(const Pattern& pattern, double distance) {
    Outline outline{distance, {}};
    for (const Edge& edge : pattern.edges) {
        if (edge.seam) continue;
        std::vector<Vec2> line = edgePoints(pattern, edge, std::min(0.01, distance / 50.0));
        const bool closed = length(pattern.vertices[edge.start].position - pattern.vertices[edge.end].position) < weld;
        const double along = lengthOf(line);
        if (along >= weld) outline.edges.push_back({&edge, std::move(line), along, closed});
    }
    return outline;
}

// Whether the outline needs more pieces than a mesh may have, by its own
// lengths alone.
bool tooLongToMesh(const Outline& outline) {
    std::size_t along = 0;
    for (const OutlineEdge& side : outline.edges) {
        along += piecesOf(side.length, outline.distance);
        if (along > mostAlongTheOutline) return true;
    }
    return false;
}

// `pieces` - 1 points spread evenly by length along a line, ends not included.
std::vector<Vec2> spreadAlong(const std::vector<Vec2>& line, std::size_t pieces) {
    std::vector<Vec2> points;
    const double total = lengthOf(line);
    std::size_t segment = 1;
    double before = 0.0;  // length of the line up to line[segment - 1]
    for (std::size_t k = 1; k < pieces; ++k) {
        const double target = total * static_cast<double>(k) / static_cast<double>(pieces);
        while (segment + 1 < line.size() && before + length(line[segment] - line[segment - 1]) < target) {
            before += length(line[segment] - line[segment - 1]);
            ++segment;
        }
        const double span = length(line[segment] - line[segment - 1]);
        const double t = span > 0.0 ? std::clamp((target - before) / span, 0.0, 1.0) : 0.0;
        points.push_back(line[segment - 1] + (line[segment] - line[segment - 1]) * t);
    }
    return points;
}

// Where creases' lines meet an edge, as fractions of it, in order: their particles run from there.
std::vector<double> foldCuts(const Pattern& pattern, const Edge& edge) {
    std::vector<double> cuts;
    for (const InternalLine& line : pattern.lines) {
        if (!line.fold) continue;
        for (const Vec2 end : {line.start, line.end})
            if (const std::optional<OutlinePoint> on = nearestOnOutline(pattern, end); on && on->edge == edge.name && length(on->position - end) < 1e-5)
                cuts.push_back(fractionAlong(pattern, edge, end));
    }
    std::ranges::sort(cuts);
    return cuts;
}

// How far apart the panel's particles are: its own, or the default.
double distanceOf(const Document& doc, PanelId panel, double fallback) {
    return std::max(doc.contains(panel) ? doc.get(panel).particleDistance.value_or(fallback) : fallback, 0.05);
}

// An edge of a panel: what a seam's part names.
struct EdgeKey {
    PanelId panel;
    EdgeRef edge;
    friend bool operator==(const EdgeKey&, const EdgeKey&) = default;
};

// Where a pleat meets the outline: its visible fold, its inner fold and the line the fold is laid on, each
// where it ends there. Between the fold and the line lie the two layers of cloth inside the pleat. A pleat a
// split goes through has its fold in one panel and the line in another.
struct Tuck {
    PanelId foldPanel, linePanel;
    Vec2 fold, inner, laidOn;
};

// Where the sewn edges are cut, and how their particles pair up.
//
// A sewn edge is cut where a part of a seam starts or ends on it, and where a cut
// on the other side of a seam meets it: the places of the two sides that meet are
// as far along each side, as a share of its whole length. Cuts are passed on
// through seams until none is new, so that a cut made by one seam reaches every
// edge sewn to that place. Between two cuts, a piece of one edge is sewn to a
// piece of another; pieces sewn together, directly or through other seams, share
// one count of particles: that of the longest, cut as finely as the finest panel
// among them asks, and the pieces of a closed edge no fewer than it needs. A seam
// that is off is cut as when it is on, so that switching it moves no particle. A
// seam to a panel that is too large to mesh counts for nothing.
//
// A seam along an edge that pleats meet is sewn through the layers of each pleat: the two layers of cloth
// inside it are sewn, by that seam, to the cloth they lie under, particle to particle, from the visible fold
// as far as the pleat is deep or the seam goes on.
class SewnEdges {
public:
    // A sewn edge: where it is cut, fractions of its length from 0 to 1, and how
    // many pieces lie between each cut and the next.
    struct Division {
        EdgeKey edge;
        std::vector<double> cuts;
        std::vector<std::size_t> pieces;
        // The particle at a cut, counted along the edge from its start.
        std::size_t particleAt(std::size_t cut) const {
            std::size_t at = 0;
            for (std::size_t k = 0; k < cut; ++k) at += pieces[k];
            return at;
        }
    };
    // A piece of one edge sewn to a piece of another, in the order the seam walks them: piece `pieceA` of an
    // edge (between its cuts `pieceA` and `pieceA + 1`) and `pieceB` of the other, walked from their starts or
    // ends.
    struct Pairing {
        SeamId seam;
        EdgeKey a, b;
        std::size_t pieceA = 0, pieceB = 0;
        bool forwardsA = true, forwardsB = true;
        int layersUnder = 0;  // how many layers under the cloth of `a` that of `b` lies, inside a pleat; 0: they meet
    };

    SewnEdges(const Document& doc, const Result& shapes, double fallbackDistance, const std::vector<PanelId>& tooLarge, const std::vector<EdgeKey>& closed, const std::vector<Tuck>& tucks) {
        const auto refused = [&](const SewnPart& part) { return std::ranges::find(tooLarge, part.edge.panel) != tooLarge.end(); };
        std::vector<Walk> walks;
        for (const SeamResult& sewn : shapes.seams) {
            if (!sewn.sewn() || !doc.contains(sewn.seam) || sewn.lengthA < weld || sewn.lengthB < weld) continue;
            if (std::ranges::any_of(sewn.partsA, refused) || std::ranges::any_of(sewn.partsB, refused)) continue;
            Walk walk{sewn.seam, {sideOf(sewn.partsA, sewn.lengthA, shapes), sideOf(sewn.partsB, sewn.lengthB, shapes)}};
            for (const Side& side : walk.sides)
                for (const SewnPart& part : side.parts) {
                    Cut& cut = cutOf({part.edge.panel, part.edge.edge}, shapes[part.edge.panel].length(part.edge.edge), distanceOf(doc, part.edge.panel, fallbackDistance));
                    add(cut, part.from);
                    add(cut, part.to);
                }
            walks.push_back(std::move(walk));
            throughTheLayers(walks, doc, shapes, fallbackDistance, tucks);
        }
        // A crease's line meets a sewn edge where a particle must be, as a seam's ends do.
        for (Cut& cut : cuts_) {
            const Pattern& pattern = shapes[cut.edge.panel];
            if (!pattern.contains(cut.edge.edge)) continue;
            for (const double at : foldCuts(pattern, pattern.edge(cut.edge.edge))) add(cut, at);
        }
        passCutsOn(walks);
        countPieces(walks, closed);
    }

    // None when the edge is in no seam.
    const Division* of(const EdgeKey& key) const {
        const auto found = std::ranges::find(divisions_, key, &Division::edge);
        return found == divisions_.end() ? nullptr : &*found;
    }
    const std::vector<Pairing>& pairings() const { return pairings_; }

private:
    // A seam's side as it is walked: its parts, and how far along the side each starts, in cm.
    struct Side {
        std::vector<SewnPart> parts;
        std::vector<double> before;
        std::vector<double> edgeLength;  // of each part's edge
        double length;
    };
    struct Walk {
        SeamId seam;
        std::array<Side, 2> sides;
        int layersUnder = 0;  // as Pairing's
    };
    // An edge's cuts as they are gathered, closer together than `close` cm counting as one.
    struct Cut {
        EdgeKey edge;
        double length;
        double distance;  // of its panel's particles
        std::vector<double> at;
    };

    static Side sideOf(const std::vector<SewnPart>& parts, double length, const Result& shapes) {
        Side side{parts, {}, {}, length};
        double sum = 0.0;
        for (const SewnPart& part : parts) {
            side.before.push_back(sum);
            side.edgeLength.push_back(shapes[part.edge.panel].length(part.edge.edge));
            sum += part.length;
        }
        return side;
    }
    // How far along the side a place of its part `i` is, as a share of the side's length.
    static double shareAt(const Side& side, std::size_t i, double at) {
        const SewnPart& part = side.parts[i];
        return (side.before[i] + std::abs(at - part.from) * side.edgeLength[i]) / side.length;
    }
    // The part of the side that a share of its length falls in, and the place on that part's edge.
    static std::pair<std::size_t, double> placeAt(const Side& side, double share) {
        const double along = std::clamp(share, 0.0, 1.0) * side.length;
        std::size_t i = 0;
        while (i + 1 < side.parts.size() && along > side.before[i] + side.parts[i].length) ++i;
        const SewnPart& part = side.parts[i];
        const double into = side.edgeLength[i] > 0.0 ? std::clamp((along - side.before[i]) / side.edgeLength[i], 0.0, std::abs(part.to - part.from)) : 0.0;
        return {i, part.to >= part.from ? part.from + into : part.from - into};
    }

    // After the seam walked last, a walk for each layer inside each pleat that it sews at: the cloth beside the
    // visible fold, walked away from it, with the layer under it, walked from the fold or from the line the
    // fold is laid on towards the inner fold. A layer is walked as far as the pleat is deep, over the places
    // where one edge goes straight on into the next; one that ends before that, at a corner, is not sewn.
    void throughTheLayers(std::vector<Walk>& walks, const Document& doc, const Result& shapes, double fallbackDistance, const std::vector<Tuck>& tucks) {
        const Walk seam = walks.back();  // a copy: the walks grow
        for (const Side& side : seam.sides)
            for (const SewnPart& part : side.parts) {
                const Pattern& pattern = shapes[part.edge.panel];
                if (!pattern.contains(part.edge.edge)) continue;
                const Edge& edge = pattern.edge(part.edge.edge);
                const double edgeLength = pattern.length(edge.name);
                const double low = std::min(part.from, part.to), high = std::max(part.from, part.to);
                for (const Tuck& tuck : tucks) {
                    if (tuck.foldPanel != part.edge.panel) continue;
                    const Pattern& under = shapes[tuck.linePanel];  // the pattern with the line the fold is laid on
                    const std::optional<OutlinePoint> onFold = nearestOnOutline(pattern, tuck.fold), onLine = nearestOnOutline(under, tuck.laidOn);
                    if (!onFold || !onLine || onFold->edge != edge.name || length(onFold->position - tuck.fold) > 1e-5 || length(onLine->position - tuck.laidOn) > 1e-5) continue;
                    const double fold = fractionAlong(pattern, edge, tuck.fold);
                    if (fold < low - 1e-9 || fold > high + 1e-9) continue;
                    // Whether a place lies further along the edge than another does, by where the edge runs there.
                    const auto ahead = [&](const Pattern& in, const Edge& of, double at, Vec2 from, Vec2 to) {
                        const std::vector<Vec2> line = edgePoints(in, of);
                        return dot(pointAlong(line, std::min(at + 1e-3, 1.0)) - pointAlong(line, std::max(at - 1e-3, 0.0)), to - from) > 0.0;
                    };
                    // The cloth that shows lies on the side of the fold away from the inner fold.
                    const bool shows = !ahead(pattern, edge, fold, tuck.fold, tuck.inner);
                    const double deep = std::min({length(tuck.inner - tuck.fold), length(tuck.inner - tuck.laidOn), (shows ? high - fold : fold - low) * edgeLength});
                    if (deep < weld) continue;
                    const auto walked = [&](PanelId panel, const Pattern& in, const EdgeRef& from, double at, bool forwards) {
                        Side walk = walkedFrom(in, panel, from, at, forwards, deep);
                        for (const SewnPart& piece : walk.parts) {
                            Cut& cut = cutOf({piece.edge.panel, piece.edge.edge}, in.length(piece.edge.edge), distanceOf(doc, panel, fallbackDistance));
                            add(cut, piece.from), add(cut, piece.to);
                        }
                        return walk;
                    };
                    const Edge& lineEdge = under.edge(onLine->edge);
                    const double laidOn = fractionAlong(under, lineEdge, tuck.laidOn);
                    Walk middle{seam.seam, {walked(tuck.foldPanel, pattern, edge.name, fold, shows), walked(tuck.foldPanel, pattern, edge.name, fold, !shows)}, 1};
                    Walk bottom{seam.seam,
                                {walked(tuck.foldPanel, pattern, edge.name, fold, shows),
                                 walked(tuck.linePanel, under, lineEdge.name, laidOn, ahead(under, lineEdge, laidOn, tuck.laidOn, tuck.inner))},
                                2};
                    for (Walk* walk : {&middle, &bottom})
                        if (std::abs(walk->sides[0].length - deep) < weld && std::abs(walk->sides[1].length - deep) < weld) walks.push_back(std::move(*walk));
                }
            }
    }

    // The outline walked from a place on an edge for so many cm, along the edges or against them, as far as it
    // goes straight on: it ends at a corner.
    static Side walkedFrom(const Pattern& pattern, PanelId panel, const EdgeRef& from, double at, bool forwards, double cm) {
        Side side{{}, {}, {}, 0.0};
        const std::size_t count = pattern.edges.size();
        std::size_t i = static_cast<std::size_t>(std::ranges::find(pattern.edges, from, &Edge::name) - pattern.edges.begin());
        const auto wayOf = [&](const Edge& edge, bool atItsEnd) {
            const std::vector<Vec2> line = edgePoints(pattern, edge);
            return line.size() < 2 ? Vec2{} : atItsEnd ? normalized(line.back() - line[line.size() - 2]) : normalized(line[1] - line[0]);
        };
        for (std::size_t n = 0; n <= count && i < count && cm - side.length > 1e-9; ++n) {
            const Edge& edge = pattern.edges[i];
            const double edgeLength = pattern.length(edge.name);
            const double taken = std::min((forwards ? 1.0 - at : at) * edgeLength, cm - side.length);
            if (taken > 1e-9) {
                side.parts.push_back(SewnPart{{panel, edge.name}, at, at + (forwards ? taken : -taken) / edgeLength, taken});
                side.before.push_back(side.length);
                side.edgeLength.push_back(edgeLength);
                side.length += taken;
            }
            const std::size_t next = forwards ? (i + 1) % count : (i + count - 1) % count;
            if (dot(wayOf(edge, forwards), wayOf(pattern.edges[next], !forwards)) < 0.999) break;
            i = next;
            at = forwards ? 0.0 : 1.0;
        }
        return side;
    }

    Cut& cutOf(const EdgeKey& edge, double length, double distance) {
        const auto found = std::ranges::find(cuts_, edge, &Cut::edge);
        if (found != cuts_.end()) return *found;
        return cuts_.emplace_back(edge, length, distance, std::vector<double>{0.0, 1.0});
    }
    Cut* findCut(const EdgeKey& edge) {
        const auto found = std::ranges::find(cuts_, edge, &Cut::edge);
        return found == cuts_.end() ? nullptr : &*found;
    }
    // Whether the cut is new: not as close as a quarter of the particle distance to one there.
    static bool add(Cut& cut, double at) {
        const double close = 0.25 * cut.distance / std::max(cut.length, weld);
        if (std::ranges::any_of(cut.at, [&](double there) { return std::abs(there - at) < close; })) return false;
        if (cut.at.size() > mostAlongTheOutline) return false;
        cut.at.insert(std::ranges::upper_bound(cut.at, at), at);
        return true;
    }

    // Each cut on a part of a seam, passed to the place on the other side that meets it, until no cut is new.
    void passCutsOn(const std::vector<Walk>& walks) {
        constexpr int mostPasses = 16;  // seams that sew an edge to itself further along could pass cuts on for ever
        bool more = true;
        for (int pass = 0; more && pass < mostPasses; ++pass) {
            more = false;
            for (const Walk& walk : walks)
                for (std::size_t from = 0; from < 2; ++from) {
                    const Side& side = walk.sides[from];
                    const Side& other = walk.sides[1 - from];
                    for (std::size_t i = 0; i < side.parts.size(); ++i) {
                        const SewnPart& part = side.parts[i];
                        const std::vector<double> here = findCut({part.edge.panel, part.edge.edge})->at;  // a copy: adding may move it
                        for (const double at : here) {
                            if (at < std::min(part.from, part.to) - 1e-12 || at > std::max(part.from, part.to) + 1e-12) continue;
                            const auto [j, place] = placeAt(other, shareAt(side, i, at));
                            more = add(*findCut({other.parts[j].edge.panel, other.parts[j].edge.edge}), place) || more;
                        }
                    }
                }
        }
    }

    // The pieces between cuts sewn together, as they are walked, and how many particles each group of them gets.
    void countPieces(const std::vector<Walk>& walks, const std::vector<EdgeKey>& closed) {
        std::vector<std::size_t> first;  // where each edge's pieces start among all pieces
        std::size_t count = 0;
        for (const Cut& cut : cuts_) {
            first.push_back(count);
            count += cut.at.size() - 1;
        }
        std::vector<std::size_t> group(count);
        for (std::size_t i = 0; i < count; ++i) group[i] = i;
        const auto root = [&](std::size_t i) {
            while (group[i] != i) i = group[i] = group[group[i]];
            return i;
        };
        const auto pieceOf = [&](const SewnPart& part, double at) -> std::pair<std::size_t, std::size_t> {
            const auto cut = std::ranges::find(cuts_, EdgeKey{part.edge.panel, part.edge.edge}, &Cut::edge);
            const auto above = std::ranges::upper_bound(cut->at, at);
            const std::size_t piece = std::clamp<std::size_t>(static_cast<std::size_t>(above - cut->at.begin()), 1, cut->at.size() - 1) - 1;
            return {static_cast<std::size_t>(cut - cuts_.begin()), piece};
        };

        for (const Walk& walk : walks) {
            // Every place where either side is cut, as a share of the walk.
            std::vector<double> shares;
            for (const Side& side : walk.sides)
                for (std::size_t i = 0; i < side.parts.size(); ++i) {
                    const SewnPart& part = side.parts[i];
                    for (const double at : findCut({part.edge.panel, part.edge.edge})->at)
                        if (at >= std::min(part.from, part.to) - 1e-12 && at <= std::max(part.from, part.to) + 1e-12) shares.push_back(shareAt(side, i, at));
                }
            std::ranges::sort(shares);
            for (std::size_t k = 0; k + 1 < shares.size(); ++k) {
                if (shares[k + 1] - shares[k] < 1e-9) continue;
                const double middle = (shares[k] + shares[k + 1]) / 2.0;
                std::array<std::pair<std::size_t, std::size_t>, 2> pieces{};
                std::array<bool, 2> forwards{};
                bool cutThere = true;
                for (std::size_t s = 0; s < 2; ++s) {
                    const auto [i, at] = placeAt(walk.sides[s], middle);
                    pieces[s] = pieceOf(walk.sides[s].parts[i], at);
                    forwards[s] = !walk.sides[s].parts[i].backwards();
                    // A cut too near another on its edge is not made there, though the other side may have it:
                    // the piece is then longer than the stretch between the two cuts, which is left unsewn.
                    const Cut& cut = cuts_[pieces[s].first];
                    const double piece = (cut.at[pieces[s].second + 1] - cut.at[pieces[s].second]) * cut.length;
                    cutThere = cutThere && piece - (shares[k + 1] - shares[k]) * walk.sides[s].length < 0.26 * cut.distance;
                }
                if (!cutThere) continue;
                const std::size_t a = first[pieces[0].first] + pieces[0].second, b = first[pieces[1].first] + pieces[1].second;
                group[root(a)] = root(b);
                const Pairing next{walk.seam, cuts_[pieces[0].first].edge, cuts_[pieces[1].first].edge, pieces[0].second, pieces[1].second, forwards[0], forwards[1], walk.layersUnder};
                const bool again = !pairings_.empty() && pairings_.back().seam == next.seam && pairings_.back().a == next.a && pairings_.back().b == next.b &&
                                   pairings_.back().pieceA == next.pieceA && pairings_.back().pieceB == next.pieceB;
                if (!again) pairings_.push_back(next);  // two shares this close are one place
            }
        }

        std::vector<double> longest(count, 0.0), finest(count, std::numeric_limits<double>::max());
        std::vector<std::size_t> fewest(count, 1);
        for (std::size_t e = 0; e < cuts_.size(); ++e) {
            const Cut& cut = cuts_[e];
            const std::size_t pieces = cut.at.size() - 1;
            const bool loop = std::ranges::find(closed, cut.edge) != closed.end();
            for (std::size_t k = 0; k < pieces; ++k) {
                const std::size_t g = root(first[e] + k);
                longest[g] = std::max(longest[g], (cut.at[k + 1] - cut.at[k]) * cut.length);
                finest[g] = std::min(finest[g], cut.distance);
                if (loop) fewest[g] = std::max(fewest[g], (fewestRoundALoop + pieces - 1) / pieces);
            }
        }
        for (std::size_t e = 0; e < cuts_.size(); ++e) {
            const Cut& cut = cuts_[e];
            Division division{cut.edge, cut.at, {}};
            for (std::size_t k = 0; k + 1 < cut.at.size(); ++k) {
                const std::size_t g = root(first[e] + k);
                division.pieces.push_back(std::max(piecesOf(longest[g], finest[g]), fewest[g]));
            }
            divisions_.push_back(std::move(division));
        }
    }

    std::vector<Cut> cuts_;
    std::vector<Division> divisions_;
    std::vector<Pairing> pairings_;
};

struct Segment {
    uint32_t a, b;
};

// The part of a line between two fractions of its length, ends included.
std::vector<Vec2> sliceOf(const std::vector<Vec2>& line, double from, double to) {
    const double total = lengthOf(line);
    std::vector<Vec2> slice{pointAlong(line, from)};
    double before = 0.0;
    for (std::size_t i = 1; i + 1 < line.size(); ++i) {
        before += length(line[i] - line[i - 1]);
        if (before > from * total && before < to * total) slice.push_back(line[i]);
    }
    slice.push_back(pointAlong(line, to));
    return slice;
}

PanelMesh meshPanel(PanelId panel, const Pattern& pattern, const Outline& outline, const SewnEdges& sewn, double thickness) {
    const double d = outline.distance;
    PanelMesh mesh;
    mesh.panel = panel;
    mesh.thickness = thickness;
    mesh.particleDistance = d;
    std::vector<Segment> boundary;

    // Corners first. Corners in the same place are one particle: that is
    // what closes a full ring across its slit.
    std::vector<uint32_t> cornerPoint(pattern.vertices.size());
    for (std::size_t i = 0; i < pattern.vertices.size(); ++i) {
        const Vec2 at = pattern.vertices[i].position;
        const auto same = std::ranges::find_if(mesh.points, [&](Vec2 point) { return length(at - point) < weld; });
        cornerPoint[i] = static_cast<uint32_t>(same - mesh.points.begin());
        if (same == mesh.points.end()) mesh.points.push_back(at);
    }

    // Then where each edge is cut and how many pieces lie between its cuts: a sewn
    // edge as its seams have it, another evenly. Nothing is put along an outline
    // that needs more than a mesh may have.
    struct Division {
        const OutlineEdge& side;
        std::vector<double> cuts;
        std::vector<std::size_t> pieces;
    };
    std::vector<Division> divisions;
    std::size_t alongTheOutline = 0;
    for (const OutlineEdge& side : outline.edges) {
        const Edge& edge = *side.edge;
        Division division{side, {0.0, 1.0}, {}};
        if (const SewnEdges::Division* seams = sewn.of({panel, edge.name})) {
            division.cuts = seams->cuts;
            division.pieces = seams->pieces;
        } else {
            // Cut where creases' lines meet it, each piece spread evenly.
            const std::vector<double> cuts = foldCuts(pattern, edge);
            for (const double at : cuts)
                if (at > division.cuts[division.cuts.size() - 2] + 1e-9 && at < 1.0 - 1e-9) division.cuts.insert(division.cuts.end() - 1, at);
            for (std::size_t k = 0; k + 1 < division.cuts.size(); ++k) division.pieces.push_back(piecesOf(side.length * (division.cuts[k + 1] - division.cuts[k]), d));
            if (side.closed && division.pieces.size() == 1) division.pieces[0] = std::max(division.pieces[0], fewestRoundALoop);
        }
        for (const std::size_t pieces : division.pieces) alongTheOutline += pieces;
        if (alongTheOutline > mostAlongTheOutline) {
            mesh.problem = panelTooLarge;
            return mesh;
        }
        divisions.push_back(std::move(division));
    }

    // Then particles along each edge: a particle at each cut, and the pieces between spread evenly.
    for (const auto& [side, cuts, pieces] : divisions) {
        const Edge& edge = *side.edge;
        EdgeParticles along{edge.name, {cornerPoint[edge.start]}};
        for (std::size_t k = 0; k < pieces.size(); ++k) {
            std::vector<Vec2> points = spreadAlong(pieces.size() == 1 ? side.line : sliceOf(side.line, cuts[k], cuts[k + 1]), pieces[k]);
            if (k + 1 < pieces.size()) points.push_back(pointAlong(side.line, cuts[k + 1]));
            for (const Vec2& point : points) {
                along.points.push_back(static_cast<uint32_t>(mesh.points.size()));
                mesh.points.push_back(point);
            }
        }
        along.points.push_back(cornerPoint[edge.end]);
        for (std::size_t i = 1; i < along.points.size(); ++i) boundary.push_back({along.points[i - 1], along.points[i]});
        mesh.edges.push_back(std::move(along));
    }
    if (boundary.size() < 3) {
        mesh.problem = "the outline is too small to mesh";
        return mesh;
    }

    std::vector<Segment> folds;
    const auto outlineParticle = [&](Vec2 at) -> std::optional<uint32_t> {
        std::optional<uint32_t> found;
        double nearest = 0.3 * d;
        for (const EdgeParticles& along : mesh.edges)
            for (const uint32_t point : along.points)
                if (const double off = length(mesh.points[point] - at); off < nearest) nearest = off, found = point;
        return found;
    };
    // Then particles along each crease's line, from one end to the other, its pieces kept as sides of
    // triangles too. An end on the outline is its particle; one inside, or where another line has its end, a
    // particle of its own.
    const auto particleAt = [&](Vec2 at) {
        if (const std::optional<uint32_t> found = outlineParticle(at)) return *found;
        for (std::size_t i = 0; i < mesh.points.size(); ++i)
            if (length(mesh.points[i] - at) < 0.3 * d) return static_cast<uint32_t>(i);
        mesh.points.push_back(at);
        return static_cast<uint32_t>(mesh.points.size() - 1);
    };
    for (const InternalLine& line : pattern.lines) {
        if (!line.fold) continue;
        const std::vector<Vec2> shape = linePoints(line);
        if (shape.size() < 2 || lengthOf(shape) < 0.5 * d) continue;
        // A line a cut runs along is the outline there: the cloth is cut, not folded.
        const std::optional<OutlinePoint> middle = nearestOnOutline(pattern, pointAlong(shape, 0.5));
        if (middle && length(middle->position - pointAlong(shape, 0.5)) < 1e-5) continue;
        uint32_t last = particleAt(shape.front());
        const uint32_t end = particleAt(shape.back());
        if (last == end) continue;
        const auto onTheOutline = [&](Vec2 at) {
            const std::optional<OutlinePoint> on = nearestOnOutline(pattern, at);
            return on && length(on->position - at) < 1e-5;
        };
        const bool straight = line.bulge == 0.0 && line.flat.empty();
        const auto crease = static_cast<uint32_t>(mesh.creases.size());
        mesh.creases.push_back({line.start, line.end, foldAngleAt(line, line.start), foldAngleAt(line, line.end), line.fold->hold, straight && line.fold->hold > 0.0 && onTheOutline(line.start) && onTheOutline(line.end)});
        std::vector<Vec2> between = spreadAlong(shape, piecesOf(lengthOf(shape), d));
        for (std::size_t k = 0; k <= between.size(); ++k) {
            uint32_t next = end;
            if (k < between.size()) {
                next = static_cast<uint32_t>(mesh.points.size());
                mesh.points.push_back(between[k]);
            }
            folds.push_back({last, next});
            mesh.hinges.push_back({last, next, crease});
            last = next;
        }
    }
    mesh.layerGap = 0.6 * d + thickness - Fabric{}.thickness;  // as far apart as the cloth keeps its layers (Cloth.cpp)

    // How large the mesh would be.
    const Bounds box = *bounds(mesh.points);
    const double rowHeight = d * std::numbers::sqrt3 / 2.0;
    if ((box.max.x - box.min.x) / d * ((box.max.y - box.min.y) / rowHeight) > static_cast<double>(mostPoints)) {
        mesh.problem = panelTooLarge;
        return mesh;
    }

    // An outline that crosses itself has no inside to fill.
    // Above 0 when c is left of the line from a to b, below 0 when right.
    const auto side = [](Vec2 a, Vec2 b, Vec2 c) { return cross(b - a, c - a); };
    for (std::size_t i = 0; i < boundary.size(); ++i)
        for (std::size_t j = i + 1; j < boundary.size(); ++j) {
            const Segment& s = boundary[i];
            const Segment& t = boundary[j];
            if (s.a == t.a || s.a == t.b || s.b == t.a || s.b == t.b) continue;  // neighbours share an end
            const Vec2 a = mesh.points[s.a], b = mesh.points[s.b], c = mesh.points[t.a], e = mesh.points[t.b];
            if (std::max(a.x, b.x) < std::min(c.x, e.x) || std::max(c.x, e.x) < std::min(a.x, b.x)) continue;
            if (std::max(a.y, b.y) < std::min(c.y, e.y) || std::max(c.y, e.y) < std::min(a.y, b.y)) continue;
            const double d1 = side(a, b, c), d2 = side(a, b, e), d3 = side(c, e, a), d4 = side(c, e, b);
            if (((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0))) {
                mesh.problem = outlineCrosses;
                return mesh;
            }
        }

    // Then particles inside, on a triangular grid, which gives even triangles:
    // the spots inside the outline and not too close to it. A row of the grid
    // asks only the pieces of the outline that cross it or come near it: every
    // spot asking every piece takes most of the time of a large panel.
    std::vector<double> crossings;               // where the outline crosses the row
    std::vector<std::pair<Vec2, Vec2>> nearby;   // its pieces that a spot of the row may be too close to
    // Each spot is the one before it plus a step. Worked out from a count
    // instead, spots would differ in their last digits, and so would every mesh.
    int row = 0;
    // NOLINTNEXTLINE(bugprone-float-loop-counter,clang-analyzer-security.FloatLoopCounter)
    for (double y = box.min.y + rowHeight / 2.0; y < box.max.y; y += rowHeight, ++row) {
        crossings.clear();
        nearby.clear();
        for (const Segment& s : boundary) {
            const Vec2 a = mesh.points[s.a], b = mesh.points[s.b];
            if ((a.y > y) != (b.y > y)) crossings.push_back((b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x);
            if (y > std::min(a.y, b.y) - d && y < std::max(a.y, b.y) + d) nearby.emplace_back(a, b);
        }
        for (const Segment& s : folds) {
            const Vec2 a = mesh.points[s.a], b = mesh.points[s.b];
            if (y > std::min(a.y, b.y) - d && y < std::max(a.y, b.y) + d) nearby.emplace_back(a, b);
        }
        // NOLINTNEXTLINE(bugprone-float-loop-counter,clang-analyzer-security.FloatLoopCounter)
        for (double x = box.min.x + (row % 2 == 0 ? d / 2.0 : d); x < box.max.x; x += d) {
            const Vec2 p{x, y};
            // Inside: an odd number of crossings lie to the right of the spot.
            if (std::ranges::count_if(crossings, [&](double at) { return x < at; }) % 2 == 0) continue;
            const bool tooClose = std::ranges::any_of(nearby, [&](const auto& piece) {
                const auto& [a, b] = piece;
                return x > std::min(a.x, b.x) - d && x < std::max(a.x, b.x) + d && distanceToSegment(p, a, b) < 0.6 * d;
            });
            if (!tooClose) mesh.points.push_back(p);
        }
    }

    // Triangulate, keeping the outline's segments as triangle sides.
    try {
        CDT::Triangulation<double> cdt(CDT::VertexInsertionOrder::Auto, CDT::IntersectingConstraintEdges::NotAllowed, 0.0);
        std::vector<CDT::V2d<double>> vertices;
        vertices.reserve(mesh.points.size());
        for (const Vec2& p : mesh.points) vertices.emplace_back(p.x, p.y);
        std::vector<CDT::Edge> edges;
        edges.reserve(boundary.size() + folds.size());
        for (const Segment& s : boundary) edges.emplace_back(s.a, s.b);
        for (const Segment& s : folds) edges.emplace_back(s.a, s.b);
        cdt.insertVertices(vertices);
        cdt.insertEdges(edges);
        // Lines inside the outline would be taken for the sides of holes.
        if (folds.empty()) cdt.eraseOuterTrianglesAndHoles();
        else cdt.eraseOuterTriangles();
        // With such lines the holes are still filled: a full ring's middle, a dart inside the panel. Those are
        // where the outline goes in by a slit; a triangle in one has an even number of the outline's pieces to
        // its right.
        const bool holesFilled = !folds.empty() && std::ranges::any_of(pattern.edges, &Edge::seam);
        const auto inAHole = [&](Vec2 p) {
            std::size_t crossings = 0;
            for (const Segment& s : boundary) {
                const Vec2 a = mesh.points[s.a], b = mesh.points[s.b];
                if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) ++crossings;
            }
            return crossings % 2 == 0;
        };
        for (const CDT::Triangle& t : cdt.triangles) {
            std::array<uint32_t, 3> corners{t.vertices[0], t.vertices[1], t.vertices[2]};
            const Vec2 a = mesh.points[corners[0]], b = mesh.points[corners[1]], c = mesh.points[corners[2]];
            const double twiceArea = cross(b - a, c - a);
            if (std::abs(twiceArea) < 1e-12) continue;
            if (holesFilled && inAHole((a + b + c) * (1.0 / 3.0))) continue;
            if (twiceArea < 0.0) std::swap(corners[1], corners[2]);
            mesh.triangles.push_back(corners);
        }
    } catch (const std::bad_alloc&) {
        throw;  // no fault of the shape
    } catch (const std::exception&) {
        mesh.triangles.clear();
        mesh.problem = outlineCrosses;
        return mesh;
    }
    if (mesh.triangles.empty()) mesh.problem = "the outline encloses no area";
    return mesh;
}

} // namespace

const EdgeParticles* PanelMesh::along(const EdgeRef& edge) const {
    const auto found = std::ranges::find(edges, edge, &EdgeParticles::edge);
    return found == edges.end() ? nullptr : &*found;
}

double PanelMesh::area() const {
    double sum = 0.0;
    for (const std::array<uint32_t, 3>& t : triangles) {
        const Vec2 a = points[t[0]], b = points[t[1]], c = points[t[2]];
        sum += cross(b - a, c - a) / 2.0;
    }
    return sum;
}

const PanelMesh* ClothMesh::find(PanelId panel) const {
    const auto found = std::ranges::find(panels, panel, &PanelMesh::panel);
    return found == panels.end() ? nullptr : &*found;
}

namespace {

// A pleat as the cloth has it. Its visible fold and its inner fold are creases, the first turning the cloth
// right back towards its back, the second right back towards its front, each bent where the hip line is, and
// the cloth is free to fold along them. A pleat is stitched down from the pleated edge as far across as it
// says: there its visible fold is sewn to the line it is laid on. A pleat a split goes through has the fold in
// one piece and the line in another: it is stitched down from the one to the other.
struct StitchedDown {
    PanelId foldPanel, linePanel;
    std::array<Vec2, 2> fold, laidOn;  // a straight stretch of each, as long as the other
};

// A crease of a pleat that the arrangement lays the panel folded along.
struct Hanging {
    PanelId panel;
    std::array<Vec2, 2> line;
};

struct Creased {
    Result shapes;  // each pleat's lines creased in its place; a piece cut through a pleat has those that lie in it
    std::vector<StitchedDown> stitched;
    std::vector<Hanging> hanging;
    std::vector<Hanging> folds;  // every stretch of a pleat's two folds: laid shut, whatever it is pressed to
    std::vector<Tuck> tucks;  // where each pleat meets the pleated edge and the side across
};

Creased withPleatsAsCreases(Result shapes) {
    Creased made;
    // The panel that has the line a pleat's fold is laid on: its own, or the piece a split left it to.
    const auto lineOf = [&](PanelId panel, const Pleat& pleat) -> std::optional<PanelId> {
        if (linesOf(pleat).inPanel[2]) return panel;
        for (const PanelResult& other : shapes.panels)
            for (const Pleat& same : other.pattern.pleats)
                if (same.layer == pleat.layer && length(same.start - pleat.start) < 1e-6 && length(same.end - pleat.end) < 1e-6 && linesOf(same).inPanel[2]) return other.panel;
        return std::nullopt;
    };
    for (PanelResult& result : shapes.panels) {
        Pattern& pattern = result.pattern;
        for (const Pleat& pleat : pattern.pleats) {
            const PleatLines lines = linesOf(pleat);
            const std::optional<PanelId> linePanel = lines.inPanel[0] ? lineOf(result.panel, pleat) : std::nullopt;
            // A stretch of a line, the cloth turned `fromAngle` at one end and `toAngle` at the other.
            const auto creased = [&](Vec2 from, Vec2 to, double fromAngle, double toAngle, double hold) {
                if (length(to - from) < 1e-6) return;  // no hip line: it lies on the pleated edge
                InternalLine line;
                line.start = from, line.end = to;
                // A crease's angle is said at its upper end: whichever end that is, the stretch turns as asked.
                // The way it turns is kept by an end that is not turned at all, too.
                const double way = fromAngle != 0.0 ? fromAngle : toAngle;
                const double atFrom = std::copysign(std::abs(fromAngle), way), atTo = std::copysign(std::abs(toAngle), way);
                line.fold = Fold{.angle = atFrom, .hold = hold, .opens = std::abs(atFrom) - std::abs(atTo)};
                if (std::abs(foldAngleAt(line, to) - toAngle) > 1e-9) line.fold = Fold{.angle = atTo, .hold = hold, .opens = std::abs(atTo) - std::abs(atFrom)};
                pattern.lines.push_back(line);
            };
            const auto pressed = [&](std::size_t fold, Vec2 from, Vec2 to) {
                creased(from, to, foldAngleAt(pleat, fold, from), foldAngleAt(pleat, fold, to), pleat.pressed[fold].hold);
                made.folds.push_back({result.panel, {from, to}});
            };
            if (linePanel)
                for (const std::size_t end : {std::size_t{0}, std::size_t{2}}) made.tucks.push_back({result.panel, *linePanel, lines.fold[end], lines.inner[end], lines.laidOn[end]});
            // A pleat a split goes through hangs in two panels, and neither is laid folded along its part.
            const bool whole = lines.inPanel[0] && lines.inPanel[2];
            const bool hip = length(lines.fold[1] - lines.fold[0]) > 1e-6;
            const std::vector<PleatStitches> stitches = stitchesOf(pleat);
            const std::array<const std::array<Vec2, 3>*, 2> folds{&lines.fold, &lines.inner};
            for (std::size_t k = 0; k < folds.size(); ++k) {
                if (!lines.inPanel[k]) continue;
                const std::array<Vec2, 3>& line = *folds[k];
                for (const std::size_t piece : {std::size_t{0}, std::size_t{1}}) {
                    const Vec2 from = line[piece], to = line[piece + 1];
                    // The visible fold has a particle where its stitches end, as the line it is laid on has.
                    std::optional<Vec2> ends;
                    for (const PleatStitches& stretch : stitches)
                        if (k == 0 && length(to - from) > 1e-6 && length(stretch.fold[0] - from) < 1e-9 && length(to - stretch.fold[1]) > 1e-6) ends = stretch.fold[1];
                    if (ends) pressed(k, from, *ends), pressed(k, *ends, to);
                    else pressed(k, from, to);
                    // One piece says where the line is: the arrangement folds the panel along the whole line it lies on.
                    if (piece == 1 && whole && (hip || ends)) made.hanging.push_back({result.panel, {ends ? *ends : from, to}});
                }
            }
            for (const PleatStitches& stretch : stitches) {
                // The line the fold is laid on turns nothing: it is there for the particles the fold is sewn to.
                if (lines.inPanel[2]) creased(stretch.laidOn[0], stretch.laidOn[1], 0.0, 0.0, 0.0);
                if (linePanel) made.stitched.push_back({result.panel, *linePanel, stretch.fold, stretch.laidOn});
            }
        }
    }
    for (PanelResult& result : shapes.panels) result.pattern.pleats.clear();
    made.shapes = std::move(shapes);
    return made;
}

// The particles of a panel that lie on a line, from its start to its end.
std::vector<uint32_t> particlesOn(const PanelMesh& panel, const std::array<Vec2, 2>& line) {
    std::vector<std::pair<double, uint32_t>> on;
    const Vec2 way = line[1] - line[0];
    const double size = length(way);
    for (std::size_t i = 0; i < panel.points.size() && size > 1e-6; ++i) {
        const double along = dot(panel.points[i] - line[0], way) / size;
        if (along < -1e-6 || along > size + 1e-6 || std::abs(cross(way, panel.points[i] - line[0])) / size > 1e-5) continue;
        on.emplace_back(along, static_cast<uint32_t>(i));
    }
    std::ranges::sort(on);
    std::vector<uint32_t> points;
    points.reserve(on.size());
    for (const auto& [along, point] : on) points.push_back(point);
    return points;
}

// The mesh of shapes whose pleats are creases already.
ClothMesh meshOfCreased(const Document& doc, const Result& shapes, MeshSettings settings, const std::vector<Tuck>& tucks) {
    ClothMesh cloth;
    std::vector<Outline> outlines;  // as shapes.panels
    std::vector<PanelId> refused;   // too large by their own outlines
    std::vector<EdgeKey> closed;    // the edges that end where they start
    for (const PanelResult& result : shapes.panels) {
        outlines.push_back(outlineOf(result.pattern, distanceOf(doc, result.panel, settings.particleDistance)));
        if (tooLongToMesh(outlines.back())) refused.push_back(result.panel);
        for (const OutlineEdge& side : outlines.back().edges)
            if (side.closed) closed.push_back({result.panel, side.edge->name});
    }
    const SewnEdges sewn(doc, shapes, settings.particleDistance, refused, closed, tucks);
    for (std::size_t i = 0; i < shapes.panels.size(); ++i) {
        const PanelResult& result = shapes.panels[i];
        if (!doc.contains(result.panel) || doc.get(result.panel).construction) continue;
        if (result.pattern.edges.empty()) continue;
        cloth.panels.push_back(meshPanel(result.panel, result.pattern, outlines[i], sewn, doc.fabric().thickness));
        cloth.panels.back().anchor = anchorOf(doc.get(result.panel).arrangement, result.pattern);
        cloth.panels.back().whole = doc.wholeOf(result.panel);
    }

    const auto indexOf = [&](PanelId panel) -> std::optional<uint32_t> {
        const PanelMesh* const found = cloth.find(panel);
        if (!found) return std::nullopt;
        return static_cast<uint32_t>(found - cloth.panels.data());
    };
    for (const SewnEdges::Pairing& pairing : sewn.pairings()) {
        // Its edges are cut as when it is on (SewnEdges): switching it moves no particle.
        if (!doc.contains(pairing.seam) || !doc.get(pairing.seam).on) continue;
        const std::optional<uint32_t> a = indexOf(pairing.a.panel), b = indexOf(pairing.b.panel);
        if (!a || !b) continue;
        const EdgeParticles* alongA = cloth.panels[*a].along(pairing.a.edge);
        const EdgeParticles* alongB = cloth.panels[*b].along(pairing.b.edge);
        const SewnEdges::Division* cutA = sewn.of(pairing.a);
        const SewnEdges::Division* cutB = sewn.of(pairing.b);
        if (!alongA || !alongB || !cutA || !cutB) continue;
        const std::size_t count = cutA->pieces[pairing.pieceA];
        const std::size_t firstA = cutA->particleAt(pairing.pieceA), firstB = cutB->particleAt(pairing.pieceB);
        if (count != cutB->pieces[pairing.pieceB] || firstA + count >= alongA->points.size() || firstB + count >= alongB->points.size()) continue;
        // Start to start, as the outlines run: the two panels' fronts face opposite ways across it.
        const bool startToStart = pairing.forwardsA == pairing.forwardsB;
        for (std::size_t k = 0; k <= count; ++k) {
            const uint32_t pointA = alongA->points[pairing.forwardsA ? firstA + k : firstA + count - k];
            const uint32_t pointB = alongB->points[pairing.forwardsB ? firstB + k : firstB + count - k];
            if (*a == *b && pointA == pointB) continue;  // a shared corner is already one particle
            const Stitch next{*a, pointA, *b, pointB, pairing.seam, startToStart, pairing.layersUnder * doc.fabric().thickness, pairing.layersUnder == 0 ? doc.get(pairing.seam).fold : 0.0};
            // Where one piece ends and the next begins, the same two particles meet twice.
            const auto same = [&](const Stitch& s) { return s.seam == next.seam && s.panelA == next.panelA && s.pointA == next.pointA && s.panelB == next.panelB && s.pointB == next.pointB; };
            if (k == 0 && !cloth.stitches.empty() && same(cloth.stitches.back())) continue;
            // The two layers inside a pleat end at one particle, its inner fold: it is sewn once.
            if (pairing.layersUnder > 0 && std::ranges::any_of(cloth.stitches, same)) continue;
            cloth.stitches.push_back(next);
        }
    }
    // A seam's fold opens along it as a crease's does along its line: all of it at the seam's upper end on
    // the flat panel of its first side, Seam::opens less at its lower end, and held as a crease is.
    for (std::size_t from = 0; from < cloth.stitches.size();) {
        std::size_t to = from + 1;
        while (to < cloth.stitches.size() && cloth.stitches[to].seam == cloth.stitches[from].seam) ++to;
        const std::span<Stitch> seam(cloth.stitches.data() + from, to - from);
        from = to;
        if (seam.front().seam == SeamId{}) continue;
        const Seam& sewnAs = doc.get(seam.front().seam);
        if (sewnAs.fold == 0.0) continue;
        const Stitch& first = seam.front(), &last = seam.back();
        const bool onOnePanel = first.panelA == last.panelA;
        const Vec2 start = cloth.panels[first.panelA].points[first.pointA], end = cloth.panels[last.panelA].points[last.pointA];
        const bool startIsUpper = !onOnePanel || start.y > end.y + 1e-6 || (start.y > end.y - 1e-6 && start.x <= end.x);
        const Vec2 upper = startIsUpper ? start : end, down = (startIsUpper ? end : start) - upper;
        for (std::size_t k = 0; k < seam.size(); ++k) {
            Stitch& stitch = seam[k];
            // How far along the seam: on one panel as its particle lies between the two ends, else as it is counted.
            double share = seam.size() > 1 ? static_cast<double>(k) / static_cast<double>(seam.size() - 1) : 0.0;
            if (onOnePanel && stitch.panelA == first.panelA && dot(down, down) > 0.0)
                share = std::clamp(dot(cloth.panels[stitch.panelA].points[stitch.pointA] - upper, down) / dot(down, down), 0.0, 1.0);
            const double turned = std::clamp(std::abs(sewnAs.fold) - sewnAs.opens * share, 0.0, 180.0);
            stitch.hold = sewnAs.hold * std::min(turned / CreaseLine::fadesBelow, 1.0);
            if (stitch.fold != 0.0) stitch.fold = std::copysign(turned, sewnAs.fold);
        }
    }
    // The edge of a pleated piece laps under what a seam sews it to, as a skirt's top lies inside its
    // waistband: the layers of a pleat, each as thick as the cloth, cannot all end at one line, and edge to
    // edge the ones pushed off it leave holes in the seam. Where a seam is sewn through pleats, the pleated
    // side's edge lies `lapsUnder` in from the other side's edge, a layer under it.
    constexpr double lapsUnder = 0.3;  // cm
    struct Shows {
        SeamId seam;
        uint32_t panel, point;
    };
    std::vector<Shows> pleated;  // the cloth that shows over a pleat's layers, where a seam is sewn through them
    for (const Stitch& through : cloth.stitches)
        if (through.under > 0.0) pleated.push_back({through.seam, through.panelA, through.pointA});
    struct Lapped {
        SeamId seam;
        uint32_t over, under;
    };
    std::vector<Lapped> lapped;  // a seam, and the two pieces of which it laps one under the other
    const auto laps = [&](SeamId seam, uint32_t over, uint32_t under) {
        return std::ranges::any_of(lapped, [&](const Lapped& one) { return one.seam == seam && one.over == over && one.under == under; });
    };
    const auto lap = [&](Stitch& stitch, bool turned) {
        if (turned) std::swap(stitch.panelA, stitch.panelB), std::swap(stitch.pointA, stitch.pointB);
        stitch.under = doc.fabric().thickness;
        stitch.lap = lapsUnder;
        stitch.fold = 0.0;
    };
    for (Stitch& stitch : cloth.stitches) {
        if (stitch.under != 0.0) continue;
        const auto shows = [&](uint32_t panel, uint32_t point) {
            return std::ranges::any_of(pleated, [&](const Shows& one) { return one.seam == stitch.seam && one.panel == panel && one.point == point; });
        };
        const bool pleatedA = shows(stitch.panelA, stitch.pointA), pleatedB = shows(stitch.panelB, stitch.pointB);
        if (pleatedA == pleatedB) continue;  // no pleats, or pleats sewn to pleats
        lap(stitch, pleatedA);
        if (!laps(stitch.seam, stitch.panelA, stitch.panelB)) lapped.push_back({stitch.seam, stitch.panelA, stitch.panelB});
    }
    // And the rest of that seam between the two pieces, where no pleat is: an edge lies under the other whole.
    for (Stitch& stitch : cloth.stitches) {
        if (stitch.under != 0.0 || stitch.panelA == stitch.panelB) continue;
        const bool asItIs = laps(stitch.seam, stitch.panelA, stitch.panelB);
        if (asItIs || laps(stitch.seam, stitch.panelB, stitch.panelA)) lap(stitch, !asItIs);
    }
    return cloth;
}

} // namespace

ClothMesh meshOf(const Document& doc, const Result& shapes, MeshSettings settings) {
    const Creased creased = withPleatsAsCreases(shapes);
    ClothMesh cloth = meshOfCreased(doc, creased.shapes, settings, creased.tucks);
    // The arrangement lays the panel folded along the creases as they hang from the hip line.
    for (const Hanging& hanging : creased.hanging) {
        const auto found = std::ranges::find(cloth.panels, hanging.panel, &PanelMesh::panel);
        if (found == cloth.panels.end()) continue;
        for (CreaseLine& crease : found->creases)
            if (length(crease.start - hanging.line[0]) < 1e-6 && length(crease.end - hanging.line[1]) < 1e-6) crease.across = true;
    }
    for (const Hanging& fold : creased.folds) {
        const auto found = std::ranges::find(cloth.panels, fold.panel, &PanelMesh::panel);
        if (found == cloth.panels.end()) continue;
        const Pattern& pattern = creased.shapes[fold.panel];
        const auto onTheOutline = [&](Vec2 at) {
            const std::optional<OutlinePoint> on = nearestOnOutline(pattern, at);
            return on && length(on->position - at) < 1e-5;
        };
        for (CreaseLine& crease : found->creases)
            if (length(crease.start - fold.line[0]) < 1e-6 && length(crease.end - fold.line[1]) < 1e-6) {
                crease.laidShut = true;
                // One that holds nothing is laid folded all the same.
                crease.across = crease.across || (onTheOutline(crease.start) && onTheOutline(crease.end));
            }
    }
    // Two pieces of a panel are one cloth where a seam that is on sews them to each other.
    const auto sewnTogether = [&](PanelId a, PanelId b) {
        const auto on = [](const std::vector<SewnPart>& parts, PanelId panel) { return std::ranges::any_of(parts, [&](const SewnPart& part) { return part.edge.panel == panel; }); };
        return std::ranges::any_of(shapes.seams, [&](const SeamResult& seam) {
            return seam.sewn() && doc.contains(seam.seam) && doc.get(seam.seam).on && ((on(seam.partsA, a) && on(seam.partsB, b)) || (on(seam.partsA, b) && on(seam.partsB, a)));
        });
    };
    // cm: a fold is held no further off the cloth it lies on. The stitch pulls sideways at a particle that
    // stands off the cloth, and the further off, the more that turns the cloth and the less it rests.
    constexpr double furthestOff = 0.2;
    for (const StitchedDown& down : creased.stitched) {
        const auto foldIn = std::ranges::find(cloth.panels, down.foldPanel, &PanelMesh::panel), lineIn = std::ranges::find(cloth.panels, down.linePanel, &PanelMesh::panel);
        if (foldIn == cloth.panels.end() || lineIn == cloth.panels.end()) continue;
        if (foldIn != lineIn && !sewnTogether(down.foldPanel, down.linePanel)) continue;
        // The two lines are as long: each of the fold's particles is sewn to the one as far down.
        const std::vector<uint32_t> fold = particlesOn(*foldIn, down.fold), laidOn = particlesOn(*lineIn, down.laidOn);
        if (fold.empty() || laidOn.empty()) continue;
        const auto foldPanel = static_cast<uint32_t>(foldIn - cloth.panels.begin()), linePanel = static_cast<uint32_t>(lineIn - cloth.panels.begin());
        // The fold lies on the cloth under it, the pleat's two layers in front of it: the stitch says so from
        // the line the fold is laid on, where the cloth has one front.
        // The stretch to the hip line and the one under it share the particle at the hip line.
        const auto sewn = [&](uint32_t onLine, uint32_t onFold) {
            return std::ranges::any_of(cloth.stitches, [&](const Stitch& stitch) {
                return stitch.seam == SeamId{} && stitch.panelA == linePanel && stitch.panelB == foldPanel && stitch.pointA == onLine && stitch.pointB == onFold;
            });
        };
        for (std::size_t k = 0; k < fold.size(); ++k) {
            // Two pieces with particles a different distance apart have a different number on the two lines.
            const uint32_t onLine = laidOn[fold.size() > 1 ? (k * (laidOn.size() - 1) + (fold.size() - 1) / 2) / (fold.size() - 1) : 0];
            if ((foldPanel != linePanel || fold[k] != onLine) && !sewn(onLine, fold[k]))
                cloth.stitches.push_back({linePanel, onLine, foldPanel, fold[k], SeamId{}, false, -std::min(2.0 * doc.fabric().thickness, furthestOff)});
        }
    }
    return cloth;
}

} // namespace twintailor::sim
