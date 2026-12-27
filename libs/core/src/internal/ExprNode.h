#pragma once

#include <cstdint>
#include <memory>

#include "twintailor/core/Expr.h"

namespace twintailor {

struct ExprNode {
    enum class Kind : uint8_t { Number, Parameter, Measurement, Add, Subtract, Multiply, Divide, Negate, Min, Max, Abs };

    Kind kind = Kind::Number;
    double number = 0.0;  // Kind::Number
    Param parameter;      // Kind::Parameter
    std::shared_ptr<const ExprNode> a, b;
    MeasurementId measurement{};  // Kind::Measurement
};

struct ExprAccess {
    static const ExprNode& node(const Expr& e) { return *e.m_node; }
    static const std::shared_ptr<const ExprNode>& share(const Expr& e) { return e.m_node; }
    static Expr make(ExprNode node) { return Expr(std::make_shared<const ExprNode>(std::move(node))); }
};

}  // namespace twintailor
