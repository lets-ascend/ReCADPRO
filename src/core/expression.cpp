#include "expression.h"

#include <QChar>

#include <cmath>
#include <limits>

namespace fab {

namespace {

struct Val {
    double v = 0.0;          // numeric value (scaled to mm^dim when units are active)
    int dim = 0;             // power of length dimension (0 = scalar, 1 = length)
    bool explicitUnit = false;
    double directUnitScale = 0.0; // > 0 when a unit suffix was applied directly to this factor
};

class Parser
{
public:
    Parser(const QString &src, bool allowUnits, Unit displayUnit)
        : m_src(src)
        , m_allowUnits(allowUnits)
        , m_displayUnit(displayUnit)
    {
    }

    std::optional<double> parse(QString *error)
    {
        skipWs();
        if (atEnd()) {
            setError(QStringLiteral("Empty expression"));
            return fail(error);
        }

        const auto res = parseAdd();
        if (!res)
            return fail(error);

        skipWs();
        if (!atEnd()) {
            setError(QStringLiteral("Unexpected token near '%1'").arg(m_src.mid(m_pos, 8).trimmed()));
            return fail(error);
        }

        double out = res->v;
        if (m_allowUnits) {
            if (res->dim == 1) {
                out = res->v;
            } else if (res->dim == 0 && !res->explicitUnit) {
                out = unitToMm(res->v, m_displayUnit);
            } else {
                setError(QStringLiteral("Incompatible units for a length"));
                return fail(error);
            }
        }

        if (!std::isfinite(out)) {
            setError(QStringLiteral("Numeric overflow"));
            return fail(error);
        }

        if (error)
            error->clear();
        return out;
    }

private:
    bool atEnd() const { return m_pos >= m_src.size(); }
    QChar peek() const { return m_pos < m_src.size() ? m_src[m_pos] : QChar(); }

    void skipWs()
    {
        while (m_pos < m_src.size() && m_src[m_pos].isSpace())
            ++m_pos;
    }

    void setError(const QString &msg)
    {
        if (m_error.isEmpty())
            m_error = msg;
    }

    std::optional<double> fail(QString *error) const
    {
        if (error)
            *error = m_error.isEmpty() ? QStringLiteral("Invalid expression") : m_error;
        return std::nullopt;
    }

    static bool isAsciiDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }
    static bool isAsciiAlpha(QChar c)
    {
        return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
    }

    std::optional<Val> parseAdd()
    {
        auto lhs = parseMul();
        if (!lhs)
            return std::nullopt;

        for (;;) {
            skipWs();
            if (atEnd())
                break;
            const QChar c = peek();
            if (c != QLatin1Char('+') && c != QLatin1Char('-'))
                break;
            ++m_pos;
            auto rhs = parseMul();
            if (!rhs)
                return std::nullopt;

            const double sign = (c == QLatin1Char('+')) ? 1.0 : -1.0;
            if (!m_allowUnits || (lhs->dim == 0 && rhs->dim == 0 && !lhs->explicitUnit && !rhs->explicitUnit)) {
                lhs = Val{lhs->v + sign * rhs->v, 0, false, 0.0};
            } else {
                auto toLengthMm = [&](const Val &x, double *mmOut) -> bool {
                    if (x.dim == 1) {
                        *mmOut = x.v;
                        return true;
                    }
                    if (x.dim == 0 && !x.explicitUnit) {
                        *mmOut = unitToMm(x.v, m_displayUnit);
                        return true;
                    }
                    return false;
                };
                double aMm = 0.0, bMm = 0.0;
                if (!toLengthMm(*lhs, &aMm) || !toLengthMm(*rhs, &bMm)) {
                    setError(QStringLiteral("Incompatible units in addition/subtraction"));
                    return std::nullopt;
                }
                lhs = Val{aMm + sign * bMm, 1, true, 0.0};
            }
            if (!std::isfinite(lhs->v)) {
                setError(QStringLiteral("Numeric overflow"));
                return std::nullopt;
            }
        }
        return lhs;
    }

    std::optional<Val> parseMul()
    {
        auto lhs = parseUnary();
        if (!lhs)
            return std::nullopt;

        for (;;) {
            skipWs();
            if (atEnd())
                break;
            const QChar c = peek();
            if (c != QLatin1Char('*') && c != QLatin1Char('/'))
                break;
            ++m_pos;
            auto rhs = parseUnary();
            if (!rhs)
                return std::nullopt;

            if (c == QLatin1Char('*')) {
                lhs = Val{lhs->v * rhs->v, lhs->dim + rhs->dim, lhs->explicitUnit || rhs->explicitUnit, 0.0};
            } else {
                // Support fractions with trailing unit suffix, e.g. 3/8", 3 / 8 in, 100 / 2 mm.
                if (m_allowUnits && lhs->dim == 0 && !lhs->explicitUnit && rhs->dim == 1 && rhs->directUnitScale > 0.0) {
                    const double rawDen = rhs->v / rhs->directUnitScale;
                    if (rawDen == 0.0) {
                        setError(QStringLiteral("Division by zero"));
                        return std::nullopt;
                    }
                    lhs = Val{(lhs->v / rawDen) * rhs->directUnitScale, 1, true, 0.0};
                } else {
                    if (rhs->v == 0.0) {
                        setError(QStringLiteral("Division by zero"));
                        return std::nullopt;
                    }
                    lhs = Val{lhs->v / rhs->v, lhs->dim - rhs->dim, lhs->explicitUnit || rhs->explicitUnit, 0.0};
                }
            }
            if (!std::isfinite(lhs->v)) {
                setError(QStringLiteral("Numeric overflow"));
                return std::nullopt;
            }
        }
        return lhs;
    }

    std::optional<Val> parseUnary()
    {
        skipWs();
        if (!atEnd() && (peek() == QLatin1Char('+') || peek() == QLatin1Char('-'))) {
            const bool neg = (peek() == QLatin1Char('-'));
            ++m_pos;
            auto sub = parseUnary();
            if (!sub)
                return std::nullopt;
            if (neg)
                sub->v = -sub->v;
            return sub;
        }
        return parseSuffixed();
    }

    std::optional<Val> parseSuffixed()
    {
        auto base = parsePower();
        if (!base)
            return std::nullopt;

        Unit u = Unit::Millimetre;
        if (!tryParseUnitSuffix(&u)) {
            if (!m_error.isEmpty())
                return std::nullopt;
            return base;
        }

        if (!m_allowUnits) {
            setError(QStringLiteral("Unit suffixes are not allowed here"));
            return std::nullopt;
        }
        if (base->dim != 0 || base->explicitUnit) {
            setError(QStringLiteral("Multiple unit suffixes on one value"));
            return std::nullopt;
        }

        const double scale = mmPerUnit(u);
        Val out{base->v * scale, 1, true, scale};

        // Support compound feet-and-inches notation like 1' 6" or 2' 3 1/2".
        if (u == Unit::Foot) {
            const int savedPos = m_pos;
            skipWs();
            if (!atEnd() && (isAsciiDigit(peek()) || peek() == QLatin1Char('.'))) {
                const auto inchesNum = parseNumberLiteral();
                if (!inchesNum && m_error == QStringLiteral("Division by zero"))
                    return std::nullopt;
                if (inchesNum) {
                    Unit u2 = Unit::Millimetre;
                    if (tryParseUnitSuffix(&u2) && u2 == Unit::Inch) {
                        out.v += *inchesNum * mmPerUnit(Unit::Inch);
                        out.directUnitScale = 0.0;
                        return out;
                    }
                }
                m_error.clear();
            }
            m_pos = savedPos;
        }

        return out;
    }

    std::optional<Val> parsePower()
    {
        auto base = parsePrimary();
        if (!base)
            return std::nullopt;

        skipWs();
        if (!atEnd() && peek() == QLatin1Char('^')) {
            ++m_pos;
            auto exp = parsePowerExponent();
            if (!exp)
                return std::nullopt;
            if (exp->dim != 0 || exp->explicitUnit) {
                setError(QStringLiteral("Exponent must be dimensionless"));
                return std::nullopt;
            }
            int newDim = 0;
            if (base->dim != 0) {
                const double rounded = std::round(exp->v);
                if (std::abs(exp->v - rounded) > 1e-12) {
                    setError(QStringLiteral("Cannot raise a unit value to a non-integer power"));
                    return std::nullopt;
                }
                newDim = base->dim * static_cast<int>(rounded);
            }
            if (base->v == 0.0 && exp->v < 0.0) {
                setError(QStringLiteral("Division by zero"));
                return std::nullopt;
            }
            const double val = std::pow(base->v, exp->v);
            if (!std::isfinite(val)) {
                setError(QStringLiteral("Invalid power operation"));
                return std::nullopt;
            }
            return Val{val, newDim, base->explicitUnit, 0.0};
        }
        return base;
    }

    std::optional<Val> parsePowerExponent()
    {
        skipWs();
        if (!atEnd() && (peek() == QLatin1Char('+') || peek() == QLatin1Char('-'))) {
            const bool neg = (peek() == QLatin1Char('-'));
            ++m_pos;
            auto sub = parsePowerExponent();
            if (!sub)
                return std::nullopt;
            if (neg)
                sub->v = -sub->v;
            return sub;
        }
        return parsePower();
    }

    std::optional<Val> parsePrimary()
    {
        skipWs();
        if (atEnd()) {
            setError(QStringLiteral("Unexpected end of expression"));
            return std::nullopt;
        }

        if (peek() == QLatin1Char('(')) {
            ++m_pos;
            auto inner = parseAdd();
            if (!inner)
                return std::nullopt;
            skipWs();
            if (atEnd() || peek() != QLatin1Char(')')) {
                setError(QStringLiteral("Missing closing parenthesis"));
                return std::nullopt;
            }
            ++m_pos;
            inner->directUnitScale = 0.0;
            return inner;
        }

        auto num = parseNumberLiteral();
        if (!num)
            return std::nullopt;
        return Val{*num, 0, false, 0.0};
    }

    std::optional<double> parseNumberLiteral()
    {
        skipWs();
        const int start = m_pos;
        bool hasIntDigits = false;
        while (!atEnd() && isAsciiDigit(peek())) {
            hasIntDigits = true;
            ++m_pos;
        }

        bool hasDot = false;
        bool hasFracDigits = false;
        if (!atEnd() && peek() == QLatin1Char('.')) {
            hasDot = true;
            ++m_pos;
            while (!atEnd() && isAsciiDigit(peek())) {
                hasFracDigits = true;
                ++m_pos;
            }
        }

        if (!hasIntDigits && !hasFracDigits) {
            setError(QStringLiteral("Expected a number"));
            return std::nullopt;
        }

        bool hasExp = false;
        if (!atEnd() && (peek() == QLatin1Char('e') || peek() == QLatin1Char('E'))) {
            int expPos = m_pos + 1;
            if (expPos < m_src.size() && (m_src[expPos] == QLatin1Char('+') || m_src[expPos] == QLatin1Char('-')))
                ++expPos;
            if (expPos < m_src.size() && isAsciiDigit(m_src[expPos])) {
                hasExp = true;
                m_pos = expPos + 1;
                while (!atEnd() && isAsciiDigit(peek()))
                    ++m_pos;
            }
        }

        bool ok = false;
        double val = m_src.mid(start, m_pos - start).toDouble(&ok);
        if (!ok || !std::isfinite(val)) {
            setError(QStringLiteral("Invalid number"));
            return std::nullopt;
        }

        // Mixed fraction: <integer> <spaces> <integer> / <integer>, e.g. "3 3/8".
        if (hasIntDigits && !hasDot && !hasExp) {
            const int afterWhole = m_pos;
            int p = afterWhole;
            while (p < m_src.size() && m_src[p].isSpace())
                ++p;
            if (p > afterWhole && p < m_src.size() && isAsciiDigit(m_src[p])) {
                const int numStart = p;
                while (p < m_src.size() && isAsciiDigit(m_src[p]))
                    ++p;
                const int numEnd = p;
                // Only simple integer numerator (not decimal) followed by '/' and integer denominator.
                if (p < m_src.size() && m_src[p] != QLatin1Char('.')) {
                    while (p < m_src.size() && m_src[p].isSpace())
                        ++p;
                    if (p < m_src.size() && m_src[p] == QLatin1Char('/')) {
                        ++p;
                        while (p < m_src.size() && m_src[p].isSpace())
                            ++p;
                        const int denStart = p;
                        while (p < m_src.size() && isAsciiDigit(m_src[p]))
                            ++p;
                        if (p > denStart && (p >= m_src.size() || m_src[p] != QLatin1Char('.'))) {
                            bool okNum = false, okDen = false;
                            const double num = m_src.mid(numStart, numEnd - numStart).toDouble(&okNum);
                            const double den = m_src.mid(denStart, p - denStart).toDouble(&okDen);
                            if (okNum && okDen) {
                                m_pos = p;
                                if (den == 0.0) {
                                    setError(QStringLiteral("Division by zero"));
                                    return std::nullopt;
                                }
                                val += num / den;
                            }
                        }
                    }
                }
            }
        }

        return val;
    }

    bool tryParseUnitSuffix(Unit *outUnit)
    {
        const int saved = m_pos;
        skipWs();
        if (atEnd()) {
            m_pos = saved;
            return false;
        }

        const QChar c = peek();
        if (c == QLatin1Char('"')) {
            ++m_pos;
            if (outUnit)
                *outUnit = Unit::Inch;
            return true;
        }
        if (c == QLatin1Char('\'')) {
            ++m_pos;
            if (outUnit)
                *outUnit = Unit::Foot;
            return true;
        }
        if (isAsciiAlpha(c)) {
            const int wordStart = m_pos;
            while (!atEnd() && isAsciiAlpha(peek()))
                ++m_pos;
            const QString word = m_src.mid(wordStart, m_pos - wordStart).toLower();
            Unit u = Unit::Millimetre;
            if (unitFromSuffix(word, &u)) {
                if (outUnit)
                    *outUnit = u;
                return true;
            }
            setError(QStringLiteral("Unknown unit '%1'").arg(word));
            return false;
        }

        m_pos = saved;
        return false;
    }

    const QString &m_src;
    bool m_allowUnits = false;
    Unit m_displayUnit = Unit::Millimetre;
    int m_pos = 0;
    QString m_error;
};

} // namespace

std::optional<double> evaluateExpression(const QString &text, QString *error)
{
    Parser parser(text, false, Unit::Millimetre);
    return parser.parse(error);
}

std::optional<double> evaluateLength(const QString &text, Unit displayUnit, QString *error)
{
    Parser parser(text, true, displayUnit);
    return parser.parse(error);
}

} // namespace fab
