#include "twintailor/cloth/CrossedCloth.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <utility>

namespace twintailor::cloth {

namespace {

Vec3 unit(Vec3 v) {
    const double size = length(v);
    return size > 0.0 ? v * (1.0 / size) : Vec3{};
}

// Where the way from p to q goes through a triangle, if it does.
std::optional<Vec3> wayThrough(Vec3 p,
                               Vec3 q,
                               const std::array<Vec3, 3>& at) {
    const Vec3 normal = cross(at[1] - at[0], at[2] - at[0]);
    const double over = dot(normal, p - at[0]);
    const double under = dot(normal, q - at[0]);
    if (!((over > 0.0 && under <= 0.0) || (over <= 0.0 && under > 0.0))) {
        return std::nullopt;
    }
    const Vec3 place = p + (q - p) * (over / (over - under));
    for (std::size_t k = 0; k < 3; ++k) {
        if (dot(cross(at[(k + 1) % 3] - at[k], place - at[k]), normal) < 0.0) {
            return std::nullopt;
        }
    }
    return place;
}

// What is seen along a way: x and y across it, and z along it.
struct Across {
    Vec3 x, y, z;

    explicit Across(Vec3 way) : z(way) {
        const Vec3 aside = std::abs(way.x) < 0.6 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        x = unit(cross(aside, way));
        y = cross(way, x);
    }
    Vec3 operator()(Vec3 at) const { return {dot(at, x), dot(at, y), dot(at, z)}; }
};

double turn(Vec3 a,
            Vec3 b,
            Vec3 c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

// Which point of a triangle a place lies over, seen from above.
std::optional<std::array<double, 3>> over(Vec3 place,
                                          const std::array<Vec3, 3>& at) {
    const double whole = turn(at[0], at[1], at[2]);
    if (whole == 0.0) {
        return std::nullopt;
    }
    const std::array<double, 3> shares{turn(at[1], at[2], place) / whole, turn(at[2], at[0], place) / whole,
                                       turn(at[0], at[1], place) / whole};
    return shares[0] >= 0.0 && shares[1] >= 0.0 && shares[2] >= 0.0 ? std::optional(shares) : std::nullopt;
}

// How far along each of two sides the one lies over the other, seen from above.
std::optional<std::array<double, 2>> over(Vec3 a0,
                                          Vec3 a1,
                                          Vec3 b0,
                                          Vec3 b1) {
    const double a = turn(b0, b1, a0), b = turn(b0, b1, a1);
    const double c = turn(a0, a1, b0), d = turn(a0, a1, b1);
    if ((a > 0.0) == (b > 0.0) || (c > 0.0) == (d > 0.0)) {
        return std::nullopt;
    }
    return std::array{a / (a - b), c / (c - d)};
}

// The three ways along which places lie spread out least, more and most (Jacobi's turns of a symmetric table).
std::array<Vec3, 3> axesOf(std::array<std::array<double, 3>, 3> m) {
    std::array<Vec3, 3> axes{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
    for (int sweep = 0; sweep < 12; ++sweep) {
        for (const auto& [p, q] : {std::pair<std::size_t, std::size_t>{0, 1}, {0, 2}, {1, 2}}) {
            if (m[p][q] == 0.0) {
                continue;
            }
            const double angle = 0.5 * std::atan2(2.0 * m[p][q], m[q][q] - m[p][p]);
            const double c = std::cos(angle), s = std::sin(angle);
            for (std::size_t k = 0; k < 3; ++k) {
                const double kp = m[k][p], kq = m[k][q];
                m[k][p] = c * kp - s * kq, m[k][q] = s * kp + c * kq;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                const double pk = m[p][k], qk = m[q][k];
                m[p][k] = c * pk - s * qk, m[q][k] = s * pk + c * qk;
            }
            const Vec3 one = axes[p], other = axes[q];
            axes[p] = one * c - other * s, axes[q] = one * s + other * c;
        }
    }
    return axes;
}

}  // namespace

void CrossedCloth::forget() {
    m_lines.clear();
    m_places.clear();
    for (const auto& [surface, particle] : m_marked) {
        m_firstMark[surface][particle] = none;
    }
    m_marks.clear();
    m_marked.clear();
}

double CrossedCloth::takes() const {
    return std::ranges::fold_left(m_lines | std::views::transform(&CrossingLine::takes), 0.0, std::plus{});
}

void CrossedCloth::connect(std::span<const ClothSurface> surfaces) {
    if (m_connected.size() != surfaces.size()) {
        forget();
        m_connected.resize(surfaces.size());
        m_firstMark.resize(surfaces.size());
    }
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        const ClothSurface& surface = surfaces[s];
        Connected& connected = m_connected[s];
        const std::size_t count = surface.positions.size();
        if (connected.areas.size() == count && std::ranges::equal(connected.triangles, surface.triangles)) {
            continue;
        }
        forget();
        m_firstMark[s].assign(count, none);
        connected.triangles.assign(surface.triangles.begin(), surface.triangles.end());
        connected.areas.assign(count, 0.0);
        connected.firstAround.assign(count + 1, 0);
        for (std::size_t t = 0; t < surface.triangles.size(); ++t) {
            const auto& [a, b, c] = surface.cornersOfTriangleInPattern[t];
            for (const uint32_t corner : surface.triangles[t]) {
                ++connected.firstAround[corner + 1];
                connected.areas[corner] += std::abs(cross(b - a, c - a)) / 6.0;
            }
        }
        std::partial_sum(connected.firstAround.begin(), connected.firstAround.end(), connected.firstAround.begin());
        connected.around.resize(connected.firstAround.back());
        for (uint32_t t = static_cast<uint32_t>(surface.triangles.size()); t-- > 0;) {
            for (const uint32_t corner : surface.triangles[t]) {
                connected.around[--connected.firstAround[corner + 1]] = t;
            }
        }
        // Each was counted down to where the one before it ends.
        std::shift_left(connected.firstAround.begin(), connected.firstAround.end(), 1);
        connected.firstAround.back() = static_cast<uint32_t>(connected.around.size());
    }
}

// Each two triangles that go through each other, and which sides of them do. O(triangles that meet).
void CrossedCloth::findCuts(std::span<const ClothSurface> surfaces,
                            const NearCloth& near) {
    m_cuts.clear();
    m_throughs.clear();
    for (std::size_t each = 0; each < near.trianglesThatMeet(); ++each) {
        const auto [one, other] = near.meeting(each);
        Cut cut{.two = {{one.surface, other.surface}, {one.triangle, other.triangle}},
                .with = static_cast<uint32_t>(m_cuts.size()),
                .middle = {}};
        std::array<std::array<Vec3, 3>, 2> at;
        for (std::size_t i = 0; i < 2; ++i) {
            for (std::size_t k = 0; k < 3; ++k) {
                at[i][k] = surfaces[cut.two.surfaces[i]].positions[m_connected[cut.two.surfaces[i]].triangles[cut.two.triangles[i]][k]];
            }
        }
        Vec3 first, last;
        int found = 0;
        for (std::size_t i = 0; i < 2; ++i) {
            const std::size_t beyond = 1 - i;
            const auto& corners = m_connected[cut.two.surfaces[i]].triangles[cut.two.triangles[i]];
            const auto& through = m_connected[cut.two.surfaces[beyond]].triangles[cut.two.triangles[beyond]];
            for (std::size_t k = 0; k < 3; ++k) {
                const uint32_t from = corners[k], to = corners[(k + 1) % 3];
                if (one.surface == other.surface && (std::ranges::contains(through, from) || std::ranges::contains(through, to))) {
                    continue;
                }
                // From the lower particle, so that both triangles of a side find the same.
                const std::size_t low = from < to ? k : (k + 1) % 3, high = from < to ? (k + 1) % 3 : k;
                if (const std::optional<Vec3> place = wayThrough(at[i][low], at[i][high], at[beyond])) {
                    (found == 0 ? first : last) = *place;
                    cut.middle = cut.middle + *place;
                    ++found;
                    m_throughs.push_back({.what = {cut.two.surfaces[i], std::min(from, to), std::max(from, to), cut.two.surfaces[beyond],
                                                   cut.two.triangles[beyond]},
                                          .cut = static_cast<uint32_t>(m_cuts.size()),
                                          .sideIsOfFirst = i == 0});
                }
            }
        }
        if (found > 0) {
            cut.middle = cut.middle * (1.0 / found);
            cut.length = found > 1 ? length(last - first) : 0.0;
            m_cuts.push_back(cut);
        }
    }
}

// The first cut of a line, and 1 where the sides are the other way round there.
std::array<uint32_t, 2> CrossedCloth::lineOf(uint32_t cut) const {
    uint32_t turned = 0;
    while (m_cuts[cut].with != cut) {
        turned ^= m_cuts[cut].isTurned ? 1U : 0U;
        cut = m_cuts[cut].with;
    }
    return {cut, turned};
}

// Cuts that have a side through a triangle in common are beside each other on one line. O(cuts x log cuts).
void CrossedCloth::joinCuts() {
    std::ranges::sort(m_throughs);
    for (std::size_t i = 1; i < m_throughs.size(); ++i) {
        const Through& one = m_throughs[i - 1];
        const Through& other = m_throughs[i];
        if (one.what != other.what) {
            continue;
        }
        const auto [first, firstTurned] = lineOf(one.cut);
        const auto [second, secondTurned] = lineOf(other.cut);
        if (first != second) {
            Cut& later = m_cuts[std::max(first, second)];
            later.with = std::min(first, second);
            later.isTurned = ((one.sideIsOfFirst != other.sideIsOfFirst ? 1U : 0U) ^ firstTurned ^ secondTurned) != 0;
        }
    }
    m_lines.clear();
    for (uint32_t i = 0; i < m_cuts.size(); ++i) {
        // What a cut is joined with comes before it, and has been through here.
        Cut& cut = m_cuts[i];
        const auto [first, turned] = lineOf(i);
        cut.isTurned = turned != 0;
        cut.with = first;
        if (first == i) {
            cut.line = static_cast<uint32_t>(m_lines.size());
            m_lines.emplace_back();
        } else {
            cut.line = m_cuts[first].line;
        }
        m_lines[cut.line].length += cut.length;
    }
    m_firstCutOfLine.assign(m_lines.size() + 1, 0);
    for (const Cut& cut : m_cuts) {
        ++m_firstCutOfLine[cut.line + 1];
    }
    std::partial_sum(m_firstCutOfLine.begin(), m_firstCutOfLine.end(), m_firstCutOfLine.begin());
    m_cutsByLine.resize(m_cuts.size());
    std::ranges::iota(m_cutsByLine, 0U);
    std::ranges::sort(m_cutsByLine, {}, [&](uint32_t cut) { return std::pair{m_cuts[cut].line, cut}; });
}

CrossedCloth::Two CrossedCloth::sidesOf(const Cut& cut) const {
    return cut.isTurned ? Two{{cut.two.surfaces[1], cut.two.surfaces[0]}, {cut.two.triangles[1], cut.two.triangles[0]}} : cut.two;
}

void CrossedCloth::startToFollow() {
    ++m_when;
    m_seenNow = 0;
}

std::size_t CrossedCloth::placeOf(const std::array<uint32_t, 4>& what) const {
    std::uint64_t number = 0;
    for (const uint32_t each : what) {
        number = (number ^ each) * 0x9E3779B97F4A7C15ULL;
        number ^= number >> 32U;
    }
    std::size_t place = number & (m_seen.size() - 1);
    while (m_seen[place].when == m_when && m_seen[place].what != what) {
        place = (place + 1) & (m_seen.size() - 1);
    }
    return place;
}

bool CrossedCloth::wasSeen(const std::array<uint32_t, 4>& what) const { return m_seen[placeOf(what)].when == m_when; }

// Whether this was not seen yet since startToFollow. O(1).
bool CrossedCloth::isNew(const std::array<uint32_t, 4>& what) {
    if (2 * (m_seenNow + 1) > m_seen.size()) {
        std::vector<Seen> before(std::max<std::size_t>(1024, 2 * m_seen.size()));
        std::swap(before, m_seen);
        m_seenNow = 0;
        for (const Seen& each : before) {
            if (each.when == m_when) {
                isNew(each.what);
            }
        }
    }
    Seen& seen = m_seen[placeOf(what)];
    if (seen.when == m_when) {
        return false;
    }
    seen = {what, m_when};
    ++m_seenNow;
    return true;
}

// Seen along the way, each place where a particle of one side lies over a triangle of the other, or a side of a triangle over a
// side, leads on to the triangles round it. Where the first side is still behind the other there they have to pass.
// Each of the amounts only grows as it goes on, so it ends as soon as one is over what is asked for.
CrossedCloth::ToPass CrossedCloth::follow(std::span<const ClothSurface> surfaces,
                                          uint32_t line,
                                          Vec3 way,
                                          const AtMost& atMost) {
    const Across across(way);
    startToFollow();
    m_toFollow.clear();
    for (uint32_t i = m_firstCutOfLine[line]; i < m_firstCutOfLine[line + 1]; ++i) {
        const Two two = sidesOf(m_cuts[m_cutsByLine[i]]);
        if (isNew({two.surfaces[0], two.triangles[0], two.surfaces[1], two.triangles[1]})) {
            m_toFollow.push_back(two);
        }
    }
    ToPass toPass{.line = m_lines[line].length};
    // Above every surface: so what was seen of particles and sides is told from what was seen of triangles.
    constexpr uint32_t ofParticle = 0x80000000, ofSides = 0xc0000000;
    for (std::size_t next = 0; next < m_toFollow.size(); ++next) {
        if (next > atMost.trianglesSeen || toPass.onTheWrongSide() > atMost.onTheWrongSide || toPass.takes() > atMost.takes) {
            toPass.isAll = false;
            break;
        }
        const Two two = m_toFollow[next];
        const auto goOn = [&](uint32_t first, uint32_t second) {
            if (isNew({two.surfaces[0], first, two.surfaces[1], second})) {
                m_toFollow.push_back({two.surfaces, {first, second}});
            }
        };
        std::array<std::array<uint32_t, 3>, 2> corners;
        std::array<std::array<Vec3, 3>, 2> at;
        for (std::size_t i = 0; i < 2; ++i) {
            corners[i] = m_connected[two.surfaces[i]].triangles[two.triangles[i]];
            for (std::size_t k = 0; k < 3; ++k) {
                at[i][k] = across(surfaces[two.surfaces[i]].positions[corners[i][k]]);
            }
        }
        const bool ofOne = two.surfaces[0] == two.surfaces[1];
        const auto around = [&](std::size_t i, uint32_t particle) {
            const Connected& connected = m_connected[two.surfaces[i]];
            return std::span(connected.around)
                .subspan(connected.firstAround[particle], connected.firstAround[particle + 1] - connected.firstAround[particle]);
        };
        // A particle of side i and the triangle of the other.
        for (std::size_t i = 0; i < 2; ++i) {
            const std::size_t beyond = 1 - i;
            for (std::size_t k = 0; k < 3; ++k) {
                const uint32_t particle = corners[i][k];
                if ((ofOne && std::ranges::contains(corners[beyond], particle)) ||
                    !isNew({ofParticle | static_cast<uint32_t>(i), particle, two.surfaces[beyond], two.triangles[beyond]})) {
                    continue;
                }
                const auto shares = over(at[i][k], at[beyond]);
                if (!shares) {
                    continue;
                }
                const double there = at[beyond][0].z * (*shares)[0] + at[beyond][1].z * (*shares)[1] + at[beyond][2].z * (*shares)[2];
                const double behind = i == 0 ? there - at[i][k].z : at[i][k].z - there;
                if (behind < 0.0) {
                    continue;
                }
                toPass.deepest = std::max(toPass.deepest, behind);
                toPass.area += m_connected[two.surfaces[i]].areas[particle];
                m_places.push_back({.pair = {.kind = NearPair::Kind::ParticleAndTriangle,
                                             .pressesApart = true,
                                             .surfaceA = two.surfaces[i],
                                             .surfaceB = two.surfaces[beyond],
                                             .particles = {particle, corners[beyond][0], corners[beyond][1], corners[beyond][2]},
                                             .shares = {1.0, (*shares)[0], (*shares)[1], (*shares)[2]},
                                             .featureA = particle,
                                             .featureB = two.triangles[beyond],
                                             .fromBToA = i == 0 ? way : way * -1.0,
                                             .distance = -behind},
                                    .line = line});
                for (const uint32_t triangle : around(i, particle)) {
                    i == 0 ? goOn(triangle, two.triangles[1]) : goOn(two.triangles[0], triangle);
                }
            }
        }
        for (std::uint8_t k = 0; k < 3; ++k) {
            const uint32_t a0 = corners[0][k], a1 = corners[0][(k + 1) % 3];
            for (std::uint8_t l = 0; l < 3; ++l) {
                const uint32_t b0 = corners[1][l], b1 = corners[1][(l + 1) % 3];
                if (ofOne && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) {
                    continue;
                }
                const auto along = over(at[0][k], at[0][(k + 1) % 3], at[1][l], at[1][(l + 1) % 3]);
                if (!along) {
                    continue;
                }
                const double behind = at[1][l].z + (at[1][(l + 1) % 3].z - at[1][l].z) * (*along)[1] - at[0][k].z -
                                      (at[0][(k + 1) % 3].z - at[0][k].z) * (*along)[0];
                if (behind < 0.0) {
                    continue;
                }
                // The triangles on both sides of each, lowest first: the side is named by that one.
                std::array<std::array<uint32_t, 2>, 2> beside{{{none, none}, {none, none}}};
                for (std::size_t i = 0; i < 2; ++i) {
                    std::size_t found = 0;
                    for (const uint32_t triangle : around(i, i == 0 ? a0 : b0)) {
                        if (found < 2 && std::ranges::contains(m_connected[two.surfaces[i]].triangles[triangle], i == 0 ? a1 : b1)) {
                            beside[i][found++] = triangle;
                        }
                    }
                }
                const auto numberOf = [&](std::size_t i, uint32_t from, uint32_t to) {
                    const auto& its = m_connected[two.surfaces[i]].triangles[beside[i][0]];
                    for (uint32_t side = 0; side < 3; ++side) {
                        if ((its[side] == from && its[(side + 1) % 3] == to) || (its[side] == to && its[(side + 1) % 3] == from)) {
                            return beside[i][0] * 3 + side;
                        }
                    }
                    return none;
                };
                const uint32_t ofA = numberOf(0, a0, a1), ofB = numberOf(1, b0, b1);
                if (!isNew({ofSides | two.surfaces[0], ofA, two.surfaces[1], ofB})) {
                    continue;
                }
                toPass.deepest = std::max(toPass.deepest, behind);
                m_places.push_back({.pair = {.kind = NearPair::Kind::SideAndSide,
                                             .pressesApart = true,
                                             .surfaceA = two.surfaces[0],
                                             .surfaceB = two.surfaces[1],
                                             .particles = {a0, a1, b0, b1},
                                             .shares = {1.0 - (*along)[0], (*along)[0], 1.0 - (*along)[1], (*along)[1]},
                                             .featureA = ofA,
                                             .featureB = ofB,
                                             .fromBToA = way,
                                             .distance = -behind},
                                    .line = line});
                for (const uint32_t first : beside[0]) {
                    for (const uint32_t second : beside[1]) {
                        if (first != none && second != none) {
                            goOn(first, second);
                        }
                    }
                }
            }
        }
    }
    return toPass;
}

// The way the line went in the last call, by the particles it goes between: nothing where it is new.
Vec3 CrossedCloth::wayBeforeOf(uint32_t line) const {
    Vec3 sum;
    for (uint32_t i = m_firstCutOfLine[line]; i < m_firstCutOfLine[line + 1]; ++i) {
        const Two two = sidesOf(m_cuts[m_cutsByLine[i]]);
        for (std::size_t side = 0; side < 2; ++side) {
            for (const uint32_t particle : m_connected[two.surfaces[side]].triangles[two.triangles[side]]) {
                for (uint32_t m = m_firstMark[two.surfaces[side]][particle]; m != none; m = m_marks[m].next) {
                    sum = sum + m_linesBefore[m_marks[m].line].way * (m_marks[m].side == side ? 1.0 : -1.0);
                }
            }
        }
    }
    return unit(sum);
}

// Tried are the ways the cloth of each side faces along the line, the way between the middles of the two sides, and those in
// which the cloth at the line lies spread least, more and most. Forth or back is told by how much cloth would have to pass:
// what most of the cloth is beside is the right side. Of these ways the one that takes least is taken.
// O(1) times the cloth on the wrong side for each.
CrossedCloth::Way CrossedCloth::shortestWay(std::span<const ClothSurface> surfaces,
                                            uint32_t line,
                                            Vec3 wayBefore) {
    const auto cuts = std::span(m_cutsByLine).subspan(m_firstCutOfLine[line], m_firstCutOfLine[line + 1] - m_firstCutOfLine[line]);
    const auto cornersOf = [&](const Two& two, std::size_t side) {
        const auto& [a, b, c] = m_connected[two.surfaces[side]].triangles[two.triangles[side]];
        const std::span<const Vec3> at = surfaces[two.surfaces[side]].positions;
        return std::array{at[a], at[b], at[c]};
    };
    std::array<Vec3, 2> middles{}, faces{};
    std::array<double, 2> areas{};
    Vec3 middle;
    for (const uint32_t each : cuts) {
        const Two two = sidesOf(m_cuts[each]);
        middle = middle + m_cuts[each].middle * (1.0 / static_cast<double>(cuts.size()));
        for (std::size_t side = 0; side < 2; ++side) {
            const auto [a, b, c] = cornersOf(two, side);
            const Vec3 facing = cross(b - a, c - a);
            faces[side] = faces[side] + facing * (dot(facing, faces[side]) < 0.0 ? -1.0 : 1.0);
            areas[side] += length(facing);
            middles[side] = middles[side] + (a + b + c) * (length(facing) / 3.0);
        }
    }
    std::array<std::array<double, 3>, 3> spread{};
    for (const uint32_t each : cuts) {
        const Two two = sidesOf(m_cuts[each]);
        for (std::size_t side = 0; side < 2; ++side) {
            const auto corners = cornersOf(two, side);
            const double area = length(cross(corners[1] - corners[0], corners[2] - corners[0]));
            for (const Vec3 corner : corners) {
                const Vec3 off = corner - middle;
                const std::array<double, 3> along{off.x, off.y, off.z};
                for (std::size_t j = 0; j < 9; ++j) {
                    spread[j / 3][j % 3] += along[j / 3] * along[j % 3] * area;
                }
            }
        }
    }
    constexpr double endless = std::numeric_limits<double>::infinity();
    constexpr double muchLess = 0.5;
    const std::size_t placesBefore = m_places.size();
    const auto attempt = [&](Vec3 way, const AtMost& atMost) {
        const ToPass toPass = follow(surfaces, line, way, atMost);
        m_places.resize(placesBefore);
        return toPass;
    };
    Way best{.way = wayBefore, .takes = endless};
    if (dot(wayBefore, wayBefore) > 0.0) {
        best.takes = muchLess * attempt(wayBefore, {}).takes();
    }
    const auto axes = axesOf(spread);
    const Vec3 betweenMiddles = areas[0] > 0.0 && areas[1] > 0.0 ? middles[1] * (1.0 / areas[1]) - middles[0] * (1.0 / areas[0]) : Vec3{};
    for (Vec3 way : {faces[0], faces[1], betweenMiddles, axes[0], axes[1], axes[2]}) {
        way = unit(way);
        if (dot(way, way) == 0.0) {
            continue;
        }
        // A line that comes apart already goes on to the same side.
        const double alongBefore = dot(way, wayBefore);
        const auto take = [&](Vec3 goes, double takes) {
            if (takes < best.takes) {
                best.way = goes;
                best.takes = takes;
            }
        };
        if (alongBefore != 0.0) {
            const Vec3 goes = alongBefore < 0.0 ? way * -1.0 : way;
            if (const ToPass toPass = attempt(goes, {.takes = best.takes}); toPass.isAll) {
                take(goes, toPass.takes());
            }
            continue;
        }
        // The one of the two that is through with less is found with no more work than that one takes, a few times over: along
        // the other way all of a large cloth may have to pass.
        ToPass forth{.isAll = false}, back{.isAll = false};
        for (std::size_t seen = 64; !forth.isAll && !back.isAll && (forth.takes() <= best.takes || back.takes() <= best.takes); seen *= 4) {
            forth = attempt(way, {.trianglesSeen = seen});
            back = attempt(way * -1.0, {.trianglesSeen = seen});
        }
        if (forth.isAll && !back.isAll) {
            back = attempt(way * -1.0, {.onTheWrongSide = forth.onTheWrongSide()});
        } else if (back.isAll && !forth.isAll) {
            forth = attempt(way, {.onTheWrongSide = back.onTheWrongSide()});
        }
        if (back.isAll && (!forth.isAll || back.onTheWrongSide() < forth.onTheWrongSide())) {
            take(way * -1.0, back.takes());
        } else if (forth.isAll) {
            take(way, forth.takes());
        }
    }
    return best;
}

void CrossedCloth::mark(uint32_t surface,
                        uint32_t particle,
                        Mark as) {
    uint32_t& first = m_firstMark[surface][particle];
    for (uint32_t m = first; m != none; m = m_marks[m].next) {
        if (m_marks[m].line == as.line && m_marks[m].side == as.side) {
            return;
        }
    }
    as.next = first;
    first = static_cast<uint32_t>(m_marks.size());
    m_marks.push_back(as);
    m_marked.push_back({surface, particle});
}

void CrossedCloth::find(std::span<const ClothSurface> surfaces,
                        const NearCloth& near) {
    connect(surfaces);
    findCuts(surfaces, near);
    std::swap(m_lines, m_linesBefore);
    joinCuts();
    m_ways.clear();
    for (uint32_t line = 0; line < m_lines.size(); ++line) {
        m_ways.push_back({.way = wayBeforeOf(line), .takes = 0.0});
    }
    for (const auto& [surface, particle] : m_marked) {
        m_firstMark[surface][particle] = none;
    }
    m_marks.clear();
    m_marked.clear();
    m_places.clear();
    // The longest first. Where the cloth on the wrong side of a line ends at another line, that one comes apart with it, and
    // has no way of its own: two ways would hold each other.
    m_order.resize(m_lines.size());
    std::ranges::iota(m_order, 0U);
    std::ranges::sort(m_order, {}, [&](uint32_t line) { return std::pair{-m_lines[line].length, line}; });
    m_comesAlong.assign(m_lines.size(), 0);
    for (const uint32_t line : m_order) {
        if (m_comesAlong[line] != 0) {
            continue;
        }
        m_ways[line] = shortestWay(surfaces, line, m_ways[line].way);
        if (!std::isfinite(m_ways[line].takes)) {
            continue;
        }
        const std::size_t first = m_places.size();
        m_lines[line].takes = follow(surfaces, line, m_ways[line].way, {}).takes();
        m_lines[line].way = m_ways[line].way;
        m_lines[line].places = m_places.size() - first;
        for (const Cut& cut : m_cuts) {
            const auto& [s, t] = cut.two;
            if (cut.line != line && (wasSeen({s[0], t[0], s[1], t[1]}) || wasSeen({s[1], t[1], s[0], t[0]}))) {
                m_comesAlong[cut.line] = 1;
            }
        }
        for (std::size_t i = first; i < m_places.size(); ++i) {
            const NearPair& pair = m_places[i].pair;
            const bool aIsFirst = dot(pair.fromBToA, m_lines[line].way) > 0.0;
            for (std::size_t k = 0; k < pair.particlesOfA() + pair.particlesOfB(); ++k) {
                const bool ofA = k < pair.particlesOfA();
                mark(ofA ? pair.surfaceA : pair.surfaceB, pair.particles[k],
                     {.line = line, .side = static_cast<std::uint8_t>(ofA == aIsFirst ? 0 : 1)});
            }
        }
        for (uint32_t i = m_firstCutOfLine[line]; i < m_firstCutOfLine[line + 1]; ++i) {
            const Two two = sidesOf(m_cuts[m_cutsByLine[i]]);
            for (std::uint8_t side = 0; side < 2; ++side) {
                for (const uint32_t particle : m_connected[two.surfaces[side]].triangles[two.triangles[side]]) {
                    mark(two.surfaces[side], particle, {.line = line, .side = side});
                }
            }
        }
    }
}

bool CrossedCloth::pass(uint32_t surfaceA,
                        std::span<const uint32_t> particlesOfA,
                        uint32_t surfaceB,
                        std::span<const uint32_t> particlesOfB) const {
    for (const uint32_t a : particlesOfA) {
        for (uint32_t m = m_firstMark[surfaceA][a]; m != none; m = m_marks[m].next) {
            for (const uint32_t b : particlesOfB) {
                for (uint32_t n = m_firstMark[surfaceB][b]; n != none; n = m_marks[n].next) {
                    if (m_marks[m].line == m_marks[n].line && m_marks[m].side != m_marks[n].side) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

}  // namespace twintailor::cloth
