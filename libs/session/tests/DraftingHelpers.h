#pragma once
// What several of the tests of Drafting use.

#include <catch2/catch_test_macros.hpp>

#include "twintailor/session/Drafting.h"

namespace twintailor::session::testing {

template <class T> std::size_t count(const Document& doc, PanelId panel) {
    std::size_t n = 0;
    for (OpId op : doc.operations(panel)) n += std::holds_alternative<T>(doc.get(op));
    return n;
}

template <class T> const T& last(const Document& doc, PanelId panel) {
    const T* found = nullptr;
    for (OpId op : doc.operations(panel))
        if (const T* t = std::get_if<T>(&doc.get(op))) found = t;
    REQUIRE(found != nullptr);
    return *found;
}

// A drag as a window reports it: begun, moved once, ended.
inline void drag(Drafting& drafting, Session& session, auto gesture, double dx, double dy) {
    gesture.by = {}, gesture.phase = DragPhase::Begin;
    drafting.handle(session, gesture);
    gesture.by = {dx, dy}, gesture.phase = DragPhase::Continue;
    drafting.handle(session, gesture);
    gesture.phase = DragPhase::End;
    drafting.handle(session, gesture);
}

// Half of a symmetric panel: a rectangle 10 by 20 cm, mirrored across its left edge.
struct Half {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    OpRef<Mirror> fold;
    Half() {
        panel = doc.add(Panel{.name = "half"});
        rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
        fold = doc.add(panel, Mirror{.across = rect.left()});
    }
};

// Three panels in a row: 20 by 10 cm each, at x = 0, 40 and 80.
struct Row {
    Document doc;
    PanelId a, b, c;
    Row() {
        a = doc.add(Panel{.name = "a", .at = {0, 0}});
        b = doc.add(Panel{.name = "b", .at = {40, 0}});
        c = doc.add(Panel{.name = "c", .at = {80, 0}});
        for (PanelId panel : {a, b, c}) doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
};

} // namespace twintailor::session::testing
