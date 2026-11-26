#pragma once

#include "units.h"

#include <QHash>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>
#include <QVector>

namespace fab {

using EntityId = quint64;
using LayerId = quint64;
using ConstraintId = quint64;

enum class EntityType { Point, Line, Circle, Arc, Polyline, Stroke, Text };

QString entityTypeName(EntityType type);
bool entityTypeFromName(const QString &name, EntityType *type);

enum class SnapKind { None, Grid, Endpoint, Midpoint, Center, Quadrant, Intersection, Perpendicular, Nearest };
QString snapKindName(SnapKind kind);

// Reference to an entity (handle == -1) or to one of its points (handle >= 0).
//
//   Point     0 = the point
//   Line      0 = start, 1 = end
//   Circle    0 = centre
//   Arc       0 = centre, 1 = start, 2 = end
//   Polyline  i = vertex i
//   Stroke    i = sample i
//   Text      0 = top-left anchor
struct EntityRef {
    EntityId entity = 0;
    int handle = -1;
    bool isPoint() const { return handle >= 0; }
    bool operator==(const EntityRef &o) const { return entity == o.entity && handle == o.handle; }
    bool operator!=(const EntityRef &o) const { return !(*this == o); }
};
inline size_t qHash(const EntityRef &r, size_t seed = 0)
{
    return qHashMulti(seed, r.entity, r.handle);
}

struct SnapPoint {
    QPointF pos;
    SnapKind kind = SnapKind::None;
    int handle = -1; // handle index when the snap point is a handle
};

// A sketch primitive in paper millimetres (y axis down). Colour and line
// weight come from the owning fabrication layer; `construction` geometry is
// drawn dashed and is reference-only (excluded from CAM export by default).
//
// Arcs: centre pts[0], radius, startDeg, spanDeg (signed). Angles use
// atan2(dy, dx) in the y-down frame, so positive spans run clockwise on screen.
struct Entity {
    EntityId id = 0;
    EntityType type = EntityType::Line;
    bool construction = false;
    QVector<QPointF> pts;
    QVector<float> pressure; // Stroke only
    double radius = 0.0;
    double startDeg = 0.0;
    double spanDeg = 0.0;
    bool closed = false; // Polyline only
    QString text;        // Text only
    double textSizeMm = 3.5;

    static Entity makePoint(QPointF p);
    static Entity makeLine(QPointF a, QPointF b);
    static Entity makeCircle(QPointF center, double radius);
    static Entity makeArc(QPointF center, double radius, double startDeg, double spanDeg);
    static bool makeArcThrough(QPointF start, QPointF through, QPointF end, Entity *out);
    // Centre-point arc: radius from `start`, sweeping towards the direction of
    // `end`, clockwise (on screen) when `clockwise` is true.
    static bool makeArcCenter(QPointF center, QPointF start, QPointF end, bool clockwise, Entity *out);
    static Entity makePolyline(const QVector<QPointF> &pts, bool closed);
    static Entity makeStroke(const QVector<QPointF> &pts, const QVector<float> &pressure);
    static Entity makeText(QPointF topLeft, const QString &text, double sizeMm);

    bool isValid() const;
    bool isCurve() const;      // has length: line/circle/arc/polyline/stroke
    bool isParametric() const; // takes part in constraint solving
    int handleCount() const;
    QPointF handlePos(int handle) const;
    void setHandlePos(int handle, QPointF p);

    // Centre-line as points (circles are closed loops; arcs sampled every maxStepDeg).
    QVector<QPointF> polyline(double maxStepDeg = 3.0) const;
    QPainterPath centerline() const;
    QRectF bounds() const;
    double distanceTo(QPointF p) const;
    bool hitTest(QPointF p, double tolMm) const { return distanceTo(p) <= tolMm; }
    bool isInside(const QRectF &rect) const;
    QPointF nearestPoint(QPointF p) const;
    QVector<SnapPoint> snapPoints() const;
    void translate(QPointF delta);
    // Rigid / similarity transforms (including mirrors).
    void transform(const QTransform &t);
    double length() const;
    double area() const;

    bool sameAs(const Entity &o) const; // geometry equality, ignores id
};

QVector<QPointF> arcPoints(QPointF center, double radius, double startDeg, double spanDeg, double maxStepDeg = 3.0);

} // namespace fab
