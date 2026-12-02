#pragma once
// Internal: what core asks of a Document beyond its verbs: putting things into
// it under ids that were chosen earlier, which only reading a file needs, and
// going through its parameters, which evaluation does. Included only by
// core/*.cpp.

#include <algorithm>
#include <utility>

#include "twintailor/core/Document.h"

namespace twintailor {

struct DocumentAccess {
    // Each with its id and its `parameter`, in the document's order: there may be
    // very many, too many to look each up by its id.
    static const auto& parameters(const Document& doc) { return doc.parameters_; }
    static uint32_t nextId(const Document& doc) { return doc.nextId_; }
    static void used(Document& doc, uint32_t id) { doc.nextId_ = std::max(doc.nextId_, id + 1); }

    static void restore(Document& doc, Param id, Parameter parameter) {
        doc.parameters_.push_back({id, std::move(parameter)});
        used(doc, id.value);
    }
    static void restore(Document& doc, PanelId id, Panel panel) {
        doc.panels_.push_back({id, std::move(panel), {}});
        used(doc, id.value);
    }
    // The panel must have been restored already.
    static void restore(Document& doc, PanelId panel, OpId id, OpData data, bool enabled) {
        doc.entry(panel).operations.push_back({id, std::move(data), enabled});
        used(doc, id.value);
    }
    static void restore(Document& doc, SeamId id, Seam seam) {
        doc.seams_.push_back({id, std::move(seam)});
        used(doc, id.value);
    }
    static void restore(Document& doc, GuideId id, Guide guide) {
        doc.guides_.push_back({id, std::move(guide)});
        used(doc, id.value);
    }
    static void restore(Document& doc, MeasurementId id, Measurement measurement) {
        doc.measurements_.push_back({id, std::move(measurement)});
        used(doc, id.value);
    }
};

} // namespace twintailor
