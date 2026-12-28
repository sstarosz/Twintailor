#pragma once
// Every function here is for the thread that owns it. With
// Threading::OneStepPerAdvance nothing runs in the background: advance()
// takes one step, so the motion repeats exactly, frame for frame.

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "twintailor/session/AvatarBody.h"
#include "twintailor/session/ClothMesher.h"
#include "twintailor/session/ClothNews.h"
#include "twintailor/session/Threading.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/StepInput.h"
#include "twintailor/core/Units.h"

namespace twintailor::session {

// Everything between the document and the cloth: the mesh, the body and the cloth's own thread.
class SimulationController {
public:
    explicit SimulationController(Threading threading = Threading::OwnThread);
    ~SimulationController();
    SimulationController(const SimulationController&) = delete;
    SimulationController& operator=(const SimulationController&) = delete;

    // ---- Simulation lifecycle ----

    // The document as it is now, with its outlines. The cloth follows what is different from the last one, and stays
    // draped (sim::Simulator::setModel). Its mesh is made in the background (Threading): until then the last one is used.
    void setDocument(const Editor& editor);
    // The same, waiting for the mesh.
    void setDocumentNow(const Editor& editor);
    // The same, with the cloth as it hung then (undo and redo).
    void setDocument(const Editor& editor,
                     std::shared_ptr<const ClothSnapshot> snapshot);
    // Only the mesh, at once, for a cloth to be put on it (setSnapshot); a frozen panel keeps the particles it has in
    // `before`. Throws if it cannot be made.
    void makeMesh(const Editor& editor,
                  std::shared_ptr<const ClothMesh> before);
    // The avatar is worked out for the cloth in the background; the cloth waits for it. Called once a frame, it takes
    // what is done. True: it is another body than before, and the cloth on that one is to be cleared.
    [[nodiscard]] bool setAvatar(const std::shared_ptr<const Avatar>& avatar);
    // The cloth as it was at another moment (undo, redo, a file just opened), also where there is none now.
    void setSnapshot(std::shared_ptr<const ClothSnapshot> snapshot);
    // No cloth any more, and not playing: Play starts a new one where it is arranged.
    void clear();
    // And no mesh: what comes next is another document.
    void forget();

    // ---- Execution control ----

    // The cloth runs from the next advance() on, or once its body and its mesh are ready.
    void play();
    // The cloth stands still at once, unless a particle is pulled.
    void pause();
    bool playing() const { return m_playing; }
    // Once a frame, while the cloth is looked at. With Threading::OneStepPerAdvance it takes one step.
    void advance();
    // The cloth stands still until the next advance(), and is still playing.
    void suspend();
    // Waits until the cloth has taken everything handed to it, so that fetch()
    // hands out news of it. It does not wait for a step.
    void waitForChanges();

    // ---- Scene interaction ----

    // The cloth runs while a particle of it is pulled, also when paused. Another mesh, or another cloth, ends the pull.
    void pullParticle(const sim::PulledParticle& pulled);
    void stopPulling();
    bool pulling() const { return m_given.pulledParticle.has_value(); }

    // ---- Results and diagnostics ----

    // Whether there is cloth: played since the last clear(), or put there.
    bool started() const { return m_started; }
    // The panels where they are arranged, as cloth that has not moved yet. Never null, and it has a mesh.
    const std::shared_ptr<const ClothSnapshot>& arranged() const { return m_mesher.arranged(); }
    std::uint64_t meshesMade() const { return m_mesher.made(); }
    // Whether no mesh could be made of this document.
    bool meshFailed(const Editor& editor) const;
    const AvatarBody& body() const { return m_body; }
    // Why the mesh or the body could not be made, once.
    [[nodiscard]] std::optional<std::string> takeProblem();
    // Copies the latest news into `into` if it is newer than what `into`
    // holds; returns whether it did. News of a cloth from before the latest
    // setSnapshot() or clear(), still on its way, is never handed out.
    bool fetch(ClothNews& into);
    // What the news tells of each particle from now on (sim::Watched), of this cloth and every later one. At once, of
    // the latest step, also while the cloth is paused.
    void setWatched(sim::Watched watched);

private:
    // What is handed to the cloth: its work, and whether it is a setModel(), which
    // one with nothing moved a later setModel() can stand in for.
    enum class Kind : uint8_t { Other, Model, ModelMoving };
    struct Change {
        std::function<void()> work;
        Kind kind = Kind::Other;
    };
    // ---- Simulation lifecycle ----

    KeptPanels keptPanels(const Editor& editor) const;
    void remesh(const Editor& editor,
                Meshing when,
                const KeptPanels& kept);
    void giveToCloth(const Editor& editor,
                     const KeptPanels& kept);
    // One with nothing in `moved` that the cloth has not taken yet when the next comes is left out: the next one carries
    // the cloth over from where it is, so a drag does not leave the cloth working through every pattern it passed.
    void setModel(std::shared_ptr<const ClothMesh> mesh,
                  Placement arranged,
                  std::vector<sim::Moved> moved);
    void fail(const char* why);  // no cloth any more, and the news says why

    // ---- Execution control ----

    void hand(std::function<void()> work,
              Kind kind = Kind::Other);  // runs it at once, or on the cloth's thread before its next step
    // Runs what touches the cloth. An error in it must not leave the cloth's
    // thread, which would end the program: the cloth is cleared and the news says why.
    template <class Work>
    void carryOut(const Work& work);
    bool stepOnce();
    void work();

    // ---- Results and diagnostics ----

    std::shared_ptr<const ClothSnapshot> newSnapshot();
    void publish();

    // What the cloth was given last, to see what is different.
    struct Given {
        std::shared_ptr<const ClothMesh> mesh;
        std::vector<Placed> places;
        sim::Environment environment;
        std::vector<PanelId> deactivated, frozen;
        std::optional<sim::PulledParticle> pulledParticle;
    };

    const Threading m_threading;
    ClothMesher m_mesher;
    AvatarBody m_body;
    Given m_given;
    bool m_playing = false;
    bool m_started = false;
    std::shared_ptr<const ClothMesh> m_clothFailedOn;  // no cloth could be made of it: not tried again before Play
    std::optional<std::string> m_problemForUser;
    std::uint64_t m_asked = 0;  // which cloth was asked for last: as ClothNews::cloth

    // The cloth's own things: touched only by whoever runs the cloth.
    sim::Simulator m_simulator;
    sim::StepInput m_input;
    sim::Watched m_watched = sim::Watched::Nothing;
    bool m_failed = false;
    std::string m_problem;      // the error that failed it
    std::uint64_t m_steps = 0;  // ClothNews::steps
    std::uint64_t m_made = 0;   // which of the asked cloths this is
    // Written in turn: one is the latest news, one is being looked at, and one is free. One that undo keeps is replaced.
    std::array<std::shared_ptr<ClothSnapshot>, 3> m_snapshots;
    std::size_t m_nextSnapshot = 0;

    // Shared between the two threads, under the lock.
    std::mutex m_lock;
    std::condition_variable m_news;
    std::vector<Change> m_changes;
    bool m_running = false;
    bool m_quit = false;
    ClothNews m_latest;
    std::thread m_thread;
};

}  // namespace twintailor::session
