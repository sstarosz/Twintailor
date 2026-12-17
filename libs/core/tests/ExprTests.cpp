// Unit tests of Expr.cpp: formulas: numbers, parameters and operators.

#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"

using namespace twintailor;

TEST_CASE("formulas are computed")
{
    Document doc;
    Param a = doc.add(Parameter{.name = "a", .value = 10});
    Param b = doc.add(Parameter{.name = "b", .value = a / 4 + 1});
    Param c = doc.add(Parameter{.name = "c", .value = -a * 2 - b});
    Param d = doc.add(Parameter{.name = "d", .value = min(a, b) + max(a, b) + abs(c)});
    Param e = doc.add(Parameter{.name = "e", .value = clamp(a, 0, 5) + clamp(a, 20, 30)});

    Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT_NEAR((result[b]), (3.5), "a / 4 + 1");
    EXPECT_NEAR((result[c]), (-23.5), "-a * 2 - b");
    EXPECT_NEAR((result[d]), (37.0), "min + max + abs");
    EXPECT_NEAR((result[e]), (25.0), "clamp");
}

TEST_CASE("unit literals are centimetres")
{
    EXPECT_NEAR((70_cm), (70.0), "cm");
    EXPECT_NEAR((5_mm), (0.5), "mm");
    EXPECT_NEAR((2.5_cm + 5_mm), (3.0), "mixed");
}

TEST_CASE("a formula that is nothing but a parameter's name says which parameter")
{
    Document doc;
    const Param hem = doc.add(Parameter{.name = "hem", .value = 30});
    EXPECT((asParameter(Expr(hem)) == hem), "hem alone is hem");
    EXPECT((!asParameter(Expr(hem) / 2) && !asParameter(Expr(30))), "a formula over it, or a number, is not");
    const std::variant<Expr, TextError> parsed = parseExpr("hem", doc);
    EXPECT((std::holds_alternative<Expr>(parsed) && asParameter(std::get<Expr>(parsed)) == hem), "typed by its name, it is hem");
}

TEST_CASE("a formula says whether it uses a parameter anywhere in it")
{
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70});
    const Param hip = doc.add(Parameter{.name = "hip", .value = 90});
    EXPECT((refersTo(Expr(waist) / 4 + 1, waist) && refersTo(max(Expr(hip), Expr(waist) * 2), waist)), "waist / 4 + 1 uses waist, and so does a max over it");
    EXPECT((!refersTo(Expr(hip) / 4, waist) && !refersTo(Expr(30), waist)), "a formula of hip, or a number, does not");
}

TEST_CASE("negative numbers stay numbers")
{
    EXPECT((asNumber(-Expr(7.5)).has_value() && *asNumber(-Expr(7.5)) == -7.5), "-7.5 is a plain number");
    const std::variant<Expr, TextError> parsed = parseExpr("-7.5", Document{});
    const Expr* expr = std::get_if<Expr>(&parsed);
    EXPECT((expr && asNumber(*expr) && *asNumber(*expr) == -7.5), "typed -7.5 is a plain number");
}
