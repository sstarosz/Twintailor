#include "Solver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

#include "../Spread.h"
#include "SubSteps.h"
#include "twintailor/sim/Body.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double gravity = 981.0;         // cm per second squared
constexpr double seamSpeed = 40.0;        // cm per second: how fast a stitch's thread is drawn in
constexpr double heldWhileSewing = 0.03;  // how much of its weight cloth feels while its seams are closing

// Times one panel's parts of the work.
class Laps {
public:
    explicit Laps(PartTimes& times) : times_(&times) {}
    void lap(StepPart part) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        (*times_)[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(now - std::exchange(last_, now)).count();
    }

private:
    PartTimes* times_;
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

double finestOf(const ClothMesh& mesh, const FlatCloth& cut) {
    double finest = defaultParticleDistance;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cut.has(p)) finest = std::min(finest, mesh.panels[p].particleDistance);
    return finest;
}

double thickestOf(const ClothMesh& mesh, const FlatCloth& cut) {
    double thickest = 0.0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cut.has(p)) thickest = std::max(thickest, mesh.panels[p].thickness);
    return thickest;
}

// A particle weighs a third of each triangle it is a corner of.
std::vector<double> lightnessOf(const ClothMesh& mesh, const FlatCloth& cut) {
    std::vector<double> mass(cut.size(), 0.0);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (!cut.has(p)) continue;
        const PanelMesh& panel = mesh.panels[p];
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            for (const uint32_t corner : t) mass[cut.firstOf[p] + corner] += area * (panel.weight / 10000.0) / 3.0;  // g/m2 to g/cm2
        }
    }
    for (double& m : mass) m = m > 0.0 ? 1.0 / m : 0.0;
    return mass;
}

} // namespace

struct Solver::Parts {
    const ClothMesh& mesh;
    const Drape& given;
    Behaviour behaviour;
    FlatCloth cut{mesh, given.at};
    int substeps = subStepsFor(finestOf(mesh, cut));
    double h = stepSeconds / substeps;
    double thickness = thickestOf(mesh, cut);
    std::vector<Vec3> at;
    Lengths lengths{behaviour.stretch};
    Bends bends{behaviour.bend};
    Creases creases;

    Parts(const ClothMesh& of, const Drape& from, Behaviour like) : mesh(of), given(from), behaviour(like) {
        std::vector<Sides> sides;
        std::vector<Stiffness> stiffness;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            stiffness.emplace_back(mesh.panels[p]);
            sides.push_back(cut.has(p) ? sidesOf(mesh.panels[p].triangles) : Sides{});
            if (cut.has(p)) at.insert(at.end(), given.at[p].begin(), given.at[p].end());
        }
        Creased creased = creasesOf(mesh, cut, stiffness, sides, behaviour.bend, h, substeps);
        creases = std::move(creased.creases);
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            if (!cut.has(p)) continue;
            lengths.add(p, mesh.panels[p], cut.firstOf[p], sides[p].all);
            for (const SharedSide& side : creased.plain[p]) bends.add(p, mesh.panels[p], stiffness[p], cut.firstOf[p], side);
        }
    }
};

Solver::Solver(const ClothMesh& mesh, const Drape& given, Behaviour behaviour) : Solver(Parts(mesh, given, behaviour)) {}

Solver::Solver(Parts&& parts)
    : behaviour_(parts.behaviour), cut_(std::move(parts.cut)), substeps_(parts.substeps), h_(parts.h), time_(parts.given.time), out_(parts.mesh.panels.size(), 0),
      draped_(parts.mesh.panels.size(), 0), put_(parts.given.put), positions_(parts.mesh.panels.size()), at_(std::move(parts.at)), speed_(at_.size()), before_(at_), stepFrom_(at_),
      pushedApart_(at_.size()), lightness_(lightnessOf(parts.mesh, cut_)), own_(lightness_), friction_(at_.size()), lengths_(std::move(parts.lengths)), bends_(std::move(parts.bends)),
      creases_(std::move(parts.creases)), stitches_(parts.mesh, cut_, parts.thickness, layersApart(parts.thickness), creases_.onACrease(at_.size()), at_),
      contact_(parts.mesh, cut_, layersApart(parts.thickness)), onBody_(std::max(behaviour_.fromBody, parts.thickness / 2.0), at_.size()) {
    put_.resize(parts.mesh.panels.size(), Put::Arranged);
    for (std::size_t p = 0; p < parts.mesh.panels.size(); ++p) {
        if (!cut_.has(p)) continue;
        const Particles of = cut_.of(p);
        positions_[p] = parts.given.at[p];
        std::fill(friction_.begin() + static_cast<std::ptrdiff_t>(of.first), friction_.begin() + static_cast<std::ptrdiff_t>(of.last), parts.mesh.panels[p].friction);
        if (p < parts.given.speed.size() && parts.given.speed[p].size() == positions_[p].size()) std::ranges::copy(parts.given.speed[p], speed_.begin() + static_cast<std::ptrdiff_t>(of.first));
    }
    for (const uint32_t panel : parts.given.draped)
        if (cut_.has(panel)) draped_[panel] = 1;
    shareOut();
    if (stitches_.checkSewing(at_, time_)) drapeAll();
}

void Solver::shareOut() {
    lengths_.shareOut(lightness_, h_);
    bends_.shareOut(lightness_, h_);
    creases_.shareOut(lightness_, h_);
}

void Solver::show() {
    for (std::size_t p = 0; p < positions_.size(); ++p)
        if (cut_.has(p)) std::copy_n(at_.begin() + cut_.firstOf[p], positions_[p].size(), positions_[p].begin());
}

void Solver::leaveOut(const std::vector<uint32_t>& panels) {
    std::vector<char> out(out_.size(), 0);
    for (const uint32_t panel : panels)
        if (panel < out.size()) out[panel] = 1;
    if (out == out_) return;
    if (hand_ && out[cut_.panelOf[hand_->particle]]) letGo();
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const uint32_t panel = cut_.panelOf[i];
        if (out[panel] == out_[panel]) continue;
        lightness_[i] = out[panel] ? 0.0 : own_[i];
        speed_[i] = {};
    }
    out_ = std::move(out);
    shareOut();
    contact_.searchAnew();
    stitches_.leaveOut(out_, cut_, at_);
    if (!sewing()) drapeAll();
}

std::optional<uint32_t> Solver::particleAt(uint32_t panel, uint32_t point) const {
    if (!cut_.has(panel) || point >= positions_[panel].size()) return std::nullopt;
    return cut_.firstOf[panel] + point;
}

void Solver::hold(uint32_t panel, uint32_t point, Vec3 to) {
    constexpr double reachOfAHand = 4.0;  // cm along the cloth, and across its seams
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || out_[panel] || !std::isfinite(to.x) || !std::isfinite(to.y) || !std::isfinite(to.z)) return;
    if (hand_ && hand_->particle == *particle) {
        hand_->to = to;
        return;
    }
    letGo();
    hand_ = Hand{*particle, lightness_[*particle], to, std::vector<char>(at_.size(), 0)};
    lightness_[*particle] = 0.0;  // the hand moves it; the cloth does not
    shareOut();
    std::vector<double> along(at_.size(), std::numeric_limits<double>::infinity());
    along[*particle] = 0.0;
    for (bool nearer = true; nearer;) {
        nearer = false;
        const auto reach = [&](uint32_t a, uint32_t b, double far) {
            if (along[a] + far < along[b] && along[a] + far <= reachOfAHand) along[b] = along[a] + far, nearer = true;
            if (along[b] + far < along[a] && along[b] + far <= reachOfAHand) along[a] = along[b] + far, nearer = true;
        };
        for (const Link& side : lengths_.sides()) reach(side.a, side.b, side.rest);
        for (const Thread& thread : stitches_.threads())
            if (thread.holds) reach(thread.a, thread.b, 0.0);
    }
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (along[i] <= reachOfAHand) hand_->under[i] = 1;
}

void Solver::letGo() {
    if (!hand_) return;
    lightness_[hand_->particle] = hand_->lightness;
    hand_.reset();
    shareOut();
    contact_.letGo();
}

void Solver::pin(uint32_t panel, uint32_t point) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle) return;
    if (hand_ && hand_->particle == *particle) letGo();
    own_[*particle] = lightness_[*particle] = 0.0;
    shareOut();
}

std::vector<uint32_t> Solver::draped() const {
    std::vector<uint32_t> panels;
    for (uint32_t p = 0; p < draped_.size(); ++p)
        if (draped_[p] != 0) panels.push_back(p);
    return panels;
}

std::span<const Vec3> Solver::speeds(std::size_t panel) const {
    if (!cut_.has(panel)) return {};
    return std::span(speed_).subspan(cut_.firstOf[panel], positions_[panel].size());
}

bool Solver::sound() const {
    return std::ranges::all_of(at_, [](const Vec3& at) { return std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z); });
}

void Solver::carry(std::size_t panel, const Motion& motion) {
    put_[panel] = Put::Carried;
    if (!cut_.has(panel)) return;
    const Particles of = cut_.of(panel);
    for (std::size_t i = of.first; i < of.last; ++i) {
        at_[i] = motion(at_[i]);
        speed_[i] = motion.turned(speed_[i]);
    }
}

void Solver::drawSeamsInAgain(double within) {
    show();
    stitches_.drawInAgain(at_);
    keepClosedSeams(within);
}

void Solver::keepClosedSeams(double within) {
    if (stitches_.keepClosed(within, at_, time_)) drapeAll();
}

void Solver::countAsSewn() {
    stitches_.countAsSewn(at_);
    drapeAll();
}

void Solver::drapeAll() {
    for (std::size_t p = 0; p < draped_.size(); ++p)
        if (out_[p] == 0 && cut_.has(p)) draped_[p] = 1;
}

//----------------------------------------------------------------------------
// The step.

template <class Work>
void Solver::onEachPanel(StepClock& clock, const Work& work) {
    constexpr std::size_t few = 512;  // particles: their work is done sooner than other threads join it
    std::vector<PartTimes> times(cut_.panels.size());
    const auto one = [&](std::size_t n) {
        Laps laps(times[n]);
        work(std::size_t{cut_.panels[n]}, laps);
    };
    if (at_.size() < few)
        for (std::size_t n = 0; n < times.size(); ++n) one(n);
    else spread(times.size(), one, WhenBusy::WorkAlone);
    clock.lapShared(times);
}

void Solver::step(const Body& body, Watched watch) {
    StepClock clock;
    watching_.assign(watch == Watched::Nothing ? 0 : at_.size(), 0.0F);
    liftPlacedPanels(body.floor);
    const double fastest = start(body);
    clock.lap(StepPart::Start);
    for (int sub = 0; sub < substeps_; ++sub) subStep(sub, fastest, watch, clock);
    finish(watch);
    clock.lap(StepPart::Seams);
    lastStep_.milliseconds = clock.times();
}

// A panel put under the floor goes up, as a whole and at rest, to stand on it. Seams it was lifted away from are drawn
// closed again.
void Solver::liftPlacedPanels(double floor) {
    bool lifted = false;
    for (const uint32_t p : cut_.panels) {
        if (put_[p] == Put::No || out_[p] != 0) continue;
        const Particles of = cut_.of(p);
        double lowest = std::numeric_limits<double>::infinity();
        bool free = true;  // none of it is pinned or held
        for (std::size_t i = of.first; i < of.last; ++i) {
            lowest = std::min(lowest, at_[i].y);
            free = free && lightness_[i] > 0.0;
        }
        if (!free || lowest >= floor) continue;
        const double up = floor + onBody_.distance() - lowest;
        for (std::size_t i = of.first; i < of.last; ++i) {
            at_[i].y += up;
            speed_[i] = {};
        }
        lifted = true;
    }
    if (lifted) stitches_.drawInMovedApart(at_);
}

double Solver::start(const Body& body) {
    double fastest = 0.0;
    for (const Vec3& v : speed_) fastest = std::max(fastest, dot(v, v));
    fastest = std::sqrt(fastest);
    // Room for what gravity and the seams can add to the speed the cloth has.
    const double reach = onBody_.distance() + 0.2 + 1.5 * stepSeconds * (fastest + gravity * stepSeconds + seamSpeed);
    std::vector<char> carried(put_.size());
    for (std::size_t p = 0; p < put_.size(); ++p) {
        carried[p] = put_[p] == Put::Carried ? 1 : 0;
        if (out_[p] == 0) put_[p] = Put::No;  // one left out stays as it was put, until it takes part
    }
    onBody_.start(body, reach, cut_, carried, lightness_, at_);
    stepFrom_ = at_;
    return fastest;
}

void Solver::subStep(int which, double fastest, Watched watch, StepClock& clock) {
    constexpr int roomEvery = 3;  // sub-steps between two measurings of how near the cloth is
    if (which % roomEvery == 0 && behaviour_.collidesWithItself) lookForCloth(fastest, clock);
    const auto keepLengths = [&](std::size_t panel) { lengths_.keep(panel, !sewing() || draped_[panel] != 0, at_); };
    // Where seams flatten the cloth, they come before every crease.
    const bool creasesLast = creases_.flattensSeams();

    // Bending before all: it can squeeze triangles, and the lengths put that right in both passes.
    onEachPanel(clock, [&](std::size_t panel, Laps& laps) {
        moveFreely(panel);
        laps.lap(StepPart::Move);
        bends_.flatten(panel, at_);
        laps.lap(StepPart::Bends);
        keepLengths(panel);
        laps.lap(StepPart::Edges);
        bends_.keepFarCornersApart(panel, at_);
        if (!creasesLast) creases_.turn(panel, lightness_, at_);
        laps.lap(StepPart::Folds);
    });
    creases_.flattenSeams(out_, at_);
    if (creasesLast)
        for (const uint32_t panel : cut_.panels) creases_.turn(panel, lightness_, at_);
    creases_.turnSeams(lightness_, out_, at_);
    clock.lap(StepPart::Folds);

    // Twice over: the stitches, and what they asked for is not followed through cloth; then the body and the floor,
    // which always win.
    const auto keepClothApart = [&] {
        clock.lap(StepPart::Stitches);
        if (behaviour_.collidesWithItself) {
            contact_.keepInRoom(at_);
            contact_.pushApart(hand(), lightness_, friction_, before_, at_, pushedApart_);
        }
        clock.lap(StepPart::ClothApart);
    };
    stitches_.findFronts(at_);
    stitches_.drawIn(seamSpeed * h_);
    stitches_.pull(lightness_, at_);
    stitches_.keepLayersInOrder(which == 0, lightness_, speed_, at_);
    keepClothApart();
    onEachPanel(clock, [&](std::size_t panel, Laps& laps) {
        onBody_.rest(cut_.of(panel), lightness_, stepFrom_, at_, contact_);
        laps.lap(StepPart::Body);
        keepLengths(panel);
        laps.lap(StepPart::Edges);
    });
    stitches_.pull(lightness_, at_);
    keepClothApart();
    onEachPanel(clock, [&](std::size_t panel, Laps& laps) {
        const Particles of = cut_.of(panel);
        onBody_.rest(of, lightness_, stepFrom_, at_, contact_);
        // Friction holds back once, after everything else: between the corrections it would undo what the stitches and
        // lengths asked for, they would redo it, and the two together pushed a garment round the body. It holds back as
        // much as it would after each of the two passes: cloth at rest on a leg stays. While seams close it holds only
        // draped cloth: a seam pulling cloth along the body would be held open by it.
        if (!sewing() || draped_[panel] != 0) onBody_.holdBack(of, 2.0, friction_, before_, at_);
        laps.lap(StepPart::Body);
        keepSpeed(panel, watch);
        // Cloth being sewn keeps its speed: slowed, its seams would close later.
        if (!sewing()) bends_.slow(panel, of, at_, speed_);
        laps.lap(StepPart::Speed);
    });
    if (sewing()) keepFromTurning();
    clock.lap(StepPart::Speed);
}

void Solver::lookForCloth(double fastest, StepClock& clock) {
    contact_.search(std::min(2.4 * fastest * stepSeconds, 0.6), at_, cut_, out_, stitches_.threads());
    clock.lap(StepPart::Search);
    contact_.untangle(sewing(), hand(), lightness_, at_);
    clock.lap(StepPart::Untangle);
    contact_.findRoom(sewing(), hand(), at_);
    clock.lap(StepPart::Search);
}

void Solver::moveFreely(std::size_t panel) {
    constexpr double leadSpeed = 300.0;  // cm per second: how fast a held particle follows the hand
    const Particles of = cut_.of(panel);
    onBody_.startSubStep(of);
    // While stitches are being drawn closed the cloth is as good as held in place, so that the pieces meet where they
    // were arranged instead of falling to the floor first. Draped cloth keeps its weight.
    const double weight = gravity * (sewing() && draped_[panel] == 0 ? heldWhileSewing : 1.0);
    for (std::size_t i = of.first; i < of.last; ++i) {
        pushedApart_[i] = {};
        before_[i] = at_[i];
        if (lightness_[i] == 0.0) continue;
        speed_[i].y -= weight * h_;
        at_[i] = at_[i] + speed_[i] * h_;
    }
    if (!hand_ || cut_.panelOf[hand_->particle] != panel) return;
    Vec3& at = at_[hand_->particle];
    const Vec3 left = hand_->to - at;
    const double far = length(left), most = leadSpeed * h_;
    at = far > most ? at + left * (most / far) : hand_->to;
}

void Solver::keepSpeed(std::size_t panel, Watched watch) {
    constexpr double topSpeed = 600.0;  // cm per second
    const Particles of = cut_.of(panel);
    const double keep = std::max(0.0, 1.0 - behaviour_.airDrag * h_);
    const std::span<const char> tangled = contact_.tangled();
    for (std::size_t i = of.first; i < of.last; ++i) {
        if (watch == Watched::PushedOutOfBody) watching_[i] += static_cast<float>(onBody_.pressed(i));
        if (lightness_[i] == 0.0) {
            speed_[i] = {};
            continue;
        }
        if (watch == Watched::PushedOffCloth) watching_[i] += static_cast<float>(length(pushedApart_[i]));
        speed_[i] = (at_[i] - before_[i]) * (keep / h_);
        // Cloth pushed off cloth keeps none of that push as speed away from it (an inelastic contact): where a stitch
        // or a fold holds it against other cloth, the two would else push each other to and fro for good. Nor does
        // cloth that goes through cloth, pushed about by what holds it there. While seams are drawn shut both keep
        // their speed: slowed, the cloth would be left behind by its seam.
        if (!sewing()) {
            const Vec3 pushed = pushedApart_[i];
            const double far = length(pushed);
            if (far > 1e-12) {
                const Vec3 way = pushed * (1.0 / far);
                const double outward = dot(speed_[i], way);
                if (outward > 0.0) speed_[i] = speed_[i] - way * std::min(outward, far * keep / h_);
            }
            if (tangled[i]) speed_[i] = {};
        }
        const double fast = length(speed_[i]);
        if (fast > topSpeed) speed_[i] = speed_[i] * (topSpeed / fast);
    }
}

// While seams are drawn shut the body's friction does not hold the cloth, and a garment that the closing
// seams set turning round the body would go on turning until they are shut: a skirt ends with its side seam
// towards the back. Cloth that is being sewn keeps no turn as a whole round its upright axis: each garment,
// the panels its seams join, about the upright line through its middle.
void Solver::keepFromTurning() {
    // Of the turn, taken away each of the 30 sub-steps of cloth at the default distance: a quarter of it is gone in
    // a step. More disturbs how other garments are sewn (at 5% a seam of the trousers ends on the wrong side of a
    // leg). Finer cloth, with more sub-steps, loses less in each, and as much in a step.
    constexpr double partOfTheTurn = 0.01;
    const double part = substeps_ == fewestSubSteps ? partOfTheTurn : 1.0 - std::pow(1.0 - partOfTheTurn, static_cast<double>(fewestSubSteps) / substeps_);
    std::vector<uint32_t> garmentOf(cut_.firstOf.size());  // of each panel, the first of the panels that seams join it to
    std::ranges::iota(garmentOf, uint32_t{0});
    const auto first = [&](uint32_t panel) {
        while (garmentOf[panel] != panel) panel = garmentOf[panel] = garmentOf[garmentOf[panel]];
        return panel;
    };
    for (const Thread& thread : stitches_.threads())
        if (thread.holds) garmentOf[first(cut_.panelOf[thread.a])] = first(cut_.panelOf[thread.b]);
    for (uint32_t panel = 0; panel < garmentOf.size(); ++panel) garmentOf[panel] = first(panel);
    struct Turning {
        Vec3 middle{}, moving{};
        double heavy = 0.0, turn = 0.0, spread = 0.0;
        bool draped = false;
    };
    std::vector<Turning> turning(cut_.firstOf.size());
    // A garment with cloth that is draped already is held by the body's friction there, and is left as it is.
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (draped_[cut_.panelOf[i]] != 0 && !out_[cut_.panelOf[i]]) turning[garmentOf[cut_.panelOf[i]]].draped = true;
    const auto taking = [&](std::size_t i) { return lightness_[i] != 0.0 && !out_[cut_.panelOf[i]] && !turning[garmentOf[cut_.panelOf[i]]].draped; };
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        Turning& one = turning[garmentOf[cut_.panelOf[i]]];
        const double mass = 1.0 / lightness_[i];
        one.middle = one.middle + at_[i] * mass, one.moving = one.moving + speed_[i] * mass, one.heavy += mass;
    }
    for (Turning& one : turning)
        if (one.heavy > 0.0) one.middle = one.middle * (1.0 / one.heavy), one.moving = one.moving * (1.0 / one.heavy);
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        Turning& one = turning[garmentOf[cut_.panelOf[i]]];
        const double mass = 1.0 / lightness_[i], x = at_[i].x - one.middle.x, z = at_[i].z - one.middle.z;
        one.turn += mass * (z * (speed_[i].x - one.moving.x) - x * (speed_[i].z - one.moving.z));
        one.spread += mass * (x * x + z * z);
    }
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        const Turning& one = turning[garmentOf[cut_.panelOf[i]]];
        if (one.spread < 1e-9) continue;
        const double round = part * one.turn / one.spread;  // radians a second round the upright axis
        speed_[i].x -= round * (at_[i].z - one.middle.z), speed_[i].z += round * (at_[i].x - one.middle.x);
    }
}

void Solver::finish(Watched watch) {
    time_ += stepSeconds;
    double furthest = 0.0;
    for (std::size_t i = 0; i < at_.size(); ++i) furthest = std::max(furthest, dot(at_[i] - stepFrom_[i], at_[i] - stepFrom_[i]));
    fastest_ = std::sqrt(furthest) / stepSeconds;
    stitches_.measureOpenSeams(at_);
    if (stitches_.checkSewing(at_, time_)) drapeAll();
    show();
    keepWatched(watch);
    lastStep_ = StepTimes{.particles = at_.size(), .substeps = substeps_, .pairsLookedAt = contact_.near().size(),
                          .tangled = static_cast<std::size_t>(std::ranges::count_if(contact_.tangled(), [](char t) { return t != 0; }))};
}

void Solver::keepWatched(Watched watch) {
    watched_.clear();
    if (watch == Watched::Nothing) return;
    if (watch == Watched::PairsLookedAt)
        for (const std::array<uint32_t, 4>& who : contact_.near())
            for (const uint32_t particle : who) watching_[particle] += 1.0F;
    if (watch == Watched::Tangled) std::ranges::transform(contact_.tangled(), watching_.begin(), [](char tangled) { return tangled != 0 ? 1.0F : 0.0F; });
    if (watch == Watched::Stretch)
        for (const Link& side : lengths_.sides()) {
            if (side.rest <= 0.0) continue;
            const auto stretch = static_cast<float>(length(at_[side.b] - at_[side.a]) / side.rest - 1.0);
            watching_[side.a] = std::max(watching_[side.a], stretch);
            watching_[side.b] = std::max(watching_[side.b], stretch);
        }
    watched_.resize(positions_.size());
    for (const uint32_t p : cut_.panels) watched_[p].assign(watching_.begin() + cut_.firstOf[p], watching_.begin() + cut_.firstOf[p] + static_cast<std::ptrdiff_t>(positions_[p].size()));
}

} // namespace twintailor::sim::xpbd
