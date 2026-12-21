#pragma once
// Commands on the cloth (Commands.h): they change no document, and only a
// Session runs them.
//
//   session.run(ResetCloth{});

#include <cstdint>
#include <string_view>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Step.h"

namespace twintailor::session {

// A particle of the cloth shown, taken hold of and led to `to`. Only a Session
// runs it, and only as a preview: it changes no document, and the whole edit is
// one undo step, which brings back the drape as it was before.
//
//   const Edit pull = session.begin();
//   session.preview(pull, PullCloth{panel, point, to});  // takes hold
//   session.preview(pull, PullCloth{panel, point, further});
//   session.commit(pull);                                // lets go; or cancel(pull)
struct PullCloth {
    static constexpr std::string_view logName = "PullCloth";

    PanelId panel;
    std::uint32_t point{};  // indexes the panel's particles in Session::cloth().mesh
    Vec3 to;
    sim::Pull pull{};
};

// The cloth taken off: the panels are back where they are arranged, and nothing
// runs until the cloth is simulated again. Only a Session runs it. It changes no
// document and is one undo step: undo brings the drape back as it hung, and redo
// takes it off again.
//
// With `panels`, only theirs is taken off: they are back where they are
// arranged and the others keep their drape, at rest, their seams to the ones
// reset drawn closed again.
//
//   session.run(ResetCloth{});
//   session.run(ResetCloth{.panels = {sleeve}});
//   session.undo();  // the drape is back at the next update()
struct ResetCloth {
    static constexpr std::string_view logName = "ResetCloth";

    std::vector<PanelId> panels{};  // none: all of them
};

} // namespace twintailor::session
