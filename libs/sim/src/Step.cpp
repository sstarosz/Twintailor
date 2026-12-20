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

double topOf(Watched what, const std::vector<std::vector<float>>& values) {
    if (what == Watched::Stretch) return 0.1;
    if (what == Watched::Tangled) return 1.0;
    double most = 0.0;
    for (const std::vector<float>& panel : values)
        for (const float value : panel) most = std::max(most, static_cast<double>(value));
    return most;
}

double StepTimes::search() const {
    double all = 0.0;
    for (const StepPart part : searchParts) all += of(part);
    return all;
}

double StepTimes::whole() const { return std::ranges::fold_left(milliseconds, 0.0, std::plus<>()); }

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::Start: return "Start";
    case StepPart::Boxes: return "Search: boxes";
    case StepPart::Search: return "Search: pairs";
    case StepPart::Order: return "Search: order";
    case StepPart::Room: return "Search: room to move";
    case StepPart::Untangle: return "Untangle";
    case StepPart::Move: return "Move";
    case StepPart::Bends: return "Bends";
    case StepPart::Edges: return "Edges";
    case StepPart::Folds: return "Folds";
    case StepPart::Stitches: return "Stitches";
    case StepPart::ClothApart: return "Cloth off cloth";
    case StepPart::Body: return "Body and floor";
    case StepPart::Speed: return "Speed";
    case StepPart::Seams: return "Seams and hand-out";
    }
    return "";
}

} // namespace twintailor::sim
