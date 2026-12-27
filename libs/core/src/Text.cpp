#include "twintailor/core/Text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <optional>
#include <vector>

#include "internal/ExprNode.h"
#include "internal/ReadNumber.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Math.h"

namespace twintailor {

namespace {

constexpr std::string_view degreeSign = "\u00B0";  // °, as UTF-8

// ---- Parsing ------------------------------------------------------------------

// How many numbers, names, brackets and minus signs a typed formula may hold:
// far more than anyone writes, and few enough that reading it never runs out of
// stack and that a file holding it opens (File.cpp).
constexpr int mostParts = 200;

// Recursive descent. Each level returns nothing after recording an error.
class Parser {
public:
    Parser(std::string_view text,
           const Document& doc)
        : m_text(text), m_doc(doc) {}

    std::variant<Expr, TextError> run() {
        std::optional<Expr> result = sum();
        skipSpaces();
        if (result && m_at < m_text.size()) {
            fail(std::format("unexpected '{}'", m_text[m_at]));
        }
        if (result && !m_error) {
            return *result;
        }
        return m_error.value_or(TextError{});
    }

private:
    // One step of arithmetic, by the sign that stands for it.
    struct Step {
        char sign;
        Expr (*join)(const Expr&,
                     const Expr&);
    };

    std::optional<Expr> sum() { return chain(&Parser::product, {'+', operator+}, {'-', operator-}); }
    std::optional<Expr> product() { return chain(&Parser::unary, {'*', operator*}, {'/', operator/}); }

    // Parts joined by either of two steps, taken from the left: a - b - c is (a - b) - c.
    std::optional<Expr> chain(std::optional<Expr> (Parser::*part)(),
                              Step one,
                              Step other) {
        std::optional<Expr> left = (this->*part)();
        while (left) {
            const Step* step = take(one.sign) ? &one : take(other.sign) ? &other : nullptr;
            if (!step) {
                break;
            }
            const std::optional<Expr> right = (this->*part)();
            if (!right) {
                return std::nullopt;
            }
            left = step->join(*left, *right);
        }
        return left;
    }

    // Every number, name, bracket and minus sign comes through here once.
    std::optional<Expr> unary() {
        if (++m_parts > mostParts) {
            return fail("the formula is too long; put a part of it in a parameter of its own");
        }
        if (take('-')) {
            std::optional<Expr> operand = unary();
            if (!operand) {
                return std::nullopt;
            }
            return -*operand;
        }
        return primary();
    }

    std::optional<Expr> primary() {
        skipSpaces();
        if (m_at >= m_text.size()) {
            return fail("the formula is incomplete");
        }
        const char c = m_text[m_at];

        if (take('(')) {
            std::optional<Expr> inner = sum();
            if (!inner) {
                return std::nullopt;
            }
            if (!take(')')) {
                return fail("missing ')'");
            }
            return inner;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            return number();
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            return named();
        }
        return fail(std::format("unexpected '{}'", c));
    }

    std::optional<Expr> number() {
        const std::size_t start = m_at;
        while (m_at < m_text.size() && (std::isdigit(static_cast<unsigned char>(m_text[m_at])) || m_text[m_at] == '.')) {
            ++m_at;
        }
        const std::string_view digits = m_text.substr(start, m_at - start);
        const std::optional<double> read = readNumber<double>(digits);
        if (!read) {
            m_at = start;
            return fail(std::format("'{}' is not a number", digits));
        }
        double value = *read;
        // An optional unit directly after the number.
        const std::size_t beforeUnit = m_at;
        skipSpaces();
        const std::string_view unit = peekWord();
        if (unit == "cm" || unit == "deg") {
            m_at += unit.size();
        } else if (unit == "mm") {
            m_at += unit.size();
            value /= 10.0;
        } else if (m_text.substr(m_at).starts_with(degreeSign)) {
            m_at += degreeSign.size();
        } else if (m_text.substr(m_at).starts_with("%")) {
            m_at += 1;
            value /= 100.0;  // a fraction: 66.7 % is 0.667
        } else {
            m_at = beforeUnit;
        }
        return Expr(value);
    }

    std::optional<Expr> named() {
        const std::size_t start = m_at;
        const std::string_view word = peekWord();
        m_at += word.size();

        if (take('(')) {
            const std::size_t expected = word == "abs" ? 1 : word == "min" || word == "max" ? 2 : word == "clamp" ? 3 : 0;
            if (expected == 0) {
                m_at = start;
                return fail(std::format("'{}' is not a function; use min, max, abs or clamp", word));
            }
            std::vector<Expr> arguments;
            for (std::size_t i = 0; i < expected; ++i) {
                if (i > 0 && !take(',')) {
                    return fail(std::format("{} needs {} values", word, expected));
                }
                std::optional<Expr> argument = sum();
                if (!argument) {
                    return std::nullopt;
                }
                arguments.push_back(*argument);
            }
            if (!take(')')) {
                return fail("missing ')'");
            }
            if (word == "abs") {
                return abs(arguments[0]);
            }
            if (word == "min") {
                return min(arguments[0], arguments[1]);
            }
            if (word == "max") {
                return max(arguments[0], arguments[1]);
            }
            return clamp(arguments[0], arguments[1], arguments[2]);
        }

        if (word == "pi") {
            return Expr(pi);
        }
        const std::vector<Param> parameters = m_doc.parameters();
        const auto named = std::ranges::find_if(parameters, [&](Param p) { return m_doc.get(p).name == word; });
        const std::vector<MeasurementId> measurements = m_doc.measurements();
        const auto measured = std::ranges::find_if(measurements, [&](MeasurementId m) { return m_doc.get(m).name == word; });
        if (named != parameters.end() && measured != measurements.end()) {
            m_at = start;
            return fail(std::format("'{}' is the name of a parameter and of a measurement; rename one of them", word));
        }
        if (named != parameters.end()) {
            return Expr(*named);
        }
        if (measured != measurements.end()) {
            return Expr(*measured);
        }
        m_at = start;
        return fail(std::format("there is no parameter or measurement named '{}'", word));
    }

    std::string_view peekWord() const {
        std::size_t end = m_at;
        while (end < m_text.size() && (std::isalnum(static_cast<unsigned char>(m_text[end])) || m_text[end] == '_')) {
            ++end;
        }
        return m_text.substr(m_at, end - m_at);
    }

    void skipSpaces() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) {
            ++m_at;
        }
    }

    bool take(char c) {
        skipSpaces();
        if (m_at < m_text.size() && m_text[m_at] == c) {
            ++m_at;
            return true;
        }
        return false;
    }

    std::nullopt_t fail(std::string message) {
        if (!m_error) {
            m_error = TextError{m_at, std::move(message)};
        }
        return std::nullopt;
    }

    std::string_view m_text;
    const Document& m_doc;
    std::size_t m_at = 0;
    int m_parts = 0;
    std::optional<TextError> m_error;
};

// ---- Formatting ---------------------------------------------------------------

using Kind = ExprNode::Kind;

// A number to so many decimals, without the zeros that say nothing: 26.00 is
// 26, and 66.70 is 66.7.
std::string rounded(double value,
                    int decimals) {
    std::string out = std::format("{:.{}f}", value, decimals);
    if (out.contains('.')) {
        while (out.back() == '0') {
            out.pop_back();
        }
        if (out.back() == '.') {
            out.pop_back();
        }
    }
    if (out == "-0") {
        out = "0";
    }
    return out;
}

// A number in a formula: to ten figures, and never as 1e-07, which cannot be
// typed in one.
std::string tenFigures(double number) {
    const bool hasSize = std::isfinite(number) && number != 0.0;
    const int beforePoint = hasSize ? static_cast<int>(std::floor(std::log10(std::abs(number)))) + 1 : 1;
    return rounded(number, std::max(10 - beforePoint, 0));
}

// How tightly a node binds: a child that binds looser than its parent needs
// parentheses.
int binding(const ExprNode& n) {
    switch (n.kind) {
    case Kind::Add:
    case Kind::Subtract: return 1;
    case Kind::Multiply:
    case Kind::Divide: return 2;
    case Kind::Negate: return 3;
    case Kind::Number: return n.number < 0.0 ? 3 : 4;
    default: return 4;
    }
}

std::string written(const ExprNode& n,
                    const Document& doc);

std::string writtenChild(const ExprNode& child,
                         int needed,
                         const Document& doc) {
    const std::string text = written(child, doc);
    return binding(child) < needed ? std::format("({})", text) : text;
}

std::string written(const ExprNode& n,
                    const Document& doc) {
    // Two sides with a sign between them; each is bracketed if it binds looser than `left` or `right`.
    const auto joined = [&](char sign, int left, int right) {
        return std::format("{} {} {}", writtenChild(*n.a, left, doc), sign, writtenChild(*n.b, right, doc));
    };
    switch (n.kind) {
    case Kind::Number: return tenFigures(n.number);
    case Kind::Parameter: return doc.contains(n.parameter) ? doc.get(n.parameter).name : "<removed>";
    case Kind::Measurement: return doc.contains(n.measurement) ? doc.get(n.measurement).name : "<removed>";
    // The right side of - and / needs parentheses even at the same level: a - (b - c).
    case Kind::Add: return joined('+', 1, 1);
    case Kind::Subtract: return joined('-', 1, 2);
    case Kind::Multiply: return joined('*', 2, 2);
    case Kind::Divide: return joined('/', 2, 3);
    case Kind::Negate: return std::format("-{}", writtenChild(*n.a, 4, doc));
    case Kind::Min: return std::format("min({}, {})", written(*n.a, doc), written(*n.b, doc));
    case Kind::Max: return std::format("max({}, {})", written(*n.a, doc), written(*n.b, doc));
    case Kind::Abs: return std::format("abs({})", written(*n.a, doc));
    }
    return "?";
}

}  // namespace

bool canBeTypedInFormulas(std::string_view name) {
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name.front()))) {
        return false;
    }
    static constexpr auto taken = std::to_array<std::string_view>({"pi", "min", "max", "abs", "clamp", "cm", "mm", "deg"});
    const auto allowed = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    return std::ranges::all_of(name, allowed) && !std::ranges::contains(taken, name);
}

std::variant<Expr, TextError> parseExpr(std::string_view text,
                                        const Document& doc) {
    return Parser(text, doc).run();
}

std::string formatExpr(const Expr& expr,
                       const Document& doc) {
    return written(ExprAccess::node(expr), doc);
}

std::variant<Expr, TextError> parseValue(std::string_view text,
                                         Unit unit,
                                         const Document& doc) {
    std::size_t start = std::min(text.find_first_not_of(' '), text.size());
    if (text.substr(start).starts_with('=')) {
        ++start;
    }
    std::variant<Expr, TextError> read = parseExpr(text.substr(start), doc);
    if (Expr* value = std::get_if<Expr>(&read); value && unit == Unit::Fraction && !text.contains('%')) {
        if (const std::optional<double> number = asNumber(*value)) {
            *value = Expr(*number / 100.0);
        }
    }
    if (auto* problem = std::get_if<TextError>(&read)) {
        problem->position += start;
    }
    return read;
}

std::string formatNumber(double value,
                         Unit unit) {
    switch (unit) {
    case Unit::Length: return rounded(value, 2);
    case Unit::Angle: return rounded(value, 1);
    case Unit::Fraction: return rounded(value * 100.0, 1);
    case Unit::None: return rounded(value, 3);
    }
    return rounded(value, 3);
}

std::string_view unitSymbol(Unit unit) {
    switch (unit) {
    case Unit::Length: return "cm";
    case Unit::Angle: return degreeSign;
    case Unit::Fraction: return "%";
    case Unit::None: return "";
    }
    return "";
}

std::string formatValue(double value,
                        Unit unit) {
    // A degree sign sits on the number; a word or a per cent sign is a space apart.
    const std::string_view symbol = unitSymbol(unit);
    if (symbol.empty()) {
        return formatNumber(value, unit);
    }
    return formatNumber(value, unit) + (unit == Unit::Angle ? "" : " ") + std::string(symbol);
}

std::string formatChange(double from,
                         double to,
                         Unit unit) {
    const double by = to - from;
    return formatValue(from, unit) + (by < 0.0 ? " \u2212 " : " + ") + formatValue(std::abs(by), unit) + " = " + formatValue(to, unit);
}

}  // namespace twintailor
