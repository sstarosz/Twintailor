#include "Drapes.h"
#include "twintailor/session/Editor.h"

#include <utility>

namespace twintailor::session {

void Drapes::keep(const Editor& editor, std::uint64_t state, std::optional<Drape> drape) {
    drapes_.insert_or_assign(state, std::move(drape));
    std::erase_if(drapes_, [&](const auto& entry) { return !editor.reaches(entry.first); });
    while (drapes_.size() > kept) drapes_.erase(drapes_.begin());  // the oldest first
}

const std::optional<Drape>* Drapes::of(std::uint64_t state) const {
    const auto found = drapes_.find(state);
    return found == drapes_.end() ? nullptr : &found->second;
}

} // namespace twintailor::session
