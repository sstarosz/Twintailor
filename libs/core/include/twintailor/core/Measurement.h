#pragma once
// A length measured on the body and kept: how far round it is at a spot of its
// surface, or how far it is along the skin through some spots. The document
// holds it (Document::add), so that it is saved, undone and measured again on
// a body of the same shape.
//
//   const MeasurementId waist = doc.add(Measurement{.name = "waist", .lie = TapeLie::Level, .spots = {spot}, .length = 68.2});
//   doc.set(waist, Measurement{.name = "waist", .spots = {spot}, .length = 68.2, .ease = 4.0});  // a formula using waist gets 72.2
//   const MeasurementId leg = doc.add(Measurement{.name = "hip to knee", .lie = TapeLie::Along, .spots = {hip, knee}, .length = 52.0});

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace twintailor {

// A spot on a body's surface: one of its triangles, and where in it, as the
// shares of its second and third corners (the first has the rest). It means the
// same place on any body with the same triangles, however its points have moved.
struct SurfaceSpot {
    std::uint32_t triangle = 0;
    double u = 0.0, v = 0.0;
    friend bool operator==(const SurfaceSpot&, const SurfaceSpot&) = default;
};

// How a tape lies at a spot: level, as round a waist or a hip, or straight
// across a limb however the limb is held, as round an arm; or along the skin from
// one spot to the next, as from the hip to the knee.
enum class TapeLie { Level, Across, Along };

// How many spots a tape along the skin may go through: far more than anyone clicks,
// and few enough that a file holding it is read at once.
inline constexpr std::size_t mostSpotsOfAMeasurement = 64;

struct Measurement {
    std::string name;  // display label
    TapeLie lie = TapeLie::Level;
    // Where on the body it is measured: one spot for a tape round, two or more for
    // one along the skin. None: the body has become one of another shape, and the
    // measurement is to be placed on it again.
    std::vector<SurfaceSpot> spots{};
    double length = 0.0;  // cm, as measured last
    // Room left, or taken away, for a garment: formulas that use the measurement get `eased()`, not
    // `length`. A number of cm to add (negative: to take away), or, with easeInPercent, a share of the
    // length: -3 is three per cent less.
    double ease = 0.0;
    bool easeInPercent = false;

    bool placed() const { return !spots.empty(); }
    double eased() const { return easeInPercent ? length * (1.0 + ease / 100.0) : length + ease; }
    friend bool operator==(const Measurement&, const Measurement&) = default;
};

} // namespace twintailor
