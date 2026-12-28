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

    // Undo and redo change the document at once, and the cloth in the next frame.
    bool isBehind(const Editor& editor) const;
    void goToStepOf(const Editor& editor);

    // For the step it is at; noCloth: that one has none. Only steps that `editor`'s undo or redo can come to stay, and of
    // those the newest `kept`.
    void keep(const Editor& editor,
              std::shared_ptr<const ClothSnapshot> cloth);
    // Of the step it is at. Null: nothing was kept.
    std::shared_ptr<const ClothSnapshot> cloth() const;
    void clear() { m_clothOfStep.clear(); }

private:
    std::uint64_t m_undoStep = 0;
    std::map<std::uint64_t, std::shared_ptr<const ClothSnapshot>> m_clothOfStep;
};

}  // namespace twintailor::session
