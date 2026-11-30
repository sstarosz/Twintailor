// The seams of a cloth: how far apart they are, when sewing is over and which
// of them stayed open.

#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <vector>

#include "ClothShared.h"

namespace twintailor::sim {

namespace {

constexpr double givingUpAfter = 3.0;  // seconds after the last thread is drawn in, a stitch that will not close is left as it is

} // namespace

double Cloth::gapOf(const Thread& thread) const { return length(at_[thread.b] - at_[thread.a]); }

void Cloth::checkTheSeams() {
    if (seamsClosed_) return;
    if (std::ranges::any_of(threads_, [](const Thread& t) { return t.holds && t.left > 0.0; })) return;
    if (drawnInAt_ < 0.0) drawnInAt_ = time_;
    const bool allClosed = std::ranges::all_of(threads_, [&](const Thread& t) { return !t.holds || gapOf(t) <= closedWithin; });
    seamsClosed_ = allClosed || time_ - drawnInAt_ >= givingUpAfter;
    if (!seamsClosed_) return;
    markDraped();
    if (!allClosed) listOpenSeams();
}

void Cloth::sewAgain() {
    seamsClosed_ = false;
    drawnInAt_ = -1.0;
    open_.clear();
}

void Cloth::keepClosedSeams() {
    for (Thread& thread : threads_)
        if (gapOf(thread) <= closedWithin) thread.left = 0.0;
    checkTheSeams();
}

void Cloth::markDraped() {
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]] == 0) draped_[i] = 1;
}

void Cloth::listOpenSeams() {
    open_.clear();
    for (const Thread& thread : threads_) {
        if (!thread.holds || gapOf(thread) <= joinedWithin) continue;
        if (std::ranges::find(open_, thread.seam, &OpenSeam::seam) == open_.end()) open_.push_back({thread.seam});
    }
    measureOpenSeams();
}

// Run after every step: with no seam open, as is usual, it costs nothing.
void Cloth::measureOpenSeams() {
    for (OpenSeam& open : open_) {
        open.widest = 0.0;
        for (const Thread& thread : threads_)
            if (thread.holds && thread.seam == open.seam) open.widest = std::max(open.widest, gapOf(thread));
    }
    std::erase_if(open_, [](const OpenSeam& open) { return open.widest <= joinedWithin; });
}

} // namespace twintailor::sim
