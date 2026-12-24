#pragma once
// Private to the library: the cloth as it was when each state of the history was
// left, so that undo and redo bring it back.
//
//   drapes.keep(editor, state, Drape{...});
//   if (const std::optional<Drape>* kept = drapes.of(editor.step()))
//       kept->has_value() ? hang(**kept) : takeTheClothOff();

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"

namespace twintailor::sim {
struct ClothMesh;
}  // namespace twintailor::sim

namespace twintailor::session {

class Editor;

struct Drape {
    std::shared_ptr<const sim::ClothMesh> mesh;
    sim::Placement positions;
    sim::Going going{};
    double time = 0.0;
    bool sewing = false;
    std::vector<std::uint32_t> draped{};  // the mesh's panels whose cloth was draped
    std::vector<PanelId> inactive;      // the panels that took no part in it
    std::vector<PanelId> frozen{};      // and those that stood still in it
};

class Drapes {
public:
    static constexpr std::size_t kept = 64;  // about 140 kB each at 2,800 particles

    // Keeps the drape of a state (Editor::step); empty: the state has no cloth.
    // Only states that `editor`'s undo or redo can come to stay, and of those
    // the newest `kept`.
    void keep(const Editor& editor, std::uint64_t state, std::optional<Drape> drape);
    // What is kept for a state; null: nothing, and the cloth there is stays.
    const std::optional<Drape>* of(std::uint64_t state) const;
    void clear() { drapes_.clear(); }

private:
    std::map<std::uint64_t, std::optional<Drape>> drapes_;
};

} // namespace twintailor::session
