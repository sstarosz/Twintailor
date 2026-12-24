#pragma once
// Private to the library: the cloth mesh of the editor's outlines, and where
// its particles are arranged in space.
//
//   const bool remeshed = mesher.remesh(editor, false);  // each frame
//   mesher.arrange(editor.document(), remeshed);
//   draw(*mesher.mesh(), mesher.arranged());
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
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::session {

class Editor;

// Where a panel stands in space, its anchor left out: a moved anchor is a change
// of shape, not of place.
struct Placed {
    PanelId panel;
    Arrangement arrangement;
    friend bool operator==(const Placed&, const Placed&) = default;
};

// The panels that keep their particles in the next mesh (sim::MeshSettings::kept).
struct KeptPanels {
    std::vector<PanelId> panels{};
    std::shared_ptr<const sim::ClothMesh> before{};  // the mesh they have them in; none: the last one made
};

class ClothMesher {
public:
    explicit ClothMesher(Threading threading) : threading_(threading) {}

    // Follows the outlines; `now`: waiting for the mesh of them. Whether the mesh changed.
    // Made again too when a panel need not keep its particles any more.
    bool remesh(const Editor& editor, bool now, const KeptPanels& kept = {});
    // The mesh of the outlines as they are, made at once. Throws if it cannot be.
    void make(const Editor& editor, const KeptPanels& kept = {});
    // Arranges the mesh again if it is another (`remeshed`) or a panel of it
    // stands elsewhere. Whether it did.
    bool arrange(const Document& doc, bool remeshed);
    // No mesh, and none under way: what there was is of another document.
    void forget();

    // Why a mesh could not be made, the one time it could not.
    std::optional<std::string> takeProblem();
    // Whether no mesh could be made of this state (Editor::meshVersion).
    bool failed(std::uint64_t version) const { return failed_ == version; }
    // Whether the mesh is still of an earlier state than this one.
    bool behind(std::uint64_t version) const { return meshed_.version != version; }
    // Whether the mesh has particles kept for panels that need not keep them any more: another is made then.
    bool keepsMoreThan(const KeptPanels& kept) const;

    const std::shared_ptr<const sim::ClothMesh>& mesh() const { return mesh_; }
    std::uint64_t made() const { return made_; }  // how many meshes have been made
    const sim::Placement& arranged() const { return arranged_; }
    const std::vector<Placed>& places() const { return places_; }  // where the panels stood as it was arranged

private:
    // What a mesh is made from (Editor::meshVersion, Editor::shapesVersion).
    struct Of {
        std::uint64_t version = 0;
        std::uint64_t shapes = 0;
        std::vector<PanelId> kept{};
    };
    static Of stateOf(const Editor& editor, const KeptPanels& kept);
    bool takeIfMade(const Document& doc, bool wait);
    void couldNotMake(Of state, const char* why);  // for takeProblem() and failed()
    bool stillDragged(const Editor& editor);

    std::shared_ptr<const sim::ClothMesh> mesh_ = std::make_shared<const sim::ClothMesh>();
    Of meshed_;
    std::uint64_t made_ = 0;
    sim::Placement arranged_;
    std::vector<Placed> places_;
    // A mesh being made in the background, and what it is made from.
    struct Making {
        std::future<std::shared_ptr<const sim::ClothMesh>> mesh;
        Of of;
    };
    Making making_;
    std::uint64_t seen_ = 0;  // the newest state seen, and since when
    std::chrono::steady_clock::time_point seenAt_;
    const Threading threading_;
    std::optional<std::uint64_t> failed_;  // the state no mesh could be made of
    std::optional<std::string> problem_;
};

} // namespace twintailor::session
