#pragma once

#include <QPointF>
#include <QVector>

#include <cmath>

// Small, dependency-free geometry helpers. Coordinates are millimetres with
// the y axis pointing down (screen convention). Angles are degrees measured
// with atan2(dy, dx), i.e. clockwise on screen.
namespace fab::geom {

constexpr double kPi = 3.14159265358979323846;

inline double distance(QPointF a, QPointF b) { return std::hypot(b.x() - a.x(), b.y() - a.y()); }
inline double degToRad(double d) { return d * kPi / 180.0; }
inline double radToDeg(double r) { return r * 180.0 / kPi; }

QPointF closestPointOnSegment(QPointF p, QPointF a, QPointF b);
double distanceToSegment(QPointF p, QPointF a, QPointF b);
bool circumcircle(QPointF a, QPointF b, QPointF c, QPointF *center, double *radius);

double angleDeg(QPointF from, QPointF to);
double normalizeDeg(double deg); // [0, 360)
bool angleInSweep(double angle, double startDeg, double spanDeg);
QPointF pointAtAngle(QPointF center, double radius, double deg);

// Counter-clockwise (visual) angle in [0, 360) for display purposes.
double displayAngleDeg(QPointF from, QPointF to);

double signedArea(const QVector<QPointF> &pts);
double polygonArea(const QVector<QPointF> &pts);

// Snaps p so the direction origin->p is a multiple of stepDeg if it is within
// thresholdDeg of one. Returns p unchanged otherwise.
QPointF snapAngle(QPointF origin, QPointF p, double stepDeg, double thresholdDeg, bool *snapped = nullptr);

QPointF snapToGrid(QPointF p, double gridMm);
QPointF snapToIsoGrid(QPointF p, double gridMm);

// --- intersections of unbounded primitives --------------------------------
// Parameter t of the projection of p onto the line a->b (0 at a, 1 at b).
double projectParam(QPointF p, QPointF a, QPointF b);
// Infinite line/line. Returns false for parallel lines. ta/tb are the
// parameters along a1->a2 and b1->b2.
bool lineLineIntersection(QPointF a1, QPointF a2, QPointF b1, QPointF b2, QPointF *out, double *ta = nullptr,
                          double *tb = nullptr);
// Infinite line through a,b with a circle. 0, 1 or 2 points.
QVector<QPointF> lineCircleIntersections(QPointF a, QPointF b, QPointF c, double r);
QVector<QPointF> circleCircleIntersections(QPointF c1, double r1, QPointF c2, double r2);
QPointF reflectPoint(QPointF p, QPointF axisA, QPointF axisB);
QPointF rotatePoint(QPointF p, QPointF center, double deg);

} // namespace fab::geom
