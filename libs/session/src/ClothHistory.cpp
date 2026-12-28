#include "twintailor/session/ClothHistory.h"
#include "twintailor/session/Editor.h"

#include <utility>

namespace twintailor::session {

bool ClothHistory::isBehind(const Editor& editor) const { return m_undoStep != editor.step(); }

void ClothHistory::goToStepOf(const Editor& editor) { m_undoStep = editor.step(); }

void ClothHistory::keep(const Editor& editor,
                        cloth::Shared<cloth::ClothSnapshot> cloth) {
    m_clothOfStep.insert_or_assign(m_undoStep, std::move(cloth));
    std::erase_if(m_clothOfStep, [&](const auto& entry) { return !editor.reaches(entry.first); });
    while (m_clothOfStep.size() > kept) {
        m_clothOfStep.erase(m_clothOfStep.begin());  // the oldest first
    }
}

std::optional<cloth::Shared<cloth::ClothSnapshot>> ClothHistory::cloth() const {
    const auto found = m_clothOfStep.find(m_undoStep);
    return found == m_clothOfStep.end() ? std::nullopt : std::optional(found->second);
}

}  // namespace twintailor::session
