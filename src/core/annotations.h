#pragma once

#include "constraint.h"
#include "entity.h"

#include <QLineF>
#include <QPolygonF>
#include <QString>
#include <QVector>

namespace fab {

class Document;

// Screen/print geometry for driving dimensions, shared by the scenegraph and
// QPainter renderers so both draw identical annotations.
struct DimensionGraphic {
    ConstraintId id = 0;
    QVector<QLineF> lines;     // dimension + extension lines (mm)
    QVector<QPolygonF> arrows; // filled arrowheads (mm)
    QPointF labelPos;          // label centre (mm)
    QString label;             // e.g. "42.0 mm", "R 12.5 mm", "\u00D8 25.0 mm", "30.0\u00B0"
    double labelAngleDeg = 0.0; // text rotation, kept readable (-90, 90]
    QRectF labelRect;          // approx label box for hit-testing (mm, unrotated)
};

struct ConstraintGlyph {
    ConstraintId id = 0;
    ConstraintType type = ConstraintType::Coincident;
    QPointF anchorMm;          // where the glyph sits (already offset from geometry)
    QString symbol;            // short text: "H", "V", "\u2225", "\u27C2", "T", "=", "\u25CE", "\u2316"/lock, "\u2022"
};

QString formatDimensionLabel(const Document &doc, const Constraint &c);
QVector<DimensionGraphic> buildDimensionGraphics(const Document &doc, double textSizeMm = 3.5);
// Non-dimensional constraints as small glyphs; mmPerPx keeps them screen-sized.
QVector<ConstraintGlyph> buildConstraintGlyphs(const Document &doc, double mmPerPx);
// Dimension whose label or line is within tol of mm, or 0.
ConstraintId dimensionAt(const Document &doc, QPointF mm, double tolMm, double textSizeMm = 3.5);

} // namespace fab
