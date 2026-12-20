#pragma once
// XPBD with small steps: every step is cut into short sub-steps, and in each the particles move freely and are then put
// right by one part of the solver after another: Lengths, Bends, Creases, Stitches, ClothContact and OnBody. Each part
// keeps its own memory and is given the places to put right. It is stable for any setting, and the same input always
// gives the same motion.
// (Macklin, Storey, Lu and others: "Small Steps in Physics Simulation", 2019.)

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "../Drape.h"
#include "Bends.h"
#include "ClothContact.h"
#include "Creases.h"
#include "Hand.h"
#include "Lengths.h"
#include "OnBody.h"
#include "FlatCloth.h"
#include "StepClock.h"
#include "Stitches.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Step.h"

namespace twintailor::sim {
struct Body;
}  // namespace twintailor::sim

namespace twintailor::sim::xpbd {

// What each of these is for is said at Cloth, which hands them on.
class Solver {
public:
    Solver(const ClothMesh& mesh, const Drape& given, Behaviour behaviour);

    void step(const Body& body, Watched watch);
    void pin(uint32_t panel, uint32_t point);
    void hold(uint32_t panel, uint32_t point, Vec3 to);
    void letGo();
    bool holding() const { return hand_.has_value(); }
    void leaveOut(const std::vector<uint32_t>& panels);

    const Placement& positions() const { return positions_; }
    double time() const { return time_; }
    double fastest() const { return fastest_; }
    bool sewing() const { return stitches_.sewing(); }
    std::vector<uint32_t> draped() const;
    const std::vector<OpenSeam>& openSeams() const { return stitches_.openSeams(); }
    bool sound() const;
    int substeps() const { return substeps_; }
    const StepTimes& lastStep() const { return lastStep_; }
    const std::vector<std::vector<float>>& watched() const { return watched_; }

    // For a cloth that goes on from this one. A panel is its index in the mesh.
    const Behaviour& behaviour() const { return behaviour_; }
    std::span<const Vec3> speeds(std::size_t panel) const;  // of its particles; none where it has no cloth
    bool isDraped(std::size_t panel) const { return draped_[panel] != 0; }
    Put put(std::size_t panel) const { return put_[panel]; }
    double closedAfterAChange() const { return stitches_.closedAfterAChange(at_); }  // how open a stitch carried over from this cloth may be and still count as closed

    void carry(std::size_t panel, const Motion& motion);  // its cloth goes along, drape and all; drawSeamsInAgain() follows
    void drawSeamsInAgain(double within);  // from where their sides are now, but for those this near
    void keepClosedSeams(double within);   // a stitch whose two sides are this near is closed already
    void countAsSewn();

private:
    struct Parts;  // what the constructor works out before the members, in Solver.cpp
    explicit Solver(Parts&& parts);

    std::optional<uint32_t> particleAt(uint32_t panel, uint32_t point) const;  // empty if the cloth has none there
    const Hand* hand() const { return hand_ ? &*hand_ : nullptr; }
    void shareOut();      // how much of a correction each particle takes: again whenever a lightness changed
    void drapeAll();      // what takes part is draped
    void show();          // positions_ from at_

    void liftPlacedPanels(double floor);  // those put under the floor since the last step
    double start(const Body& body);       // puts outside what was put inside; gives the fastest particle's speed
    void subStep(int which, double fastest, Watched watch, StepClock& clock);
    void moveFreely(std::size_t panel);
    void lookForCloth(double fastest, StepClock& clock);
    void keepSpeed(std::size_t panel, Watched watch);  // whatever movement is left
    void keepFromTurning();
    void finish(Watched watch);
    void keepWatched(Watched watch);
    // Panels are worked on side by side: work(panel, laps). Nothing in it touches another panel's particles, so the
    // cloth moves exactly as if they were worked on one after another.
    template <class Work>
    void onEachPanel(StepClock& clock, const Work& work);

    Behaviour behaviour_;
    FlatCloth cut_;
    int substeps_;
    double h_;  // seconds: a sub-step
    double time_;
    double fastest_ = 0.0;  // cm per second: the furthest a particle went over the last step, by that step's time

    // By panel.
    std::vector<char> out_;     // 1: it is left out
    std::vector<char> draped_;  // 1: it keeps its weight and friction while seams are drawn closed
    std::vector<Put> put_;
    Placement positions_;       // at_, as it is handed out

    // By particle.
    std::vector<Vec3> at_, speed_;
    std::vector<Vec3> before_;       // where it was as the sub-step began
    std::vector<Vec3> stepFrom_;     // and as the step began
    std::vector<Vec3> pushedApart_;  // how far cloth pushed it off cloth in this sub-step
    std::vector<double> lightness_;  // one over its mass; zero when it stands still: pinned, held or left out
    std::vector<double> own_;        // its lightness while it takes part and is not held
    std::vector<double> friction_;   // its fabric's

    Lengths lengths_;
    Bends bends_;
    Creases creases_;
    Stitches stitches_;
    ClothContact contact_;
    OnBody onBody_;
    std::optional<Hand> hand_;

    StepTimes lastStep_;
    std::vector<float> watching_;  // by particle, while a step adds up what is watched
    std::vector<std::vector<float>> watched_;
};

} // namespace twintailor::sim::xpbd
