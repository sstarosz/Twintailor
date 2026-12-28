#include "twintailor/session/ClothHistory.h"
#include "twintailor/session/Editor.h"

#include <utility>

namespace twintailor::session {

void ClothHistory::keep(const Editor& editor,
                        std::uint64_t undoStep,
                        std::shared_ptr<const ClothSnapshot> cloth) {
    m_clothOfStep.insert_or_assign(undoStep, std::move(cloth));
    std::erase_if(m_clothOfStep, [&](const auto& entry) { return !editor.reaches(entry.first); });
    while (m_clothOfStep.size() > kept) {
        m_clothOfStep.erase(m_clothOfStep.begin());  // the oldest first
    }
}

std::shared_ptr<const ClothSnapshot> ClothHistory::at(std::uint64_t undoStep) const {
    const auto found = m_clothOfStep.find(undoStep);
    return found == m_clothOfStep.end() ? nullptr : found->second;
}

}  // namespace twintailor::session
