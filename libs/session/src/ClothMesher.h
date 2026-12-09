#pragma once
// Private to the library: the cloth mesh of the editor's outlines, and where
// its particles are arranged in space.
//
//   const bool remeshed = mesher.remesh(editor, false);  // each frame
//   mesher.arrange(editor.document(), body, remeshed);
//   draw(*mesher.mesh(), mesher.arranged());
//
// With Threading::OwnThread a mesh is made in the background: the last one made
// is held until the next is done. It never names a panel the document no longer
// has: if the next cannot be made, the one before goes on without that panel.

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

class ClothMesher {
public:
    explicit ClothMesher(Threading threading) : threading_(threading) {}
    void setThreading(Threading threading) { threading_ = threading; }

    // Follows the outlines; `now`: waiting for the mesh of them. Whether the mesh changed.
    bool remesh(const Editor& editor, bool now);
    // The mesh of the outlines as they are, made at once. Throws if it cannot be.
    void make(const Editor& editor);
    // Arranges the mesh again if it is another (`remeshed`), a panel of it
    // stands elsewhere, or the body it is laid round is another. Whether it did.
    bool arrange(const Document& doc, const sim::Body& body, bool remeshed);
    // No mesh, and none under way: what there was is of another document.
    void forget();

    // Why a mesh could not be made, the one time it could not.
    std::optional<std::string> takeProblem();
    // Whether no mesh could be made of these outlines (Editor::shapesVersion).
    bool failed(std::uint64_t shapes) const { return failed_ == shapes; }

    const std::shared_ptr<const sim::ClothMesh>& mesh() const { return mesh_; }
    std::uint64_t made() const { return made_; }  // how many meshes have been made
    const sim::Placement& arranged() const { return arranged_; }
    const std::vector<Placed>& places() const { return places_; }  // where the panels stood as it was arranged

private:
    bool takeIfMade(const Document& doc, bool wait);
    void couldNotMake(std::uint64_t shapes, const char* why);  // for takeProblem() and failed()

    std::shared_ptr<const sim::ClothMesh> mesh_ = std::make_shared<const sim::ClothMesh>();
    std::uint64_t meshedShapes_ = 0;
    std::uint64_t made_ = 0;
    sim::Placement arranged_;
    std::vector<Placed> places_;
    const sim::DistanceField* laidRound_ = nullptr;  // the body it was arranged round, to tell another by
    // A mesh being made in the background, and what it is made from.
    struct Making {
        std::future<std::shared_ptr<const sim::ClothMesh>> mesh;
        std::uint64_t shapes = 0;
    };
    Making making_;
    Threading threading_;
    std::optional<std::uint64_t> failed_;  // the outlines no mesh could be made of
    std::optional<std::string> problem_;
};

} // namespace twintailor::session
