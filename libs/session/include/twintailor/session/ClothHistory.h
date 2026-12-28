#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>

#include <optional>

#include "twintailor/cloth/SimulationWorld.h"

namespace twintailor::session {

class Editor;

// The cloth of each undo step (Editor::step), so that undo and redo bring it back.
class ClothHistory {
public:
    static constexpr std::size_t kept = 64;  // about 300 kB each at 2,800 particles

    // Undo and redo change the document at once, and the cloth in the next frame.
    bool isBehind(const Editor& editor) const;
    void goToStepOf(const Editor& editor);

    // For the step it is at; null: the cloth stands as it is arranged there. Only steps that `editor`'s undo or redo can
    // come to stay, and of those the newest `kept`.
    void keep(const Editor& editor,
              cloth::Shared<cloth::ClothSnapshot> cloth);
    // Of the step it is at. None: nothing was kept.
    std::optional<cloth::Shared<cloth::ClothSnapshot>> cloth() const;
    void clear() { m_clothOfStep.clear(); }

private:
    std::uint64_t m_undoStep = 0;
    std::map<std::uint64_t, cloth::Shared<cloth::ClothSnapshot>> m_clothOfStep;
};

}  // namespace twintailor::session
