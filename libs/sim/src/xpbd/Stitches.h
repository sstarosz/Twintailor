#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "FlatCloth.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Step.h"

namespace twintailor::sim::xpbd {

// A stitch is a thread being drawn in: the two particles it sews are no further apart than the thread it has left, and
// the layers between.
struct Thread {
    std::uint32_t a = 0, b = 0;
    double left = 0.0;  // cm of thread still to be drawn in
    SeamId seam;
    bool holds = true;  // false while a panel it sews is left out
    // Through layers (Stitch::under): b is held behind the back of the cloth at a, `under` cm, as many layers as that
    // is fabric thicknesses; negative, in front of it.
    double under = 0.0;
    double apart = 0.0;  // cm: the layers between
    // Where on the cloth b is sewn to: a, or a place in from the edge at a (Stitch::lap), as shares of the corners of
    // the triangle it is in.
    std::array<std::uint32_t, 3> on{};
    std::array<double, 3> share{1.0, 0.0, 0.0};
    std::uint32_t firstFace = 0, faces = 0;  // through layers: the triangles at a
    Vec3 front{};  // the way the cloth at a faces; shorter the nearer a is to a fold, where it faces no one way
};

// The threads of the seams, the layers they hold in order, and whether the cloth is still being sewn. A list of
// particles or places is the whole cloth's.
class Stitches {
public:
    // `apart` is how far apart two layers lie on each other, `thickness` how thick one is. `onACrease` is 1 for
    // the particles of a crease's line.
    Stitches(const ClothMesh& mesh, const FlatCloth& cut, double thickness, double apart, std::span<const char> onACrease, std::span<const Vec3> at);

    std::span<const Thread> threads() const { return threads_; }

    // One sub-step: the threads are drawn in, the way the cloth faces is looked up, the threads pull.
    void drawIn(double by);
    void findFronts(std::span<const Vec3> at);
    void pull(std::span<const double> lightness, std::span<Vec3> at) const;
    // Puts the cloth beside the stitches through layers back on its side of the cloth it is sewn under or over.
    // Every pair is looked at once a step, with `lookAtAll`; then only those that lay over each other.
    void keepLayersInOrder(bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at);

    // Sewing lasts until every stitch has closed, or a few seconds more if one cannot.
    bool sewing() const { return !closed_; }
    // Each of these is true when sewing ended with it.
    bool checkSewing(std::span<const Vec3> at, double time);
    bool keepClosed(double within, std::span<const Vec3> at, double time);  // a stitch whose two sides are this near is closed already
    void countAsSewn(std::span<const Vec3> at);
    void drawInAgain(std::span<const Vec3> at);      // all of them, from where their sides are now
    void drawInMovedApart(std::span<const Vec3> at); // those whose sides were moved further apart than their thread
    void leaveOut(std::span<const char> panels, const FlatCloth& cut, std::span<const Vec3> at);  // by panel: 1 for those left out
    // How open sewing left a stitch, at most, and a little more.
    double closedAfterAChange(std::span<const Vec3> at) const;

    const std::vector<OpenSeam>& openSeams() const { return open_; }
    void measureOpenSeams(std::span<const Vec3> at);  // those that have closed leave the list

private:
    // Cloth beside a particle that a stitch holds under other cloth: `particle`, a neighbour of the stitch's second
    // particle, stays on that side of `face`, a triangle near its first.
    struct Layered {
        std::uint32_t particle = 0;
        std::array<std::uint32_t, 3> face{};
        std::uint32_t thread = 0;
    };
    // And a side of a triangle beside the second particle stays on that side of a side near the first.
    struct LayeredSides {
        std::array<std::uint32_t, 2> under{}, over{};
        std::uint32_t thread = 0;
    };
    void addThreads(const ClothMesh& mesh, const FlatCloth& cut, double thickness, double apart);
    void addLayers(const ClothMesh& mesh, const FlatCloth& cut, std::span<const char> onACrease);
    void sewAgain();
    void listOpenSeams(std::span<const Vec3> at);
    // Both tell whether the two lie over each other, or nearly; out of their order, they are moved back.
    bool keepInOrder(const Layered& one, bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at) const;
    bool keepInOrder(const LayeredSides& one, bool lookAtAll, std::span<const double> lightness, std::span<const Vec3> speed, std::span<Vec3> at) const;

    std::vector<Thread> threads_;
    std::vector<std::array<std::uint32_t, 3>> faces_;  // at the first particle of each stitch through layers
    std::vector<Layered> layered_;
    std::vector<LayeredSides> layeredSides_;
    std::vector<std::uint32_t> layeredNow_, layeredSidesNow_;  // of the two, those that lay over each other when all were looked at
    bool closed_ = false;
    double drawnInAt_ = -1.0;  // seconds: when the last thread was drawn in; below zero while some still are
    std::vector<OpenSeam> open_;
};

} // namespace twintailor::sim::xpbd
