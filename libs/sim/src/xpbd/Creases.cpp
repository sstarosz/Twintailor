#include "Creases.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

#include "SubSteps.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double mostTurnPerPass = 0.1;  // radians: how far a crease turns its two sides in one correction, so that a fold closes over a few

// Over how many of its radii a round fold grows to its roundness from an end that is sewn: the seam presses
// the cloth flat there.
constexpr double roundGrowsOver = 8.0;
// Radians: a side that a round fold turns less than this is plain cloth.
constexpr double hardlyTurned = 0.02;

// A crease whose fold is round (PanelMesh::roundOf): the cloth turns about its line with a radius, over a band as wide as the turn
// is long on that circle, and not along the one line of particles. Each side of two triangles in the band
// turns its share: as far as its four particles are turned when the flat panel is rolled round the circle.
struct RoundFold {
    const CreaseLine* line = nullptr;
    Vec2 along{};         // the way the line runs on the flat panel
    double length = 0.0;
    double sharp = 0.0;   // cm: the radius of a fold pressed sharp, its two layers a layer apart
    double radius = 0.0;  // cm: its radius where nothing presses it
    bool sewnAtStart = false, sewnAtEnd = false;

    // Its radius `far` cm along the line.
    double radiusAt(double far) const {
        double grown = 1.0;
        if (sewnAtStart) grown = std::min(grown, far / (roundGrowsOver * radius));
        if (sewnAtEnd) grown = std::min(grown, (length - far) / (roundGrowsOver * radius));
        return sharp + (radius - sharp) * std::clamp(grown, 0.0, 1.0);
    }
    struct Turned {
        double turn = 0.0;  // radians, as a hinge's
        double off = 0.0;   // cm from the line to the middle of the side
    };
    // How far the side from `flat[0]` to `flat[1]` is turned, with the far corner `flat[2]` on its left and
    // `flat[3]` on its right; nothing where the fold does not reach it.
    std::optional<Turned> turned(const std::array<Vec2, 4>& flat) const {
        const Vec2 middle = (flat[0] + flat[1]) * 0.5;
        const double whole = line->angleAt(middle) * std::numbers::pi / 180.0;
        const double round = radiusAt(dot(along, middle - line->start));
        const double band = std::abs(whole) * round;
        bool reached = false;
        std::array<Vec3, 4> rolled{};
        for (std::size_t k = 0; k < 4; ++k) {
            const Vec2 from = flat[k] - line->start;
            const double across = cross(along, from), far = dot(along, from);
            reached = reached || (std::abs(across) < band / 2.0 && far > -1e-6 && far < length + 1e-6);
            // Round the circle within the band, straight on beyond it; towards the front for a turn that is positive.
            const double onIt = std::clamp(across, -band / 2.0, band / 2.0), angle = onIt / round, beyond = across - onIt;
            rolled[k] = {far, round * std::sin(angle) + beyond * std::cos(angle), std::copysign(round * (1.0 - std::cos(angle)) + beyond * std::sin(angle), whole)};
        }
        if (!reached) return std::nullopt;
        const Vec3 edge = rolled[1] - rolled[0];
        const Vec3 left = cross(edge, rolled[2] - rolled[0]), right = cross(rolled[0] - rolled[1], rolled[3] - rolled[1]);
        if (length3(edge) < 1e-12 || length3(left) < 1e-12 || length3(right) < 1e-12) return std::nullopt;
        const Vec3 leftFacing = normalized(left), rightFacing = normalized(right);
        const double turn = std::atan2(dot(cross(rightFacing, leftFacing), edge) / length3(edge), dot(rightFacing, leftFacing));
        if (std::abs(turn) < hardlyTurned) return std::nullopt;
        return Turned{turn, std::abs(cross(along, middle - line->start))};
    }
    static double length3(Vec3 v) { return twintailor::length(v); }
};

// The creases of a panel whose folds are round.
// `sewn` says for each of the panel's particles whether a stitch holds it.
std::vector<RoundFold> roundFoldsOf(const PanelMesh& panel, const std::vector<char>& sewn) {
    std::vector<RoundFold> folds;
    for (const CreaseLine& line : panel.creases) {
        const double length = twintailor::length(line.end - line.start);
        const double radius = panel.roundOf(line), sharp = panel.layerGap / 2.0;
        if (length < 1e-9 || radius <= 0.0) continue;
        // Whether the line ends on an edge that is sewn: the particle of the line nearest that end is on an
        // edge with a particle a stitch holds. A pleat is sewn so at its edge, its inner folds with it.
        const auto crease = static_cast<uint32_t>(&line - panel.creases.data());
        const auto sewnAt = [&](Vec2 end) {
            uint32_t nearest = none;
            for (const sim::Hinge& hinge : panel.hinges)
                for (const uint32_t k : {hinge.a, hinge.b})
                    if (hinge.crease == crease && k < panel.points.size() && (nearest == none || twintailor::length(panel.points[k] - end) < twintailor::length(panel.points[nearest] - end))) nearest = k;
            if (nearest == none || sewn.empty()) return false;
            for (const EdgeParticles& edge : panel.edges)
                if (std::ranges::contains(edge.points, nearest) && std::ranges::any_of(edge.points, [&](uint32_t k) { return k < sewn.size() && sewn[k] != 0; })) return true;
            return false;
        };
        folds.push_back({&line, (line.end - line.start) * (1.0 / length), length, sharp, radius, sewnAt(line.start), sewnAt(line.end)});
    }
    return folds;
}

// How far short of its whole turn a fold leans: folded, the two layers lie a layer apart and the fold between them, so
// each of its two triangles leans as far as its own far corner `stands` from the line.
double turnOf(double degrees, std::array<double, 2> stands, double gap) {
    const double whole = std::abs(radians(degrees));
    const double leans = std::atan2(gap / 2.0 * std::sin(whole / 2.0), std::max(stands[0], 1e-9)) + std::atan2(gap / 2.0 * std::sin(whole / 2.0), std::max(stands[1], 1e-9));
    return std::copysign(std::max(whole - leans, 0.0), degrees);
}

double standsFrom(Vec2 from, Vec2 to, Vec2 far) { return std::abs(cross(to - from, far - from)) / std::max(length(to - from), 1e-9); }

double stiffnessBetween(const FlatCloth& cut, std::span<const Stiffness> stiffness, std::uint32_t a, std::uint32_t b) {
    const std::uint32_t one = cut.panelOf[a], other = cut.panelOf[b];
    return one == other ? stiffness[one].along(cut.flat[b] - cut.flat[a]) : acrossSeam(stiffness[one], stiffness[other]);
}

// How much a hinge of cloth this stiff gives, held as firmly as `hold` says.
double hingeGives(double bend, double stiffness, double hold, double h) { return foldsBy(bend, stiffness) / (4.0 * h * h) * (1.0 - hold) / std::max(hold, 1e-3); }

// How far two stitches next to each other are shut: wholly within `joinedWithin`, less and less up to twice that, so
// that what depends on it does not come and go as a stitch gives a little.
double shutAt(std::span<const Vec3> at, const std::array<std::uint32_t, 4>& sewn) {
    const double open = std::max(length(at[sewn[0]] - at[sewn[1]]), length(at[sewn[2]] - at[sewn[3]]));
    return std::clamp(2.0 - open / joinedWithin, 0.0, 1.0);
}

// The particles a stitch holds, by panel and point: 1 for those. A panel with none has an empty list.
std::vector<std::vector<char>> sewnOf(const ClothMesh& mesh) {
    std::vector<std::vector<char>> sewn(mesh.panels.size());
    for (const Stitch& stitch : mesh.stitches)
        for (const auto& [panel, point] : {std::pair{stitch.panelA, stitch.pointA}, std::pair{stitch.panelB, stitch.pointB}}) {
            if (panel >= mesh.panels.size() || point >= mesh.panels[panel].points.size()) continue;
            if (sewn[panel].empty()) sewn[panel].assign(mesh.panels[panel].points.size(), 0);
            sewn[panel][point] = 1;
        }
    return sewn;
}

// How a side of two triangles is turned, and how firmly.
struct Turn {
    double radians = 0.0, hold = 0.0;
    bool beside = false;
};
std::optional<Turn> turnAt(const PanelMesh& panel, std::span<const RoundFold> roundFolds, const CreaseLine* crease, const SharedSide& side) {
    const Vec2 from = panel.points[side.one.from], to = panel.points[side.one.to], left = panel.points[side.one.far], right = panel.points[side.other.far];
    const Vec2 middle = (from + to) * 0.5;
    // A round fold turns every side it reaches, the one nearest its line the most.
    const RoundFold* nearest = nullptr;
    RoundFold::Turned by{};
    for (const RoundFold& fold : roundFolds)
        if (const auto turned = fold.turned({from, to, left, right}); turned && (!nearest || turned->off < by.off)) nearest = &fold, by = *turned;
    if (nearest && nearest->line->holdAt(middle) > 0.0) return Turn{by.turn, nearest->line->holdAt(middle), crease == nullptr};
    if (crease && crease->holdAt(middle) > 0.0)
        return Turn{turnOf(crease->angleAt(middle), {standsFrom(from, to, left), standsFrom(from, to, right)}, panel.layerGap), crease->holdAt(middle)};
    return std::nullopt;
}

} // namespace

Creased creasesOf(const ClothMesh& mesh, const FlatCloth& cut, std::span<const Stiffness> stiffness, std::span<const Sides> sides, double bend, double h, int substeps) {
    Creased made{.creases = {}, .plain = std::vector<std::vector<SharedSide>>(mesh.panels.size())};
    // A crease turns its sides no faster with more sub-steps a step. A hinge that gives is held back by that already;
    // one held all the way, which does not give, is held back by this.
    made.creases.mostTurn_ = mostTurnPerPass * fewestSubSteps / substeps;
    const std::vector<std::vector<char>> sewn = sewnOf(mesh);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (!cut.has(p)) continue;
        const PanelMesh& panel = mesh.panels[p];
        const std::uint32_t first = cut.firstOf[p];
        const std::vector<RoundFold> roundFolds = roundFoldsOf(panel, sewn[p]);
        std::map<std::pair<std::uint32_t, std::uint32_t>, const CreaseLine*> creaseAt;
        for (const sim::Hinge& hinge : panel.hinges) creaseAt.emplace(std::minmax(hinge.a, hinge.b), &panel.creases[hinge.crease]);
        for (const SharedSide& side : sides[p].shared) {
            const auto crease = creaseAt.find(std::minmax(side.one.from, side.one.to));
            const std::optional<Turn> turn = turnAt(panel, roundFolds, crease == creaseAt.end() ? nullptr : crease->second, side);
            if (!turn) {
                made.plain[p].push_back(side);
                continue;
            }
            const double bends = stiffness[p].along(panel.points[side.other.far] - panel.points[side.one.far]);
            made.creases.hinges_.add(p, {first + side.one.from, first + side.one.to, first + side.one.far, first + side.other.far, turn->radians, hingeGives(bend, bends, turn->hold, h), turn->beside});
        }
    }
    made.creases.addSeams(mesh, cut, stiffness, sides, bend, h);
    return made;
}

// A seam folds the cloth where two neighbours on one side's outline are sewn to two neighbours on the other's: the
// triangle on each side of the seam is turned as a crease's two are. Where its fold fades out (CreaseLine::fadesBelow)
// the cloth is flattened instead, as much as it has faded.
void Creases::addSeams(const ClothMesh& mesh, const FlatCloth& cut, std::span<const Stiffness> stiffness, std::span<const Sides> sides, double bend, double h) {
    // By the two ends of each side, the lower first.
    std::map<std::pair<std::uint32_t, std::uint32_t>, Side> outline;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cut.has(p))
            for (const Side& side : sides[p].outline) {
                const std::uint32_t first = cut.firstOf[p], from = first + side.from, to = first + side.to;
                outline.emplace(std::minmax(from, to), Side{from, to, first + side.far});
            }
    struct SewnTo {
        std::uint32_t particle;
        double fold, hold;
    };
    std::map<std::uint32_t, std::vector<SewnTo>> sewnTo;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> lieOnEachOther;  // the particles a stitch lays one on the other, the lower first
    for (const Stitch& stitch : mesh.stitches) {
        if (!cut.has(stitch.panelA) || !cut.has(stitch.panelB) || stitch.under != 0.0) continue;
        const std::uint32_t one = cut.firstOf[stitch.panelA] + stitch.pointA, other = cut.firstOf[stitch.panelB] + stitch.pointB;
        lieOnEachOther.emplace_back(std::min(one, other), std::max(one, other));
        if (stitch.fold == 0.0 && stitch.hold > 0.0) continue;  // a seam with no fold: it folds as the cloth pleases
        // Start to start the two fronts face opposite ways: the seam folds towards the front of its first side,
        // whose triangle the hinge is read from.
        sewnTo[one].push_back({other, stitch.fold, stitch.hold});
    }
    std::ranges::sort(lieOnEachOther);
    const std::vector<Vec2>& flat = cut.flat;
    const auto stands = [&](const Side& side) { return standsFrom(flat[side.from], flat[side.to], flat[side.far]); };
    // How far along the side from `start` its far corner is.
    const auto farAlong = [&](const Side& side, std::uint32_t start) {
        const Vec2 way = flat[side.from == start ? side.to : side.from] - flat[start];
        return dot(flat[side.far] - flat[start], way) / std::max(length(way), 1e-9);
    };
    const auto sewSides = [&](const Side& side, const SewnTo& from, const SewnTo& to) {
        const auto found = outline.find(std::minmax(from.particle, to.particle));
        if (found == outline.end()) return;
        const Side& other = found->second;
        const std::array<std::uint32_t, 2> panels{cut.panelOf[side.far], cut.panelOf[other.far]};
        const double bends = stiffnessBetween(cut, stiffness, side.far, other.far);
        if (const double faded = 1.0 - std::min(std::abs(from.fold) / CreaseLine::fadesBelow, 1.0); faded > 0.0) {
            // As far apart as the two far corners are with both triangles flat, the seam's side between them.
            const double along = farAlong(side, side.from) - farAlong(other, from.particle), across = stands(side) + stands(other);
            const BendAsCut bent = bendOf({side.from, side.to, side.far, other.far}, {flat[side.from], flat[side.to], flat[side.far]}, {flat[from.particle], flat[to.particle], flat[other.far]}, bends);
            faded_.push_back({bent.bend, bent.fabric, {side.far, other.far, std::sqrt(along * along + across * across)}, foldsBy(bend, bends), {side.from, from.particle, side.to, to.particle}, panels, faded});
        }
        if (from.fold == 0.0 || from.hold <= 0.0) return;
        // Its two far corners stitched to each other lie on each other: there the fold leans nothing.
        const bool stitchedShut = std::ranges::binary_search(lieOnEachOther, std::pair{std::min(side.far, other.far), std::max(side.far, other.far)});
        const double turn = turnOf(from.fold, {stands(side), stands(other)}, stitchedShut ? 0.0 : mesh.panels[cut.panelOf[side.from]].layerGap);
        seamHinges_.push_back({{side.from, side.to, side.far, other.far, turn, hingeGives(bend, bends, from.hold, h)}, from.particle, to.particle, panels});
    };
    for (const auto& [ends, side] : outline) {
        const auto from = sewnTo.find(side.from), to = sewnTo.find(side.to);
        if (from == sewnTo.end() || to == sewnTo.end()) continue;
        for (const SewnTo& sewnFrom : from->second)
            for (const SewnTo& sewnEnd : to->second) sewSides(side, sewnFrom, sewnEnd);
    }
}

void Creases::shareOut(std::span<const double> lightness, double h) {
    for (Faded& one : faded_) {
        xpbd::shareOut(one.farCorners, one.gives, lightness, h);
        xpbd::shareOut(one.bend, one.fabric, lightness, h);
    }
}

std::vector<char> Creases::onACrease(std::size_t particles) const {
    std::vector<char> on(particles, 0);
    for (const Hinge& hinge : hinges_.all())
        if (!hinge.beside) on[hinge.a] = on[hinge.b] = 1;
    return on;
}

// The angle between the two triangles is worked out from where the four particles are, and the four are moved along
// its gradient, the lighter further, by as much as the hinge gives.
std::optional<std::array<Vec3, 4>> Creases::push(const Hinge& hinge, const std::array<double, 4>& light, double shut, std::span<const Vec3> at) const {
    const Vec3 p1 = at[hinge.a], p2 = at[hinge.b], p3 = at[hinge.left], p4 = at[hinge.right];
    const Vec3 edge = p2 - p1;
    const double along = length(edge);
    if (along < 1e-9) return std::nullopt;
    const Vec3 left = cross(edge, p3 - p1), right = cross(p1 - p2, p4 - p2);  // each triangle's normal, as long as twice its area
    const double leftSquared = dot(left, left), rightSquared = dot(right, right);
    if (leftSquared < 1e-12 || rightSquared < 1e-12) return std::nullopt;
    const Vec3 leftFacing = left * (1.0 / std::sqrt(leftSquared)), rightFacing = right * (1.0 / std::sqrt(rightSquared));
    double turned = std::atan2(dot(cross(rightFacing, leftFacing), edge) / along, dot(rightFacing, leftFacing));
    // Which way round to the target: from flat the short way is the way the crease turns, even for a half turn.
    if (hinge.turn > 0.0 && turned < -std::numbers::pi / 2.0) turned += 2.0 * std::numbers::pi;
    if (hinge.turn < 0.0 && turned > std::numbers::pi / 2.0) turned -= 2.0 * std::numbers::pi;
    const double wrong = std::clamp(turned - hinge.turn, -mostTurnPerPass, mostTurnPerPass) * shut;
    // How each particle moves the angle: the far corners by one over their height over the side, along their
    // triangle's normal; the ends of the side by what keeps the sum of forces and of turns nothing.
    const Vec3 g3 = left * (along / leftSquared), g4 = right * (along / rightSquared);
    const double u3 = dot(p3 - p1, edge) / (along * along), u4 = dot(p4 - p1, edge) / (along * along);
    const std::array<Vec3, 4> push{g3 * (u3 - 1.0) + g4 * (u4 - 1.0), g3 * -u3 + g4 * -u4, g3, g4};
    double whole = hinge.gives;
    for (std::size_t k = 0; k < 4; ++k) whole += light[k] * dot(push[k], push[k]);
    if (whole <= hinge.gives || whole < 1e-12) return std::nullopt;
    double by = -wrong / whole;
    const double turns = std::abs(wrong * ((whole - hinge.gives) / whole));
    if (turns > mostTurn_) by *= mostTurn_ / turns;
    return std::array<Vec3, 4>{push[0] * (by * light[0]), push[1] * (by * light[1]), push[2] * (by * light[2]), push[3] * (by * light[3])};
}

void Creases::turn(std::size_t panel, std::span<const double> lightness, std::span<Vec3> at) const {
    for (const Hinge& hinge : hinges_.of(panel)) {
        const std::array<std::uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        if (const auto moves = push(hinge, {lightness[who[0]], lightness[who[1]], lightness[who[2]], lightness[who[3]]}, 1.0, at))
            for (std::size_t k = 0; k < 4; ++k) at[who[k]] = at[who[k]] + (*moves)[k];
    }
}

void Creases::turnSeams(std::span<const double> lightness, std::span<const char> leftOut, std::span<Vec3> at) const {
    // The particles sewn to the side's two go with them, as one: the seam's threads have nothing to draw
    // back, and the fold turns the cloth round nothing, as the four alone would.
    const auto together = [&](std::uint32_t one, std::uint32_t sewn) {
        const double light = lightness[one], other = lightness[sewn];
        return light > 0.0 && other > 0.0 ? light * other / (light + other) : 0.0;
    };
    for (const SeamHinge& seam : seamHinges_) {
        if (leftOut[seam.panels[0]] || leftOut[seam.panels[1]]) continue;
        const Hinge& hinge = seam.hinge;
        const double shut = shutAt(at, {hinge.a, seam.sewnA, hinge.b, seam.sewnB});
        if (shut <= 0.0) continue;
        const auto moves = push(hinge, {together(hinge.a, seam.sewnA), together(hinge.b, seam.sewnB), lightness[hinge.left], lightness[hinge.right]}, shut, at);
        if (!moves) continue;
        const std::array<std::uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        for (std::size_t k = 0; k < 4; ++k) at[who[k]] = at[who[k]] + (*moves)[k];
        at[seam.sewnA] = at[seam.sewnA] + (*moves)[0];
        at[seam.sewnB] = at[seam.sewnB] + (*moves)[1];
    }
}

void Creases::flattenSeams(std::span<const char> leftOut, std::span<Vec3> at) const {
    for (const Faded& one : faded_) {
        if (leftOut[one.panels[0]] || leftOut[one.panels[1]]) continue;
        const double shut = shutAt(at, one.sewn);
        if (shut <= 0.0) continue;
        const Bend& bend = one.bend;
        Vec3 off{};
        for (std::size_t n = 0; n < 4; ++n) off = off + at[bend.particles[n]] * bend.curve[n];
        for (std::size_t n = 0; n < 4; ++n) at[bend.particles[n]] = at[bend.particles[n]] - off * (bend.share[n] * shut * one.faded);
        const Link& link = one.farCorners;
        const Vec3 between = at[link.b] - at[link.a];
        const double apart = length(between);
        if (apart < 1e-9) continue;
        const double over = (1.0 - link.rest / apart) * shut * one.faded;
        at[link.a] = at[link.a] + between * (over * link.shareA);
        at[link.b] = at[link.b] - between * (over * link.shareB);
    }
}

} // namespace twintailor::sim::xpbd
