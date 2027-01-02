#include "twintailor/session/SettingCommands.h"

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/sim/Measure.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>

#include "twintailor/core/Text.h"
#include "Names.h"

namespace twintailor::session {

namespace {

bool nameTaken(const Document& doc,
               const std::string& name) {
    return !nameProblem(doc, name, "parameter").empty();
}

constexpr double& numberOf(Arrangement& place,
                           SpaceField field) {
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

// A plain number past a limit the field takes is that limit, and a count is whole; past a limit it may not be, it is left to be refused.
Expr heldToLimits(const OpData& operation,
                  FieldId id,
                  const Expr& value) {
    const std::optional<double> number = asNumber(value);
    if (!number) {
        return value;
    }
    for (const Field& field : fields(operation)) {
        if (field.id != id) {
            continue;
        }
        double held = *number;
        if (field.limits.lowIncluded) {
            held = std::max(held, field.limits.low);
        }
        if (field.limits.highIncluded) {
            held = std::min(held, field.limits.high);
        }
        return field.limits.whole ? std::round(held) : held;
    }
    return value;
}

void setPlace(Document& doc,
              const PanelField& of,
              double number) {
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

}  // namespace

std::expected<Nothing, std::string> SetField::apply(Document& doc,
                                                    const Result& before) const {
    if (const Param* parameter = std::get_if<Param>(&field)) {
        doc.set(*parameter, value);
    } else if (const OperationField* of = std::get_if<OperationField>(&field)) {
        doc.set(of->operation, of->field, pulled ? heldToLimits(doc.get(of->operation), of->field, value) : value);
    } else {
        const std::optional<double> number = valueOf(value, before);
        if (!number) {
            return std::unexpected("This works out to no number now.");
        }
        setPlace(doc, std::get<PanelField>(field), *number);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> RenamePanel::apply(Document& doc,
                                                       const Result&) const {
    if (name.find_first_not_of(" \t") == std::string::npos) {
        return std::unexpected("A panel needs a name. Type one, or press Escape to keep the old one.");
    }
    doc.rename(panel, name);
    return Nothing{};
}

std::expected<Nothing, std::string> SetConstruction::apply(Document& doc,
                                                           const Result&) const {
    doc.setConstruction(panel, construction);
    return Nothing{};
}

std::expected<Nothing, std::string> SetParticleDistance::apply(Document& doc,
                                                               const Result&) const {
    const std::optional<double> cm = asNumber(distance);
    if (!cm || *cm < finestParticleDistance || *cm > coarsestParticleDistance) {
        return std::unexpected("Between " + formatValue(finestParticleDistance, Unit::Length) + " and " +
                               formatValue(coarsestParticleDistance, Unit::Length) + ".");
    }
    for (const PanelId panel : panels) {
        doc.setParticleDistance(panel, cm);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetWearOrder::apply(Document& doc,
                                                        const Result&) const {
    const std::optional<double> number = asNumber(order);
    if (!number || *number < 0.0 || *number > outermostWearOrder || *number != std::floor(*number)) {
        return std::unexpected(
            std::format("A whole number from 0, next to the body, to {}: a jacket over a shirt is 1.", outermostWearOrder));
    }
    for (const PanelId panel : panels) {
        doc.setWearOrder(panel, static_cast<int>(*number));
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetSimulationMode::apply(Document& doc,
                                                             const Result&) const {
    for (const PanelId panel : panels) {
        doc.setSimulationMode(panel, simulationMode);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> HideBody::apply(Document& doc,
                                                    const Result&) const {
    doc.hideBody();
    return Nothing{};
}

std::expected<Nothing, std::string> ShowBody::apply(Document& doc,
                                                    const Result&) const {
    doc.showBody();
    return Nothing{};
}

std::expected<Nothing, std::string> SetGround::apply(Document& doc,
                                                     const Result&) const {
    doc.setGround(ground);
    return Nothing{};
}

std::expected<AddFabric::Done, std::string> AddFabric::apply(Document& doc,
                                                             const Result&) const {
    const auto taken = [&](const std::string& name) {
        return std::ranges::any_of(doc.fabrics(), [&](FabricId each) { return doc.get(each).name == name; });
    };
    Fabric another = fabric;
    if (taken(another.name)) {
        another.name = firstFreeNumbered(another.name + " ", 2, taken);
    }
    return Done{doc.add(std::move(another))};
}

std::expected<Nothing, std::string> RenameFabric::apply(Document& doc,
                                                        const Result&) const {
    if (name.find_first_not_of(" \t") == std::string::npos) {
        return std::unexpected("A fabric needs a name.");
    }
    Fabric renamed = doc.get(fabric);
    renamed.name = name;
    doc.set(fabric, std::move(renamed));
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveFabric::apply(Document& doc,
                                                        const Result&) const {
    if (doc.fabrics().size() == 1) {
        return std::unexpected("A pattern needs a fabric. Add another one first.");
    }
    doc.remove(fabric);
    return Nothing{};
}

std::expected<Nothing, std::string> SetPanelFabric::apply(Document& doc,
                                                          const Result&) const {
    for (const PanelId panel : panels) {
        doc.setFabric(panel, fabric);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetGrain::apply(Document& doc,
                                                    const Result&) const {
    if (!(std::abs(degrees) <= 180.0)) {
        return std::unexpected("Between -180° and 180°.");
    }
    for (const PanelId panel : panels) {
        const std::optional<PanelId> from = doc.cutAs(panel);
        doc.setGrain(panel, from && std::ranges::contains(panels, *from) ? std::nullopt : std::optional(degrees));
    }
    return Nothing{};
}

std::expected<Nothing, std::string> ColourFabric::apply(Document& doc,
                                                        const Result&) const {
    Fabric coloured = doc.get(fabric);
    coloured.front = front;
    coloured.back = back;
    doc.set(fabric, std::move(coloured));
    return Nothing{};
}

std::expected<Nothing, std::string> SetFabricNumber::apply(Document& doc,
                                                           const Result&) const {
    const FabricNumber& limits = *std::ranges::find(fabricNumbers, number, &FabricNumber::number);
    if (!limits.allows(value)) {
        return std::unexpected(
            std::format("Between {:g} and {:g}{}{}.", limits.least, limits.most, limits.unit.empty() ? "" : " ", limits.unit));
    }
    Fabric changed = doc.get(fabric);
    changed.*number = value;
    doc.set(fabric, std::move(changed));
    return Nothing{};
}

std::expected<AddParameter::Done, std::string> AddParameter::apply(Document& doc,
                                                                   const Result&) const {
    if (copyOf) {
        Parameter copy = doc.get(*copyOf);
        const std::string base = copy.name + "_copy";
        copy.name = nameTaken(doc, base) ? firstFreeNumbered(base, 2, [&](const std::string& free) { return nameTaken(doc, free); }) : base;
        return Done{doc.add(std::move(copy))};
    }
    std::string chosen = name;
    if (chosen.empty()) {
        chosen = firstFreeNumbered("p", 1, [&](const std::string& free) { return nameTaken(doc, free); });
    } else if (std::string why = nameProblem(doc, chosen, "parameter"); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    return Done{doc.add(Parameter{.name = chosen, .value = value, .unit = unit})};
}

std::expected<Nothing, std::string> RenameParameter::apply(Document& doc,
                                                           const Result&) const {
    static_cast<void>(doc.get(parameter));  // it is there
    if (std::string why = nameProblem(doc, name, "parameter", parameter); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    doc.rename(parameter, name);
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveParameter::apply(Document& doc,
                                                           const Result&) const {
    doc.remove(parameter);
    return Nothing{};
}

std::expected<Nothing, std::string> SetAvatar::apply(Document& doc,
                                                     const Result&) const {
    if (avatar && std::max(avatar->surface.points.size(), avatar->surface.triangles.size()) > mostOfAnAvatar) {
        return std::unexpected(std::format("this avatar has {} points and {} triangles, and a pattern holds at most {} of each. "
                                           "Reduce the model in the program it came from and load it again.",
                                           avatar->surface.points.size(), avatar->surface.triangles.size(), mostOfAnAvatar));
    }
    doc.setAvatar(avatar);
    // The measurements that are still placed are measured on the body as it now is.
    for (const MeasurementId id : doc.measurements()) {
        Measurement kept = doc.get(id);
        if (!kept.placed() || !doc.avatar()) {
            continue;
        }
        if (const std::optional<sim::Tape> tape = sim::tapeThrough(doc.avatar()->surface, kept.spots, kept.lie)) {
            kept.length = tape->length;
        } else {
            kept.spots.clear();
        }
        doc.set(id, std::move(kept));
    }
    return Nothing{};
}

}  // namespace twintailor::session
