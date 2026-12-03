#pragma once
// Private to the library: what a session keeps beside its editor, for the files
// of Session.
//
//   state_->mesher.arrange(document(), remeshed);

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Session.h"
#include "AvatarBody.h"
#include "ClothMesher.h"
#include "Drapes.h"

namespace twintailor::session {

// Takes out what names a panel or seam the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list, const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}

// The body the cloth meets, for telling whether it has been told of another.
struct BodyInUse {
    bool present = true;
    bool ground = true;
    const sim::DistanceField* field = nullptr;
    friend bool operator==(const BodyInUse&, const BodyInUse&) = default;
};

struct Session::State {
    explicit State(Threading threading) : mesher(threading), simulation(std::make_unique<Simulation>(threading)) {}

    std::optional<ActionLog> log;
    std::optional<std::pair<std::uint64_t, std::string_view>> previewed;  // the preview last noted: its edit and command

    AvatarBody body;
    ClothMesher mesher;
    Drapes drapes;
    std::uint64_t shownStep = 0;        // the state of the history that the cloth is of
    std::optional<std::string> toTell;  // a problem update() has still to hand out
    // What is hidden and frozen, and the body's looks. Its drape stays empty: the cloth is below.
    SceneState scene;
    std::uint64_t sceneVersion = 1;
    std::vector<Measurement> measured;  // the measurements the scene was last of
    std::uint64_t measuredAt = 0;       // the document's version when they were looked at

    // The cloth in motion.
    std::unique_ptr<Simulation> simulation;
    Simulation::News cloth;
    bool simulating = false;
    std::optional<std::uint64_t> playedAt;  // the state of the history that Play last made
    std::vector<Placed> clothPlaced;  // where each panel stood the last time the cloth was told
    BodyInUse bodyInUse;
    struct Held {
        std::uint32_t panel, point;  // panel indexes cloth.mesh's panels
    };
    std::optional<Held> held;
    std::optional<Edit> pull;  // the edit the cloth is being pulled in

    // The scene as it was last saved, to tell whether it has changed since.
    struct Saved {
        SceneState scene;
        bool cloth = false;  // whether there was cloth
        double time = 0.0;
        sim::Placement positions;
    };
    Saved saved;
    bool clothMoved = false;  // the cloth differs from the saved one: worked out when news of it comes

    BodyInUse bodyNow() const { return {!scene.bodyHidden, !scene.groundOff, body.prepared().field.get()}; }
    // The body to hand the cloth: none while it is hidden, and with the floor far below when the ground is off.
    sim::Body bodyForCloth() const {
        sim::Body made = scene.bodyHidden ? sim::Body{} : body.prepared();
        if (scene.groundOff) made.floor = sim::noGround;
        return made;
    }
};

} // namespace twintailor::session
