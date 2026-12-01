#include "twintailor/session/SettingCommands.h"

#include "twintailor/sim/Measure.h"

#include <algorithm>
#include <format>
#include <optional>

#include "twintailor/core/Text.h"
#include "Names.h"

namespace twintailor::session {

namespace {

bool parameterNamed(const Document& doc, const std::string& name, std::optional<Param> but = std::nullopt) {
    return std::ranges::any_of(doc.parameters(), [&](Param other) { return !(but && other == *but) && doc.get(other).name == name; });
}

// Why `name` can't be the name of a parameter (`self`, if it exists already); empty if it can.
std::string nameProblem(const Document& doc, const std::string& name, std::optional<Param> self = std::nullopt) {
    if (!canBeTypedInFormulas(name))
        return "'" + name + "' can't be a parameter name. Use letters, digits and underscores, starting with a letter; "
               "not pi, min, max, abs, clamp, cm, mm or deg.";
    if (parameterNamed(doc, name, self)) return "There is already a parameter named '" + name + "'. Choose another name.";
    return {};
}

constexpr double& numberOf(Arrangement& place, SpaceField field) {
    switch (field) {
    case SpaceField::X: return place.at.x;
    case SpaceField::Y: return place.at.y;
    case SpaceField::Z: return place.at.z;
    case SpaceField::Turn: return place.turn;
    case SpaceField::Tilt: return place.tilt;
    case SpaceField::Roll: return place.roll;
    case SpaceField::Wrap: break;
    }
    return place.wrap;
}

void setPlace(Document& doc, const PanelField& of, double number) {
    const Panel& panel = doc.get(of.panel);
    if (const SpaceField* space = std::get_if<SpaceField>(&of.field)) {
        Arrangement next = panel.arrangement;
        next.placed = true;
        numberOf(next, *space) = number;
        doc.arrange(of.panel, next);
        return;
    }
    const TableField table = std::get<TableField>(of.field);
    if (table == TableField::Angle) {
        doc.turn(of.panel, number);
        return;
    }
    Vec2 at = panel.at;
    (table == TableField::X ? at.x : at.y) = number;
    doc.place(of.panel, at);
}

} // namespace

std::expected<Nothing, std::string> SetField::apply(Document& doc, const Result& before) const {
    if (const Param* parameter = std::get_if<Param>(&field)) {
        doc.set(*parameter, value);
    } else if (const OperationField* of = std::get_if<OperationField>(&field)) {
        doc.set(of->operation, of->field, value);
    } else {
        const std::optional<double> number = valueOf(value, before);
        if (!number) return std::unexpected("This works out to no number now.");
        setPlace(doc, std::get<PanelField>(field), *number);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> RenamePanel::apply(Document& doc, const Result&) const {
    if (name.find_first_not_of(" \t") == std::string::npos) return std::unexpected("A panel needs a name. Type one, or press Escape to keep the old one.");
    doc.rename(panel, name);
    return Nothing{};
}

std::expected<Nothing, std::string> SetConstruction::apply(Document& doc, const Result&) const {
    doc.setConstruction(panel, construction);
    return Nothing{};
}

std::expected<Nothing, std::string> SetParticleDistance::apply(Document& doc, const Result&) const {
    const std::optional<double> cm = asNumber(distance);
    if (!cm || *cm < finestParticleDistance || *cm > coarsestParticleDistance)
        return std::unexpected("Between " + formatValue(finestParticleDistance, Unit::Length) + " and " + formatValue(coarsestParticleDistance, Unit::Length) + ".");
    doc.setParticleDistance(panel, *cm);
    return Nothing{};
}

std::expected<AddParameter::Done, std::string> AddParameter::apply(Document& doc, const Result&) const {
    std::string chosen = name;
    if (chosen.empty()) {
        chosen = firstFreeNumbered("p", 1, [&](const std::string& free) { return parameterNamed(doc, free); });
    } else if (std::string why = nameProblem(doc, chosen); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    return Done{doc.add(Parameter{.name = chosen, .value = value, .unit = unit})};
}

std::expected<Nothing, std::string> RenameParameter::apply(Document& doc, const Result&) const {
    static_cast<void>(doc.get(parameter));  // it is there
    if (std::string why = nameProblem(doc, name, parameter); !why.empty()) return std::unexpected(std::move(why));
    doc.rename(parameter, name);
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveParameter::apply(Document& doc, const Result&) const {
    doc.remove(parameter);
    return Nothing{};
}

std::expected<Nothing, std::string> SetAvatar::apply(Document& doc, const Result&) const {
    if (avatar && std::max(avatar->surface.points.size(), avatar->surface.triangles.size()) > mostOfAnAvatar)
        return std::unexpected(std::format("this avatar has {} points and {} triangles, and a pattern holds at most {} of each. "
                                           "Reduce the model in the program it came from and load it again.",
                                           avatar->surface.points.size(), avatar->surface.triangles.size(), mostOfAnAvatar));
    doc.setAvatar(avatar);
    // The measurements that are still placed are measured on the body as it now is.
    for (const MeasurementId id : doc.measurements()) {
        Measurement kept = doc.get(id);
        if (!kept.at || !doc.avatar()) continue;
        if (const std::optional<sim::Tape> tape = sim::tapeRound(doc.avatar()->surface, *kept.at, kept.lie)) kept.length = tape->length;
        else kept.at.reset();
        doc.set(id, std::move(kept));
    }
    return Nothing{};
}

} // namespace twintailor::session
