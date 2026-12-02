#pragma once
// Commands on the length an edge is given of its own (Commands.h).
//
//   const auto given = session.run(GiveEdgeLength{front, rect.top()});

#include <expected>
#include <string>
#include <string_view>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// An edge given a length of its own, as long as it is now (a SetLength layer),
// where its shape has no setting for it or one that it shares with another edge.
// On a symmetric panel it is given to the drawn side. It keeps the end on the
// mirror of a symmetric panel, else both ends move.
struct GiveEdgeLength {
    static constexpr std::string_view logName = "GiveEdgeLength";

    PanelId panel;
    EdgeRef edge;

    struct Done {
        OpRef<SetLength> layer;
    };
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A line given the distance between its ends, as long as it is now (a SetLineLength layer). Refused,
// with why, where the line has an end that is not a corner of the outline.
struct GiveLineLength {
    static constexpr std::string_view logName = "GiveLineLength";

    PanelId panel;
    LineRef line;

    struct Done {
        OpRef<SetLineLength> layer;
    };
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// The lengths given to an edge alone removed, so that its shape's setting gives
// it a length again; a layer that is off is kept. Refused if the edge has none
// of its own, or if the shape's setting would not give it a length, its corners
// having been moved.
struct RemoveEdgeLength {
    static constexpr std::string_view logName = "RemoveEdgeLength";

    PanelId panel;
    EdgeRef edge;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A parameter that measures one edge made to set it instead (Parameter::measures): the edge's length, its
// shape's setting or one of its own (given first if there is none), becomes the parameter, and the
// parameter keeps what set the edge, a number or a formula. Then a change of the parameter changes the
// edge, where before a change of the edge changed the parameter: the two are linked one way at a time.
// Refused for a parameter that adds up several edges, which could not say which to change.
struct LetParameterSetEdge {
    static constexpr std::string_view logName = "LetParameterSetEdge";

    Param parameter;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Which end stays where it is when an edge, or a line, is given its length: a SetLength or a
// SetLineLength layer.
struct SetKeeping {
    static constexpr std::string_view logName = "SetKeeping";

    OpId layer;
    SetLength::Keeping keeping{};
    Grows grows = Grows::AwayFromSeams;

    using Done = Nothing;
    constexpr ChangeRules rules() const { return {.grows = grows}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
