#include "twintailor/session/GuideCommands.h"

#include <algorithm>
#include <cmath>

#include "Names.h"

namespace twintailor::session {

namespace {

bool guideNamed(const Document& doc, std::string_view name, std::optional<GuideId> except = std::nullopt) {
    return std::ranges::any_of(doc.guides(), [&](GuideId other) { return !(except && *except == other) && doc.get(other).name == name; });
}

// Why the panels cannot be used, or nothing.
std::string unknownPanel(const Document& doc, const std::vector<PanelId>& panels) {
    if (std::ranges::all_of(panels, [&](PanelId panel) { return doc.contains(panel); })) return {};
    return "A panel the guide is on is no longer there.";
}

} // namespace

std::expected<AddGuide::Done, std::string> AddGuide::apply(Document& doc, const Result&) const {
    if (std::string why = unknownPanel(doc, panels); !why.empty()) return std::unexpected(std::move(why));
    const std::string chosen = name.empty() ? firstFreeNumbered("guide", 1, [&](const std::string& free) { return guideNamed(doc, free); }) : name;
    if (guideNamed(doc, chosen)) return std::unexpected(std::format("There is already a guide named '{}'. Choose another name.", chosen));
    return Done{doc.add(Guide{.name = chosen, .direction = direction, .from = from, .distance = distance, .panels = panels})};
}

std::expected<Nothing, std::string> SetGuide::apply(Document& doc, const Result&) const {
    if (!doc.contains(guide)) return std::unexpected("That guide is no longer there.");
    if (value.name.find_first_not_of(" 	") == std::string::npos) return std::unexpected("A guide needs a name. Type one.");
    if (guideNamed(doc, value.name, guide)) return std::unexpected(std::format("There is already a guide named '{}'. Choose another name.", value.name));
    if (std::string why = unknownPanel(doc, value.panels); !why.empty()) return std::unexpected(std::move(why));
    doc.set(guide, value);
    return Nothing{};
}

std::expected<Nothing, std::string> MoveGuide::apply(Document& doc, const Result& before) const {
    if (!doc.contains(guide) || !doc.contains(panel)) return std::unexpected("That guide is no longer there.");
    const Guide& held = doc.get(guide);
    const std::optional<double> now = asNumber(held.distance);
    if (!now) return std::unexpected("This guide's distance comes from a formula. Change the formula in its card.");
    const std::vector<GuideLine>& lines = before.guidesOn(panel);
    const auto line = std::ranges::find(lines, guide, &GuideLine::guide);
    if (line == lines.end()) return std::unexpected("This guide has no line on that panel to drag.");
    // Where the pointer is, in the panel's own measures, across the line.
    const Panel& placed = doc.get(panel);
    const Vec2 own = turned(to - placed.at, -placed.angle);
    const bool level = held.direction == GuideDirection::Level;
    // Which way the distance grows: the line lies at `from` plus or minus it.
    double grows = level ? -1.0 : 1.0;
    if (const PanelSide* side = std::get_if<PanelSide>(&held.from)) grows = *side == PanelSide::Bottom || *side == PanelSide::Left ? 1.0 : -1.0;
    const double moved = std::round((*now + grows * ((level ? own.y : own.x) - line->at)) * 10.0) / 10.0;
    Guide changed = held;
    changed.distance = Expr(moved);
    doc.set(guide, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveGuide::apply(Document& doc, const Result&) const {
    if (!doc.contains(guide)) return std::unexpected("That guide is no longer there.");
    doc.remove(guide);
    return Nothing{};
}

} // namespace twintailor::session
