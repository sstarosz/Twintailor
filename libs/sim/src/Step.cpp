#include "twintailor/sim/Step.h"

#include <algorithm>
#include <functional>

namespace twintailor::sim {

std::string_view nameOf(Watched what) {
    switch (what) {
    case Watched::Nothing: return "Nothing";
    case Watched::PairsLookedAt: return "Pairs looked at";
    case Watched::PushedOffCloth: return "Pushed off cloth";
    case Watched::PushedOutOfBody: return "Pushed out of the body";
    case Watched::Stretch: return "Stretch";
    case Watched::Tangled: return "Tangled";
    }
    return "";
}

double topOf(Watched what,
             const std::vector<std::vector<float>>& values) {
    if (what == Watched::Stretch) {
        return 0.1;
    }
    if (what == Watched::Tangled) {
        return 1.0;
    }
    double most = 0.0;
    for (const std::vector<float>& panel : values) {
        for (const float value : panel) {
            most = std::max(most, static_cast<double>(value));
        }
    }
    return most;
}

double StepTimes::of(const StepGroup& group) const {
    double all = 0.0;
    for (auto part = static_cast<std::size_t>(group.first); part <= static_cast<std::size_t>(group.last); ++part) {
        all += milliseconds[part];
    }
    return all;
}

double StepTimes::whole() const { return std::ranges::fold_left(milliseconds, 0.0, std::plus<>()); }

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::Start: return "Start";
    case StepPart::Boxes: return "Boxes round the cloth";
    case StepPart::Search: return "Find the pairs";
    case StepPart::Order: return "Put in order";
    case StepPart::Room: return "Room to move";
    case StepPart::Crossings: return "Find what goes through";
    case StepPart::MoveOut: return "Move it out";
    case StepPart::Move: return "Move";
    case StepPart::Bends: return "Bends";
    case StepPart::Edges: return "Lengths";
    case StepPart::Folds: return "Folds";
    case StepPart::Stitches: return "Pull the threads";
    case StepPart::Layers: return "Layers in order";
    case StepPart::Front: return "Which way is front";
    case StepPart::StayInRoom: return "Stay in room";
    case StepPart::PushApart: return "Push off cloth";
    case StepPart::Body: return "Out of the body";
    case StepPart::Friction: return "Friction";
    case StepPart::Speed: return "New speed";
    case StepPart::SlowBending: return "Slowed bending";
    case StepPart::Turning: return "Kept from turning";
    case StepPart::Seams: return "Seams and hand-out";
    }
    return "";
}

}  // namespace twintailor::sim
