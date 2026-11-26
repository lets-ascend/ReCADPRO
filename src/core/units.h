#pragma once

#include <QSizeF>
#include <QString>

namespace fab {

// reMarkable Paper Pro display: 11.8" Canvas Color, 2160 x 1620 px, 229 PPI.
constexpr double kPaperProPpi = 229.0;
constexpr double kMmPerInch = 25.4;
constexpr double kPaperProPxPerMm = kPaperProPpi / kMmPerInch; // 9.0157...
constexpr int kPaperProWidthPx = 2160;
constexpr int kPaperProHeightPx = 1620;

enum class Unit { Millimetre, Centimetre, Metre, Inch, Foot };

double mmPerUnit(Unit unit);
inline double mmToUnit(double mm, Unit unit) { return mm / mmPerUnit(unit); }
inline double unitToMm(double value, Unit unit) { return value * mmPerUnit(unit); }
QString unitSuffix(Unit unit);
bool unitFromSuffix(const QString &suffix, Unit *unit);

// All document geometry is stored in paper millimetres. The page setup maps
// paper millimetres to real-world lengths via the drawing scale (1:N).
struct PageSetup {
    QSizeF sizeMm{297.0, 210.0};
    double drawingScale = 1.0; // 1 paper mm == drawingScale real-world mm
    Unit unit = Unit::Millimetre;

    double toRealMm(double paperMm) const { return paperMm * drawingScale; }
    QString formatLength(double paperMm, int decimals = -1) const;
    QString formatArea(double paperMm2, int decimals = -1) const;
    QString scaleLabel() const;

    bool operator==(const PageSetup &o) const
    {
        return sizeMm == o.sizeMm && drawingScale == o.drawingScale && unit == o.unit;
    }
    bool operator!=(const PageSetup &o) const { return !(*this == o); }
};

} // namespace fab
