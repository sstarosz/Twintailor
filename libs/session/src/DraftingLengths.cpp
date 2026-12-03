#include "twintailor/session/Drafting.h"

#include <variant>

#include "DraftingShared.h"
#include "LengthSettings.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// A field that is nothing but a parameter's name: what is typed for it is the parameter's value.
void nameIn(Outcome::LengthField& field, const Document& doc, const Field& setting) {
    const std::optional<Param> named = asParameter(setting.value);
    if (!named || !doc.contains(*named)) return;
    field.parameter = named;
    field.parameterName = doc.get(*named).name;
}

// What a window needs to let a length be typed: the field, and whether it is the
// edge's own or its shape's, which end an own one keeps, and whether the other is on offer.
Outcome::LengthField lengthFieldFor(const Document& doc, const EdgeRef& shown, const LengthSetting& setting) {
    const OpData& data = doc.get(setting.operation);
    Outcome::LengthField field{.operation = setting.operation, .field = setting.field, .edge = shown};
    if (const SetLength* set = std::get_if<SetLength>(&data)) {
        field.edge = set->edge;  // the drawn side, where the length was given
        field.ownLength = true;
        field.keeping = set->keeping;
    }
    if (doc.contains(shown.op))
        for (const Dimension& dimension : dimensions(doc.get(shown.op), shown.op))
            if (dimension.edge.role == shown.role) {
                field.canSwitch = true;
                field.shapeSetting = std::string(fields(doc.get(shown.op))[dimension.field.index].label);
            }
    nameIn(field, doc, fields(data)[setting.field.index]);
    field.label = std::string(fields(data)[setting.field.index].label) + " of " + nameOf(Reference(shown), doc);
    field.caption = std::string(fields(data)[setting.field.index].label) + " of " + edgeName(shown, doc);
    return field;
}

// The field of a SetLineLength, as a window types it.
Outcome::LengthField lengthFieldForLine(const Document& doc, const LineRef& line, const LengthSetting& setting) {
    const auto& set = std::get<SetLineLength>(doc.get(setting.operation));
    Outcome::LengthField field{.operation = setting.operation, .field = setting.field, .edge = {}, .line = line};
    field.ownLength = true;
    field.keeping = set.keeping;
    nameIn(field, doc, fields(doc.get(setting.operation))[setting.field.index]);
    field.label = "distance between the ends of the line";
    field.caption = "Length of line";
    return field;
}

} // namespace

Outcome Drafting::on(Session& session, const EditLineLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    show(doc, g.panel);
    if (!session.editor().shapes()[g.panel].contains(g.line)) return outcome;
    // The Length tool has done its work once there is a length to type.
    const auto done = [&] {
        if (tool == Tool::Length) tool = Tool::Select;
    };
    if (const std::optional<LengthSetting> setting = lineLengthSetBy(doc, session.editor().shapes(), g.panel, g.line)) {
        outcome.typeLength = lengthFieldForLine(doc, g.line, *setting);
        done();
        return outcome;
    }
    const auto given = session.run(typingIn(session), GiveLineLength{g.panel, g.line});
    if (!taken(given, outcome)) return outcome;  // the tool stays, to try another line
    done();
    outcome.typeLength = lengthFieldForLine(session.document(), g.line, LengthSetting{given->layer, FieldId{0}});
    return outcome;
}

Outcome Drafting::on(Session& session, const EditLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    show(doc, g.panel);
    const Pattern& shape = session.editor().shapes()[g.panel];
    if (!shape.contains(g.edge)) return outcome;
    // The Length tool (`ownLength`) has done its work once there is a length to type.
    const auto done = [&] {
        if (g.ownLength) tool = Tool::Select;
    };
    const std::optional<LengthSetting> setting = lengthSetBy(doc, session.editor().shapes(), g.panel, g.edge);
    const bool ownAlready = setting && std::holds_alternative<SetLength>(doc.get(setting->operation));
    if (setting && (ownAlready || !g.ownLength)) {
        outcome.typeLength = lengthFieldFor(doc, g.edge, *setting);
        done();
        return outcome;
    }
    // Nothing sets this edge's length yet (a T-shirt's shoulder, or an edge whose
    // corners were dragged), or the tool wants one of its own: give it one, as
    // long as it is now, and type that. On a symmetric panel it is made for the drawn side.
    const auto given = session.run(typingIn(session), GiveEdgeLength{g.panel, g.edge});
    if (!taken(given, outcome)) return outcome;  // the tool stays, to try another edge
    done();
    outcome.typeLength = lengthFieldFor(session.document(), g.edge, LengthSetting{given->layer, FieldId{0}});
    return outcome;
}

Outcome Drafting::on(Session& session, const UseShapeLength& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    show(doc, g.panel);
    if (!ownLengthsOf(doc, g.panel, drawnSide(doc, g.panel, g.edge).edge).empty()) {
        if (!taken(session.run(typingIn(session), RemoveEdgeLength{g.panel, g.edge}), outcome)) {
            // The edge's own length stays what is typed.
            if (const std::optional<LengthSetting> now = lengthSetBy(doc, session.editor().shapes(), g.panel, g.edge)) outcome.typeLength = lengthFieldFor(doc, g.edge, *now);
            return outcome;
        }
    }
    // The shape's setting gives the edge its length again, as long as it was when it was given up.
    if (const std::optional<LengthSetting> setting = lengthSetBy(session.document(), session.editor().shapes(), g.panel, g.edge))
        outcome.typeLength = lengthFieldFor(session.document(), g.edge, *setting);
    else
        outcome.notice = "Its corners were moved, so this edge's length is not the shape's setting now. Give it a length of its own, or change the shape's.";
    return outcome;
}

} // namespace twintailor::session
