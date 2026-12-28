#include "twintailor/session/Drapes.h"
#include "twintailor/session/Editor.h"

#include <utility>

namespace twintailor::session {

void Drapes::keep(const Editor& editor,
                  std::uint64_t state,
                  std::optional<Drape> drape) {
    m_drapes.insert_or_assign(state, std::move(drape));
    std::erase_if(m_drapes, [&](const auto& entry) { return !editor.reaches(entry.first); });
    while (m_drapes.size() > kept) {
        m_drapes.erase(m_drapes.begin());  // the oldest first
    }
}

const std::optional<Drape>* Drapes::of(std::uint64_t state) const {
    const auto found = m_drapes.find(state);
    return found == m_drapes.end() ? nullptr : &found->second;
}

}  // namespace twintailor::session
