#pragma once

#include "units.h"

#include <QString>

#include <optional>

namespace fab {

// Calculator-style expression evaluation for the numeric keypad:
//   "125.4 / 2", "3 + 3/8", "3 3/8" (mixed fraction), "(10 + 2) * 1.5", "-4.2"
// Operators: + - * / ^, parentheses, unary minus. Returns nullopt on error.
std::optional<double> evaluateExpression(const QString &text, QString *error = nullptr);

// Like evaluateExpression but the result is a length in millimetres. Numbers
// are in `displayUnit` unless suffixed: mm, cm, m, in, ", ft, '.
// e.g. evaluateLength("3 3/8\"", Unit::Millimetre) == 85.725
std::optional<double> evaluateLength(const QString &text, Unit displayUnit, QString *error = nullptr);

} // namespace fab
