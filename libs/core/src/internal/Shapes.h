#pragma once
// The numbers are within their fields' limits.

#include "twintailor/core/Ids.h"

namespace twintailor {
struct Pattern;
}  // namespace twintailor

namespace twintailor::outline {

// As Rect: its bottom-left corner at the origin.
Pattern rectangle(OpId op,
                  double width,
                  double height);

// As Circle: `sweep` in degrees; a whole turn is a whole circle.
Pattern circle(OpId op,
               double radius,
               double sweep);

// As RingSector: `sweep` in degrees, `innerLength` that of the inner arc.
Pattern ringSector(OpId op,
                   double innerLength,
                   double sweep,
                   double depth);

}  // namespace twintailor::outline
