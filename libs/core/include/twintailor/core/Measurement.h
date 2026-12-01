#pragma once
// A length measured on the body and kept: how far round it is at a spot of its
// surface. The document holds it (Document::add), so that it is saved, undone
// and measured again on a body of the same shape.
//
//   const MeasurementId waist = doc.add(Measurement{.name = "waist", .lie = TapeLie::Level, .at = spot, .length = 68.2});

#include <cstdint>
#include <optional>
#include <string>

namespace twintailor {

// A spot on a body's surface: one of its triangles, and where in it, as the
// shares of its second and third corners (the first has the rest). It means the
// same place on any body with the same triangles, however its points have moved.
struct SurfaceSpot {
    std::uint32_t triangle = 0;
    double u = 0.0, v = 0.0;
    friend bool operator==(const SurfaceSpot&, const SurfaceSpot&) = default;
};

// How a tape lies round the body at a spot: level, as round a waist or a hip, or
// straight across a limb however the limb is held, as round an arm.
enum class TapeLie { Level, Across };

struct Measurement {
    std::string name;  // display label
    TapeLie lie = TapeLie::Level;
    // Where on the body it is measured. None: the body has become one of another
    // shape, and the measurement is to be placed on it again.
    std::optional<SurfaceSpot> at{};
    double length = 0.0;  // cm, as measured last
    friend bool operator==(const Measurement&, const Measurement&) = default;
};

} // namespace twintailor
