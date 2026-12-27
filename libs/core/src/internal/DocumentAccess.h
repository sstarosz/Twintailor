#pragma once

#include <algorithm>
#include <utility>

#include "twintailor/core/Document.h"

namespace twintailor {

struct DocumentAccess {
    // Each with its id and its `parameter`, in the document's order: there may be
    // very many, too many to look each up by its id.
    static const auto& parameters(const Document& doc) { return doc.m_parameters; }
    static uint32_t nextId(const Document& doc) { return doc.m_nextId; }
    static void used(Document& doc,
                     uint32_t id) {
        doc.m_nextId = std::max(doc.m_nextId, id + 1);
    }

    static void restore(Document& doc,
                        Param id,
                        Parameter parameter) {
        doc.m_parameters.push_back({id, std::move(parameter)});
        used(doc, id.value);
    }
    static void restore(Document& doc,
                        PanelId id,
                        Panel panel) {
        doc.m_panels.push_back({id, std::move(panel), {}});
        used(doc, id.value);
    }
    // The panel must have been restored already.
    static void restore(Document& doc,
                        PanelId panel,
                        OpId id,
                        OpData data,
                        bool enabled,
                        std::string name) {
        doc.entry(panel).operations.push_back({id, std::move(data), enabled, std::move(name)});
        used(doc, id.value);
    }
    static void restore(Document& doc,
                        SeamId id,
                        Seam seam) {
        doc.m_seams.push_back({id, std::move(seam)});
        used(doc, id.value);
    }
    static void restore(Document& doc,
                        MeasurementId id,
                        Measurement measurement) {
        doc.m_measurements.push_back({id, std::move(measurement)});
        used(doc, id.value);
    }
    static void restore(Document& doc,
                        FabricId id,
                        Fabric fabric) {
        doc.m_fabrics.push_back({id, std::move(fabric)});
        used(doc, id.value);
    }
    // The fabric a new document has makes way for those of a file.
    static void clearFabrics(Document& doc) { doc.m_fabrics.clear(); }
};

}  // namespace twintailor
