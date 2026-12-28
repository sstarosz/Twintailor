#pragma once
// Private to the library: the cloth mesh of the editor's outlines, and where
// its particles are arranged in space.
//
// With Threading::OwnThread a mesh is made in the background: the last one made
// is held until the next is done. It never names a panel the document no longer
// has: if the next cannot be made, the one before goes on without that panel.
// While a particle distance is dragged none is begun until it stands still.

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twintailor/session/Threading.h"
#include "twintailor/sim/ClothSnapshot.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::session {

class Editor;

// Where a panel stands in space, its anchor left out: a moved anchor is a change
// of shape, not of place.
struct Placed {
    PanelId panel;
    Arrangement arrangement;
    friend bool operator==(const Placed&,
                           const Placed&) = default;
};

enum class Meshing : std::uint8_t { InBackground, Now };

// The panels that keep their particles in the next mesh (sim::MeshSettings::kept).
struct KeptPanels {
    std::vector<PanelId> panels{};
    std::shared_ptr<const sim::ClothMesh> before{};  // the mesh they have them in; none: the last one made
};

class ClothMesher {
public:
    explicit ClothMesher(Threading threading) : m_threading(threading) {}

    // Follows the outlines. Whether the mesh changed.
    // Made again too when a panel need not keep its particles any more.
    bool remesh(const Editor& editor,
                Meshing when,
                const KeptPanels& kept = {});
    // The mesh of the outlines as they are, made at once. Throws if it cannot be.
    void make(const Editor& editor,
              const KeptPanels& kept = {});
    // Arranges the mesh again if it is another (`remeshed`) or a panel of it
    // stands elsewhere. Whether it did.
    bool arrange(const Document& doc,
                 bool remeshed);
    // No mesh, and none under way: what there was is of another document.
    void forget();

    // Why a mesh could not be made, the one time it could not.
    [[nodiscard]] std::optional<std::string> takeProblem();
    // Whether no mesh could be made of this state (Editor::meshVersion).
    bool failed(std::uint64_t version) const { return m_failed == version; }
    // Whether the mesh is still of an earlier state than this one.
    bool behind(std::uint64_t version) const { return m_meshed.version != version; }
    // Whether the mesh has particles kept for panels that need not keep them any more: another is made then.
    bool keepsMoreThan(const KeptPanels& kept) const;

    const std::shared_ptr<const sim::ClothMesh>& mesh() const { return m_mesh; }
    std::uint64_t made() const { return m_made; }  // how many meshes have been made
    // Never null; its mesh is mesh(), once arrange() has been called.
    const std::shared_ptr<const sim::ClothSnapshot>& arranged() const { return m_arranged; }
    const std::vector<Placed>& places() const { return m_places; }  // where the panels stood as it was arranged

private:
    // What a mesh is made from (Editor::meshVersion, Editor::shapesVersion).
    struct Of {
        std::uint64_t version = 0;
        std::uint64_t shapes = 0;
        std::vector<PanelId> kept{};
    };
    static Of stateOf(const Editor& editor,
                      const KeptPanels& kept);
    bool takeIfMade(const Document& doc,
                    bool wait);
    void couldNotMake(Of state,
                      const char* why);  // for takeProblem() and failed()
    bool stillDragged(const Editor& editor);

    std::shared_ptr<const sim::ClothMesh> m_mesh = std::make_shared<const sim::ClothMesh>();
    Of m_meshed;
    std::uint64_t m_made = 0;
    std::shared_ptr<const sim::ClothSnapshot> m_arranged =
        std::make_shared<const sim::ClothSnapshot>(sim::ClothSnapshot{.mesh = m_mesh, .positions = {}});
    std::vector<Placed> m_places;
    // A mesh being made in the background, and what it is made from.
    struct Making {
        std::future<std::shared_ptr<const sim::ClothMesh>> mesh;
        Of of;
    };
    Making m_making;
    std::uint64_t m_seen = 0;  // the newest state seen, and since when
    std::chrono::steady_clock::time_point m_seenAt;
    const Threading m_threading;
    std::optional<std::uint64_t> m_failed;  // the state no mesh could be made of
    std::optional<std::string> m_problem;
};

}  // namespace twintailor::session
