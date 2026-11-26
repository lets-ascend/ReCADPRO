#include "expression.h"

#include <QTest>

#include <cmath>

using namespace fab;

class TstExpression : public QObject
{
    Q_OBJECT
private slots:
    void basicArithmeticAndPrecedence()
    {
        QString err;
        auto check = [&](const QString &expr, double expected) {
            const auto v = evaluateExpression(expr, &err);
            QVERIFY2(v.has_value(), qPrintable(QStringLiteral("%1 failed: %2").arg(expr, err)));
            QVERIFY(err.isEmpty());
            QVERIFY2(std::abs(*v - expected) < 1e-9,
                     qPrintable(QStringLiteral("%1 => %2 (expected %3)").arg(expr).arg(*v).arg(expected)));
        };

        check(QStringLiteral("42"), 42.0);
        check(QStringLiteral("  125.4 / 2  "), 62.7);
        check(QStringLiteral(".5 + 5."), 5.5);
        check(QStringLiteral("2 + 3 * 4"), 14.0);
        check(QStringLiteral("(10 + 2) * 1.5"), 18.0);
        check(QStringLiteral("10 - 3 - 2"), 5.0);
        check(QStringLiteral("16 / 2 / 4"), 2.0);
        check(QStringLiteral("2 ^ 3 ^ 2"), 512.0);
        check(QStringLiteral("2^3/8"), 1.0);
        check(QStringLiteral("((2 + 3) * (4 - 1)) / 5"), 3.0);
        check(QStringLiteral("1.5e2 + 2.5E-1"), 150.25);
    }

    void unaryOperators()
    {
        auto check = [](const QString &expr, double expected) {
            const auto v = evaluateExpression(expr);
            QVERIFY(v.has_value());
            QVERIFY(std::abs(*v - expected) < 1e-9);
        };

        check(QStringLiteral("-4.2"), -4.2);
        check(QStringLiteral("+4.2"), 4.2);
        check(QStringLiteral("--5"), 5.0);
        check(QStringLiteral("+-5"), -5.0);
        check(QStringLiteral("-2 ^ 2"), -4.0);
        check(QStringLiteral("(-2) ^ 2"), 4.0);
        check(QStringLiteral("2 ^ -3"), 0.125);
        check(QStringLiteral("10 * -2.5"), -25.0);
    }

    void mixedFractions()
    {
        auto check = [](const QString &expr, double expected) {
            const auto v = evaluateExpression(expr);
            QVERIFY(v.has_value());
            QVERIFY(std::abs(*v - expected) < 1e-9);
        };

        check(QStringLiteral("3 3/8"), 3.375);
        check(QStringLiteral("3 + 3/8"), 3.375);
        check(QStringLiteral("-3 3/8"), -3.375);
        check(QStringLiteral("2 * 1 1/2"), 3.0);
        check(QStringLiteral("5 1/4 - 2 1/2"), 2.75);
        check(QStringLiteral("(1 3/16 + 13/16) * 2"), 4.0);
    }

    void lengthsAndUnits()
    {
        QString err;
        auto checkLen = [&](const QString &expr, Unit displayUnit, double expectedMm) {
            const auto v = evaluateLength(expr, displayUnit, &err);
            QVERIFY2(v.has_value(), qPrintable(QStringLiteral("%1 failed: %2").arg(expr, err)));
            QVERIFY2(std::abs(*v - expectedMm) < 1e-9,
                     qPrintable(QStringLiteral("%1 => %2 (expected %3)").arg(expr).arg(*v).arg(expectedMm)));
        };

        // Bare numbers use displayUnit
        checkLen(QStringLiteral("50"), Unit::Millimetre, 50.0);
        checkLen(QStringLiteral("2.5"), Unit::Centimetre, 25.0);
        checkLen(QStringLiteral("0.5"), Unit::Metre, 500.0);
        checkLen(QStringLiteral("2"), Unit::Inch, 50.8);
        checkLen(QStringLiteral("1"), Unit::Foot, 304.8);
        checkLen(QStringLiteral("10 / 2"), Unit::Inch, 127.0);
        checkLen(QStringLiteral("(10 + 2) * 1.5"), Unit::Centimetre, 180.0);

        // Explicit unit suffixes: mm, cm, m, in, ", ft, '
        checkLen(QStringLiteral("3 3/8\""), Unit::Millimetre, 85.725);
        checkLen(QStringLiteral("3 3/8 in"), Unit::Millimetre, 85.725);
        checkLen(QStringLiteral("3/8\""), Unit::Millimetre, 9.525);
        checkLen(QStringLiteral("3 / 8 in"), Unit::Centimetre, 9.525);
        checkLen(QStringLiteral("-3 3/8\""), Unit::Millimetre, -85.725);
        checkLen(QStringLiteral("10\" / 2"), Unit::Millimetre, 127.0);
        checkLen(QStringLiteral("2 * 3\""), Unit::Millimetre, 152.4);
        checkLen(QStringLiteral("12 mm"), Unit::Inch, 12.0);
        checkLen(QStringLiteral("4.5 cm"), Unit::Inch, 45.0);
        checkLen(QStringLiteral("0.25 m"), Unit::Millimetre, 250.0);
        checkLen(QStringLiteral("2 ft"), Unit::Millimetre, 609.6);
        checkLen(QStringLiteral("2'"), Unit::Millimetre, 609.6);
        checkLen(QStringLiteral("1' + 6\""), Unit::Millimetre, 457.2);
        checkLen(QStringLiteral("1' 6\""), Unit::Millimetre, 457.2);
        checkLen(QStringLiteral("1' 3 1/2\""), Unit::Millimetre, 393.7);
        checkLen(QStringLiteral("10 cm + 5"), Unit::Millimetre, 105.0);
        checkLen(QStringLiteral("(10 + 2) cm"), Unit::Inch, 120.0);
        checkLen(QStringLiteral("(1 m / 10 cm) * 5 mm"), Unit::Inch, 50.0);
        checkLen(QStringLiteral("2 ^ -3 mm"), Unit::Inch, 0.125);
        checkLen(QStringLiteral("10 IN"), Unit::Millimetre, 254.0);
    }

    void divisionByZeroAndErrors()
    {
        auto expectFail = [](const QString &expr, const char *substr = nullptr) {
            QString err;
            const auto v = evaluateExpression(expr, &err);
            QVERIFY2(!v.has_value(), qPrintable(QStringLiteral("Expected failure for: %1").arg(expr)));
            QVERIFY2(!err.isEmpty(), qPrintable(QStringLiteral("Expected error message for: %1").arg(expr)));
            if (substr)
                QVERIFY2(err.contains(QLatin1String(substr), Qt::CaseInsensitive), qPrintable(err));
            // Passing nullptr for error must also be safe.
            QVERIFY(!evaluateExpression(expr, nullptr).has_value());
        };

        expectFail(QString(), "empty");
        expectFail(QStringLiteral("   "), "empty");
        expectFail(QStringLiteral("1 / 0"), "zero");
        expectFail(QStringLiteral("10 / (5 - 5)"), "zero");
        expectFail(QStringLiteral("3 1/0"), "zero");
        expectFail(QStringLiteral("0 ^ -2"), "zero");
        expectFail(QStringLiteral("(-4) ^ 0.5"));
        expectFail(QStringLiteral("1 + * 2"));
        expectFail(QStringLiteral("(1 + 2"), "parenthesis");
        expectFail(QStringLiteral("1 + 2)"));
        expectFail(QStringLiteral("3 3"));
        expectFail(QStringLiteral("."));
        expectFail(QStringLiteral("10 +"));
        expectFail(QStringLiteral("10 mm"), "unit");
        expectFail(QStringLiteral("5\""), "unit");

        QString lenErr;
        QVERIFY(!evaluateLength(QStringLiteral("10\" / 0"), Unit::Millimetre, &lenErr).has_value());
        QVERIFY(lenErr.contains(QStringLiteral("zero"), Qt::CaseInsensitive));
        QVERIFY(!evaluateLength(QStringLiteral("10 parsec"), Unit::Millimetre, &lenErr).has_value());
        QVERIFY(!lenErr.isEmpty());
        QVERIFY(!evaluateLength(QStringLiteral("2\" * 3\""), Unit::Millimetre, &lenErr).has_value());
        QVERIFY(!evaluateLength(QStringLiteral("10 mm cm"), Unit::Millimetre, &lenErr).has_value());
    }
};

QTEST_GUILESS_MAIN(TstExpression)
#include "tst_expression.moc"
