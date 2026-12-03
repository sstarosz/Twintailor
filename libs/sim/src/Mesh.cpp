#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <new>
#include <numbers>
#include <optional>
#include <utility>

#include <CDT.h>

#include "twintailor/core/Drawing.h"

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

// Points along a line at each of these lengths from its start, which rise.
std::vector<Vec2> pointsAtLengths(const std::vector<Vec2>& line, const std::vector<double>& targets) {
    std::vector<Vec2> points;
    std::size_t segment = 1;
    double before = 0.0;  // length of the line up to line[segment - 1]
    for (const double target : targets) {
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

// `pieces` - 1 points spread evenly by length along a line, ends not included.
std::vector<Vec2> spreadAlong(const std::vector<Vec2>& line, std::size_t pieces) {
    const double total = lengthOf(line);
    std::vector<double> targets;
    for (std::size_t k = 1; k < pieces; ++k) targets.push_back(total * static_cast<double>(k) / static_cast<double>(pieces));
    return pointsAtLengths(line, targets);
}

// The points at these fractions of a line's length (0 to 1, rising), ends not included.
std::vector<Vec2> pointsAtFractions(const std::vector<Vec2>& line, const std::vector<double>& fractions) {
    const double total = lengthOf(line);
    std::vector<double> targets;
    targets.reserve(fractions.size());
    for (const double fraction : fractions) targets.push_back(total * fraction);
    return pointsAtLengths(line, targets);
}

// How far apart the panel's particles are: its own, or the default.
double distanceOf(const Document& doc, PanelId panel, double fallback) {
    return std::max(doc.contains(panel) ? doc.get(panel).particleDistance.value_or(fallback) : fallback, 0.05);
}

// An edge of a panel: what a seam side names.
struct EdgeKey {
    PanelId panel;
    EdgeRef edge;
    friend bool operator==(const EdgeKey&, const EdgeKey&) = default;
};

// How many pieces each sewn edge is divided into. Edges joined by seams,
// directly or through other seams, share one count: that of the longest,
// cut as finely as the finest panel among them asks, and into no fewer than a
// closed edge among them needs. A seam to a panel that is too large to mesh
// counts for nothing: its other side is cut as if alone.
class PieceCounts {
public:
    PieceCounts(const Document& doc, const Result& shapes, double fallbackDistance, const std::vector<PanelId>& tooLarge,
                const std::vector<EdgeKey>& closed) {
        const auto refused = [&](PanelId panel) { return std::ranges::find(tooLarge, panel) != tooLarge.end(); };
        for (const SeamResult& sewn : shapes.seams) {
            if (!sewn.sewn() || !doc.contains(sewn.seam)) continue;
            const Seam& seam = doc.get(sewn.seam);
            if (!seam.simple()) continue;  // Chains does those
            const PanelEdge& sideA = seam.a.front().edge;
            const PanelEdge& sideB = seam.b.front().edge;
            if (refused(sideA.panel) || refused(sideB.panel)) continue;
            const std::size_t a = indexOf({sideA.panel, sideA.edge}, sewn.lengthA, distanceOf(doc, sideA.panel, fallbackDistance));
            const std::size_t b = indexOf({sideB.panel, sideB.edge}, sewn.lengthB, distanceOf(doc, sideB.panel, fallbackDistance));
            group_[root(a)] = root(b);
        }
        std::vector<double> longest(keys_.size(), 0.0), finest(keys_.size(), std::numeric_limits<double>::max());
        for (std::size_t i = 0; i < keys_.size(); ++i) {
            longest[root(i)] = std::max(longest[root(i)], length_[i]);
            finest[root(i)] = std::min(finest[root(i)], distance_[i]);
        }
        std::vector<std::size_t> fewest(keys_.size(), 1);
        for (std::size_t i = 0; i < keys_.size(); ++i)
            if (std::ranges::find(closed, keys_[i]) != closed.end()) fewest[root(i)] = fewestRoundALoop;
        pieces_.resize(keys_.size());
        for (std::size_t i = 0; i < keys_.size(); ++i) pieces_[i] = std::max(piecesOf(longest[root(i)], finest[root(i)]), fewest[root(i)]);
    }

    // 0 when the edge is in no seam.
    std::size_t of(const EdgeKey& key) const {
        const std::size_t i = find(key);
        return i < keys_.size() ? pieces_[i] : 0;
    }

private:
    // Where an edge is among the sewn ones; their number for one that is not.
    std::size_t find(const EdgeKey& key) const { return static_cast<std::size_t>(std::ranges::find(keys_, key) - keys_.begin()); }
    std::size_t indexOf(const EdgeKey& key, double length, double distance) {
        if (const std::size_t i = find(key); i < keys_.size()) return i;
        keys_.push_back(key);
        length_.push_back(length);
        distance_.push_back(distance);
        group_.push_back(keys_.size() - 1);
        return keys_.size() - 1;
    }
    std::size_t root(std::size_t i) {
        while (group_[i] != i) i = group_[i] = group_[group_[i]];
        return i;
    }

    std::vector<EdgeKey> keys_;
    std::vector<double> length_;
    std::vector<double> distance_;  // of the panel the edge is on
    std::vector<std::size_t> group_;
    std::vector<std::size_t> pieces_;
};

// The seams of several edges to several, worked out where their edges are cut.
// Each side is laid along the seam in order, and cut where the other side's edges
// end: from one such place to the next, one edge meets one edge, cut into as many
// pieces on each, and the stitches pair those pieces. A seam of one edge to one
// is not here: PieceCounts does it.
class Chains {
public:
    // Particle k of a stretch is the edge's particle `first + step * k`, counting along the edge from its start.
    struct End {
        EdgeKey edge;
        std::size_t first = 0;
        int step = 1;
        bool along = true;  // the seam runs from the edge's start to its end
    };
    struct Stretch {
        SeamId seam;
        End a, b;
        std::size_t pieces = 1;
    };

    Chains(const Document& doc, const Result& shapes, double fallbackDistance, const std::vector<PanelId>& tooLarge) {
        for (const SeamResult& sewn : shapes.seams) {
            if (!sewn.sewn() || !doc.contains(sewn.seam)) continue;
            const Seam& seam = doc.get(sewn.seam);
            if (seam.simple() || sewn.lengthA < weld || sewn.lengthB < weld) continue;
            const auto refused = [&](const SeamEdge& side) { return std::ranges::find(tooLarge, side.edge.panel) != tooLarge.end(); };
            if (std::ranges::any_of(seam.a, refused) || std::ranges::any_of(seam.b, refused)) continue;
            plan(doc, seam, sewn, fallbackDistance);
        }
    }

    // The cuts along an edge, as fractions of its length from its start, ends not included; none when it is on no such seam.
    const std::vector<double>* cutsOf(const EdgeKey& key) const {
        const auto found = std::ranges::find(cuts_, key, &Cuts::edge);
        return found == cuts_.end() ? nullptr : &found->between;
    }
    const std::vector<Stretch>& stretches() const { return stretches_; }

private:
    // A side laid along the seam: its edges in order, and the lengths they have.
    struct Piece {
        EdgeKey edge;
        double length;
        bool along;
    };
    // Where the two sides are cut together: how far along each, as a fraction of its own length, and which edge
    // starts there on each (none, when the other side's edge is what ends there).
    struct Break {
        double a, b;
        std::optional<std::size_t> startsA, startsB;
    };
    struct Cuts {
        EdgeKey edge;
        std::vector<double> between;
    };
    // An edge as it is built along the seam, from where the seam enters it.
    struct Built {
        EdgeKey edge;
        bool along;
        std::vector<double> at;  // fractions of the edge, in the order of the seam, ends included
    };

    static std::vector<Piece> laidAlong(const std::vector<SeamEdge>& side, const std::vector<double>& lengths, bool backToFront) {
        std::vector<Piece> pieces;
        pieces.reserve(side.size());
        for (std::size_t i = 0; i < side.size(); ++i)
            pieces.push_back({{side[i].edge.panel, side[i].edge.edge}, lengths[i], backToFront ? side[i].backwards : !side[i].backwards});
        if (backToFront) std::ranges::reverse(pieces);
        return pieces;
    }

    static std::vector<double> fractionsOf(const std::vector<Piece>& pieces, double total) {
        std::vector<double> ends;  // where each piece ends
        ends.reserve(pieces.size());
        double sum = 0.0;
        for (const Piece& piece : pieces) ends.push_back((sum += piece.length) / total);
        return ends;
    }

    void plan(const Document& doc, const Seam& seam, const SeamResult& sewn, double fallbackDistance) {
        // The start of one side meets the end of the other, unless the seam is reversed.
        const std::vector<Piece> a = laidAlong(seam.a, sewn.partsA, false);
        const std::vector<Piece> b = laidAlong(seam.b, sewn.partsB, !seam.reversed);
        const std::vector<double> endsA = fractionsOf(a, sewn.lengthA), endsB = fractionsOf(b, sewn.lengthB);
        double distance = std::numeric_limits<double>::max();
        for (const std::vector<Piece>* side : {&a, &b})
            for (const Piece& piece : *side) distance = std::min(distance, distanceOf(doc, piece.edge.panel, fallbackDistance));
        const double together = 0.25 * distance / std::max(sewn.lengthA, sewn.lengthB);  // ends this near are one place

        std::vector<Break> breaks{{0.0, 0.0, 0, 0}};
        std::size_t i = 0, j = 0;  // the edges of each side that end next
        while (i + 1 < a.size() || j + 1 < b.size()) {
            const double nextA = i + 1 < a.size() ? endsA[i] : 2.0, nextB = j + 1 < b.size() ? endsB[j] : 2.0;
            if (std::abs(nextA - nextB) < together) breaks.push_back({nextA, nextB, ++i, ++j});
            else if (nextA < nextB) breaks.push_back({nextA, nextA, ++i, std::nullopt});
            else breaks.push_back({nextB, nextB, std::nullopt, ++j});
            breaks.back().a = std::max(breaks.back().a, breaks[breaks.size() - 2].a);  // the places rise
            breaks.back().b = std::max(breaks.back().b, breaks[breaks.size() - 2].b);
        }
        breaks.push_back({1.0, 1.0, a.size(), b.size()});

        std::vector<Built> built;
        const auto build = [&](const Piece& piece) -> Built& {
            const auto found = std::ranges::find(built, piece.edge, &Built::edge);
            if (found != built.end()) return *found;
            return built.emplace_back(piece.edge, piece.along, std::vector<double>{});
        };
        struct Placed {
            std::size_t built, at;
        };
        std::vector<std::array<Placed, 2>> placed;  // for each stretch, where it starts on each side
        std::vector<std::size_t> pieces;
        std::size_t edgeA = 0, edgeB = 0;
        for (std::size_t k = 0; k + 1 < breaks.size(); ++k) {
            const Break& from = breaks[k];
            const Break& to = breaks[k + 1];
            if (from.startsA) edgeA = *from.startsA;
            if (from.startsB) edgeB = *from.startsB;
            // Where along its edge a stretch starts and ends, as a fraction of the edge's length in the order of the seam.
            const auto within = [&](const std::vector<Piece>& side, const std::vector<double>& ends, std::size_t edge, double total, double at, bool starts, bool entered) {
                if (entered) return starts ? 0.0 : 1.0;
                const double before = edge == 0 ? 0.0 : ends[edge - 1];
                const double span = side[edge].length / total;
                return span > 0.0 ? std::clamp((at - before) / span, 0.0, 1.0) : 0.0;
            };
            const double a0 = within(a, endsA, edgeA, sewn.lengthA, from.a, true, from.startsA.has_value());
            const double a1 = within(a, endsA, edgeA, sewn.lengthA, to.a, false, to.startsA.has_value());
            const double b0 = within(b, endsB, edgeB, sewn.lengthB, from.b, true, from.startsB.has_value());
            const double b1 = within(b, endsB, edgeB, sewn.lengthB, to.b, false, to.startsB.has_value());
            const double lengthHere = std::max(std::abs(a1 - a0) * a[edgeA].length, std::abs(b1 - b0) * b[edgeB].length);
            const std::size_t n = piecesOf(lengthHere, distance);
            pieces.push_back(n);
            std::array<Placed, 2> here{};
            const std::array<const Piece*, 2> sides = {&a[edgeA], &b[edgeB]};
            const std::array<double, 2> starts = {a0, b0}, ends = {a1, b1};
            for (int side = 0; side < 2; ++side) {
                Built& edge = build(*sides[side]);
                here[side] = {static_cast<std::size_t>(&edge - built.data()), edge.at.empty() ? 0 : edge.at.size() - 1};
                for (std::size_t m = edge.at.empty() ? 0 : 1; m <= n; ++m)
                    edge.at.push_back(starts[side] + (ends[side] - starts[side]) * static_cast<double>(m) / static_cast<double>(n));
            }
            placed.push_back({here[0], here[1]});
        }

        // Each edge's own order, from its start to its end, where the seam runs against it.
        for (Built& edge : built) {
            if (!edge.along) std::ranges::reverse(edge.at);
            for (double& at : edge.at) at = std::clamp(at, 0.0, 1.0);
            if (!edge.along)
                for (double& at : edge.at) at = 1.0 - at;  // they were fractions along the seam: from the edge's end
            Cuts cut{edge.edge, {}};
            for (std::size_t m = 1; m + 1 < edge.at.size(); ++m) cut.between.push_back(edge.at[m]);
            cuts_.push_back(std::move(cut));
        }
        for (std::size_t k = 0; k < placed.size(); ++k) {
            std::array<End, 2> ends;
            for (std::size_t side = 0; side < 2; ++side) {
                const Built& edge = built[placed[k][side].built];
                const std::size_t last = edge.at.size() - 1;
                ends[side] = edge.along ? End{edge.edge, placed[k][side].at, 1, true} : End{edge.edge, last - placed[k][side].at, -1, false};
            }
            stretches_.push_back({sewn.seam, ends[0], ends[1], pieces[k]});
        }
    }

    std::vector<Cuts> cuts_;
    std::vector<Stretch> stretches_;
};

struct Segment {
    uint32_t a, b;
};

PanelMesh meshPanel(PanelId panel, const Pattern& pattern, const Outline& outline, const PieceCounts& counts, const Chains& chains) {
    const double d = outline.distance;
    PanelMesh mesh;
    mesh.panel = panel;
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

    // Then how many pieces each edge is cut into: nothing is put along an
    // outline that needs more than a mesh may have.
    struct Division {
        const OutlineEdge& side;
        std::size_t pieces;
        const std::vector<double>* cuts;  // where a seam of several edges cuts it, if it is on one
    };
    std::vector<Division> divisions;
    std::size_t alongTheOutline = 0;
    for (const OutlineEdge& side : outline.edges) {
        const Edge& edge = *side.edge;
        const std::vector<double>* const cuts = chains.cutsOf({panel, edge.name});
        std::size_t pieces = cuts ? cuts->size() + 1 : counts.of({panel, edge.name});
        if (pieces == 0) pieces = piecesOf(side.length, d);
        if (side.closed && !cuts) pieces = std::max(pieces, fewestRoundALoop);
        alongTheOutline += pieces;
        if (alongTheOutline > mostAlongTheOutline) {
            mesh.problem = panelTooLarge;
            return mesh;
        }
        divisions.push_back({side, pieces, cuts});
    }

    // Then particles along each edge.
    for (const auto& [side, pieces, cuts] : divisions) {
        const Edge& edge = *side.edge;
        EdgeParticles along{edge.name, {cornerPoint[edge.start]}};
        for (const Vec2& point : cuts ? pointsAtFractions(side.line, *cuts) : spreadAlong(side.line, pieces)) {
            along.points.push_back(static_cast<uint32_t>(mesh.points.size()));
            mesh.points.push_back(point);
        }
        along.points.push_back(cornerPoint[edge.end]);
        for (std::size_t i = 1; i < along.points.size(); ++i) boundary.push_back({along.points[i - 1], along.points[i]});
        mesh.edges.push_back(std::move(along));
    }
    if (boundary.size() < 3) {
        mesh.problem = "the outline is too small to mesh";
        return mesh;
    }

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
        edges.reserve(boundary.size());
        for (const Segment& s : boundary) edges.emplace_back(s.a, s.b);
        cdt.insertVertices(vertices);
        cdt.insertEdges(edges);
        cdt.eraseOuterTrianglesAndHoles();
        for (const CDT::Triangle& t : cdt.triangles) {
            std::array<uint32_t, 3> corners{t.vertices[0], t.vertices[1], t.vertices[2]};
            const Vec2 a = mesh.points[corners[0]], b = mesh.points[corners[1]], c = mesh.points[corners[2]];
            const double twiceArea = cross(b - a, c - a);
            if (std::abs(twiceArea) < 1e-12) continue;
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

ClothMesh meshOf(const Document& doc, const Result& shapes, MeshSettings settings) {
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
    const PieceCounts counts(doc, shapes, settings.particleDistance, refused, closed);
    const Chains chains(doc, shapes, settings.particleDistance, refused);
    for (std::size_t i = 0; i < shapes.panels.size(); ++i) {
        const PanelResult& result = shapes.panels[i];
        if (!doc.contains(result.panel) || doc.get(result.panel).construction) continue;
        if (result.pattern.edges.empty()) continue;
        cloth.panels.push_back(meshPanel(result.panel, result.pattern, outlines[i], counts, chains));
        cloth.panels.back().anchor = anchorOf(doc.get(result.panel).arrangement, result.pattern);
    }

    const auto indexOf = [&](PanelId panel) -> std::optional<uint32_t> {
        const PanelMesh* const found = cloth.find(panel);
        if (!found) return std::nullopt;
        return static_cast<uint32_t>(found - cloth.panels.data());
    };
    for (const SeamResult& sewn : shapes.seams) {
        if (!sewn.sewn() || !doc.contains(sewn.seam)) continue;
        const Seam& seam = doc.get(sewn.seam);
        // Its edges are cut as when it is on (PieceCounts): switching it moves no particle.
        if (!seam.on || !seam.simple()) continue;
        const PanelEdge& sideA = seam.a.front().edge;
        const PanelEdge& sideB = seam.b.front().edge;
        const std::optional<uint32_t> a = indexOf(sideA.panel), b = indexOf(sideB.panel);
        if (!a || !b) continue;
        const EdgeParticles* alongA = cloth.panels[*a].along(sideA.edge);
        const EdgeParticles* alongB = cloth.panels[*b].along(sideB.edge);
        if (!alongA || !alongB || alongA->points.size() != alongB->points.size()) continue;
        const std::size_t count = alongA->points.size();
        for (std::size_t i = 0; i < count; ++i) {
            // Start meets end, unless the seam is reversed.
            const uint32_t partner = alongB->points[seam.reversed ? i : count - 1 - i];
            if (*a == *b && alongA->points[i] == partner) continue;  // a shared corner is already one particle
            cloth.stitches.push_back({*a, alongA->points[i], *b, partner, sewn.seam, seam.reversed});
        }
    }
    for (const Chains::Stretch& stretch : chains.stretches()) {
        const auto seam = std::ranges::find(shapes.seams, stretch.seam, &SeamResult::seam);
        if (seam == shapes.seams.end() || !doc.contains(stretch.seam) || !doc.get(stretch.seam).on) continue;
        const std::optional<uint32_t> a = indexOf(stretch.a.edge.panel), b = indexOf(stretch.b.edge.panel);
        if (!a || !b) continue;
        const EdgeParticles* alongA = cloth.panels[*a].along(stretch.a.edge.edge);
        const EdgeParticles* alongB = cloth.panels[*b].along(stretch.b.edge.edge);
        if (!alongA || !alongB) continue;
        // The fronts face opposite ways across it when both run the same way along their edges.
        const bool reversed = stretch.a.along == stretch.b.along;
        const auto at = [](const EdgeParticles& along, const Chains::End& end, std::size_t k) -> std::optional<uint32_t> {
            const auto index = static_cast<std::ptrdiff_t>(end.first) + end.step * static_cast<std::ptrdiff_t>(k);
            if (index < 0 || std::cmp_greater_equal(index, along.points.size())) return std::nullopt;
            return along.points[static_cast<std::size_t>(index)];
        };
        for (std::size_t k = 0; k <= stretch.pieces; ++k) {
            const std::optional<uint32_t> pointA = at(*alongA, stretch.a, k), pointB = at(*alongB, stretch.b, k);
            if (!pointA || !pointB) break;
            if (*a == *b && *pointA == *pointB) continue;  // a shared corner is already one particle
            const Stitch next{*a, *pointA, *b, *pointB, stretch.seam, reversed};
            // Where one stretch ends and the next begins, the same two particles may meet twice.
            if (!cloth.stitches.empty() && cloth.stitches.back().seam == next.seam && cloth.stitches.back().panelA == next.panelA && cloth.stitches.back().pointA == next.pointA &&
                cloth.stitches.back().panelB == next.panelB && cloth.stitches.back().pointB == next.pointB)
                continue;
            cloth.stitches.push_back(next);
        }
    }
    return cloth;
}

} // namespace twintailor::sim
