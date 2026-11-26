#pragma once

// Private helpers shared by intersect.cpp, snapengine.cpp and modify.cpp.
// Not part of the public core API.

#include "entity.h"

#include <QVector>

namespace fab::detail {

// Intersections of a and b where each side can independently be treated as
// "extended" (lines infinite, arcs full circles). Polyline/stroke segments are
// always bounded. Duplicates closer than kMergeTol are merged.
QVector<QPointF> intersectCurves(const Entity &a, bool extendA, const Entity &b, bool extendB);

// Intersections between non-adjacent segments of one polyline/stroke
// (self-crossings). Empty for every other entity type.
QVector<QPointF> selfIntersections(const Entity &e);

constexpr double kMergeTol = 1e-7; // mm

} // namespace fab::detail
