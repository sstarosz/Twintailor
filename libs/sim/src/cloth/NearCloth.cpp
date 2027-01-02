#include "twintailor/cloth/NearCloth.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

#include "twintailor/cloth/CrossedCloth.h"

namespace twintailor::cloth {

namespace {

constexpr uint32_t ofNone = 0xffffffff;

using Clock = std::chrono::steady_clock;
void addTime(double& millisecondsInOut,
             Clock::time_point& last) {
    const Clock::time_point now = Clock::now();
    millisecondsInOut += std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
}

double thicknessOf(const ClothSurface& surface,
                   uint32_t triangle) {
    return surface.thicknessOfPiece[surface.pieceOfTriangle.empty() ? 0 : surface.pieceOfTriangle[triangle]];
}

// Where two sides are nearest to each other, if that is between the ends of both: how far along each, from 0 to 1.
// Sides that run the same way, and those nearest at an end, give nothing: there a particle and a triangle are the pair.
struct AlongBoth {
    double first = 0.0, second = 0.0;
    bool between = false;
    bool atOneEnd = false;  // between the ends of one, and exactly at an end of the other as far as rounding can tell
};
AlongBoth nearestOfSides(Vec3 a0,
                         Vec3 a1,
                         Vec3 b0,
                         Vec3 b1) {
    const Vec3 alongA = a1 - a0;
    const Vec3 alongB = b1 - b0;
    const Vec3 apart = a0 - b0;
    const double aa = dot(alongA, alongA);
    const double bb = dot(alongB, alongB);
    const double ab = dot(alongA, alongB);
    const double whole = aa * bb - ab * ab;
    if (whole <= 1e-12 * aa * bb) {
        return {};
    }
    const double ofA = dot(alongA, apart);
    const double ofB = dot(alongB, apart);
    const double first = (ab * ofB - ofA * bb) / whole;
    const double second = (aa * ofB - ab * ofA) / whole;
    constexpr double rounding = 1e-9;  // of a side
    const auto isInside = [](double share) { return share > rounding && share < 1.0 - rounding; };
    const auto isAtEnd = [](double share) { return std::min(std::abs(share), std::abs(share - 1.0)) <= rounding; };
    return {std::clamp(first, 0.0, 1.0), std::clamp(second, 0.0, 1.0), first > 0.0 && first < 1.0 && second > 0.0 && second < 1.0,
            (isInside(first) && isAtEnd(second)) || (isAtEnd(first) && isInside(second))};
}

// cm, between two sides where they are nearest, at their ends too: between the ends of both where the lines are
// nearest there, else from an end of one to the other.
double betweenSides(Vec3 a0,
                    Vec3 a1,
                    Vec3 b0,
                    Vec3 b1) {
    if (const AlongBoth along = nearestOfSides(a0, a1, b0, b1); along.between) {
        return length((a0 + (a1 - a0) * along.first) - (b0 + (b1 - b0) * along.second));
    }
    const auto toSide = [](Vec3 place, Vec3 from, Vec3 to) {
        const Vec3 along = to - from;
        const double whole = dot(along, along);
        const double share = whole > 0.0 ? std::clamp(dot(place - from, along) / whole, 0.0, 1.0) : 0.0;
        return length(place - (from + along * share));
    };
    return std::min({toSide(a0, b0, b1), toSide(a1, b0, b1), toSide(b0, a0, a1), toSide(b1, a0, a1)});
}

bool meet(const Vec3& lowA,
          const Vec3& highA,
          const Vec3& lowB,
          const Vec3& highB) {
    return lowA.x <= highB.x && lowB.x <= highA.x && lowA.y <= highB.y && lowB.y <= highA.y && lowA.z <= highB.z && lowB.z <= highA.z;
}

}  // namespace

std::optional<double> shareOfWayThrough(Vec3 from,
                                        Vec3 to,
                                        const std::array<Vec3, 3>& corners) {
    const auto& [a, b, c] = corners;
    const Vec3 normal = cross(b - a, c - a);
    const double over = dot(normal, from - a), under = dot(normal, to - a);
    if (over * under > 0.0 || over == under) {
        return std::nullopt;
    }
    const double share = over / (over - under);
    const Vec3 at = from + (to - from) * share;
    const bool isInside =
        dot(cross(b - a, at - a), normal) >= 0.0 && dot(cross(c - b, at - b), normal) >= 0.0 && dot(cross(a - c, at - c), normal) >= 0.0;
    return isInside ? std::optional(share) : std::nullopt;
}

// Ericson, Real-Time Collision Detection, 5.1.5.
std::array<double, 3> nearestOnTriangle(Vec3 place,
                                        Vec3 a,
                                        Vec3 b,
                                        Vec3 c) {
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ap = place - a;
    const double d1 = dot(ab, ap);
    const double d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return {1.0, 0.0, 0.0};
    }
    const Vec3 bp = place - b;
    const double d3 = dot(ab, bp);
    const double d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return {0.0, 1.0, 0.0};
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 / (d1 - d3);
        return {1.0 - v, v, 0.0};
    }
    const Vec3 cp = place - c;
    const double d5 = dot(ab, cp);
    const double d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return {0.0, 0.0, 1.0};
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 / (d2 - d6);
        return {1.0 - w, 0.0, w};
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return {0.0, 1.0 - w, w};
    }
    const double whole = va + vb + vc;
    return {va / whole, vb / whole, vc / whole};
}

// Which triangle each particle and each side is measured for: the lowest it is of. Which sides are at the border of
// their piece: those that no other triangle of the piece has, or not at the same place of the pattern, as the two legs
// of a dart that is sewn shut. Only when a surface's triangles or pattern are not those of the last time, as after a
// seam shut. O(triangles x log triangles) then, O(triangles) to see that nothing changed.
bool NearCloth::know(std::span<const ClothSurface> surfaces) {
    bool others = m_known.size() != surfaces.size();
    m_known.resize(surfaces.size());
    m_rooms.resize(surfaces.size());
    m_facing.resize(surfaces.size());
    std::vector<SideOfTriangle>& sides = m_sides;
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        const ClothSurface& surface = surfaces[s];
        Known& known = m_known[s];
        if (known.firstTriangleOfParticle.size() == surface.positions.size() && std::ranges::equal(known.triangles, surface.triangles) &&
            std::ranges::equal(known.cornersInPattern, surface.cornersOfTriangleInPattern)) {
            continue;
        }
        others = true;
        known.triangles.assign(surface.triangles.begin(), surface.triangles.end());
        known.cornersInPattern.assign(surface.cornersOfTriangleInPattern.begin(), surface.cornersOfTriangleInPattern.end());
        known.sidesAtBorder.assign(surface.triangles.size(), 0);
        known.fromPattern.resize(surface.triangles.size());
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            const auto& [x0, x1, x2] = known.cornersInPattern[t];
            const Vec2 first = x1 - x0;
            const Vec2 second = x2 - x0;
            const double whole = cross(first, second);
            known.fromPattern[t] = {second.y / whole, -second.x / whole, -first.y / whole, first.x / whole};
        }
        known.firstTriangleOfParticle.assign(surface.positions.size(), ofNone);
        known.sidesItIsFirstOf.assign(surface.triangles.size(), 0);
        known.particlesItIsFirstOf.assign(surface.triangles.size(), 0);
        sides.clear();
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            for (std::uint8_t k = 0; k < 3; ++k) {
                const uint32_t from = surface.triangles[t][k];
                const uint32_t to = surface.triangles[t][(k + 1) % 3];
                known.firstTriangleOfParticle[from] = std::min(known.firstTriangleOfParticle[from], t);
                sides.emplace_back(std::min(from, to), std::max(from, to), t, k);
            }
        }
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            for (std::uint8_t k = 0; k < 3; ++k) {
                if (known.firstTriangleOfParticle[surface.triangles[t][k]] == t) {
                    known.particlesItIsFirstOf[t] |= static_cast<std::uint8_t>(1U << k);
                }
            }
        }
        std::ranges::sort(sides);
        std::vector<std::uint8_t>& particleAtEdge = m_particleAtEdge;
        particleAtEdge.assign(surface.positions.size(), 0);
        known.cornersAtEdge.assign(surface.triangles.size(), 0);
        known.sidesAtEdge.assign(surface.triangles.size(), 0);
        known.cornerAcross.assign(surface.triangles.size(), {ofNone, ofNone, ofNone});
        const auto pieceOf = [&](uint32_t triangle) { return surface.pieceOfTriangle.empty() ? 0U : surface.pieceOfTriangle[triangle]; };
        const auto inPattern = [&](uint32_t triangle, uint32_t particle) {
            const auto& corners = surface.triangles[triangle];
            return known.cornersInPattern[triangle][corners[0] == particle ? 0 : corners[1] == particle ? 1 : 2];
        };
        for (std::size_t i = 0; i < sides.size();) {
            const auto& [low, high, triangle, side] = sides[i];
            known.sidesItIsFirstOf[triangle] |= static_cast<std::uint8_t>(1U << side);
            std::size_t end = i + 1;
            while (end < sides.size() && std::get<0>(sides[end]) == low && std::get<1>(sides[end]) == high) {
                ++end;
            }
            if (end == i + 1) {
                known.sidesAtEdge[triangle] |= static_cast<std::uint8_t>(1U << side);
                particleAtEdge[low] = particleAtEdge[high] = 1;
            }
            if (end == i + 2) {
                const auto& [lowToo, highToo, beyond, sideBeyond] = sides[i + 1];
                known.cornerAcross[triangle][side] = surface.triangles[beyond][(sideBeyond + 2) % 3];
                known.cornerAcross[beyond][sideBeyond] = surface.triangles[triangle][(side + 2) % 3];
            }
            for (std::size_t one = i; one < end; ++one) {
                const uint32_t its = std::get<2>(sides[one]);
                int ofItsPiece = 0;
                bool atTheSamePlace = false;
                for (std::size_t other = i; other < end; ++other) {
                    const uint32_t that = std::get<2>(sides[other]);
                    if (other != one && pieceOf(that) == pieceOf(its)) {
                        ++ofItsPiece;
                        atTheSamePlace = inPattern(its, low) == inPattern(that, low) && inPattern(its, high) == inPattern(that, high);
                    }
                }
                if (ofItsPiece != 1 || !atTheSamePlace) {
                    known.sidesAtBorder[its] |= static_cast<std::uint8_t>(1U << std::get<3>(sides[one]));
                }
            }
            i = end;
        }
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            for (std::uint8_t k = 0; k < 3; ++k) {
                known.cornersAtEdge[t] |= static_cast<std::uint8_t>(particleAtEdge[surface.triangles[t][k]] << k);
            }
        }
    }
    return others;
}

// A tree over the triangles m_order[first] and the `count` after it: halved across the longer way of where they lie in
// their pattern until four or fewer are left. Its boxes are fitted later.
uint32_t NearCloth::build(uint32_t first,
                          uint32_t count) {
    const auto made = static_cast<uint32_t>(m_nodes.size());
    m_nodes.push_back({.box = {}, .first = first, .count = count});
    if (count <= 4) {
        return made;
    }
    Vec2 low = m_inPattern[m_order[first]];
    Vec2 high = low;
    for (uint32_t i = first + 1; i < first + count; ++i) {
        const Vec2& middle = m_inPattern[m_order[i]];
        low = {std::min(low.x, middle.x), std::min(low.y, middle.y)};
        high = {std::max(high.x, middle.x), std::max(high.y, middle.y)};
    }
    const auto along = high.x - low.x >= high.y - low.y ? &Vec2::x : &Vec2::y;
    const uint32_t half = count / 2;
    // The triangle's own number decides between two at the same place.
    std::nth_element(m_order.begin() + first, m_order.begin() + first + half, m_order.begin() + first + count,
                     [&](uint32_t one, uint32_t other) {
                         return std::pair{m_inPattern[one].*along, one} < std::pair{m_inPattern[other].*along, other};
                     });
    const uint32_t left = build(first, half);
    const uint32_t right = build(first + half, count - half);
    m_nodes[made].left = left;
    m_nodes[made].right = right;
    return made;
}

// For each branch from `node` down: whether the straight way in the pattern between any two of its places stays in the
// piece, and then the triangles that such a way can cross. It stays where every border of the piece that reaches into
// the branch's box in the pattern has all of the branch on its inner side: no border then goes between two places of
// the branch. `metAbove` are the piece's triangles and `bordersAbove` its borders that reach into the box of the
// branch above. O(triangles x borders) at worst, for a piece.
void NearCloth::findWaysThatStay(uint32_t node,
                                 Stretch metAbove,
                                 Stretch bordersAbove,
                                 bool stayAbove) {
    Node& made = m_nodes[node];
    if (made.left == 0) {
        return;
    }
    Vec2 low = m_cornersInPattern[m_order[made.first]][0];
    Vec2 high = low;
    for (uint32_t i = made.first; i < made.first + made.count; ++i) {
        for (const Vec2& corner : m_cornersInPattern[m_order[i]]) {
            low = {std::min(low.x, corner.x), std::min(low.y, corner.y)};
            high = {std::max(high.x, corner.x), std::max(high.y, corner.y)};
        }
    }
    const auto reachesIn = [&](std::initializer_list<Vec2> places) {
        Vec2 least = *places.begin();
        Vec2 most = least;
        for (const Vec2& place : places) {
            least = {std::min(least.x, place.x), std::min(least.y, place.y)};
            most = {std::max(most.x, place.x), std::max(most.y, place.y)};
        }
        return least.x <= high.x && low.x <= most.x && least.y <= high.y && low.y <= most.y;
    };
    // What is met is added to the lists for the branches below, and taken off again after them.
    const std::size_t metBefore = m_metOnWays.size();
    const std::size_t bordersBefore = m_borders.size();
    for (std::size_t i = metAbove.first; i < metAbove.end; ++i) {
        const uint32_t item = m_metOnWays[i];
        if (const auto& [a, b, c] = m_cornersInPattern[item]; reachesIn({a, b, c})) {
            m_metOnWays.push_back(item);
        }
    }
    const Stretch met{metBefore, m_metOnWays.size()};
    bool stay = stayAbove;
    if (!stayAbove) {
        stay = true;
        for (std::size_t each = bordersAbove.first; each < bordersAbove.end; ++each) {
            const Border border = m_borders[each];
            if (!reachesIn({border.from, border.to})) {
                continue;
            }
            m_borders.push_back(border);
            for (uint32_t i = made.first; stay && i < made.first + made.count; ++i) {
                for (const Vec2& corner : m_cornersInPattern[m_order[i]]) {
                    stay = stay && cross(border.to - border.from, corner - border.from) * border.inside >= -border.slack;
                }
            }
        }
    }
    const Stretch borders{bordersBefore, m_borders.size()};
    made.waysStayInPiece = stay;
    if (stay) {
        made.firstBeside = static_cast<uint32_t>(m_beside.size());
        for (std::size_t i = met.first; i < met.end; ++i) {
            const uint32_t item = m_metOnWays[i];
            if (m_placeInOrder[item] < made.first || m_placeInOrder[item] >= made.first + made.count) {
                m_beside.push_back(item);
            }
        }
        made.besideCount = static_cast<uint32_t>(m_beside.size()) - made.firstBeside;
    }
    const uint32_t left = made.left;
    const uint32_t right = made.right;
    findWaysThatStay(left, met, borders, stay);
    findWaysThatStay(right, met, borders, stay);
    m_metOnWays.resize(metBefore);
    m_borders.resize(bordersBefore);
}

// Whether the cloth lies open between any two places of a branch whose ways stay in the piece. With the two ways of
// the pattern as the branch has them on average, made square, each triangle on such a way must carry every way of the
// pattern at least leastOfOpenCloth as far along that same way of the branch. Then two places are that far apart at
// least, whatever lies between them. O(its triangles), and less where it does not lie open.
bool NearCloth::liesOpen(const Node& node) const {
    const double least = leastOfOpenCloth * node.count;
    const double alongU = length(node.laid.alongU);
    if (!(alongU >= least)) {
        return false;
    }
    const Vec3 u = node.laid.alongU * (1.0 / alongU);
    const Vec3 across = node.laid.alongV - u * dot(u, node.laid.alongV);
    const double alongV = length(across);
    if (!(alongV >= least)) {
        return false;
    }
    const Vec3 v = across * (1.0 / alongV);
    // The least that a triangle carries any way of the pattern along the branch's: the lower own value of the even part
    // of a 2 x 2 table.
    const auto open = [&](uint32_t item) {
        const Laid& laid = m_laid[item];
        const double uu = dot(u, laid.alongU);
        const double vv = dot(v, laid.alongV);
        const double uv = (dot(u, laid.alongV) + dot(v, laid.alongU)) / 2.0;
        const double over = (uu + vv) / 2.0 - leastOfOpenCloth;
        const double apart = (uu - vv) / 2.0;
        return over > 0.0 && over * over >= apart * apart + uv * uv;
    };
    for (uint32_t i = node.first; i < node.first + node.count; ++i) {
        if (!open(m_order[i])) {
            return false;
        }
    }
    for (uint32_t i = node.firstBeside; i < node.firstBeside + node.besideCount; ++i) {
        if (!open(m_beside[i])) {
            return false;
        }
    }
    return true;
}

void NearCloth::keep(NearPair pair,
                     Vec3 nearestOfA,
                     Vec3 nearestOfB,
                     const Item& b,
                     double thickness,
                     const Vec3* fromBToA) {
    const Vec3 between = nearestOfA - nearestOfB;
    pair.distance = length(between);
    if (fromBToA != nullptr) {
        pair.fromBToA = *fromBToA;
        pair.distance = dot(between, *fromBToA);
    } else if (pair.distance > 1e-12) {
        pair.fromBToA = between * (1.0 / pair.distance);
    } else {
        const Vec3 normal = cross(b.at[1] - b.at[0], b.at[2] - b.at[0]);
        const double size = length(normal);
        pair.fromBToA = size > 0.0 ? normal * (1.0 / size) : Vec3{0, 1, 0};
    }
    pair.thickness = thickness;
    const auto room = static_cast<float>(pair.distance - thickness);
    const std::size_t roomOf = pair.kind == NearPair::Kind::PointAndTriangle ? 0 : 4;  // an inner point is no particle
    for (std::size_t i = 0; i < roomOf; ++i) {
        const bool ofA = pair.kind == NearPair::Kind::ParticleAndTriangle ? i == 0 : i < 2;
        float& its = m_rooms[ofA ? pair.surfaceA : pair.surfaceB][pair.particles[i]];
        its = std::min(its, room);
    }
    m_pairs.push_back(pair);
}

// A side is what is nearest to a place only while the place is beyond it for both triangles that have it. Where the place
// stands straight over one of them, that triangle's face is what it is near: its normal, towards the place. Of both
// where it stands over both, as in a fold; no direction where the side itself is nearest. And nothing at all where the place
// is on the inner side of it for a triangle and not over that triangle: another side or corner of it is nearer, and two
// sheets that lie on each other would push each other along. `nearest` is how far along the side its own nearest place is,
// of 1. No triangle counts that the place's own side hangs on by a corner: that place lies as good as in its face however
// far it is from the side.
std::optional<Vec3> NearCloth::faceUnder(const Item& triangle,
                                         uint32_t side,
                                         double nearest,
                                         Vec3 toPlace,
                                         const SideOf& placeIsOn) const {
    const Vec3& from = triangle.at[side];
    const Vec3 along = triangle.at[(side + 1) % 3] - from;
    Vec3 faces;
    bool otherIsNearer = false;
    const auto add = [&](uint32_t corner, Vec3 third) {
        if (triangle.surface == placeIsOn.surface && (corner == placeIsOn.from || corner == placeIsOn.to)) {
            return;
        }
        const double thirdAlong = dot(third - from, along) / dot(along, along);
        const Vec3 inwards = (third - from) - along * thirdAlong;
        // What each corner is of the point of the face that the place stands over.
        const double ofThird = dot(toPlace, inwards) / dot(inwards, inwards);
        const double ofTo = nearest + dot(toPlace, along) / dot(along, along) - ofThird * thirdAlong;
        if (!(ofThird > 0.0)) {
            return;
        }
        if (ofTo < 0.0 || ofThird + ofTo > 1.0) {
            otherIsNearer = true;
            return;
        }
        const Vec3 normal = cross(along, third - from);
        const double towards = dot(normal, toPlace);
        if (const double size = length(normal); size > 0.0 && towards != 0.0) {
            faces = faces + normal * ((towards > 0.0 ? 1.0 : -1.0) / size);
        }
    };
    add(triangle.corners[(side + 2) % 3], triangle.at[(side + 2) % 3]);
    if (triangle.sidesWithCornerAcross >> side & 1U) {
        add(m_known[triangle.surface].cornerAcross[triangle.triangle][side], triangle.cornerAcrossAt[side]);
    }
    return otherIsNearer ? std::nullopt : std::optional(faces);
}

// The way the cloth faces at the place of a triangle that these shares of its corners make, on the side of `towards`, as
// if it were as round as its triangles try to be. An edge that lies across cloth presses on it that way. Each
// triangle's own normal would jump from one to the next, and cloth that bends over an edge hang there by its friction
// for as long as a triangle lies nearly flat across it. Nothing where `towards` runs along the cloth.
std::optional<Vec3> NearCloth::facing(const Item& triangle,
                                      const std::array<double, 3>& shares,
                                      Vec3 towards) const {
    constexpr double leastTowards = 0.5;  // the cosine of 60 degrees
    const std::vector<Vec3>& ofParticles = m_facing[triangle.surface];
    Vec3 faces;
    for (std::size_t k = 0; k < 3; ++k) {
        faces = faces + ofParticles[triangle.corners[k]] * shares[k];
    }
    const double size = length(faces);
    const double along = dot(faces, towards);
    if (std::abs(along) <= leastTowards * size * length(towards)) {
        return std::nullopt;
    }
    return faces * ((along > 0.0 ? 1.0 : -1.0) / size);
}

// Whether the place of a triangle that these shares of its corners make is on an open edge of its mesh.
bool NearCloth::onOpenEdge(const Item& triangle,
                           const std::array<double, 3>& shares) {
    constexpr double none = 1e-9;  // of a corner: what rounding leaves where the place is on a side or a corner
    for (std::size_t k = 0; k < 3; ++k) {
        if (shares[k] > none) {
            continue;
        }
        const std::size_t next = (k + 1) % 3;
        const std::size_t last = (k + 2) % 3;
        if (shares[next] > none && shares[last] > none) {
            return (triangle.sidesAtEdge >> next & 1U) != 0;  // on the side that faces corner k
        }
        return (triangle.cornersAtEdge >> (shares[next] > none ? next : last) & 1U) != 0;
    }
    return false;
}

// The inner points of one triangle that are near another. An inner point is 2/3 of one corner and 1/6 of each other:
// three of them share the triangle's weight among its corners as its particles do.
void NearCloth::measureInnerPoints(const Item& one,
                                   const Item& other,
                                   double seen,
                                   double thickness) {
    constexpr double most = 2.0 / 3.0;
    constexpr double least = 1.0 / 6.0;
    for (uint32_t k = 0; k < 3; ++k) {
        std::array<double, 3> of{least, least, least};
        of[k] = most;
        const Vec3 at = one.at[0] * of[0] + one.at[1] * of[1] + one.at[2] * of[2];
        if (at.x < other.low.x - seen || at.x > other.high.x + seen || at.y < other.low.y - seen || at.y > other.high.y + seen ||
            at.z < other.low.z - seen || at.z > other.high.z + seen) {
            continue;
        }
        ++m_measured;
        const std::array<double, 3> shares = nearestOnTriangle(at, other.at[0], other.at[1], other.at[2]);
        const Vec3 nearest = other.at[0] * shares[0] + other.at[1] * shares[1] + other.at[2] * shares[2];
        if (const Vec3 between = at - nearest; dot(between, between) < seen * seen) {
            keep({.kind = NearPair::Kind::PointAndTriangle,
                  .pressesApart = !onOpenEdge(other, shares),
                  .surfaceA = one.surface,
                  .surfaceB = other.surface,
                  .particles = {one.corners[0], one.corners[1], one.corners[2], other.corners[0], other.corners[1], other.corners[2]},
                  .shares = {of[0], of[1], of[2], shares[0], shares[1], shares[2]},
                  .featureA = one.triangle * 3 + k,
                  .featureB = other.triangle},
                 at, nearest, other, thickness);
        }
    }
}

// From how far two triangles see each other: their thickness, what is seen beyond it, and the farthest they can come
// towards each other: both go their way, or one that may stay does.
double NearCloth::seenBy(const Item& one,
                         const Item& other,
                         double beyondThickness) {
    const double towards =
        std::max({length(one.moves - other.moves), one.mayStay ? length(other.moves) : 0.0, other.mayStay ? length(one.moves) : 0.0});
    return (one.thickness + other.thickness) / 2.0 + beyondThickness + towards + one.cornersMoveApart + other.cornersMoveApart;
}

// Two triangles whose boxes meet, for pairsToProtect(): each particle of one with the other triangle and each side of
// one with each side of the other, of those that share no particle, by the true distance between them. A particle or a
// side that several triangles share is measured for the first of them only.
void NearCloth::measureToProtect(const Item& one,
                                 const Item& other,
                                 double beyondThickness) {
    const bool ofOneSurface = one.surface == other.surface;
    const double seen = seenBy(one, other, beyondThickness);
    const double thickness = (one.thickness + other.thickness) / 2.0;
    for (const auto& [a, b] : {std::pair{&one, &other}, std::pair{&other, &one}}) {
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t particle = a->corners[k];
            const Vec3& at = a->at[k];
            if (!(a->particlesItIsFirstOf >> k & 1U) ||
                (ofOneSurface && (particle == b->corners[0] || particle == b->corners[1] || particle == b->corners[2])) ||
                at.x < b->low.x - seen || at.x > b->high.x + seen || at.y < b->low.y - seen || at.y > b->high.y + seen ||
                at.z < b->low.z - seen || at.z > b->high.z + seen) {
                continue;  // farther from its box than they see each other
            }
            const std::array<double, 3> shares = nearestOnTriangle(a->at[k], b->at[0], b->at[1], b->at[2]);
            const double distance = length(a->at[k] - (b->at[0] * shares[0] + b->at[1] * shares[1] + b->at[2] * shares[2]));
            if (distance < seen) {
                m_pairsToProtect.push_back({.kind = PairToProtect::Kind::ParticleAndTriangle,
                                            .surfaceA = a->surface,
                                            .surfaceB = b->surface,
                                            .particles = {particle, b->corners[0], b->corners[1], b->corners[2]},
                                            .distance = distance,
                                            .thickness = thickness});
            }
        }
    }
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t a0 = one.corners[i], a1 = one.corners[(i + 1) % 3];
        const Vec3& fromA = one.at[i];
        const Vec3& toA = one.at[(i + 1) % 3];
        const Vec3 lowA{std::min(fromA.x, toA.x) - seen, std::min(fromA.y, toA.y) - seen, std::min(fromA.z, toA.z) - seen};
        const Vec3 highA{std::max(fromA.x, toA.x) + seen, std::max(fromA.y, toA.y) + seen, std::max(fromA.z, toA.z) + seen};
        for (uint32_t j = 0; j < 3 && (one.sidesItIsFirstOf >> i & 1U); ++j) {
            const uint32_t b0 = other.corners[j], b1 = other.corners[(j + 1) % 3];
            const Vec3& fromB = other.at[j];
            const Vec3& toB = other.at[(j + 1) % 3];
            if (!(other.sidesItIsFirstOf >> j & 1U) || (ofOneSurface && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) ||
                std::min(fromB.x, toB.x) > highA.x || std::max(fromB.x, toB.x) < lowA.x || std::min(fromB.y, toB.y) > highA.y ||
                std::max(fromB.y, toB.y) < lowA.y || std::min(fromB.z, toB.z) > highA.z || std::max(fromB.z, toB.z) < lowA.z) {
                continue;
            }
            const double distance = betweenSides(one.at[i], one.at[(i + 1) % 3], other.at[j], other.at[(j + 1) % 3]);
            if (distance < seen) {
                m_pairsToProtect.push_back({.kind = PairToProtect::Kind::SideAndSide,
                                            .surfaceA = one.surface,
                                            .surfaceB = other.surface,
                                            .particles = {a0, a1, b0, b1},
                                            .distance = distance,
                                            .thickness = thickness});
            }
        }
    }
}

// Two triangles whose boxes meet: each particle of one with the other triangle, and each side of one with each side
// of the other. A particle or a side that several triangles share is measured for the first of them only. What is
// farther from the other's box than they see each other is not measured: it cannot be a pair.
void NearCloth::measure(const Item& one,
                        const Item& other,
                        double beyondThickness) {
    const bool ofOneSurface = one.surface == other.surface;
    const double thickness = (one.thickness + other.thickness) / 2.0;
    const double seen = seenBy(one, other, beyondThickness);
    const double seenSquared = seen * seen;
    const bool shareACorner = ofOneSurface && std::ranges::any_of(one.corners, [&](uint32_t corner) {
                                  return std::ranges::find(other.corners, corner) != other.corners.end();
                              });
    if (!shareACorner) {
        measureInnerPoints(one, other, seen, thickness);
        measureInnerPoints(other, one, seen, thickness);
    }
    if (!(one.particlesItIsFirstOf | other.particlesItIsFirstOf) && !(one.sidesItIsFirstOf && other.sidesItIsFirstOf)) {
        return;
    }
    for (const auto& [a, b] : {std::pair{&one, &other}, std::pair{&other, &one}}) {
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t particle = a->corners[k];
            const Vec3& at = a->at[k];
            if (!(a->particlesItIsFirstOf >> k & 1U) ||
                (ofOneSurface && (particle == b->corners[0] || particle == b->corners[1] || particle == b->corners[2])) ||
                at.x < b->low.x - seen || at.x > b->high.x + seen || at.y < b->low.y - seen || at.y > b->high.y + seen ||
                at.z < b->low.z - seen || at.z > b->high.z + seen) {
                continue;
            }
            ++m_measured;
            const std::array<double, 3> shares = nearestOnTriangle(at, b->at[0], b->at[1], b->at[2]);
            const Vec3 nearest = b->at[0] * shares[0] + b->at[1] * shares[1] + b->at[2] * shares[2];
            if (const Vec3 between = at - nearest; dot(between, between) < seenSquared) {
                const bool presses = !onOpenEdge(*b, shares);
                const std::optional<Vec3> faces = presses && (a->cornersAtEdge >> k & 1U) ? facing(*b, shares, between) : std::nullopt;
                keep({.kind = NearPair::Kind::ParticleAndTriangle,
                      .pressesApart = presses,
                      .onAnOpenEdge = presses && (a->cornersAtEdge >> k & 1U) != 0,
                      .surfaceA = a->surface,
                      .surfaceB = b->surface,
                      .particles = {particle, b->corners[0], b->corners[1], b->corners[2]},
                      .shares = {1.0, shares[0], shares[1], shares[2]},
                      .featureA = particle,
                      .featureB = b->triangle},
                     at, nearest, *b, thickness, faces ? &*faces : nullptr);
            }
        }
    }
    if (!(one.sidesItIsFirstOf && other.sidesItIsFirstOf)) {
        return;
    }
    for (uint32_t i = 0; i < 3; ++i) {
        if (!(one.sidesItIsFirstOf >> i & 1U)) {
            continue;
        }
        const uint32_t a0 = one.corners[i];
        const uint32_t a1 = one.corners[(i + 1) % 3];
        const Vec3& fromA = one.at[i];
        const Vec3& toA = one.at[(i + 1) % 3];
        const Vec3 lowA{std::min(fromA.x, toA.x) - seen, std::min(fromA.y, toA.y) - seen, std::min(fromA.z, toA.z) - seen};
        const Vec3 highA{std::max(fromA.x, toA.x) + seen, std::max(fromA.y, toA.y) + seen, std::max(fromA.z, toA.z) + seen};
        for (uint32_t j = 0; j < 3; ++j) {
            const uint32_t b0 = other.corners[j];
            const uint32_t b1 = other.corners[(j + 1) % 3];
            const Vec3& fromB = other.at[j];
            const Vec3& toB = other.at[(j + 1) % 3];
            if (!(other.sidesItIsFirstOf >> j & 1U) || (ofOneSurface && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) ||
                std::min(fromB.x, toB.x) > highA.x || std::max(fromB.x, toB.x) < lowA.x || std::min(fromB.y, toB.y) > highA.y ||
                std::max(fromB.y, toB.y) < lowA.y || std::min(fromB.z, toB.z) > highA.z || std::max(fromB.z, toB.z) < lowA.z) {
                continue;
            }
            ++m_measured;
            const AlongBoth along = nearestOfSides(fromA, toA, fromB, toB);
            // A particle of one open edge right at another open edge: it presses on no triangle there, so the sides do.
            const bool endOfEdges = along.atOneEnd && (one.sidesAtEdge >> i & 1U) && (other.sidesAtEdge >> j & 1U);
            if (!along.between && !endOfEdges) {
                continue;
            }
            const Vec3 ofA = fromA + (toA - fromA) * along.first;
            const Vec3 ofB = fromB + (toB - fromB) * along.second;
            if (const Vec3 between = ofA - ofB; dot(between, between) < seenSquared) {
                const bool oneIsOpen = (one.sidesAtEdge >> i & 1U) != 0;
                const bool otherIsOpen = (other.sidesAtEdge >> j & 1U) != 0;
                std::optional<Vec3> fromFaces;
                if (oneIsOpen != otherIsOpen) {
                    const uint32_t side = oneIsOpen ? j : i;
                    std::array<double, 3> shares{};
                    shares[(side + 1) % 3] = oneIsOpen ? along.second : along.first;
                    shares[side] = 1.0 - shares[(side + 1) % 3];
                    fromFaces = facing(oneIsOpen ? other : one, shares, between);
                }
                bool nearest = true;
                if (!fromFaces) {
                    const std::optional<Vec3> ofOther = faceUnder(other, j, along.second, between, {one.surface, a0, a1});
                    const std::optional<Vec3> ofOne = faceUnder(one, i, along.first, between * -1.0, {other.surface, b0, b1});
                    nearest = ofOther && ofOne;
                    const Vec3 faces = nearest ? *ofOther - *ofOne : Vec3{};
                    if (const double size = length(faces); size > 0.0) {
                        fromFaces = faces * (1.0 / size);
                    }
                }
                keep({.kind = NearPair::Kind::SideAndSide,
                      .pressesApart = nearest,
                      .onAnOpenEdge = oneIsOpen != otherIsOpen,
                      .surfaceA = one.surface,
                      .surfaceB = other.surface,
                      .particles = {a0, a1, b0, b1},
                      .shares = {1.0 - along.first, along.first, 1.0 - along.second, along.second},
                      .featureA = one.triangle * 3 + i,
                      .featureB = other.triangle * 3 + j},
                     ofA, ofB, other, thickness, fromFaces ? &*fromFaces : nullptr);
            }
        }
    }
}

void NearCloth::find(std::span<const ClothSurface> surfaces,
                     double beyondThickness) {
    m_milliseconds = {};
    Clock::time_point clock = Clock::now();
    const auto done = [&](Stage stage) { addTime(m_milliseconds[static_cast<std::size_t>(stage)], clock); };
    const bool others = know(surfaces);
    m_pairs.clear();
    m_pairsToProtect.clear();
    m_met.clear();
    m_metOutsideOpenCloth = 0;
    m_measured = 0;
    m_inOpenCloth = 0;
    m_items.clear();
    m_boxes.clear();
    m_laid.clear();
    // A box round each triangle, wider by half of what it sees: two that are near enough have boxes that meet.
    // O(triangles).
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        const ClothSurface& surface = surfaces[s];
        m_rooms[s].assign(surface.positions.size(), nothingNear);
        m_facing[s].assign(surface.positions.size(), Vec3{});
        for (const auto& [a, b, c] : surface.triangles) {
            const Vec3 normal = cross(surface.positions[b] - surface.positions[a], surface.positions[c] - surface.positions[a]);
            for (const uint32_t corner : {a, b, c}) {
                m_facing[s][corner] = m_facing[s][corner] + normal;
            }
        }
        for (Vec3& faces : m_facing[s]) {
            const double size = length(faces);
            faces = size > 0.0 ? faces * (1.0 / size) : Vec3{};
        }
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            const auto& [a, b, c] = surface.triangles[t];
            const Vec3& p = surface.positions[a];
            const Vec3& q = surface.positions[b];
            const Vec3& r = surface.positions[c];
            const double thickness = thicknessOf(surface, t);
            const Vec3 low{std::min({p.x, q.x, r.x}), std::min({p.y, q.y, r.y}), std::min({p.z, q.z, r.z})};
            const Vec3 high{std::max({p.x, q.x, r.x}), std::max({p.y, q.y, r.y}), std::max({p.z, q.z, r.z})};
            Vec3 moves;
            double cornersMoveApart = 0.0;
            if (!surface.movesUntilNextSearch.empty()) {
                const std::array<Vec3, 3> each{surface.movesUntilNextSearch[a], surface.movesUntilNextSearch[b],
                                               surface.movesUntilNextSearch[c]};
                moves = (each[0] + each[1] + each[2]) * (1.0 / 3.0);
                cornersMoveApart = std::max({length(each[0] - moves), length(each[1] - moves), length(each[2] - moves)});
            }
            const Vec3 wider = Vec3{1, 1, 1} * ((thickness + beyondThickness) / 2.0 + cornersMoveApart);
            m_items.push_back({.surface = s,
                               .triangle = t,
                               .corners = {a, b, c},
                               .at = {p, q, r},
                               .low = low,
                               .high = high,
                               .thickness = thickness,
                               .moves = moves,
                               .cornersMoveApart = cornersMoveApart,
                               .mayStay = !surface.pressedOn.empty() &&
                                          (surface.pressedOn[a] > 0.0F || surface.pressedOn[b] > 0.0F || surface.pressedOn[c] > 0.0F),
                               .particlesItIsFirstOf = m_known[s].particlesItIsFirstOf[t],
                               .sidesItIsFirstOf = m_known[s].sidesItIsFirstOf[t],
                               .cornersAtEdge = m_known[s].cornersAtEdge[t],
                               .sidesAtEdge = m_known[s].sidesAtEdge[t]});
            for (std::uint8_t k = 0; k < 3; ++k) {
                if (const uint32_t across = m_known[s].cornerAcross[t][k]; across != ofNone) {
                    m_items.back().sidesWithCornerAcross |= static_cast<std::uint8_t>(1U << k);
                    m_items.back().cornerAcrossAt[k] = surface.positions[across];
                }
            }
            m_boxes.push_back(
                {Vec3{std::min(low.x, low.x + moves.x), std::min(low.y, low.y + moves.y), std::min(low.z, low.z + moves.z)} - wider,
                 Vec3{std::max(high.x, high.x + moves.x), std::max(high.y, high.y + moves.y), std::max(high.z, high.z + moves.z)} + wider});
            const std::array<double, 4>& fromPattern = m_known[s].fromPattern[t];
            m_laid.push_back({(q - p) * fromPattern[0] + (r - p) * fromPattern[2], (q - p) * fromPattern[1] + (r - p) * fromPattern[3]});
        }
    }
    done(Stage::Boxes);
    if (others) {
        // Room for the pairs of a garment. Cloth that lies on cloth everywhere takes about 25 for a triangle, and a heap
        // more: that much is asked for once it is there.
        constexpr std::size_t pairsOfATriangle = 4;
        m_pairs.reserve(pairsOfATriangle * m_items.size());
        m_pairsToProtect.reserve(pairsOfATriangle * m_items.size());
        // The trees anew: of each surface its triangles piece after piece, each piece with a tree of its own.
        m_order.resize(m_items.size());
        std::ranges::iota(m_order, 0U);
        m_inPattern.clear();
        m_cornersInPattern.clear();
        m_placeInOrder.resize(m_items.size());
        m_nodes.clear();
        m_roots.clear();
        m_beside.clear();
        uint32_t first = 0;
        for (std::size_t s = 0; s < surfaces.size(); ++s) {
            const ClothSurface& surface = surfaces[s];
            for (const auto& corners : surface.cornersOfTriangleInPattern) {
                m_cornersInPattern.push_back(corners);
                m_inPattern.push_back((corners[0] + corners[1] + corners[2]) * (1.0 / 3.0));
            }
            const auto end = first + static_cast<uint32_t>(surface.triangles.size());
            const auto pieceOf = [&](uint32_t item) {
                return surface.pieceOfTriangle.empty() ? 0U : surface.pieceOfTriangle[item - first];
            };
            std::sort(m_order.begin() + first, m_order.begin() + end,
                      [&](uint32_t one, uint32_t other) { return std::pair{pieceOf(one), one} < std::pair{pieceOf(other), other}; });
            for (uint32_t from = first; from < end;) {
                uint32_t to = from + 1;
                while (to < end && pieceOf(m_order[to]) == pieceOf(m_order[from])) {
                    ++to;
                }
                const uint32_t root = build(from, to - from);
                m_roots.push_back(root);
                m_borders.clear();
                Vec2 low = m_inPattern[m_order[from]];
                Vec2 high = low;
                for (uint32_t i = from; i < to; ++i) {
                    m_placeInOrder[m_order[i]] = i;
                    for (const Vec2& corner : m_cornersInPattern[m_order[i]]) {
                        low = {std::min(low.x, corner.x), std::min(low.y, corner.y)};
                        high = {std::max(high.x, corner.x), std::max(high.y, corner.y)};
                    }
                }
                for (uint32_t i = from; i < to; ++i) {
                    const auto& corners = m_cornersInPattern[m_order[i]];
                    for (std::size_t k = 0; k < 3; ++k) {
                        if (m_known[s].sidesAtBorder[m_order[i] - first] >> k & 1U) {
                            const Vec2 along = corners[(k + 1) % 3] - corners[k];
                            m_borders.push_back({.from = corners[k],
                                                 .to = corners[(k + 1) % 3],
                                                 .inside = cross(along, corners[(k + 2) % 3] - corners[k]) >= 0.0 ? 1.0 : -1.0,
                                                 .slack = 1e-9 * length(along) * length(high - low)});
                        }
                    }
                }
                m_metOnWays.assign(m_order.begin() + from, m_order.begin() + to);
                findWaysThatStay(root, {0, m_metOnWays.size()}, {0, m_borders.size()}, false);
                from = to;
            }
            first = end;
        }
    }
    // The boxes of the trees and how their cloth is laid, from the leaves up: a branch comes before what it branches
    // into. O(triangles).
    for (std::size_t n = m_nodes.size(); n-- > 0;) {
        Node& node = m_nodes[n];
        if (node.left == 0) {
            node.box = m_boxes[m_order[node.first]];
            node.laid = m_laid[m_order[node.first]];
            for (uint32_t i = node.first + 1; i < node.first + node.count; ++i) {
                const Box& each = m_boxes[m_order[i]];
                node.box.low = {std::min(node.box.low.x, each.low.x), std::min(node.box.low.y, each.low.y),
                                std::min(node.box.low.z, each.low.z)};
                node.box.high = {std::max(node.box.high.x, each.high.x), std::max(node.box.high.y, each.high.y),
                                 std::max(node.box.high.z, each.high.z)};
                node.laid = {node.laid.alongU + m_laid[m_order[i]].alongU, node.laid.alongV + m_laid[m_order[i]].alongV};
            }
        } else {
            const Node& left = m_nodes[node.left];
            const Node& right = m_nodes[node.right];
            node.box.low = {std::min(left.box.low.x, right.box.low.x), std::min(left.box.low.y, right.box.low.y),
                            std::min(left.box.low.z, right.box.low.z)};
            node.box.high = {std::max(left.box.high.x, right.box.high.x), std::max(left.box.high.y, right.box.high.y),
                             std::max(left.box.high.z, right.box.high.z)};
            node.laid = {left.laid.alongU + right.laid.alongU, left.laid.alongV + right.laid.alongV};
        }
    }
    done(Stage::Tree);
    // Each tree against itself and against each other one: two branches whose boxes do not meet hold no pair, and a
    // branch whose cloth lies open holds none in itself. Each two triangles are met once.
    m_toDo.clear();
    for (std::size_t i = m_roots.size(); i-- > 0;) {
        for (std::size_t j = m_roots.size(); j-- > i;) {
            m_toDo.push_back({m_roots[i], m_roots[j], false});
        }
    }
    while (!m_toDo.empty()) {
        const auto [a, b, inOpenCloth] = m_toDo.back();
        m_toDo.pop_back();
        const Node& one = m_nodes[a];
        const Node& other = m_nodes[b];
        if (a != b && !meet(one.box.low, one.box.high, other.box.low, other.box.high)) {
            continue;
        }
        const bool oneIsALeaf = one.left == 0;
        const bool otherIsALeaf = other.left == 0;
        if (oneIsALeaf && otherIsALeaf) {
            for (uint32_t i = one.first; i < one.first + one.count; ++i) {
                for (uint32_t j = a == b ? i + 1 : other.first; j < other.first + other.count; ++j) {
                    const uint32_t first = std::min(m_order[i], m_order[j]);
                    const uint32_t second = std::max(m_order[i], m_order[j]);
                    if (meet(m_boxes[first].low, m_boxes[first].high, m_boxes[second].low, m_boxes[second].high)) {
                        m_met.push_back({first, second, inOpenCloth});
                        m_metOutsideOpenCloth += inOpenCloth ? 0 : 1;
                    }
                }
            }
        } else if (a == b) {
            // Cloth that lies open holds no pair that presses. That it holds none to protect is not shown yet, so those
            // are still looked for.
            const bool open = inOpenCloth || (one.waysStayInPiece && liesOpen(one));
            m_inOpenCloth += open && !inOpenCloth ? one.count : 0;
            m_toDo.push_back({one.right, one.right, open});
            m_toDo.push_back({one.left, one.right, open});
            m_toDo.push_back({one.left, one.left, open});
        } else if (const Vec3 ofOne = one.box.high - one.box.low, ofOther = other.box.high - other.box.low;
                   otherIsALeaf || (!oneIsALeaf && std::max({ofOne.x, ofOne.y, ofOne.z}) >= std::max({ofOther.x, ofOther.y, ofOther.z}))) {
            // The larger of the two is halved: boxes of a like size part soonest.
            m_toDo.push_back({one.right, b, inOpenCloth});
            m_toDo.push_back({one.left, b, inOpenCloth});
        } else {
            m_toDo.push_back({a, other.right, inOpenCloth});
            m_toDo.push_back({a, other.left, inOpenCloth});
        }
    }
    done(Stage::Meeting);
    for (const auto& [first, second, inOpenCloth] : m_met) {
        if (!inOpenCloth) {
            measure(m_items[first], m_items[second], beyondThickness);
        }
        measureToProtect(m_items[first], m_items[second], beyondThickness);
    }
    done(Stage::Measuring);
}

std::span<const NearCloth::TriangleBetween> NearCloth::trianglesBetween(Vec3 from,
                                                                        Vec3 to) {
    const Vec3 low{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)};
    const Vec3 high{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    m_between.clear();
    m_nodesToDo.assign(m_roots.begin(), m_roots.end());
    while (!m_nodesToDo.empty()) {
        const Node& node = m_nodes[m_nodesToDo.back()];
        m_nodesToDo.pop_back();
        if (!meet(node.box.low, node.box.high, low, high)) {
            continue;
        }
        if (node.left != 0) {
            m_nodesToDo.push_back(node.right);
            m_nodesToDo.push_back(node.left);
            continue;
        }
        for (const uint32_t which : std::span(m_order).subspan(node.first, node.count)) {
            const Item& item = m_items[which];
            if (const auto share = shareOfWayThrough(from, to, item.at)) {
                m_between.push_back(
                    {.surface = item.surface, .triangle = item.triangle, .shareOfWay = *share, .thickness = item.thickness});
            }
        }
    }
    std::ranges::sort(m_between, {}, [](const TriangleBetween& each) { return std::tuple{each.surface, each.shareOfWay, each.triangle}; });
    return m_between;
}

void NearCloth::leaveOutWhatPasses(const CrossedCloth& crossed) {
    std::erase_if(m_pairs, [&](const NearPair& pair) {
        const std::span<const uint32_t> particles = pair.particles;
        return crossed.pass(pair.surfaceA, particles.first(pair.particlesOfA()), pair.surfaceB,
                            particles.subspan(pair.particlesOfA(), pair.particlesOfB()));
    });
    std::erase_if(m_pairsToProtect, [&](const PairToProtect& pair) {
        const std::span<const uint32_t> particles = pair.particles;
        const std::size_t ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
        return crossed.pass(pair.surfaceA, particles.first(ofA), pair.surfaceB, particles.subspan(ofA));
    });
}

}  // namespace twintailor::cloth
