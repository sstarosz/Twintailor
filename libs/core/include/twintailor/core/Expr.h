#pragma once
// A numeric field: a number, a parameter, a measurement, or a formula over them.
//
//   Expr a = 4_cm;
//   Expr b = waist;              // waist is a Param
//   Expr c = waist / 4 + 1_cm;
//   Expr d = hip / 2;            // hip is a MeasurementId: its length in cm
//
// An Expr is an immutable value that refers to parameters and measurements by
// handle, so there are no names to mistype and renaming one breaks nothing.
// How it is stored is private to the core.

#include <memory>
#include <optional>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Units.h"

namespace twintailor {

struct ExprNode;

class Expr {
public:
    Expr();  // 0
    Expr(int value);
    Expr(double value);
    Expr(Param parameter);
    Expr(MeasurementId measurement);

private:
    friend struct ExprAccess;
    explicit Expr(std::shared_ptr<const ExprNode> node);
    std::shared_ptr<const ExprNode> node_;
};

// The number, if the formula is nothing but a number typed in; empty if it
// refers to a parameter or computes anything.
std::optional<double> asNumber(const Expr& expr);
// The parameter, if the formula is nothing but its name: then a number typed for
// the field can be the parameter's value, and the link stays.
std::optional<Param> asParameter(const Expr& expr);
// Whether the formula uses the parameter anywhere in it: `waist / 4 + 1` uses waist.
bool refersTo(const Expr& expr, Param parameter);

Expr operator+(const Expr& a, const Expr& b);
Expr operator-(const Expr& a, const Expr& b);
Expr operator*(const Expr& a, const Expr& b);
Expr operator/(const Expr& a, const Expr& b);
Expr operator-(const Expr& a);

Expr min(const Expr& a, const Expr& b);
Expr max(const Expr& a, const Expr& b);
Expr abs(const Expr& a);
Expr clamp(const Expr& value, const Expr& low, const Expr& high);

} // namespace twintailor
