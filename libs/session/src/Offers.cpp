#include "twintailor/session/Offers.h"

#include <array>

#include "twintailor/core/Document.h"
#include "twintailor/core/Fields.h"
#include "Offering.h"

namespace twintailor::session {

namespace {

constexpr std::array<Offered, 17> everything{{
    {Offer::Rectangle, "Rectangle", "a width and a height", true},
    {Offer::Circle, "Circle", "a radius; a sweep below 360 makes a slice", true},
    {Offer::RingSector, "Ring", "a whole ring or part of one, as for a circle skirt: inner length, sweep, depth", true},
    {Offer::Instance, "Instance", "the finished outline of another panel", true},
    {Offer::Curve, "Curve", "bend an edge into an arc", false},
    {Offer::FreeCurve, "Free curve", "shape an edge with two handles", false},
    {Offer::Line, "Line", "between two points on the outline (easier with the Line tool)", false},
    {Offer::AngledLine, "Angled line", "an internal line from a corner at an angle", false},
    {Offer::Cut, "Cut", "cut along a line and keep one side", false},
    {Offer::Mirror, "Mirror", "complete a half across one of its edges", false},
    {Offer::AdjustPoint, "Adjust point", "move one corner", false},
    {Offer::AddPoint, "Add point", "a new corner on an edge (easier with the Point tool)", false},
    {Offer::Scale, "Scale", "bigger or smaller along x and y (easier with the scale gizmo, R)", false},
    {Offer::SetLength, "Set length", "give one edge its own length, such as a trousers' waist and ankle", false},
    {Offer::Pleats, "Pleats", "fold cloth along a straight edge or a ring's inner edge (easier with the Pleats tool)", false},
    {Offer::Crease, "Crease", "fold cloth along a line, as pressed (easier with the Crease tool)", false},
    {Offer::Dart, "Dart", "a V into an edge, or with From edge a dart inside the panel (easier with the Dart tool, which sews it shut)",
     false},
}};

// The panel's latest line that is on, for what is made along one; none, and it is still to be chosen.
LineRef latestLine(const Document& doc,
                   PanelId panel) {
    LineRef latest{};
    for (const OpId op : doc.operations(panel)) {
        if (doc.enabled(op) && (std::holds_alternative<Line>(doc.get(op)) || std::holds_alternative<LineBetween>(doc.get(op)))) {
            latest = LineRef{op};
        }
    }
    return latest;
}

// What each starts as.
OpData startOf(const Document& doc,
               PanelId panel,
               Offer offer) {
    switch (offer) {
    case Offer::Rectangle: return Rect{.width = 20_cm, .height = 20_cm};
    case Offer::Circle: return Circle{.radius = 20_cm};
    case Offer::RingSector: return RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 60_cm};
    case Offer::Instance: {
        Instance instance{};
        for (const PanelId other : doc.panels()) {
            if (!(other == panel) && instance.source == PanelId{}) {
                instance.source = other;
            }
        }
        return instance;
    }
    case Offer::Curve: return Curve{.edge = {}, .bulge = 2_cm};
    case Offer::FreeCurve: return Bezier{.edge = {}, .startHandle = {0_cm, 0_cm}, .endHandle = {0_cm, 0_cm}};
    case Offer::Line: return LineBetween{};
    case Offer::AngledLine: return Line{.from = {}, .angle = 45_deg};
    case Offer::Cut: return Cut{.along = latestLine(doc, panel)};
    case Offer::Mirror: return Mirror{.across = {}};
    case Offer::AdjustPoint: return AdjustPoint{.corner = {}, .dx = 0_cm, .dy = 0_cm};
    case Offer::AddPoint: return AddPoint{.at = {{}, 0.5}};
    case Offer::Scale: return Scale{.x = 1.0, .y = 1.0};
    case Offer::SetLength: return SetLength{.edge = {}, .length = unchosenLength};
    case Offer::Pleats: return Pleats{.edge = {}, .count = 6.0, .depth = 2_cm};
    case Offer::Dart: return Dart{.at = {{}, 10_cm}};
    case Offer::Crease: return Crease{.line = latestLine(doc, panel)};
    }
    return Rect{.width = 20_cm, .height = 20_cm};
}

}  // namespace

std::vector<Offered> offersFor(const Document& doc,
                               PanelId panel) {
    const bool empty = doc.operations(panel).empty();
    std::vector<Offered> offers;
    for (const Offered& offer : everything) {
        if (offer.starting == empty) {
            offers.push_back(offer);
        }
    }
    return offers;
}

Added addOffered(Document& doc,
                 PanelId panel,
                 Offer offer) {
    const OpId added = std::visit([&](auto operation) { return OpId(doc.add(panel, std::move(operation))); }, startOf(doc, panel, offer));
    // An edge, corner or line it needs and has not got yet is chosen next.
    std::optional<ReferenceId> toChoose;
    const std::vector<ReferenceField> slots = references(doc.get(added));
    if (!slots.empty() && !std::holds_alternative<PanelId>(slots[0].value) && !isChosen(slots[0].value)) {
        toChoose = slots[0].id;
    }
    return {added, toChoose};
}

}  // namespace twintailor::session
