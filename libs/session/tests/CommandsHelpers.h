#pragma once

#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"

namespace twintailor::session::testing {

// A front 20 by 40 cm, its width a parameter.
struct Front {
    Document doc;
    Param width;
    PanelId panel;
    OpRef<Rect> rect;
    Front() {
        width = doc.add(Parameter{.name = "width", .value = 20_cm});
        panel = doc.add(Panel{.name = "front"});
        rect = doc.add(panel, Rect{.width = width, .height = 40_cm});
    }
};

// A panel of plain numbers, whose corners can be dragged.
struct Plain {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    Plain() {
        panel = doc.add(Panel{.name = "plain"});
        rect = doc.add(panel, Rect{.width = 20_cm, .height = 40_cm});
    }
};

inline double heightOf(const Editor& editor,
                       PanelId panel,
                       const CornerRef& corner) {
    return editor.shapes()[panel].position(corner).y;
}

// Two rectangles 20 by 10 cm, side by side on the table: 0 to 20 and 40 to 60.
struct Two {
    Document doc;
    PanelId a, b;
    OpRef<Rect> rect;
    Two() {
        a = doc.add(Panel{.name = "a"});
        rect = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
        b = doc.add(Panel{.name = "b", .at = {40, 0}});
        doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    }
};

}  // namespace twintailor::session::testing
