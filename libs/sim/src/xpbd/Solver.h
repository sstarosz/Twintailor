#pragma once
// The method is XPBD with small steps: every step is cut into short
// sub-steps, and in each the particles move freely and are then corrected so
// that triangles keep their shape as far as their fabric does not stretch, the cloth resists bending, stitches close and
// nothing is inside the body. It is stable for any setting, and the same
// input always gives the same motion.
//
// Finer cloth takes more sub-steps (substeps()): each sub-step corrects a
// length only once or twice, and a correction reaches one particle further
// each time, so a mesh with more particles across the same cloth would hold
// its lengths less well and be stretchier. With sub-steps in proportion to
// how many particles there are along a length, cloth at 0.5 cm stretches as
// little as at 2 cm, at four times the work per particle.
//
// Bending is resisted twice over. Cloth is cut flat and is as hard to bend out
// of that as its fabric is stiff (Fabric::stiffnessWarp): a box pleat's
// face stands flat, and a flap held at one end sags as a beam of that
// stiffness does. That push is weak where the cloth is folded right back, so
// the far corners of two triangles are kept apart too (sharpFoldCompliance), which
// is strong on a sharp fold and nothing near flat.
//
// A crease held all the way is pressed sharp: the cloth turns along its line.
// One held less in thick cloth is round (PanelMesh::roundOf): the cloth turns
// over a band beside the line, and its two layers stand apart at the fold.
//
// Cloth is kept from passing through cloth triangle against triangle:
// two layers rest as far apart as they are thick and half
// a millimetre (apartWhenTouching), whatever the particles' distance, held back
// sideways by friction; and what the lengths, the stitches and the hand ask
// for moves no particle further at a time than up to a plane between it and the
// cloth it may touch, along which it slides freely, so that cloth which is not
// through cloth does not go through it (after Chen, Diaz, Yuksel: Divide and Truncate).
// What a stitch holds, and a particle's neighbours in its panel while the cloth lies flat between them, or across a pressed crease, are passed by.
//
// The body pushes out particles; between them, where the skin is rounder than a triangle, planes keep it under the cloth.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Drape.h"
#include "Spread.h"
#include "Touching.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/Environment.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Step.h"

namespace twintailor::sim {
class DistanceField;
}  // namespace twintailor::sim

namespace twintailor::sim::xpbd {

// What the parts of a step work on, and all that they tell each other: of each particle, or of the cloth a hand holds.
struct Particles {
    std::vector<Vec3> at, speed;
    std::vector<Vec3> before;        // where it was when this sub-step began
    std::vector<Vec3> from;          // and when this step began
    std::vector<double> lightness;   // one over its mass; zero when it stands still: pinned, held, frozen or left out
    std::vector<double> own;         // its lightness while it takes part and is not held
    std::vector<double> friction;    // its fabric's
    std::vector<double> thickness;   // its fabric's
    std::vector<uint32_t> panelOf;   // its panel
    std::vector<uint8_t> beingSewn;  // of each panel: one while the seams of its garment are drawn shut
    bool isSewn(std::size_t particle) const { return beingSewn[panelOf[particle]] != 0; }
    std::vector<Vec2> flat;         // where it is in its panel's flat pattern
    std::vector<uint8_t> draped;    // one: it is not held up while its seams are drawn in
    std::vector<uint8_t> heldUp;    // of each panel: one: it is, just now
    std::vector<Vec3> free;         // the speed it began this sub-step with, before anything held it
    std::vector<Vec3> pushedApart;  // how far cloth pushed it away from cloth in this sub-step
    std::vector<Vec3> pushedOut;    // and how far the body and the floor pushed it out
    std::vector<double> pressed;    // and how far in all, whichever way
    struct PulledParticle {
        uint32_t particle;
        double lightness;  // what it had before it was taken hold of
        Vec3 to;
        Vec3 each{};  // how far the hand takes it in each sub-step of this step
    };
    std::optional<PulledParticle> pulledParticle;
    // What it has when no hand holds it: a hand moves cloth, a pin does not.
    double lightnessOf(std::size_t particle) const {
        return pulledParticle && pulledParticle->particle == particle ? pulledParticle->lightness : lightness[particle];
    }
    // Garments worn over each other: of each two panels, 1 when the first is worn over the second, -1 when under it, 0 when
    // that is not known or they are one garment. None: no garment is worn over another.
    std::vector<signed char> worn;
    std::vector<double> facesOut;  // of each panel: 1 when it faces out by its front, -1 by its back
    std::vector<char>
        wrongSide;  // of each particle: whether it is on the wrong side of another garment, or that garment there; 2: where both can give
    std::vector<Vec3> out;      // of each particle: the way out of its cloth, while a garment is worn over another
    std::vector<char> still;    // of each panel: whether it is frozen or left out; none: all of them move
    bool pushedInVain = false;  // cloth goes through cloth, and moving it out has not helped for a while
    // Forgotten between cloth and cloth that stands still once moving it out did not help: only one of the two can give, and if
    // something holds that one on its wrong side, as a pin, it would be pushed out and pulled back for good.
    int wornOver(uint32_t one,
                 uint32_t other) const {
        if (worn.empty()) {
            return 0;
        }
        const uint32_t its = panelOf[one];
        const uint32_t theirs = panelOf[other];
        if (pushedInVain && !still.empty() && (still[its] != 0 || still[theirs] != 0)) {
            return 0;
        }
        return worn[its * facesOut.size() + theirs];
    }
    std::vector<char> led;  // while a hand holds one: whether it is under the hand; else empty
};

// Where a side of the cloth goes through a triangle of it.
struct Through {
    uint32_t a, b, face;  // the side a-b goes through the triangle
};

// Which part of the cloth is on the wrong side. Where cloth goes through cloth there is a line. Cut along the whole line,
// a piece of cloth that hangs through another falls into a part on its right side and one on its wrong side: the smaller
// one, that nothing holds, is to go back. No part is where a line ends in a fold of the same cloth, or cuts nothing off.
class WrongParts {
public:
    // The mesh, and which of its particles are sewn together: a line and a part go on across a closed seam.
    void know(const Particles& cloth,
              std::span<const std::array<uint32_t, 3>> faces,
              std::span<const std::array<uint32_t, 2>> sides,
              const std::vector<std::array<uint32_t, 2>>& sewn);
    void find(const Particles& cloth,
              std::span<const std::array<uint32_t, 3>> faces,
              std::span<const std::array<uint32_t, 2>> sides,
              std::span<const std::array<uint32_t, 2>> sideFaces,
              std::span<const Through> through);
    enum class Goes : uint8_t { Unknown, SideThroughFace, FacePastSide };
    struct Way {
        Goes what = Goes::Unknown;
        uint32_t towards = 0;  // a particle on the right side: of the side that goes back, or of the triangle
        double eager = 0.0;
    };
    std::span<const Way> ways() const { return m_ways; }    // of each place where cloth goes through cloth
    bool inVain() const { return m_inVain >= longInVain; }  // for a tenth of a second nothing was found to go back
    void nothingIsThrough();
    void tryAgain();
    // What it knows from before, for cloth that is made again: SolverMemory's last three.
    void remembered(std::vector<double>& eager,
                    std::vector<double>& least,
                    std::array<int, 3>& looked) const {
        eager = m_eager, least = m_leastIn, looked = {m_inVain, m_passedBy, m_linesTogether};
    }
    void remember(std::span<const double> eager,
                  std::span<const double> least,
                  const std::array<int, 3>& looked) {
        std::ranges::copy(eager.first(std::min(eager.size(), m_eager.size())), m_eager.begin());
        std::ranges::copy(least.first(std::min(least.size(), m_leastIn.size())), m_leastIn.begin());
        m_inVain = std::clamp(looked[0], 0, longInVain + rarest), m_passedBy = std::clamp(looked[1], 0, inAStep << rarest),
        m_linesTogether = std::clamp(looked[2], 0, inAStep);
    }

private:
    void comesClear(std::size_t panel,
                    int times);
    uint32_t rootOf(uint32_t line);
    uint32_t groupOf(uint32_t point);
    void own(uint32_t point);
    void join(uint32_t one,
              uint32_t other);
    void lookRound(uint32_t point);
    bool isCut(uint32_t one,
               uint32_t other) const;
    using Faces = std::span<const std::array<uint32_t, 3>>;
    using Line = std::span<const uint32_t>;
    void cutAlong(std::span<const Through> through,
                  Line line);
    void goOnToTheEdge(Faces faces,
                       std::span<const Through> through,
                       Line line);
    void begin(Faces faces,
               std::span<const Through> through,
               Line line);
    bool findSmallest(Faces faces,
                      std::span<const Through> through,
                      Line line);
    bool findSmallerKind(Faces faces,
                         std::span<const Through> through,
                         Line line);
    void keep(const Particles& cloth,
              Faces faces,
              std::span<const Through> through,
              Line line);
    void forgetTheCut();

    // A point is the particles that are sewn together, or one that is not sewn.
    std::vector<uint32_t> m_pointOf;
    AtParticles m_nextTo;                              // of each point, those a side of a triangle leads to
    std::vector<double> m_around;                      // of each, the cloth round it: a third of its triangles
    std::vector<uint32_t> m_piece;                     // of each: the first point of all that hangs together with it
    std::vector<char> m_atEdge;                        // of each: whether it is at the edge of the cloth
    std::vector<char> m_held;                          // of each: whether it stands still
    std::vector<uint32_t> m_sidePoints;                // of each side, the first side with the same two points
    std::vector<std::array<uint32_t, 2>> m_openSides;  // the sides at the edge of the cloth, by their points
    std::size_t m_panels = 0;
    // What is found:
    std::vector<double> m_wrongIn, m_leastIn,
        m_eager;  // of each panel: how much of it is to go back, the least that ever was, and how much it is moved: less while that does not get less
    std::vector<Way> m_ways;
    static constexpr int inAStep = 10, longInVain = 6 * inAStep;
    static constexpr int rarest = 6;   // so many times the wait gets twice as long
    int m_linesTogether = 0;           // how many looks more several lines are not taken together
    int m_inVain = 0, m_passedBy = 0;  // how many times nothing was found to go back, and how many times it was not looked for since
    // While it is looked for:
    std::vector<uint32_t> m_line, m_alone, m_inLines, m_way, m_before;
    std::vector<std::pair<uint64_t, uint32_t>> m_met;
    std::vector<std::array<uint32_t, 2>> m_cut, m_beside;
    struct Group {
        uint32_t into = 0;                      // the one it was joined to, or itself
        uint32_t next = m_none, last = m_none;  // the first and the last of its points that are still to be looked round
        uint32_t piece = 0;                     // of cloth that hangs together, the one it is of
        double area = 0.0;
        bool holds = false;  // something in it stands still
        bool over = false;   // it is whole, and is not the part
        bool back = false;   // it is to go back
        uint8_t kind = 0;
    };
    static constexpr uint32_t m_none = 0xFFFFFFFFU;
    std::vector<Group> m_groups;
    std::vector<uint32_t> m_apart;           // of each piece of cloth, by its first point: how many groups it is in
    std::vector<uint32_t> m_group, m_after;  // of each point: its group, and the next in the group's list
    std::vector<char> m_atCut, m_atEnd;      // of each point: whether it is on a side that is cut; or at a triangle that the line ends in
    std::vector<uint32_t> m_ends, m_touched;
};

// The part that keeps cloth from cloth: finds what is near what, moves cloth that goes through cloth back out of it,
// and pushes off each other what touches.
//
//   if (contact.isOld(cloth, touching, untilNext))                 // every few sub-steps
//       contact.enclose(cloth), contact.find(cloth, reach), contact.list(cloth, reach);
//   contact.findCrossings(cloth);
//   contact.moveOut(cloth, body, offBody);
//   contact.measureRoom(cloth, touching);
//   contact.keepInRoom(cloth);                                     // in every one
//   contact.pushApart(cloth);
//   contact.takeBounce(cloth, h);                                  // once each has its speed
//   contact.moveTanglesAsOne(cloth);
//   contact.keepGoing(cloth, keep);
class SelfContact {
public:
    using Through = xpbd::Through;
    // The mesh, by its particles, and which of its sides are creases, the lower particle first.
    void know(const Particles& cloth,
              std::vector<std::array<uint32_t, 3>> faces,
              std::vector<std::array<uint32_t, 2>> creased,
              std::vector<std::array<uint32_t, 2>> shortOfShut = {});
    // Which of its particles take part, and which are sewn to each other: before the first search, and when it changes.
    void lookAmong(const Particles& cloth,
                   const std::vector<std::array<uint32_t, 2>>& sewn,
                   const std::vector<char>& passedBy,
                   const std::vector<char>& frozen = {},
                   const std::atomic<bool>* stop = nullptr);

    // Whether the list of what is near what is too old to tell what may touch. Then it is made anew, in three parts.
    // It is asked again `seconds` later; until then the cloth goes on as it does.
    bool isOld(const Particles& cloth,
               double touching,
               double seconds);
    void enclose(const Particles& cloth,
                 std::span<const double> further = {});  // told how much further round each it looks, or it finds that by how fast each is
    void find(const Particles& cloth,
              double reach,
              double touching = std::numeric_limits<double>::infinity());  // told how near cloth touches, it lists less
    void list(const Particles& cloth,
              double reach);
    void findCrossings(const Particles& cloth);  // where cloth that moved goes through cloth,
    void moveOut(Particles& cloth,
                 const DistanceField* body = nullptr,
                 double offBody = 0.0);               // and that moved back out of it, but not nearer to the body than so much
    void moveLayersTogether(const Particles& cloth);  // moveOut()'s: how far it is moved, so that the layers of one garment keep apart
    void measureRoom(const Particles& cloth,
                     double touching);  // how far each particle may go for now, and what could touch
    // `joined`: the particles that are one point with others, point after point, and where in it each point ends.
    void keepInRoom(Particles& cloth,
                    std::span<const uint32_t> joined = {},
                    std::span<const uint32_t> ends = {});
    void pushApart(Particles& cloth);
    void takeBounce(Particles& cloth,
                    double h);                // out of its speed, once it has the speed of this sub-step
    void moveTanglesAsOne(Particles& cloth);  // and what goes through each other keeps the speed it has together
    // Last: loose cloth goes on as a whole as it began the sub-step, slowed only to `keep` of that by the air.
    void keepGoing(Particles& cloth,
                   double keep);

    // Until its room is measured again, unless another layer of cloth is near it. By its seam it is let go past its own
    // garment too: the pieces it is sewn to are always near, and held by them the seam would hang open for good.
    void letGoOf(std::size_t particle,
                 bool byItsSeam) {
        if (particle < m_room.size() &&
            (m_besideLayer[particle] & ~static_cast<int>(byItsSeam ? Beside::ItsGarment : Beside::Nothing)) == 0) {
            m_room[particle] = std::numeric_limits<double>::infinity();
        }
    }
    void takeAlong(std::size_t particle,
                   Vec3 by) {  // its room goes with it
        if (particle < m_roomFrom.size()) {
            m_roomFrom[particle] = m_roomFrom[particle] + by;
        }
    }
    void sewAnew();  // the seams begin to be drawn in
    void triedSoFar(double& eagerness,
                    PushedOut& pushed) const {
        eagerness = m_tried[0].eagerness;
        pushed = {.between = m_tried[1].eagerness,
                  .fewest = {m_tried[0].fewest, m_tried[1].fewest},
                  .inVain = {m_tried[0].inVain, m_tried[1].inVain},
                  .leftSome = m_inVain};
    }
    void goOnTrying(double eagerness,
                    const PushedOut& pushed) {
        m_tried = {Tried{eagerness, pushed.fewest[0], pushed.inVain[0]}, Tried{pushed.between, pushed.fewest[1], pushed.inVain[1]}};
        m_inVain = pushed.leftSome;
    }
    // Those that their room stopped last, one by one, and which panel names those that this one goes on with.
    template <class Each>
    void eachStopped(const Each& each) const {
        for (const std::vector<StoppedParticle>& stopped : m_stoppedIn) {
            for (const auto& [particle, asked] : stopped) {
                each(particle, asked);
            }
        }
    }
    std::optional<uint32_t> goesWith(std::size_t panel) const {
        return panel < m_noWalls.size() && m_noWalls[panel] != 0 ? std::optional(m_groupOf[panel]) : std::nullopt;
    }
    void goOnAsItWent(const std::vector<StoppedParticle>& stopped,
                      std::span<const std::optional<uint32_t>> goesWith);
    const WrongParts& parts() const { return m_wrongParts; }
    WrongParts& parts() { return m_wrongParts; }
    const std::vector<Vec3>& searchedAt() const {
        return m_searchedAt;
    }  // where the cloth was at the latest search; none: not searched yet
    double searchedWithin() const { return m_searchedWithin; }
    const std::vector<double>& searchedFurther() const { return m_further; }  // and how much further round each
    void tryAgain() { m_tried = {}, m_inVain = 0, m_wrongParts.tryAgain(); }  // tangled cloth is moved out at full strength again
    bool knowsNoPart() const {
        return m_wrongParts.inVain();
    }  // that is on the wrong side, and does not look for one all the time any more
    bool tangled(std::size_t particle) const { return particle < m_tangled.size() && m_tangled[particle] != 0; }
    std::span<const Through> goThrough() const { return m_through; }  // what findCrossings() found
    std::span<const std::array<uint32_t, 3>> faces() const { return m_faces; }
    std::span<const uint32_t> facesAt(std::size_t particle) const { return m_facesAt.at(particle); }  // the triangles it is a corner of
    std::span<const Touch> pairs() const { return m_nearby ? m_nearby->all() : std::span<const Touch>{}; }

private:
    template <class Wanted>
    void workOutRoom(const Wanted& wanted);         // of the particles that this is wanted of, the room they have and not the least of it
    double atLeastApart(const Touch& touch) const;  // how near the two can have come since the search
    const std::array<uint32_t, 2>& facesOf(uint32_t a,
                                           uint32_t b) const;  // the triangles the side a-b is a side of
    std::optional<Vec3> goesThrough(const Particles& cloth,
                                    uint32_t a,
                                    uint32_t b,
                                    uint32_t face) const;

    std::vector<std::array<uint32_t, 3>> m_faces;           // every triangle, by its particles
    AtParticles m_facesAt;                                  // of each particle, those it is a corner of
    std::vector<std::array<uint32_t, 2>> m_sides;           // every side of a triangle
    std::vector<std::array<uint32_t, 2>> m_sideFaces;       // of each side, the one or two triangles it is a side of
    std::vector<std::array<uint32_t, 2>> m_shortOfShut;     // the sides that are creases, but for those pressed shut or nearly
    std::vector<char> m_hasCrease;                          // of each panel
    std::vector<char> m_drawsItselfOut;                     // of each panel: whether it has one and goes through itself
    std::vector<uint32_t> m_layer;                          // of each triangle: from one crease to the next (InPattern::layer)
    std::vector<Vec3> m_flatAt;                             // the pattern of each panel, to measure in
    enum class InOneSeam : uint8_t { No, Clear, Crossed };  // whether a seam joins two panels to a third along some way, and how they lay
    std::vector<InOneSeam> m_inOneSeam;                     // of each two panels, when that began
    std::size_t m_panels = 0;
    bool m_seamsBegin = false;                 // it begins: how they lie, the next findCrossings() sees
    double m_typicalSide = 0.0;                // how long a side of a triangle is in the pattern, on average
    std::optional<Nearby> m_nearby;            // the search for what is near what; none until lookAmong()
    std::vector<double> m_nearestAt;           // of each particle: how near other cloth was at the search, or how far it looked
    double m_movesListed = 0.0;                // how far cloth may move for the pairs the search listed to be all that matter
    std::vector<Vec3> m_searchedAt;            // where the particles were at the search
    double m_searchedWithin = 0.0;             // how far it looked
    std::vector<double> m_moved;               // how far each particle has moved since,
    double m_mostMoved = 0.0;                  // and how far the one that moved most
    std::vector<Vec3> m_untangledAt;           // where each particle was when findCrossings() last looked at it
    std::vector<char> m_lookAt, m_lookAtSide;  // of each particle, then of each side: whether it looks at it now
    bool m_lookedThrough = false;              // whether findCrossings() looked at any just now
    std::vector<uint32_t> m_pointOf;           // of each particle: one of those it is sewn to, the same for all of them
    std::vector<char> m_tangled;               // of each particle: whether cloth it is part of goes through other cloth just now
    enum class Beside : std::uint8_t { Nothing = 0, ItsGarment = 1, Another = 2 };
    std::vector<std::uint8_t>
        m_besideLayer;  // of each particle: whether the search found another panel near it, or a fold of its own: of its garment, of another, or both
    uint32_t m_inVain = 0;  // how many times in a row tangled cloth was moved out and some was left
    // What came of moving tangled cloth out, since the last time it was tried anew:
    struct Tried {
        double eagerness = 1.0;               // how much of its way out it is moved: less while it does not come out
        uint32_t fewest = PushedOut::notYet;  // crossings whose way out is guessed that were left, at the least
        uint32_t inVain = 0;                  // times in a row that left no fewer
    };
    std::array<Tried, 2> m_tried{};  // of panels through themselves, and of one through another
    // findCrossings()'s and moveOut()'s, kept so that they make no new ones each time:
    std::vector<Vec3> m_facing;  // of each triangle, as long as twice its area
    Finds<Through> m_throughIn;
    Finds<uint32_t> m_folded;               // of the listed pairs, the sides that are neighbours
    std::vector<Through> m_through;         // all of it
    std::vector<Vec3> m_push, m_pushAlone;  // of each particle: how far it is moved out this time, and what it would be moved by itself
    struct MovedLayers {
        std::array<uint32_t, 4> who;
        std::array<double, 4> share;
        Vec3 way;
        double apart = 0.0, whole = 0.0;
    };
    std::vector<std::vector<MovedLayers>>
        m_movedLayers;                // near each other in one garment, one of them moved out; what each stretch of the pairs found
    std::vector<char> m_isMoved;      // of each particle: whether it is moved out this time
    std::vector<Vec3> m_wayOut;       // of each particle
    std::vector<char> m_fromAnother;  // of each particle: whether what it is through, or is gone through by, is another panel
    // moveTanglesAsOne()'s: cloth that goes through each other in one place.
    struct HardToTurn {
        Vec3 x, y, z;  // how hard something is to turn about its middle, row by row
        void add(Vec3 from,
                 double mass);
        Vec3 turnedBy(Vec3 turn) const;                                                      // how fast it turns with so much turn in it
        Vec3 turnIn(Vec3 fast) const { return {dot(x, fast), dot(y, fast), dot(z, fast)}; }  // and how much is in it when it turns so fast
    };
    struct Tangle {
        Vec3 middle, moving;  // its middle, and how fast that goes
        Vec3 free;            // and would go, if nothing had held it
        Vec3 turn, freeTurn;  // how fast it turns, about which way, and would turn
        HardToTurn hard;
        double heavy = 0.0;
        uint32_t panel = 0;   // of one of its particles
        bool stands = false;  // a particle of it stands still
    };
    struct OfTangle {
        uint32_t particle, tangle;
    };
    std::vector<OfTangle> m_ofTangle;  // the particles that are of a tangle, each with its tangle's number
    std::vector<Tangle> m_tangles;
    std::vector<uint32_t> m_tangleOf;  // of each particle, one before it in its tangle, or itself: the first
    std::vector<uint32_t> m_numberOf;  // of each such first particle: its tangle's number
    struct Whole {
        Vec3 middle, moving;  // its middle, and how fast that goes
        Vec3 turn;            // how fast it turns, about which way
        Vec3 back, turnBack;  // the speed and the turn it gets back of what its tangles lost
        HardToTurn hard;
        double heavy = 0.0;
        bool tangled = false;
        bool held = false;  // it hangs from a particle that stands still, or lies on the body or the floor
        bool isLoose() const { return tangled && !held; }
    };
    std::vector<uint32_t> m_wholeOf;                    // of each panel: the first of those it hangs together with
    std::vector<Whole> m_wholes;                        // of each such first panel
    std::vector<uint32_t> m_heldBy;                     // of each such first panel: a particle that held it when that was last looked for
    std::vector<std::array<uint32_t, 2>> m_sewnPanels;  // two that a seam joins
    std::vector<uint32_t> m_garmentOf;                  // of each panel: one of those that seams join with it, the same for all of them
    // keepGoing()'s: cloth near each other.
    struct Loose {
        Vec3 middle, from;  // where its middle is, and where that was before this sub-step
        Vec3 moving, turn;  // what it lost of its speed and of its turn
        HardToTurn hard;
        double heavy = 0.0;
        bool held = false;
    };
    std::vector<uint32_t> m_nearOf;  // of each panel: the first of those that are near each other or sewn together
    std::vector<Loose> m_loose;      // of each such first panel
    std::vector<std::vector<std::array<uint32_t, 2>>> m_nearPanels;  // list()'s: which come near each other in each stretch of the pairs
    void findTangles(const Particles& cloth);
    void measureWholes(const Particles& cloth);
    WrongParts m_wrongParts;  // the parts of it that are to go back
    std::vector<double> m_goesFar;
    // The pairs that could touch before room is found again, where each is nearest and how near it may come.
    struct Touching {
        std::array<uint32_t, 4> who{};
        std::array<double, 4> share{};
        double least = 0.0;
        std::optional<Vec3> away;  // from the second to the first; none at a corner or an end, that slides past
        // Of one panel, on either side of a crease: the fold holds them to each other, and they cannot rub. A crease pressed
        // flat pulls them together as hard as they are pushed apart, in every sub-step. With friction as strong as that push
        // a pleat turned to and fro for ever.
        bool besideCrease = false;
    };
    std::vector<std::vector<Touching>> m_touchingIn;  // what each stretch of the pairs finds
    // How far apart they were pushed in this sub-step, in cm, one list after another; and those that were, which are few.
    std::vector<double> m_pushed;
    struct Pushed {
        std::size_t place = 0;
        const Touching* which = nullptr;
    };
    std::vector<Pushed> m_pushedAt, m_pushedInOrder;  // as they were pushed, and in the order of the pairs
    std::vector<Vec3> m_ahead;                        // how far each particle goes, and which way, before room is found again
    std::vector<double> m_farAhead;                   // how far that is
    std::vector<double> m_further;                    // how much further round each the search looked
    double m_goodFor = 0.0_cm;                        // how far each may go until the search is made again, beside that
    std::vector<double> m_room;                       // how far from that way each particle may be
    // A wall between the two of a pair that may meet, where room was found: `way` points from the second to the first,
    // which are `apart` along it. Each moves towards the other only as far as its share of `apart`, shared as far as each
    // would move, and `beyond` more for a particle further from the wall than the nearest one of its side.
    struct Wall {
        std::array<uint32_t, 4> who{};
        Vec3 way;
        double apart = 0.0;
        std::array<double, 4> beyond{};
        bool sides = false;
    };
    std::vector<double> m_goneSquared;  // of each particle, the square of how far it has gone since room was measured
    // Across each triangle where room is measured, and how long that is: many pairs ask it of the same triangle.
    struct Across {
        Vec3 way;
        double size = 0.0;
    };
    std::vector<Across> m_acrossFace;  // of every triangle, or empty where few are asked for
    Across acrossOf(const Particles& cloth,
                    std::size_t face) const;
    Wall wallBetween(const Particles& cloth,
                     const Touch& touch,
                     const Nearest& nearest) const;
    std::vector<std::vector<Wall>> m_wallsIn;  // what each stretch of the pairs finds
    // Two with no wall between them, `apart` where room was found: neither comes nearer the other than that lets it.
    struct Together {
        std::array<uint32_t, 4> who{};
        double apart = 0.0;
        bool sides = false;
    };
    std::vector<Together> m_together;
    std::vector<std::vector<Together>>
        m_togetherIn;  // measureRoom()'s, kept so that it makes no new ones each time: what each stretch of the pairs finds of them
    std::vector<std::vector<uint32_t>> m_mayStopTogether;  // keepInRoom()'s: those of the two that may stop something just now
    std::vector<std::vector<const Wall*>> m_mayStopWall;
    // Of each particle, what its room was found with: it is no more than `most`, and the way to the nearest cloth less the rest.
    struct RoomFrom {
        double most = 0.0, moved = 0.0, ahead = 0.0;
    };
    std::vector<RoomFrom> m_roomFoundWith;
    std::vector<char> m_atLeastRoom;  // of each: one while it may have more
    std::vector<uint32_t> m_asked;    // those whose room is worked out just now
    double m_leastRoom = 0.0, m_movedAtRoom = 0.0,
           m_aheadAtRoom = 0.0;        // the least there is, and how far the one that moved most had moved, and the fastest goes on
    std::vector<uint32_t> m_joinedOf;  // list()'s, of each particle: the group of its panel
    std::vector<char> m_tangledPanel;  // of each panel: whether some of it goes through cloth just now
    // Of each panel: whether some of it is kept apart by balls, without a wall, and the panel that names those it is so with;
    // goOnTogether() moves them on together, and those that go different ways are found by measureRoom().
    std::vector<char> m_noWalls, m_differ;
    std::vector<std::vector<std::array<uint32_t, 2>>>
        m_goTogetherIn;                   // measureRoom()'s: two panels that do, as each stretch of the pairs finds them
    std::vector<double> m_nearestNoSide;  // cm, of each particle: the nearest it is to cloth with no way between them
    std::vector<uint32_t> m_groupOf;
    struct Group {
        Vec3 moving;
        double heavy = 0.0;
        double least = std::numeric_limits<double>::infinity();  // how far ahead the slowest of its particles goes
        bool stands = false;
    };
    std::vector<Group> m_groups;
    double m_seconds = 0.0;  // how long it is until room is measured again
    void goOnTogether(const Particles& cloth,
                      std::span<const char> which,
                      double more);
    std::vector<Vec3> m_roomFrom;
    std::vector<std::vector<StoppedParticle>>
        m_stoppedIn;  // keepInRoom()'s: those that their room stopped, of each stretch of the particles
    void goOnWithCloth(const Particles& cloth,
                       double seconds);
    std::vector<Vec3> m_gone;    // keepInRoom()'s: how far each particle would go from there,
    std::vector<double> m_part;  // and how much of that it may
};

// What each of these is for is said at Simulator, which hands them on.
class Solver {
public:
    Solver(const ClothMesh& mesh,
           const Drape& given,
           const std::atomic<bool>* stop = nullptr);

    void step(const Environment& environment,
              const std::atomic<bool>* stop = nullptr);
    void pin(uint32_t panel,
             uint32_t point);
    void pullParticle(uint32_t panel,
                      uint32_t point,
                      Vec3 to);
    void stopPulling();
    bool pulling() const { return m_cloth.pulledParticle.has_value(); }
    void leaveOut(const std::vector<uint32_t>& panels,
                  const std::vector<uint32_t>& frozen,
                  const std::atomic<bool>* stop = nullptr);

    std::span<const Vec3> positions() const { return m_cloth.at; }  // of all particles, panel after panel
    std::span<const Vec3> positions(std::size_t panel) const {
        return ofPanel(std::span(m_cloth.at), panel);
    }  // none where it has no cloth
    double time() const { return m_time; }
    double fastest() const { return m_fastest; }
    bool sewing() const {
        return std::ranges::any_of(m_cloth.beingSewn, [](uint8_t one) { return one != 0; });
    }
    std::vector<uint32_t> draped() const;
    bool isLeftOut(std::size_t panel) const { return m_out[panel] != 0; }
    bool isFrozen(std::size_t panel) const { return m_frozen[panel] != 0; }
    const std::vector<OpenSeam>& openSeams() const { return m_open; }
    bool sound() const;
    int substeps() const { return m_substeps; }
    const StepTimes& lastStep() const { return m_lastStep; }
    std::vector<std::vector<float>> watched(Watched what) const;

    // For a cloth that goes on from this one. A panel is its index in the mesh.
    std::span<const Vec3> speeds(std::size_t panel) const { return ofPanel(std::span(m_cloth.speed), panel); }
    bool isDraped(std::size_t panel) const;
    void triedSoFar(double& eagerness,
                    PushedOut& pushed) const {
        m_contact.triedSoFar(eagerness, pushed);
    }  // SolverMemory::eagerness, pushedOut
    void goOnTrying(double eagerness,
                    const PushedOut& pushed) {
        m_contact.goOnTrying(eagerness, pushed);
    }
    void searched(std::vector<std::vector<SearchedFrom>>& at,
                  double& within) const;  // SolverMemory::searchedAt
    void searchFirst(const std::vector<std::vector<SearchedFrom>>& at,
                     double within);  // in the next step, as it was searched then
    void wentOn(std::vector<std::vector<StoppedParticle>>& stopped,
                std::vector<std::optional<uint32_t>>& goesWith) const;  // SolverMemory::stopped, goesWith
    void goOnAsItWent(const std::vector<std::vector<StoppedParticle>>& stopped,
                      const std::vector<std::optional<uint32_t>>& goesWith);
    void skinFound(std::vector<std::vector<Vec3>>& at) const;  // SolverMemory::skinFoundAt
    void findSkinFirst(const std::vector<std::vector<Vec3>>& at);
    const WrongParts& parts() const { return m_contact.parts(); }
    WrongParts& parts() { return m_contact.parts(); }
    Put put(std::size_t panel) const { return m_put[panel]; }
    double closedAfterAChange() const;  // how open a stitch carried over from this cloth may be and still count as closed

    void carry(std::size_t panel,
               const Motion& motion);      // its cloth goes along, drape and all; drawSeamsInAgain() follows
    void drawSeamsInAgain(double within);  // from where their sides are now, but for those this near
    void keepClosedSeams(double within);   // a stitch whose two sides are this near is closed already
    void countAsSewn();
    void neverHung(uint32_t panel);  // it takes no part yet; cloth with nothing left to sew counts as draped when it is made

private:
    friend struct SolverParts;  // ConservationTests.cpp
    struct Link {
        uint32_t a = 0, b = 0;
        double rest = 0.0;
        double shareA = 0.0, shareB = 0.0;  // how much of a correction each end takes; set at the start of every step
    };
    // Four triangles with no particle in common, worked out at once, kept as they were cut as far as their
    // fabric does not stretch: 1 cm along the warp and 1 cm along the weft stay that long and square to each
    // other. Where 1 cm of warp now leads is the sides from the first corner to the second and to the third,
    // each times its `warp`, and so for the weft. What gives is one over how hard a triangle is to stretch; the
    // shares, and the four numbers for the bias, are set at the start of every step.
    struct Weave {
        static constexpr std::size_t lanes = 4;
        using Four = std::array<float, lanes>;
        std::array<std::array<uint32_t, lanes>, 3> particles{};
        std::size_t used = 0;  // the last may hold fewer than four; the rest repeat its first and are not written
        std::array<Four, 2> warp{}, weft{};
        Four warpGives{}, weftGives{}, biasGives{};
        std::array<Four, 3> warpShare{}, weftShare{}, light{};
        Four gives{}, warpMoves{}, weftMoves{}, sheared{};
    };
    // The two triangles beside a side of the cloth that is no crease, brought back into one plane as they
    // were cut, as hard to bend as the fabric is: the side's two particles and the two far corners. The sum
    // of their places, each by its `curve`, is nothing while they lie flat, however stretched or turned, and
    // points out of the bend when they do not. `area` is that of the two triangles; `share` is how much of a
    // correction each particle takes, set at the start of every step.
    struct Bend {
        std::array<uint32_t, 4> particles{};
        std::array<double, 4> curve{};
        std::array<double, 4> share{};
        double area = 0.0;
    };
    // A Bend whose fabric slows it as it bends (Fabric::damping), kept small: it is gone through in every
    // sub-step. `share` is how much of the speed it bends with each particle loses.
    struct Slowed {
        std::array<uint32_t, 4> particles{};
        std::array<float, 4> curve{}, share{};
    };
    void findSlowed(double h);            // those of m_bends, at the start of every step
    void slowBending(std::size_t piece);  // takes from the cloth's speed what the friction of its threads does as it bends
    // The Bend of two triangles with a side in common, as they were cut: `left` is the side's two ends and
    // the far corner of one, `right` the same ends and the far corner of the other, each in its own panel's
    // flat pattern.
    static Bend bendOf(const std::array<uint32_t, 4>& particles,
                       const std::array<Vec2, 3>& left,
                       const std::array<Vec2, 3>& right);
    // A crease's stretch: the two triangles that share the side a-b, whose far corners are `left` and `right`
    // looking from a to b, are turned `turn` radians (positive towards the front) and held as firmly as
    // `hold` says. `give` is how much the hinge gives, worked out at the start of every step.
    // A seam's fold is a hinge too: the triangle on the left is one panel's, the one on the right the other's,
    // whose particles `sewnA` and `sewnB` are sewn to a and b. It turns the cloth as far as both stitches are shut.
    struct Hinge {
        uint32_t a = 0, b = 0, left = 0, right = 0;
        double turn = 0.0;
        double hold = 1.0;
        double give = 0.0;
        uint32_t sewnA = 0xFFFFFFFFU, sewnB = 0xFFFFFFFFU;  // none: a crease in one panel
        bool beside = false;                                // of a round fold: a side beside its line, which turns a share of the fold
        bool shut = false;  // a crease pressed so far that its two layers lie on each other, or nearly: they may touch
    };
    struct Thread {
        uint32_t a = 0, b = 0;
        double left = 0.0;  // how much thread is still to be drawn in
        SeamId seam;
        bool holds = true;    // false while a panel it sews is left out, or both are frozen
        bool joined = false;  // its two particles have met and are one point
        // A stitch through layers (Stitch::under): b is held behind the back of the cloth at a, `under` cm,
        // as many layers as that is fabric thicknesses; negative, in front of it. The thread pulls b towards
        // a, to no nearer than `apart`, the layers between: what keeps it on its side is keepLayersInOrder,
        // by `front`, the way the cloth at a faces (shorter the nearer a is to a fold), from the triangles at
        // a, `faces` of m_throughFaces from `firstFace`. A thread pulls only along itself: one that held b at a
        // place off the cloth would pull the cloth sideways with nothing pulling back, and turn it. Drawn in,
        // one sewn in from the edge, or one that holds b behind the cloth, lies straight across the cloth.
        double under = 0.0;
        double apart = 0.0;
        // Where on the cloth b is sewn to: a, or a place in from the edge at a (Stitch::lap), as shares of the
        // corners of the triangle it is in.
        std::array<uint32_t, 3> on{};
        std::array<double, 3> share{1.0, 0.0, 0.0};
        uint32_t firstFace = 0, faces = 0;
        Vec3 front{};
    };
    // Cloth beside a particle that a stitch through layers holds under other cloth: `particle`, a neighbour of
    // the stitch's second particle, stays on that side of `face`, a triangle near its first.
    struct Layered {
        uint32_t particle = 0;
        std::array<uint32_t, 3> face{};
        uint32_t thread = 0;
    };
    // And a side of a triangle beside the second particle stays on that side of a side near the first.
    struct LayeredSides {
        std::array<uint32_t, 2> under{}, over{};
        uint32_t thread = 0;
    };
    // The panel's part of a list that has one of each particle; empty if it has no cloth.
    template <class One>
    std::span<One> ofPanel(std::span<One> all,
                           std::size_t panel) const {
        return m_countOf[panel] == 0 ? std::span<One>{} : all.subspan(m_firstOf[panel], m_countOf[panel]);
    }
    // The particle at a point of a panel; empty if the cloth has none there.
    std::optional<uint32_t> particleAt(uint32_t panel,
                                       uint32_t point) const;

    // The step, part by part, in the order they are done. What holds for the whole of a step:
    struct Now {
        double h = 0.0;                        // how long a sub-step is, in seconds
        double untilNext = 0.0;                // and how long it is until near cloth is measured again
        const DistanceField* field = nullptr;  // the body's, if there is one
        double nearing = 1.0;                  // how much nearer the body can come for each cm a particle moves
        double standing = 0.0;                 // how high a particle is that rests on the floor
        double touching = 0.0;                 // how near cloth comes to cloth
        double reach = 0.0;                    // how far the search for cloth near cloth looks
        double gravity = 0.0;                  // as Environment's
        double airDrag = 0.0;                  // as Environment's
    };
    Now startStep(const Environment& environment);
    bool isHeldUp(uint32_t panel) const;
    bool isAnySlowed() const;  // whether slowBending() has anything to do
    void findCovered();
    bool isHeldStill(uint32_t panel) const;  // held up, and not let flap
    void moveFreely(std::size_t piece,
                    const Now& now);  // and the held particle towards the hand
    void keepFlat(std::size_t piece);
    void keepFolds(std::size_t piece);
    void keepFoldsOfSeams();
    enum class Pull : uint8_t { DrawIn, Hold, HoldWhatMet };  // draw in: each thread gets shorter first
    void pullStitches(Pull how,
                      const Now& now);
    void findJoined();  // which particles are one point through this step
    void joinPlaces();  // each such point's particles are at one place, as heavy as all of them
    void joinSpeeds();
    void findNearThrough(bool anew);  // where two panels go through each other, and round there; `anew` also where that is as before
    void findSpeedOfPlaces();         // what the cloth at each such place has together
    void noteSpeedNearThrough();
    void gainNoSpeedNearThrough(const Now& now);
    void pushApart();  // cloth off cloth, each such point as one
    void holdBack(std::span<const uint32_t> of);
    void takeSpeed(std::size_t piece,
                   const Now& now);  // from how far its particles have moved

    // Particles are in the middle of the cloth, so thick cloth keeps them further away.
    double clothDistanceFrom(const Body& body) const { return std::max(body.leastClothDistance, m_thickness / 2.0); }
    double clothDistanceFrom(const Ground& ground) const { return std::max(ground.leastClothDistance, m_thickness / 2.0); }
    void bringOut(uint32_t i,
                  Vec3 outward,
                  double by);
    double offSkinAt(const DistanceField& field,
                     Vec3 at) const;
    // How stiff the cloth is, in g cm2/s2, bent so that the way from one particle to the other curves: its
    // panel's fabric's along that way, and across a seam what two fabrics in a row are together.
    double stiffnessBetween(uint32_t a,
                            uint32_t b) const;
    // How easily it folds there, for its stiffness.
    double bendsBetween(uint32_t a,
                        uint32_t b) const;
    static constexpr double stiffnessOf(double microNewtonMetres) { return microNewtonMetres * 10.0; }
    void liftPlacedPanels(const Ground& ground);  // those put under the floor since the last step
    void share(std::vector<Link>& links,
               double stepSquared,
               const auto& complianceOf) const;
    void share(std::vector<Weave>& weaves,
               double stepSquared) const;
    void solve(std::span<const Weave> weaves);
    void solve(std::span<const Link> links);
    void share(std::vector<Bend>& bends,
               double stepSquared) const;
    [[nodiscard]] double bendingArea(const Bend& bend) const;
    void solve(std::span<const Bend> bends);    // brings each pair of triangles nearer to one plane
    void solve(std::span<const Hinge> hinges);  // turns each crease's two sides towards its angle
    void solveSeamFolds();  // resists bending across a shut seam where its fold has opened to nothing, as inside a panel
    void lookAtLeaders();   // where those lie that lead others out of the body: before each restOnBody()
    // Puts what is inside the body or under the floor outside, held back sideways by friction (of cloth not draped, and draped).
    void restOnBody(std::span<const uint32_t> of,
                    const DistanceField* field,
                    double nearing,
                    double standing);

    bool areSeamsNearlyShut(uint32_t panel) const { return m_cloth.beingSewn[panel] == 0 || m_nearlyShut[panel] != 0; }
    bool isSewn(std::size_t piece) const { return m_cloth.beingSewn[m_pieces[piece].panel] != 0; }
    bool keepsOffSkin(std::size_t piece) const;  // whether planes keep the cloth between its particles off the skin now
    void findPlanes(const Now& now);             // those under the triangles that moved
    void findSkin(std::size_t piece,
                  const DistanceField& field);  // under those of its triangles that isFoundAgain() names
    void measureFromEdge();
    bool isDeepInside(uint32_t i) const;
    void lead(uint32_t a,
              uint32_t b,
              double longest);
    void findCaught();    // the corners of triangles that are caught in the body
    void keepToPlanes();  // no part of a triangle is under one of its planes
    enum class Lift : std::uint8_t { ForGood, ForNow };
    void keepOffSkin(std::size_t piece,
                     Lift lift);
    bool liftOffSkin();  // the same for now, where garments are worn over each other: whether it did
    void putBack();      // what that lifted

    bool standsStill(uint32_t panel) const { return m_out[panel] != 0 || m_frozen[panel] != 0; }
    void readyContact(const std::atomic<bool>* stop =
                          nullptr);  // which particles of the cloth are looked at for cloth near cloth: made, or some panels left out
    void layClear(const std::vector<std::vector<std::optional<Vec3>>>& goesOnFrom);  // see Drape
    void layApart(std::span<const char> atEdge);  // `atEdge`: of each particle, whether it lies on the outline of its panel

    // The seams.
    Vec3 sewnTo(const Thread& thread) const;   // the place on the cloth its second particle is sewn to
    double gapOf(const Thread& thread) const;  // how much further the second of the two it sews is from there than the layers between
    void findFront();                          // the way the cloth faces at each stitch through layers
    // Puts the cloth beside the stitches through layers back on its side of the cloth it is sewn under or
    // over. Every pair is looked at once a step (`lookAtAll`), then only those that lay over each other.
    void keepLayersInOrder(bool lookAtAll);
    void takeSpeedOfOrder(double seconds);  // and they do not fly on by that
    void findGarments();
    void findWhatIsWornOver();  // which garment is over which, when sewing begins
    void findWrongSides();      // which cloth lies on the wrong side of another garment, at the start of a step
    void markWrongSides();      // and every few sub-steps, which of it is there still
    void putOnRightSides();     // that cloth moved towards its own side
    void listWhatTurns();       // what keepFromTurning() looks at in this step
    void keepFromTurning();
    struct Turns {
        uint32_t particle, garment;
        double mass;
    };
    std::vector<Turns> m_turns;
    struct Garment {
        Vec3 middle{}, moving{};
        double heavy = 0.0, turn = 0.0, spread = 0.0;
        double round = 0.0_rad_per_s;  // round the upright axis, taken away
        bool draped = false;
    };
    std::vector<uint32_t> m_garmentOf;  // of each panel
    std::vector<Garment> m_garments;

    bool isInsideOf(Vec3 at,
                    uint32_t garment) const;  // whether the cloth of the garment is round the point
    void findWaysOut();
    // Every triangle by the place it is at, to find those near a particle; and the way out of the cloth, at each and at each particle.
    void sortFaces(double cell);
    template <class Wanted, class Each>
    void facesNear(Vec3 at,
                   const double& within,
                   const Wanted& wanted,
                   const Each& each) const;
    double m_cell = 1.0;
    std::vector<std::pair<uint64_t, uint32_t>> m_facesByPlace;
    std::vector<Vec3> m_outOfFace;
    std::vector<Vec3> m_waysOut;  // of each triangle, as long as twice its area
    // The triangles of a garment in one such place, seen from afar as one: m_facesByPlace from `first` to `last`.
    struct Patch {
        uint64_t place = 0;
        uint32_t garment = 0, first = 0, last = 0;
        Vec3 middle, facing;  // as long as twice the area
        double reach = 0.0;
    };
    std::vector<Patch> m_patches, m_wholes;  // and patches near each other: m_patchesOfWholes from `first` to `last`
    std::vector<uint32_t> m_patchesOfWholes;
    std::vector<std::pair<uint64_t, uint32_t>> m_byWhole;
    // A particle that is on the wrong side of a triangle of another garment, or was when the step began.
    struct WrongSide {
        uint32_t particle = 0, face = 0;
        double way = 0.0;            // 1: it belongs outside the triangle, -1: inside
        std::optional<Vec3> inside;  // it is inside the other garment, not just behind that triangle: the way out of it from there
    };
    // How far the particle is on its own side of that triangle, along the way back to it; none when it is no longer over it.
    struct OffFace {
        std::array<double, 3> share{};
        Vec3 back{};
        double off = 0.0;
    };
    std::optional<OffFace> offFace(const WrongSide& one) const;
    std::vector<WrongSide> m_wrongSides;
    std::vector<std::vector<WrongSide>> m_wrongIn;
    std::vector<uint32_t> m_nearestUnder;  // of each particle: the nearest triangle of the garments worn under its own, at the latest look
    std::vector<Layered> m_layered;
    std::vector<LayeredSides> m_layeredSides;
    // keepLayersInOrder()'s, for takeSpeedOfOrder(): what it moved apart in this sub-step, and by how much in all.
    struct PutInOrder {
        std::array<uint32_t, 4> who{};
        std::array<double, 4> share{};  // of the way each goes along `way`; less than nothing: against it
        Vec3 way;
        double by = 0.0;
        double all = 0.0;  // how light they are together
    };
    std::vector<PutInOrder> m_putInOrder;
    std::vector<double> m_says;                             // of each thread: how much it says of the order just now, 0 to 1
    std::vector<std::vector<uint32_t>> m_nearIn;            // what each stretch of the pairs finds
    std::vector<uint32_t> m_layeredNow, m_layeredSidesNow;  // those of the two that lie over each other, or nearly, this step
    std::vector<std::array<uint32_t, 3>> m_throughFaces;    // the triangles at the first particle of each stitch through layers
    void checkTheSeams(double within);  // ends the sewing of each garment whose stitches are all this near, or given up on
    void sewAgain();                    // some threads are to be drawn in: sewing begins again
    void markDraped();                  // what takes part is draped
    void drape(uint32_t panel);         // one panel's cloth is draped
    void listOpenSeams();               // when sewing ends: those that are open now
    void measureOpenSeams();            // the listed ones again; those that have closed leave the list

    // Adds the time since the last lap to `part`. One clock reading: a step has a few dozen a sub-step.
    void lap(StepPart part);
    // Strips are worked on side by side, or borders, each by itself: work(piece, times). Nothing in it touches another
    // one's particles, so the cloth moves exactly as if they were worked on one after another.
    using PartTimes = std::array<double, stepParts>;
    template <class Work>
    void onEach(const std::vector<uint32_t>& pieces,
                const Work& work);
    // The time of work side by side, added to its parts as they shared it.
    void lapTogether();
    std::vector<PartTimes> m_partTimes;  // of each piece, the last time some were worked on
    StepTimes m_lastStep;
    std::vector<float> m_offCloth, m_outOfBody;  // cm, of each particle over the latest step, for watched()
    std::chrono::steady_clock::time_point m_lapFrom;

    double m_distanceFromBody = 0.0;  // clothDistanceFrom() this step's body
    Particles m_cloth;
    SelfContact m_contact;
    std::vector<Vec3> m_searchFirstAt;  // searchFirst(), until the next step
    std::vector<double> m_searchFirstFurther;
    double m_searchFirstWithin = 0.0;
    int m_substeps = 30;  // substeps()
    double m_time = 0.0;

    // Per panel.
    std::vector<uint32_t> m_firstOf;  // its first particle, or none
    std::vector<uint32_t> m_countOf;  // how many it has
    std::vector<char> m_out;          // whether it is left out
    std::vector<char> m_frozen;       // whether it stands still, with other cloth resting on it
    std::vector<Put> m_put;           // how it came to be where it is

    // A plane between the skin and a place on a triangle that is near it: the place stays `least` along `out`.
    struct Plane {
        std::array<uint32_t, 3> who{};
        std::array<float, 3> share{};
        std::array<float, 3> out{};
        float least = 0.0F;
    };
    struct OverSkin {
        std::array<uint32_t, 3> who{};
        double goodFor =
            -1.0;  // how far its corners may go from m_skinFoundAt before its planes are found again; less than 0: they are not found yet
        uint32_t places = 1;      // each of its sides is cut into so many parts, to look at the places between
        uint32_t planes = 0;      // how many of m_nearSkin are its, after those of the triangles before it
        double longest = 0.0_cm;  // its longest side in the flat pattern
        bool through = false;     // it goes right through the body
        bool letGo = false;       // it was caught there, pulled long, and is not out yet
    };
    std::vector<std::vector<OverSkin>> m_overSkin;  // of each piece: its triangles
    // Of each particle: where it was when the planes under its triangles were found, and nothing but that decides them. So it is
    // all that must be kept of them for cloth to go on as it would have. And of each panel, whether that is known.
    std::vector<Vec3> m_skinFoundAt;
    std::vector<std::uint8_t> m_skinIsFound;
    struct SkinAt {
        Contact nearest{}, onRounds{};
        bool isKnown = false;
    };
    std::vector<SkinAt> m_skinAt;         // and what the body says there, once it was asked
    std::vector<std::uint8_t> m_movedOn;  // findPlanes()'s: of each particle, whether it is somewhere else now
    bool isFoundAgain(const OverSkin& one) const {
        return one.goodFor < 0.0 || (m_movedOn[one.who[0]] | m_movedOn[one.who[1]] | m_movedOn[one.who[2]]) != 0;
    }
    std::vector<Vec3> m_lifted;                      // of each particle: how far liftOffSkin() moved it, until it is put back
    std::vector<std::vector<Plane>> m_nearSkin;      // of each piece: all their planes, one after another
    std::vector<std::vector<Plane>> m_nearSkinNext;  // where the next are written, before the two change places
    std::shared_ptr<const DistanceField> m_skin;     // the body the planes were found on
    std::vector<std::uint8_t> m_caught;  // of each particle: 1 at a triangle that goes right through the body, 2 where that is pulled long
    struct Led {
        uint32_t by = 0xFFFFFFFFU;  // the particle that leads it through the body; none: it is not led
        Vec3 out{};                 // and which way is out where that one lies
        Vec3 to{};                  // where that one lay when last looked at (lookAtLeaders)
        int now = 0, times = 0;     // for how long it is led, this time and in all
    };
    std::vector<Led> m_led;                // of each particle
    std::vector<uint32_t> m_ledNow;        // the particles that are led
    std::vector<double> m_fromEdge;        // of each particle
    std::vector<std::uint8_t> m_comesOut;  // of each particle: it was put inside the body and is on its way out
    std::vector<double> m_offSkin;         // of each particle: how far it keeps off the body in this step
    std::vector<double> m_clearance;       // of each particle: how far the body was when this step began, if within reach
    // Of each panel's fabric, in g cm2/s2: halfway between its warp's and its weft's, how much more its warp's
    // is than that, and which way its warp runs in the flat pattern.
    struct Stiffness {
        double middle = 0.0, lean = 0.0;
        Vec2 warp{};
    };
    std::vector<Stiffness> m_stiffness;
    std::vector<double> m_slowness;    // and its damping, in seconds: bending at one a second it pushes back as if bent by this much
    std::vector<char> m_covered;       // of each panel: a narrow piece is being sewn over it
    std::vector<char> m_narrow;        // of each panel
    std::vector<char> m_sewnToNarrow;  // of each panel
    std::vector<char> m_hasToTurn;     // of each panel: a seam gathers it, as a ruffle, or folds it

    // What holds the particles together.
    std::vector<Link> m_edges, m_folds;
    std::vector<Weave> m_weaves;  // every triangle of cloth that stretches, four at a time
    // Where a piece's m_edges, m_weaves, m_folds, m_bends and m_hinges end, and the next one's begin (those of seams come
    // after all). Its triangles are kept as they were cut by the edges or the weaves: cloth that is being sewn, or that
    // does not stretch, keeps their sides as long as they were cut. The threads pull far harder than anything does on
    // cloth that is worn, and would distort it.
    struct Ends {
        std::size_t edges = 0, weaves = 0, folds = 0, bends = 0, hinges = 0;
    };
    // Panels are worked on in pieces: strips of a panel, each particle in one, and the borders between them, which hold
    // what joins two strips. No two strips have a particle in common, and no two borders.
    struct Piece {
        uint32_t panel = 0;
        std::vector<uint32_t> particles;  // a border's are in its strips too
        bool stretches = false;
        Ends ends;
    };
    std::vector<Piece> m_pieces;
    std::vector<uint32_t> m_strips, m_borders;  // which of them are which
    Ends startOf(std::size_t piece) const { return piece == 0 ? Ends{} : m_pieces[piece - 1].ends; }
    void keepShape(std::size_t piece);
    std::vector<Bend> m_bends;                  // the same sides as m_folds
    std::vector<std::vector<Slowed>> m_slowed;  // of each piece
    using Row = std::array<float, 4>;           // a place or a speed, and a zero
    std::vector<Row> m_placeRows, m_speedRows;  // slowBending's, kept so that it makes no new ones in every sub-step
    std::vector<Hinge> m_hinges;                // creases: where the cloth is pressed, which m_folds and m_bends leave out
    // Across a seam whose fold has faded out, between two neighbouring stitches: the far corners of the
    // triangle on either side, kept apart as m_folds keeps those inside a panel, and the two triangles, kept
    // in one plane as m_bends keeps them; with the stitches' four particles (one side's and the particle it is
    // sewn to, twice) and how far the fold has faded, 0 to 1.
    struct SeamFoldEnds {
        std::array<uint32_t, 4> sewn{};
        double faded = 1.0;
    };
    std::vector<Link> m_seamFolds;
    std::vector<Bend> m_seamBends;
    std::vector<SeamFoldEnds> m_seamFoldEnds;
    std::vector<Thread> m_threads;
    // Where two panels go through each other, and round there.
    struct SpeedOfAll {
        Vec3 push{};  // speed times weight
        double weight = 0.0;
        Vec3 lost{};  // of push
    };
    std::vector<uint32_t> m_nearThrough, m_nearWith;  // the particles there since the last look; and of each: the first of its place
    std::vector<SpeedOfAll> m_speedOfAll;             // of the first of each place
    std::vector<double> m_speedNearThrough;           // how fast each of them was past its place when the sub-step began
    std::vector<char> m_isNearThrough;
    std::vector<Through> m_nearThroughOf;  // of what they were found
    std::vector<uint32_t> m_joined;        // the particles that are one point with others, point after point
    std::vector<uint32_t> m_joinedEnds;    // where each point's end in it
    std::vector<uint32_t> m_joinedWith;    // of each particle, as they are put together: another of its point, or itself
    std::vector<std::pair<uint32_t, uint32_t>> m_joinedPairs;  // the first of each point, and each of its particles
    std::vector<Vec3> m_joinedAt;                              // where each point was before cloth was pushed off cloth
    double m_fastest = 0.0_cm_per_s;                           // the furthest a particle went over the last step, by that step's time

    double m_thickness = 0.0;  // how thick the cloth is (PanelMesh::thickness): its thickest panel's

    // The seams.
    std::vector<uint8_t> m_nearlyShut;  // of each panel: each stitch of its garment has been, at one moment, within 2 cm
    std::vector<double> m_drawnInAt;    // of each panel: when its garment's last thread was drawn in; below zero while some still are
    struct SeamsOf {
        bool any = false;        // it has some
        bool drawnIn = true;     // all its threads
        double widest = 0.0_cm;  // its most open stitch
    };
    std::vector<SeamsOf> m_seamsOf;  // of each garment (m_garmentOf), as checkTheSeams found them last
    bool m_orderKnown = false;       // whether this cloth has been asked which garment is worn over which
    double m_pulledFor = 0.0_s;      // how long the seams have been pulled since sewing began, or began again
    void findShutGarments();
    std::vector<char> m_garmentShut;  // of each garment: all its threads were drawn in and its stitches, at one moment, within 2 cm
    std::vector<char> m_shutNow;      // and of each garment whether it is so just now
    std::vector<double> m_shutAfter;  // of each garment (m_garmentOf): seconds of pulling until its seams are shut
    std::vector<OpenSeam> m_open;
};

template <class Work>
void Solver::onEach(const std::vector<uint32_t>& pieces,
                    const Work& work) {
    if (pieces.empty()) {
        return;
    }
    constexpr std::size_t few = 512;  // particles: their work is done sooner than other threads join it
    m_partTimes.assign(pieces.size(), PartTimes{});
    const auto one = [&](std::size_t n) { work(std::size_t{pieces[n]}, m_partTimes[n]); };
    std::size_t particles = 0;
    for (const uint32_t piece : pieces) {
        particles += m_pieces[piece].particles.size();
    }
    if (particles < few) {
        for (std::size_t n = 0; n < pieces.size(); ++n) {
            one(n);
        }
    } else {
        spread(pieces.size(), one, WhenBusy::WorkAlone);
    }
    lapTogether();
}

}  // namespace twintailor::sim::xpbd
