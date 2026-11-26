#include "entity.h"

#include "geometry.h"

#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

QRectF pointsBounds(const QVector<QPointF> &pts)
{
    if (pts.isEmpty())
        return {};
    double minX = pts[0].x(), maxX = minX, minY = pts[0].y(), maxY = minY;
    for (const QPointF &p : pts) {
        minX = std::min(minX, p.x());
        maxX = std::max(maxX, p.x());
        minY = std::min(minY, p.y());
        maxY = std::max(maxY, p.y());
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

double segmentsDistance(const QVector<QPointF> &pts, QPointF p, bool closed)
{
    if (pts.isEmpty())
        return kInf;
    if (pts.size() == 1)
        return geom::distance(p, pts[0]);
    double best = kInf;
    for (int i = 1; i < pts.size(); ++i)
        best = std::min(best, geom::distanceToSegment(p, pts[i - 1], pts[i]));
    if (closed && pts.size() > 2)
        best = std::min(best, geom::distanceToSegment(p, pts.last(), pts.first()));
    return best;
}

QPointF segmentsNearest(const QVector<QPointF> &pts, QPointF p, bool closed)
{
    if (pts.isEmpty())
        return p;
    if (pts.size() == 1)
        return pts[0];
    QPointF best = pts[0];
    double bestD = kInf;
    const int n = pts.size();
    const int segs = closed && n > 2 ? n : n - 1;
    for (int i = 0; i < segs; ++i) {
        const QPointF q = geom::closestPointOnSegment(p, pts[i], pts[(i + 1) % n]);
        const double d = geom::distance(p, q);
        if (d < bestD) {
            bestD = d;
            best = q;
        }
    }
    return best;
}

double polylineLength(const QVector<QPointF> &pts, bool closed)
{
    double len = 0.0;
    for (int i = 1; i < pts.size(); ++i)
        len += geom::distance(pts[i - 1], pts[i]);
    if (closed && pts.size() > 2)
        len += geom::distance(pts.last(), pts.first());
    return len;
}

QSizeF approxTextSize(const QString &text, double sizeMm)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    int longest = 1;
    for (const QString &l : lines)
        longest = std::max<int>(longest, static_cast<int>(l.size()));
    return QSizeF(longest * sizeMm * 0.62, lines.size() * sizeMm * 1.25);
}

} // namespace

QString entityTypeName(EntityType type)
{
    switch (type) {
    case EntityType::Point: return QStringLiteral("point");
    case EntityType::Line: return QStringLiteral("line");
    case EntityType::Circle: return QStringLiteral("circle");
    case EntityType::Arc: return QStringLiteral("arc");
    case EntityType::Polyline: return QStringLiteral("polyline");
    case EntityType::Stroke: return QStringLiteral("stroke");
    case EntityType::Text: return QStringLiteral("text");
    }
    return {};
}

bool entityTypeFromName(const QString &name, EntityType *type)
{
    static const EntityType all[] = {EntityType::Point,    EntityType::Line,   EntityType::Circle, EntityType::Arc,
                                     EntityType::Polyline, EntityType::Stroke, EntityType::Text};
    for (EntityType t : all) {
        if (entityTypeName(t) == name) {
            if (type)
                *type = t;
            return true;
        }
    }
    return false;
}

QString snapKindName(SnapKind kind)
{
    switch (kind) {
    case SnapKind::None: return QStringLiteral("none");
    case SnapKind::Grid: return QStringLiteral("grid");
    case SnapKind::Endpoint: return QStringLiteral("endpoint");
    case SnapKind::Midpoint: return QStringLiteral("midpoint");
    case SnapKind::Center: return QStringLiteral("center");
    case SnapKind::Quadrant: return QStringLiteral("quadrant");
    case SnapKind::Intersection: return QStringLiteral("intersection");
    case SnapKind::Perpendicular: return QStringLiteral("perpendicular");
    case SnapKind::Nearest: return QStringLiteral("nearest");
    }
    return {};
}

Entity Entity::makePoint(QPointF p)
{
    Entity e;
    e.type = EntityType::Point;
    e.pts = {p};
    return e;
}

Entity Entity::makeLine(QPointF a, QPointF b)
{
    Entity e;
    e.type = EntityType::Line;
    e.pts = {a, b};
    return e;
}

Entity Entity::makeCircle(QPointF center, double radius)
{
    Entity e;
    e.type = EntityType::Circle;
    e.pts = {center};
    e.radius = radius;
    return e;
}

Entity Entity::makeArc(QPointF center, double radius, double startDeg, double spanDeg)
{
    Entity e;
    e.type = EntityType::Arc;
    e.pts = {center};
    e.radius = radius;
    e.startDeg = startDeg;
    e.spanDeg = spanDeg;
    return e;
}

bool Entity::makeArcThrough(QPointF start, QPointF through, QPointF end, Entity *out)
{
    QPointF c;
    double r = 0;
    if (!geom::circumcircle(start, through, end, &c, &r) || r > 1e5)
        return false;
    const double a0 = geom::angleDeg(c, start);
    const double a1 = geom::angleDeg(c, through);
    const double a2 = geom::angleDeg(c, end);
    double span = geom::normalizeDeg(a2 - a0);
    if (!geom::angleInSweep(a1, a0, span))
        span -= 360.0;
    if (out)
        *out = makeArc(c, r, a0, span);
    return true;
}

bool Entity::makeArcCenter(QPointF center, QPointF start, QPointF end, bool clockwise, Entity *out)
{
    const double r = geom::distance(center, start);
    if (r < 1e-6 || geom::distance(center, end) < 1e-9)
        return false;
    const double a0 = geom::angleDeg(center, start);
    const double a1 = geom::angleDeg(center, end);
    double span = geom::normalizeDeg(a1 - a0);
    if (!clockwise)
        span -= 360.0;
    if (std::abs(span) < 1e-6)
        return false;
    if (out)
        *out = makeArc(center, r, a0, span);
    return true;
}

Entity Entity::makePolyline(const QVector<QPointF> &pts, bool closed)
{
    Entity e;
    e.type = EntityType::Polyline;
    e.pts = pts;
    e.closed = closed;
    return e;
}

Entity Entity::makeStroke(const QVector<QPointF> &pts, const QVector<float> &pressure)
{
    Entity e;
    e.type = EntityType::Stroke;
    e.pts = pts;
    e.pressure = pressure;
    e.pressure.resize(pts.size());
    return e;
}

Entity Entity::makeText(QPointF topLeft, const QString &text, double sizeMm)
{
    Entity e;
    e.type = EntityType::Text;
    e.pts = {topLeft};
    e.text = text;
    e.textSizeMm = sizeMm;
    return e;
}

bool Entity::isValid() const
{
    switch (type) {
    case EntityType::Point: return pts.size() == 1;
    case EntityType::Line: return pts.size() == 2;
    case EntityType::Circle: return pts.size() == 1 && radius > 0;
    case EntityType::Arc: return pts.size() == 1 && radius > 0 && spanDeg != 0.0;
    case EntityType::Polyline: return pts.size() >= 2;
    case EntityType::Stroke: return !pts.isEmpty();
    case EntityType::Text: return pts.size() == 1 && !text.isEmpty();
    }
    return false;
}

bool Entity::isCurve() const
{
    return type != EntityType::Point && type != EntityType::Text;
}

bool Entity::isParametric() const
{
    return type == EntityType::Point || type == EntityType::Line || type == EntityType::Circle
        || type == EntityType::Arc || type == EntityType::Polyline;
}

int Entity::handleCount() const
{
    switch (type) {
    case EntityType::Point:
    case EntityType::Circle:
    case EntityType::Text: return 1;
    case EntityType::Line: return 2;
    case EntityType::Arc: return 3;
    case EntityType::Polyline:
    case EntityType::Stroke: return pts.size();
    }
    return 0;
}

QPointF Entity::handlePos(int h) const
{
    if (type == EntityType::Arc && !pts.isEmpty()) {
        if (h == 1)
            return geom::pointAtAngle(pts[0], radius, startDeg);
        if (h == 2)
            return geom::pointAtAngle(pts[0], radius, startDeg + spanDeg);
        return pts[0];
    }
    if (h >= 0 && h < pts.size())
        return pts[h];
    return pts.isEmpty() ? QPointF() : pts[0];
}

void Entity::setHandlePos(int h, QPointF p)
{
    if (type == EntityType::Arc && !pts.isEmpty()) {
        if (h == 0) {
            pts[0] = p;
        } else if (h == 1) {
            const double end = startDeg + spanDeg;
            radius = geom::distance(pts[0], p);
            startDeg = geom::angleDeg(pts[0], p);
            double span = end - startDeg;
            // Keep the arc running in the same direction.
            span = spanDeg >= 0 ? geom::normalizeDeg(span) : -geom::normalizeDeg(-span);
            if (std::abs(span) > 1e-9)
                spanDeg = span;
        } else if (h == 2) {
            radius = geom::distance(pts[0], p);
            const double end = geom::angleDeg(pts[0], p);
            double span = end - startDeg;
            span = spanDeg >= 0 ? geom::normalizeDeg(span) : -geom::normalizeDeg(-span);
            if (std::abs(span) > 1e-9)
                spanDeg = span;
        }
        return;
    }
    if (h >= 0 && h < pts.size())
        pts[h] = p;
}

QVector<QPointF> Entity::polyline(double maxStepDeg) const
{
    switch (type) {
    case EntityType::Circle: {
        QVector<QPointF> p = arcPoints(pts[0], radius, 0.0, 360.0, maxStepDeg);
        return p;
    }
    case EntityType::Arc:
        return arcPoints(pts[0], radius, startDeg, spanDeg, maxStepDeg);
    case EntityType::Polyline:
        if (closed && pts.size() > 2) {
            QVector<QPointF> p = pts;
            p.append(pts.first());
            return p;
        }
        return pts;
    case EntityType::Text:
        return {};
    default:
        return pts;
    }
}

QPainterPath Entity::centerline() const
{
    QPainterPath path;
    if (!isValid())
        return path;
    if (type == EntityType::Circle) {
        path.addEllipse(pts[0], radius, radius);
        return path;
    }
    if (type == EntityType::Text) {
        path.addRect(bounds());
        return path;
    }
    const QVector<QPointF> p = polyline();
    path.moveTo(p[0]);
    for (int i = 1; i < p.size(); ++i)
        path.lineTo(p[i]);
    if (type == EntityType::Polyline && closed)
        path.closeSubpath();
    return path;
}

QRectF Entity::bounds() const
{
    if (pts.isEmpty())
        return {};
    switch (type) {
    case EntityType::Circle:
        return QRectF(pts[0].x() - radius, pts[0].y() - radius, 2 * radius, 2 * radius);
    case EntityType::Arc:
        return pointsBounds(arcPoints(pts[0], radius, startDeg, spanDeg, 1.0));
    case EntityType::Text:
        return QRectF(pts[0], approxTextSize(text, textSizeMm));
    default:
        return pointsBounds(pts);
    }
}

double Entity::distanceTo(QPointF p) const
{
    if (!isValid())
        return kInf;
    switch (type) {
    case EntityType::Point: return geom::distance(p, pts[0]);
    case EntityType::Line: return geom::distanceToSegment(p, pts[0], pts[1]);
    case EntityType::Circle: return std::abs(geom::distance(p, pts[0]) - radius);
    case EntityType::Arc: {
        if (geom::angleInSweep(geom::angleDeg(pts[0], p), startDeg, spanDeg))
            return std::abs(geom::distance(p, pts[0]) - radius);
        return std::min(geom::distance(p, handlePos(1)), geom::distance(p, handlePos(2)));
    }
    case EntityType::Polyline: return segmentsDistance(pts, p, closed);
    case EntityType::Stroke: return segmentsDistance(pts, p, false);
    case EntityType::Text: {
        const QRectF b = bounds();
        if (b.contains(p))
            return 0.0;
        const double dx = std::max({b.left() - p.x(), 0.0, p.x() - b.right()});
        const double dy = std::max({b.top() - p.y(), 0.0, p.y() - b.bottom()});
        return std::hypot(dx, dy);
    }
    }
    return kInf;
}

bool Entity::isInside(const QRectF &rect) const
{
    const QRectF b = bounds();
    return rect.contains(b.adjusted(1e-9, 1e-9, -1e-9, -1e-9)) || (b.isEmpty() && rect.contains(b.topLeft()));
}

QPointF Entity::nearestPoint(QPointF p) const
{
    if (!isValid())
        return p;
    switch (type) {
    case EntityType::Point:
    case EntityType::Text: return pts[0];
    case EntityType::Line: return geom::closestPointOnSegment(p, pts[0], pts[1]);
    case EntityType::Circle: {
        const double d = geom::distance(p, pts[0]);
        if (d < 1e-12)
            return pts[0] + QPointF(radius, 0);
        return pts[0] + (p - pts[0]) * (radius / d);
    }
    case EntityType::Arc: {
        const double a = geom::angleDeg(pts[0], p);
        if (geom::angleInSweep(a, startDeg, spanDeg))
            return geom::pointAtAngle(pts[0], radius, a);
        const QPointF s = handlePos(1), e = handlePos(2);
        return geom::distance(p, s) <= geom::distance(p, e) ? s : e;
    }
    case EntityType::Polyline: return segmentsNearest(pts, p, closed);
    case EntityType::Stroke: return segmentsNearest(pts, p, false);
    }
    return p;
}

QVector<SnapPoint> Entity::snapPoints() const
{
    QVector<SnapPoint> s;
    if (!isValid())
        return s;
    switch (type) {
    case EntityType::Point:
        s.append({pts[0], SnapKind::Endpoint, 0});
        break;
    case EntityType::Line:
        s.append({pts[0], SnapKind::Endpoint, 0});
        s.append({pts[1], SnapKind::Endpoint, 1});
        s.append({(pts[0] + pts[1]) / 2.0, SnapKind::Midpoint, -1});
        break;
    case EntityType::Circle:
        s.append({pts[0], SnapKind::Center, 0});
        for (int q = 0; q < 4; ++q)
            s.append({geom::pointAtAngle(pts[0], radius, q * 90.0), SnapKind::Quadrant, -1});
        break;
    case EntityType::Arc:
        s.append({pts[0], SnapKind::Center, 0});
        s.append({handlePos(1), SnapKind::Endpoint, 1});
        s.append({handlePos(2), SnapKind::Endpoint, 2});
        s.append({geom::pointAtAngle(pts[0], radius, startDeg + spanDeg / 2.0), SnapKind::Midpoint, -1});
        for (int q = 0; q < 4; ++q) {
            if (geom::angleInSweep(q * 90.0, startDeg, spanDeg))
                s.append({geom::pointAtAngle(pts[0], radius, q * 90.0), SnapKind::Quadrant, -1});
        }
        break;
    case EntityType::Polyline:
        for (int i = 0; i < pts.size(); ++i) {
            s.append({pts[i], SnapKind::Endpoint, i});
            if (i > 0)
                s.append({(pts[i - 1] + pts[i]) / 2.0, SnapKind::Midpoint, -1});
        }
        if (closed && pts.size() > 2)
            s.append({(pts.last() + pts.first()) / 2.0, SnapKind::Midpoint, -1});
        break;
    case EntityType::Stroke:
        s.append({pts.first(), SnapKind::Endpoint, 0});
        if (pts.size() > 1)
            s.append({pts.last(), SnapKind::Endpoint, int(pts.size()) - 1});
        break;
    case EntityType::Text:
        break;
    }
    return s;
}

void Entity::translate(QPointF delta)
{
    for (QPointF &p : pts)
        p += delta;
}

void Entity::transform(const QTransform &t)
{
    switch (type) {
    case EntityType::Circle: {
        const double s = std::sqrt(std::abs(t.determinant()));
        pts[0] = t.map(pts[0]);
        radius *= s;
        break;
    }
    case EntityType::Arc: {
        const QPointF s = t.map(handlePos(1));
        const QPointF m = t.map(geom::pointAtAngle(pts[0], radius, startDeg + spanDeg / 2.0));
        const QPointF e = t.map(handlePos(2));
        Entity a;
        if (makeArcThrough(s, m, e, &a)) {
            pts = a.pts;
            radius = a.radius;
            startDeg = a.startDeg;
            spanDeg = a.spanDeg;
        }
        break;
    }
    default:
        for (QPointF &p : pts)
            p = t.map(p);
        break;
    }
}

double Entity::length() const
{
    if (!isValid())
        return 0.0;
    switch (type) {
    case EntityType::Line: return geom::distance(pts[0], pts[1]);
    case EntityType::Circle: return 2.0 * geom::kPi * radius;
    case EntityType::Arc: return std::abs(spanDeg) / 360.0 * 2.0 * geom::kPi * radius;
    case EntityType::Polyline: return polylineLength(pts, closed);
    case EntityType::Stroke: return polylineLength(pts, false);
    default: return 0.0;
    }
}

double Entity::area() const
{
    if (type == EntityType::Circle)
        return geom::kPi * radius * radius;
    if (type == EntityType::Polyline && closed)
        return geom::polygonArea(pts);
    return 0.0;
}

bool Entity::sameAs(const Entity &o) const
{
    return type == o.type && construction == o.construction && pts == o.pts && pressure == o.pressure
        && radius == o.radius && startDeg == o.startDeg && spanDeg == o.spanDeg && closed == o.closed
        && text == o.text && textSizeMm == o.textSizeMm;
}

QVector<QPointF> arcPoints(QPointF center, double radius, double startDeg, double spanDeg, double maxStepDeg)
{
    const int n = std::max(2, static_cast<int>(std::ceil(std::abs(spanDeg) / std::max(0.1, maxStepDeg))));
    QVector<QPointF> out;
    out.reserve(n + 1);
    for (int i = 0; i <= n; ++i)
        out.append(geom::pointAtAngle(center, radius, startDeg + spanDeg * i / n));
    return out;
}

} // namespace fab
