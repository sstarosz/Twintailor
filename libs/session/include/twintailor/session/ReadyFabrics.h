#pragma once
// The fabrics a pattern can be given by name. Each is one specific cloth,
// because "cotton" alone has no single weight or stiffness.

#include <vector>

namespace twintailor {
struct Fabric;
}  // namespace twintailor

namespace twintailor::session {

// The first is the one a new document has.
const std::vector<Fabric>& readyFabrics();

}  // namespace twintailor::session
