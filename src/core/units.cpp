#include "units.h"

#include <cmath>

namespace fab {

double mmPerUnit(Unit unit)
{
    switch (unit) {
    case Unit::Millimetre: return 1.0;
    case Unit::Centimetre: return 10.0;
    case Unit::Metre: return 1000.0;
    case Unit::Inch: return 25.4;
    case Unit::Foot: return 304.8;
    }
    return 1.0;
}

QString unitSuffix(Unit unit)
{
    switch (unit) {
    case Unit::Millimetre: return QStringLiteral("mm");
    case Unit::Centimetre: return QStringLiteral("cm");
    case Unit::Metre: return QStringLiteral("m");
    case Unit::Inch: return QStringLiteral("in");
    case Unit::Foot: return QStringLiteral("ft");
    }
    return QStringLiteral("mm");
}

bool unitFromSuffix(const QString &suffix, Unit *unit)
{
    const QString s = suffix.trimmed().toLower();
    for (Unit u : {Unit::Millimetre, Unit::Centimetre, Unit::Metre, Unit::Inch, Unit::Foot}) {
        if (s == unitSuffix(u)) {
            if (unit)
                *unit = u;
            return true;
        }
    }
    return false;
}

static int defaultDecimals(Unit unit)
{
    switch (unit) {
    case Unit::Millimetre: return 1;
    case Unit::Centimetre: return 2;
    default: return 3;
    }
}

QString PageSetup::formatLength(double paperMm, int decimals) const
{
    const double v = mmToUnit(toRealMm(paperMm), unit);
    const int d = decimals < 0 ? defaultDecimals(unit) : decimals;
    return QString::number(v, 'f', d) + QLatin1Char(' ') + unitSuffix(unit);
}

QString PageSetup::formatArea(double paperMm2, int decimals) const
{
    const double real = paperMm2 * drawingScale * drawingScale;
    const double per = mmPerUnit(unit);
    const double v = real / (per * per);
    const int d = decimals < 0 ? defaultDecimals(unit) : decimals;
    return QString::number(v, 'f', d) + QLatin1Char(' ') + unitSuffix(unit) + QStringLiteral("\u00B2");
}

QString PageSetup::scaleLabel() const
{
    if (drawingScale >= 1.0)
        return QStringLiteral("1:") + QString::number(drawingScale, 'g', 6);
    return QString::number(1.0 / drawingScale, 'g', 6) + QStringLiteral(":1");
}

} // namespace fab
