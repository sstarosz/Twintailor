#pragma once
// What several of the tests of Session use.

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>
#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "Limb.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/AvatarImport.h"

namespace twintailor::session::testing {

struct Skirt {
    Document doc;
    Param length;
    PanelId panel;
    OpRef<Rect> rect;
    Skirt() {
        length = doc.add(Parameter{.name = "length", .value = 40});
        panel = doc.add(Panel{.name = "skirt"});
        rect = doc.add(panel, Rect{.width = 40_cm, .height = length});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 140, 40}});
    }
};

inline void frames(Session& session, int count) {
    for (int i = 0; i < count; ++i) session.update();
}

inline double heightOf(const std::vector<Vec3>& points) {
    double low = 1e9, high = -1e9;
    for (const Vec3& p : points) low = std::min(low, p.y), high = std::max(high, p.y);
    return high - low;
}

// Two panels sewn along their sides, and a ball under them.
struct Pair {
    Skirt start;
    PanelId other;
    SeamId seam;
    Pair() {
        other = start.doc.add(Panel{.name = "other"});
        const OpRef<Rect> rect = start.doc.add(other, Rect{.width = 40_cm, .height = 40_cm});
        start.doc.arrange(other, Arrangement{.placed = true, .at = {0, 140, -40}});
        seam = start.doc.add(Seam{.a = {start.panel, start.rect.right()}, .b = {other, rect.left()}});
    }
};

inline double furthest(const sim::Placement& a, const sim::Placement& b) {
    double most = a.size() == b.size() ? 0.0 : 1e9;
    for (std::size_t p = 0; p < a.size() && p < b.size(); ++p) {
        if (a[p].size() != b[p].size()) return 1e9;
        for (std::size_t i = 0; i < a[p].size(); ++i) most = std::max(most, length(a[p][i] - b[p][i]));
    }
    return most;
}

} // namespace twintailor::session::testing
