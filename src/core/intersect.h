#pragma once

#include "entity.h"

#include <QVector>

namespace fab {

// Intersection points of two finite curves (line segments, circles, arcs
// within their sweep, polyline/stroke segments). Duplicates (closer than
// 1e-7 mm) are merged. Points and text never intersect.
QVector<QPointF> intersect(const Entity &a, const Entity &b);

// Same, but treating lines as infinite and arcs as full circles (used by
// Extend to find where a curve *would* meet a boundary).
QVector<QPointF> intersectExtended(const Entity &a, const Entity &b);

// Position of p along a curve: line/polyline = arc-length from the start,
// arc = angle travelled from startDeg (degrees, along spanDeg's direction),
// circle = angle from 0 degrees. Used to order cut points for Trim.
double curveParameter(const Entity &e, QPointF p);

} // namespace fab
