#include "twintailor/core/Document.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <ranges>
#include <stdexcept>
#include <variant>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Find.h"
#include "internal/FieldAccess.h"

namespace twintailor {

namespace {

[[noreturn]] void unknown(const char* what) { throw std::out_of_range(std::format("twintailor::Document: unknown {}", what)); }

// The document keeps each kind of thing in a list of entries, each with its
// `id`. The entry with this id, or nullptr.
template <class Entries, class Id>
auto* find(Entries& entries,
           Id id) {
    return findBy(entries, id, [](const auto& e) { return e.id; });
}

// An operation's entry, in whichever panel holds it; nullptr if none does.
// A loop of its own: every lookup of an operation comes here, and searching a
// joined view of the panels' lists is three times as slow.
template <class Panels>
auto* findOperation(Panels& panels,
                    OpId operation) {
    for (auto& p : panels) {
        if (auto* found = find(p.operations, operation)) {
            return found;
        }
    }
    return decltype(find(panels.front().operations, operation)){};
}

// What a find found; throws for a handle the document doesn't hold.
template <class Entry>
Entry& known(Entry* entry,
             const char* what) {
    if (!entry) {
        unknown(what);
    }
    return *entry;
}

// Removes the entry with this id; returns how many went, 0 or 1.
template <class Entries, class Id>
std::size_t drop(Entries& entries,
                 Id id) {
    return std::erase_if(entries, [&](const auto& e) { return e.id == id; });
}

template <class Entries>
auto idsOf(const Entries& entries) {
    std::vector<decltype(entries.front().id)> ids(entries.size());
    std::ranges::transform(entries, ids.begin(), [](const auto& e) { return e.id; });
    return ids;
}

}  // namespace

// ---- PanelCopy --------------------------------------------------------------

PanelCopy::PanelCopy(PanelId source,
                     PanelId panel,
                     std::vector<std::pair<OpId, OpId>> operations)
    : m_source(source), m_panel(panel), m_operations(std::move(operations)) {}

OpId PanelCopy::operator[](OpId original) const {
    return orThrow(findBy(m_operations, original, &std::pair<OpId, OpId>::first),
                   "twintailor::PanelCopy: operation is not part of the copied panel")
        .second;
}

// ---- Private lookups --------------------------------------------------------

Document::ParameterEntry& Document::entry(Param parameter) { return known(find(m_parameters, parameter), "parameter"); }

Document::PanelEntry& Document::entry(PanelId panel) { return known(find(m_panels, panel), "panel"); }

Document::OperationEntry& Document::entry(OpId operation) { return known(findOperation(m_panels, operation), "operation"); }

OpId Document::append(PanelId panel,
                      OpData data) {
    PanelEntry& p = entry(panel);
    const OpId id{m_nextId++};
    p.operations.push_back({id, std::move(data), true});
    return id;
}

// ---- Parameters -------------------------------------------------------------

Param Document::add(Parameter parameter) {
    const Param id{m_nextId++};
    m_parameters.push_back({id, std::move(parameter)});
    return id;
}

void Document::set(Param parameter,
                   Expr value) {
    entry(parameter).parameter.value = std::move(value);
}

void Document::rename(Param parameter,
                      std::string name) {
    entry(parameter).parameter.name = std::move(name);
}

void Document::remove(Param parameter) {
    if (drop(m_parameters, parameter) == 0) {
        unknown("parameter");
    }
}

// ---- Panels -----------------------------------------------------------------

PanelId Document::add(Panel panel) {
    const PanelId id{m_nextId++};
    m_panels.push_back({id, std::move(panel), {}});
    return id;
}

PanelCopy Document::copy(PanelId source,
                         Panel description) {
    // Copy the operations first: adding a panel may move the source in memory.
    std::vector<OperationEntry> operations = entry(source).operations;

    std::vector<std::pair<OpId, OpId>> mapping;
    mapping.reserve(operations.size());
    for (OperationEntry& o : operations) {
        const OpId fresh{m_nextId++};
        mapping.emplace_back(o.id, fresh);
        o.id = fresh;
    }
    // A curve in the copy must bend the copy's rectangle, not the original's.
    for (OperationEntry& o : operations) {
        remapReferences(o.data, mapping);
    }

    const PanelId id{m_nextId++};
    m_panels.push_back({id, std::move(description), std::move(operations)});
    return {source, id, std::move(mapping)};
}

void Document::rename(PanelId panel,
                      std::string name) {
    entry(panel).panel.name = std::move(name);
}

void Document::place(PanelId panel,
                     Vec2 at) {
    entry(panel).panel.at = at;
}

void Document::turn(PanelId panel,
                    double degrees) {
    entry(panel).panel.angle = degrees;
}

void Document::arrange(PanelId panel,
                       Arrangement arrangement) {
    entry(panel).panel.arrangement = arrangement;
}

void Document::setConstruction(PanelId panel,
                               bool construction) {
    entry(panel).panel.construction = construction;
}

void Document::setParticleDistance(PanelId panel,
                                   std::optional<double> cm) {
    entry(panel).panel.particleDistance = cm;
}

void Document::setWearOrder(PanelId panel,
                            int order) {
    entry(panel).panel.wearOrder = order;
}

void Document::setSimulationMode(PanelId panel,
                                 SimulationMode simulationMode) {
    entry(panel).panel.simulationMode = simulationMode;
}

std::vector<PanelId> Document::panels(SimulationMode that) const {
    std::vector<PanelId> found = panels();
    std::erase_if(found, [&](PanelId panel) { return get(panel).simulationMode != that; });
    return found;
}

void Document::remove(PanelId panel) {
    if (drop(m_panels, panel) == 0) {
        unknown("panel");
    }
    const auto there = [&](const SeamStretch& s) { return s.panel == panel; };
    for (SeamEntry& e : m_seams) {
        std::erase_if(e.seam.a, there);
        std::erase_if(e.seam.b, there);
    }
    std::erase_if(m_seams, [](const SeamEntry& e) { return e.seam.a.empty() || e.seam.b.empty(); });
}

// ---- Seams ------------------------------------------------------------------

namespace {

// Throws for a side of no stretch; `known` throws for a panel the document doesn't hold.
template <class Known>
void check(const Seam& seam,
           Known&& known) {
    if (seam.a.empty() || seam.b.empty()) {
        throw std::invalid_argument("twintailor::Document: a seam needs a stretch on each side");
    }
    for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
        for (const SeamStretch& stretch : *side) {
            known(stretch.panel);
        }
    }
}

// The panels a seam is on, each once, in the order they come.
std::vector<PanelId> panelsOf(const Seam& seam) {
    std::vector<PanelId> panels;
    for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
        for (const SeamStretch& stretch : *side) {
            if (std::ranges::find(panels, stretch.panel) == panels.end()) {
                panels.push_back(stretch.panel);
            }
        }
    }
    return panels;
}

// Whether two seams sew the same places together (Seam::sewsAs), with
// `fits(panel of x, panel of y)` saying which panels count as the same.
template <class Fits>
bool sameSeam(const Seam& x,
              const Seam& y,
              Fits&& fits) {
    const auto sameSide = [&](const std::vector<SeamStretch>& p, const std::vector<SeamStretch>& q) {
        return std::ranges::equal(p, q, [&](const SeamStretch& s, const SeamStretch& t) {
            return fits(s.panel, t.panel) && s.from == t.from && s.to == t.to && s.forwards == t.forwards;
        });
    };
    const auto same = [&](const Seam& z) {
        return (sameSide(x.a, z.a) && sameSide(x.b, z.b)) || (sameSide(x.a, z.b) && sameSide(x.b, z.a));
    };
    return same(y) || same(y.turned());
}

// The seam with the stretches of one panel moved to another.
Seam moved(Seam seam,
           PanelId from,
           PanelId to) {
    for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
        for (SeamStretch& stretch : *side) {
            if (stretch.panel == from) {
                stretch.panel = to;
            }
        }
    }
    return seam;
}

// The seam as a mirrored instance has it. Its edges run the other way, so a place
// `at` along one is `1 - at` there and each stretch runs against its outline; both
// sides are then walked from their other end, which sews the same places together
// and leaves a whole edge as it was.
Seam mirrored(Seam seam) {
    for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
        std::ranges::reverse(*side);
        for (SeamStretch& s : *side) {
            s = {s.panel, {s.to.edge, 1.0 - s.to.at}, {s.from.edge, 1.0 - s.from.at}, s.forwards};
        }
    }
    return seam;
}

}  // namespace

SeamId Document::add(Seam seam) {
    check(seam, [&](PanelId panel) { entry(panel); });
    const SeamId id{m_nextId++};
    m_seams.push_back({id, std::move(seam)});
    return id;
}

void Document::set(SeamId seam,
                   Seam value) {
    check(value, [&](PanelId panel) { entry(panel); });
    known(find(m_seams, seam), "seam").seam = std::move(value);
}

void Document::remove(SeamId seam) {
    if (drop(m_seams, seam) == 0) {
        unknown("seam");
    }
}

SewnAsSource Document::sewAsSource(PanelId instance) {
    const std::optional<Instance> follows = instanceOf(instance);  // throws if unknown
    if (!follows) {
        return {};
    }
    const PanelId source = follows->source;

    // Whether `panel` follows `other` the way `instance` follows its source.
    const auto alike = [&](PanelId panel, PanelId other) {
        const std::optional<Instance> its = instanceOf(panel);
        return its && its->source == other && its->mirrored == follows->mirrored;
    };
    // Whether a seam like `copy` is there, its stretches on `fixed` on that panel and the others on a follower
    // of the panel `copy` has them on.
    const auto there = [&](const Seam& copy, PanelId fixed) {
        return std::ranges::any_of(m_seams, [&](const SeamEntry& e) {
            return sameSeam(e.seam, copy, [&](PanelId have, PanelId want) { return want == fixed ? have == fixed : alike(have, want); });
        });
    };

    // The instance's edges sewn by hand: by a seam that is no copy of one of the source's. A copy of the source's
    // seams is not added to them, or the edge would be sewn twice.
    const auto copyOfSourceSeam = [&](const Seam& seam) {
        const auto fits = [&](PanelId have, PanelId want) { return have == instance ? want == source : have == want || alike(have, want); };
        return std::ranges::any_of(m_seams, [&](const SeamEntry& e) {
            return e.seam.sews(source) && sameSeam(seam, follows->mirrored ? mirrored(e.seam) : e.seam, fits);
        });
    };
    std::vector<EdgeRef> byHand;
    for (const SeamEntry& e : m_seams) {
        if (!e.seam.sews(instance) || copyOfSourceSeam(e.seam)) {
            continue;
        }
        for (const std::vector<SeamStretch>* side : {&e.seam.a, &e.seam.b}) {
            for (const SeamStretch& stretch : *side) {
                if (stretch.panel == instance) {
                    byHand.insert(byHand.end(), {stretch.from.edge, stretch.to.edge});
                }
            }
        }
    }
    const auto sewnElsewhere = [&](const Seam& copy) {
        for (const std::vector<SeamStretch>* side : {&copy.a, &copy.b}) {
            for (const SeamStretch& stretch : *side) {
                if (stretch.panel == instance &&
                    (std::ranges::contains(byHand, stretch.from.edge) || std::ranges::contains(byHand, stretch.to.edge))) {
                    return true;
                }
            }
        }
        return false;
    };

    SewnAsSource done;
    const std::vector<SeamEntry> before = m_seams;  // adding to m_seams moves it
    for (const SeamEntry& entry : before) {
        if (!entry.seam.sews(source)) {
            continue;
        }
        const std::vector<PanelId> panels = panelsOf(entry.seam);
        if (panels.size() > 2) {
            continue;  // a seam over more than two panels is not followed
        }
        // Its other side goes to a follower of the same kind: mirrored too, when this one is.
        const Seam followed = follows->mirrored ? mirrored(entry.seam) : entry.seam;
        Seam copy = moved(followed, source, instance);
        if (panels.size() == 1) {
            if (std::ranges::any_of(m_seams, [&](const SeamEntry& e) { return sameSeam(e.seam, copy, std::equal_to<>{}); })) {
                continue;
            }
        } else {
            const PanelId neighbour = panels[0] == source ? panels[1] : panels[0];
            if (there(copy, instance)) {
                continue;
            }
            // The source itself is never the other side, even when it follows the neighbour.
            auto newestFirst = m_panels | std::views::reverse;
            const auto partner = std::ranges::find_if(newestFirst, [&](const PanelEntry& p) {
                return p.id != source && alike(p.id, neighbour) && !there(moved(followed, neighbour, p.id), p.id);
            });
            if (partner == newestFirst.end()) {
                continue;
            }
            copy = moved(copy, neighbour, partner->id);
        }
        if (sewnElsewhere(copy)) {
            ++done.left;
            continue;
        }
        done.added.push_back(add(std::move(copy)));
    }
    return done;
}

std::vector<SeamId> Document::sewAsOriginals(std::span<const PanelCopy> copies) {
    const auto copyOf = [&](PanelId original) { return std::ranges::find(copies, original, &PanelCopy::source); };
    // An edge named in the copy as it is in the original; one of another panel (an instance's source) stays.
    const auto inCopy = [](const PanelCopy& copy, EdgeRef edge) {
        const auto remap = [&](OpId& id) {
            if (const auto* pair = findBy(copy.m_operations, id, &std::pair<OpId, OpId>::first)) {
                id = pair->second;
            }
        };
        remap(edge.op);
        for (OpId& id : edge.via) {
            remap(id);
        }
        return edge;
    };
    std::vector<SeamId> added;
    const std::vector<SeamEntry> before = m_seams;  // adding to m_seams moves it
    for (const SeamEntry& entry : before) {
        const std::vector<PanelId> panels = panelsOf(entry.seam);
        if (!std::ranges::all_of(panels, [&](PanelId panel) { return copyOf(panel) != copies.end(); })) {
            continue;
        }
        Seam copy = entry.seam;
        for (std::vector<SeamStretch>* side : {&copy.a, &copy.b}) {
            for (SeamStretch& stretch : *side) {
                const PanelCopy& to = *copyOf(stretch.panel);
                stretch = {to.panel(),
                           {inCopy(to, stretch.from.edge), stretch.from.at},
                           {inCopy(to, stretch.to.edge), stretch.to.at},
                           stretch.forwards};
            }
        }
        added.push_back(add(std::move(copy)));
    }
    return added;
}

// ---- Operations -------------------------------------------------------------

void Document::set(OpId operation,
                   FieldId field,
                   Expr value) {
    Expr* target = fieldAt(entry(operation).data, field.index);
    if (!target) {
        throw std::out_of_range("twintailor::Document: the operation has no such field");
    }
    *target = std::move(value);
}

void Document::set(OpId operation,
                   ReferenceId reference,
                   const Reference& value) {
    switch (setReferenceAt(entry(operation).data, reference.index, value)) {
    case ReferenceChange::Done: return;
    case ReferenceChange::NoSuchReference: throw std::out_of_range("twintailor::Document: the operation has no such reference");
    case ReferenceChange::WrongKind:
        throw std::invalid_argument("twintailor::Document: that kind of thing cannot be used for this reference");
    }
}

void Document::remove(OpId operation) { drop(entry(panelOf(operation)).operations, operation); }

void Document::setEnabled(OpId operation,
                          bool enabled) {
    entry(operation).enabled = enabled;
}
void Document::rename(OpId operation,
                      std::string name) {
    entry(operation).name = std::move(name);
}

void Document::move(OpId operation,
                    std::size_t index) {
    std::vector<OperationEntry>& ops = entry(panelOf(operation)).operations;
    if (index >= ops.size()) {
        throw std::out_of_range("twintailor::Document: move index is past the end of the panel");
    }
    const auto it = std::ranges::find(ops, operation, &OperationEntry::id);
    const auto target = ops.begin() + static_cast<std::ptrdiff_t>(index);
    if (it < target) {
        std::ranges::rotate(it, it + 1, target + 1);
    } else {
        std::ranges::rotate(target, it, it + 1);
    }
}

// ---- Fabrics ----------------------------------------------------------------

FabricId Document::add(Fabric fabric) {
    const FabricId id{m_nextId++};
    m_fabrics.push_back({id, std::move(fabric)});
    return id;
}

void Document::set(FabricId fabric,
                   Fabric value) {
    known(find(m_fabrics, fabric), "fabric").fabric = std::move(value);
}

void Document::remove(FabricId fabric) {
    static_cast<void>(get(fabric));
    if (m_fabrics.size() == 1) {
        throw std::invalid_argument("twintailor::Document: the only fabric cannot be removed");
    }
    drop(m_fabrics, fabric);
    for (PanelEntry& p : m_panels) {
        if (p.panel.fabric == fabric) {
            p.panel.fabric.reset();
        }
    }
}

void Document::setFabric(PanelId panel,
                         std::optional<FabricId> fabric) {
    if (fabric) {
        static_cast<void>(get(*fabric));
    }
    entry(panel).panel.fabric = fabric;
}

std::vector<FabricId> Document::fabrics() const { return idsOf(m_fabrics); }

bool Document::contains(FabricId fabric) const { return find(m_fabrics, fabric) != nullptr; }

const Fabric& Document::get(FabricId fabric) const { return known(find(m_fabrics, fabric), "fabric").fabric; }

FabricId Document::fabricOf(PanelId panel) const {
    for (std::size_t depth = 0; depth < m_panels.size(); ++depth) {  // panels that follow each other in a loop end the chain
        if (const std::optional<FabricId>& own = get(panel).fabric) {
            return *own;
        }
        const std::optional<PanelId> from = cutAs(panel);
        if (!from) {
            break;
        }
        panel = *from;
    }
    return m_fabrics.front().id;
}

void Document::setGrain(PanelId panel,
                        std::optional<double> grain) {
    entry(panel).panel.grain = grain;
}

double Document::grainOf(PanelId panel) const {
    bool mirrored = false;
    for (std::size_t depth = 0; depth < m_panels.size(); ++depth) {  // as fabricOf
        if (const std::optional<double>& own = get(panel).grain) {
            return std::remainder(mirrored ? -*own : *own, 360.0);
        }
        const std::optional<PanelId> from = cutAs(panel);
        if (!from) {
            break;
        }
        if (const std::optional<Instance> instance = instanceOf(panel)) {
            mirrored = mirrored != instance->mirrored;
        }
        panel = *from;
    }
    return 0.0;
}

// ---- The avatar -------------------------------------------------------------

void Document::setAvatar(std::shared_ptr<const Avatar> avatar) {
    // A spot means the same place only on a body with the same triangles.
    if (m_avatar && (!avatar || avatar->surface.triangles != m_avatar->surface.triangles)) {
        for (MeasurementEntry& e : m_measurements) {
            e.measurement.spots.clear();
        }
    }
    m_avatar = std::move(avatar);
}

// ---- Measurements -----------------------------------------------------------

MeasurementId Document::add(Measurement measurement) {
    const MeasurementId id{m_nextId++};
    m_measurements.push_back({id, std::move(measurement)});
    return id;
}

void Document::set(MeasurementId measurement,
                   Measurement value) {
    known(find(m_measurements, measurement), "measurement").measurement = std::move(value);
}

void Document::remove(MeasurementId measurement) {
    if (drop(m_measurements, measurement) == 0) {
        unknown("measurement");
    }
}

std::vector<MeasurementId> Document::measurements() const { return idsOf(m_measurements); }

bool Document::contains(MeasurementId measurement) const { return find(m_measurements, measurement) != nullptr; }

const Measurement& Document::get(MeasurementId measurement) const {
    return known(find(m_measurements, measurement), "measurement").measurement;
}

// ---- Reading ----------------------------------------------------------------

std::vector<Param> Document::parameters() const { return idsOf(m_parameters); }

std::vector<PanelId> Document::panels() const { return idsOf(m_panels); }

std::vector<OpId> Document::operations(PanelId panel) const { return idsOf(known(find(m_panels, panel), "panel").operations); }

std::vector<SeamId> Document::seams() const { return idsOf(m_seams); }

PanelId Document::panelOf(OpId operation) const {
    for (const PanelEntry& p : m_panels) {
        if (find(p.operations, operation)) {
            return p.id;
        }
    }
    unknown("operation");
}

bool Document::enabled(OpId operation) const { return known(findOperation(m_panels, operation), "operation").enabled; }
const std::string& Document::name(OpId operation) const { return known(findOperation(m_panels, operation), "operation").name; }

std::optional<Instance> Document::instanceOf(PanelId panel) const {
    const std::vector<OperationEntry>& operations = known(find(m_panels, panel), "panel").operations;
    const auto first = std::ranges::find_if(operations, &OperationEntry::enabled);
    if (first == operations.end() || !std::holds_alternative<Instance>(first->data)) {
        return std::nullopt;
    }
    return std::get<Instance>(first->data);
}

std::optional<PanelId> Document::splitFrom(PanelId panel) const {
    const std::vector<OperationEntry>& operations = known(find(m_panels, panel), "panel").operations;
    const Offcut* offcut = operations.empty() ? nullptr : std::get_if<Offcut>(&operations.front().data);
    if (!offcut || !contains(offcut->of.id)) {
        return std::nullopt;
    }
    return panelOf(offcut->of.id);
}

std::optional<PanelId> Document::cutAs(PanelId panel) const {
    if (const std::optional<Instance> instance = instanceOf(panel)) {
        return contains(instance->source) ? std::optional(instance->source) : std::nullopt;
    }
    return splitFrom(panel);
}

PanelId Document::wholeOf(PanelId panel) const {
    for (std::size_t depth = 0; depth < m_panels.size(); ++depth) {  // panels cut from each other in a loop end the chain
        const std::optional<PanelId> from = splitFrom(panel);
        if (!from) {
            break;
        }
        panel = *from;
    }
    return panel;
}

bool Document::contains(Param parameter) const { return find(m_parameters, parameter) != nullptr; }

bool Document::contains(PanelId panel) const { return find(m_panels, panel) != nullptr; }

bool Document::contains(OpId operation) const { return findOperation(m_panels, operation) != nullptr; }

bool Document::contains(SeamId seam) const { return find(m_seams, seam) != nullptr; }

const Parameter& Document::get(Param parameter) const { return known(find(m_parameters, parameter), "parameter").parameter; }

const Panel& Document::get(PanelId panel) const { return known(find(m_panels, panel), "panel").panel; }

const OpData& Document::get(OpId operation) const { return known(findOperation(m_panels, operation), "operation").data; }

const Seam& Document::get(SeamId seam) const { return known(find(m_seams, seam), "seam").seam; }

}  // namespace twintailor
