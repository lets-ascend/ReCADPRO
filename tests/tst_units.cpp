#include "units.h"

#include <QTest>

using namespace fab;

class TstUnits : public QObject
{
    Q_OBJECT
private slots:
    void paperProDensity()
    {
        QVERIFY(qAbs(kPaperProPxPerMm - 9.0157) < 1e-3);
        // A 50 mm line on the Paper Pro is ~451 physical pixels.
        QCOMPARE(qRound(50.0 * kPaperProPxPerMm), 451);
    }

    void conversions()
    {
        QCOMPARE(mmToUnit(25.4, Unit::Inch), 1.0);
        QCOMPARE(mmToUnit(1000.0, Unit::Metre), 1.0);
        QCOMPARE(unitToMm(1.0, Unit::Foot), 304.8);
        QCOMPARE(unitToMm(2.5, Unit::Centimetre), 25.0);
    }

    void suffixRoundTrip()
    {
        for (Unit u : {Unit::Millimetre, Unit::Centimetre, Unit::Metre, Unit::Inch, Unit::Foot}) {
            Unit parsed = Unit::Millimetre;
            QVERIFY(unitFromSuffix(unitSuffix(u), &parsed));
            QCOMPARE(parsed, u);
        }
        Unit dummy;
        QVERIFY(!unitFromSuffix(QStringLiteral("parsec"), &dummy));
    }

    void drawingScale()
    {
        PageSetup page;
        page.drawingScale = 100.0; // 1:100
        page.unit = Unit::Metre;
        // 50 mm on paper at 1:100 is 5 m in the real world.
        QCOMPARE(page.formatLength(50.0), QStringLiteral("5.000 m"));
        QCOMPARE(page.scaleLabel(), QStringLiteral("1:100"));
        // 10 mm x 10 mm on paper at 1:100 = 1 m^2.
        QCOMPARE(page.formatArea(100.0, 2), QStringLiteral("1.00 m\u00B2"));
    }

    void enlargementScale()
    {
        PageSetup page;
        page.drawingScale = 0.5;
        QCOMPARE(page.scaleLabel(), QStringLiteral("2:1"));
        QCOMPARE(page.formatLength(20.0), QStringLiteral("10.0 mm"));
    }
};

QTEST_GUILESS_MAIN(TstUnits)
#include "tst_units.moc"
