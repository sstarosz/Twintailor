#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>

#include "twintailor/core/ClothSnapshot.h"

namespace twintailor::session {

class Editor;

// The cloth of each undo step (Editor::step), so that undo and redo bring it back.
class ClothHistory {
public:
    static constexpr std::size_t kept = 64;  // about 300 kB each at 2,800 particles

    // Of a step with no cloth, noCloth is kept. Only steps that `editor`'s undo or redo can come to stay, and of those the
    // newest `kept`.
    void keep(const Editor& editor,
              std::uint64_t undoStep,
              std::shared_ptr<const ClothSnapshot> cloth);
    // Null: nothing was kept.
    std::shared_ptr<const ClothSnapshot> at(std::uint64_t undoStep) const;
    void clear() { m_clothOfStep.clear(); }

private:
    std::map<std::uint64_t, std::shared_ptr<const ClothSnapshot>> m_clothOfStep;
};

}  // namespace twintailor::session
