#include "geometry.h"

#include <algorithm>
#include <limits>

namespace fab::geom {

QPointF closestPointOnSegment(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (len2 < 1e-18)
        return a;
    double t = ((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2;
    t = std::clamp(t, 0.0, 1.0);
    return a + ab * t;
}

double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    return distance(p, closestPointOnSegment(p, a, b));
}

bool circumcircle(QPointF a, QPointF b, QPointF c, QPointF *center, double *radius)
{
    const double d = 2.0 * (a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y()) + c.x() * (a.y() - b.y()));
    if (std::abs(d) < 1e-9)
        return false;
    const double a2 = a.x() * a.x() + a.y() * a.y();
    const double b2 = b.x() * b.x() + b.y() * b.y();
    const double c2 = c.x() * c.x() + c.y() * c.y();
    const QPointF u((a2 * (b.y() - c.y()) + b2 * (c.y() - a.y()) + c2 * (a.y() - b.y())) / d,
                    (a2 * (c.x() - b.x()) + b2 * (a.x() - c.x()) + c2 * (b.x() - a.x())) / d);
    if (center)
        *center = u;
    if (radius)
        *radius = distance(u, a);
    return true;
}

double angleDeg(QPointF from, QPointF to)
{
    return radToDeg(std::atan2(to.y() - from.y(), to.x() - from.x()));
}

double normalizeDeg(double deg)
{
    double r = std::fmod(deg, 360.0);
    if (r < 0)
        r += 360.0;
    if (r >= 360.0)
        r -= 360.0;
    return r;
}

bool angleInSweep(double angle, double startDeg, double spanDeg)
{
    constexpr double eps = 1e-6;
    if (spanDeg >= 0)
        return normalizeDeg(angle - startDeg) <= spanDeg + eps || normalizeDeg(startDeg - angle) <= eps;
    return normalizeDeg(startDeg - angle) <= -spanDeg + eps || normalizeDeg(angle - startDeg) <= eps;
}

QPointF pointAtAngle(QPointF center, double radius, double deg)
{
    const double r = degToRad(deg);
    return QPointF(center.x() + radius * std::cos(r), center.y() + radius * std::sin(r));
}

double displayAngleDeg(QPointF from, QPointF to)
{
    return normalizeDeg(-angleDeg(from, to));
}

double signedArea(const QVector<QPointF> &pts)
{
    double s = 0.0;
    const int n = pts.size();
    for (int i = 0; i < n; ++i) {
        const QPointF &p = pts[i];
        const QPointF &q = pts[(i + 1) % n];
        s += p.x() * q.y() - q.x() * p.y();
    }
    return s / 2.0;
}

double polygonArea(const QVector<QPointF> &pts)
{
    return std::abs(signedArea(pts));
}

QPointF snapAngle(QPointF origin, QPointF p, double stepDeg, double thresholdDeg, bool *snapped)
{
    if (snapped)
        *snapped = false;
    const double r = distance(origin, p);
    if (r < 1e-9 || stepDeg <= 0)
        return p;
    const double a = angleDeg(origin, p);
    const double nearest = std::round(a / stepDeg) * stepDeg;
    if (std::abs(a - nearest) > thresholdDeg)
        return p;
    if (snapped)
        *snapped = true;
    return pointAtAngle(origin, r, nearest);
}

QPointF snapToGrid(QPointF p, double g)
{
    if (g <= 0)
        return p;
    return QPointF(std::round(p.x() / g) * g, std::round(p.y() / g) * g);
}

QPointF snapToIsoGrid(QPointF p, double g)
{
    if (g <= 0)
        return p;
    // Triangular lattice with side g: columns every g*cos(30) and points every
    // g along each column, with odd columns offset by g/2.
    const double h = g * std::cos(degToRad(30.0));
    const int ci = static_cast<int>(std::round(p.x() / h));
    QPointF best = p;
    double bestD = std::numeric_limits<double>::infinity();
    for (int i = ci - 1; i <= ci + 1; ++i) {
        const double off = (i % 2 != 0) ? g / 2.0 : 0.0;
        const double j = std::round((p.y() - off) / g);
        const QPointF c(i * h, j * g + off);
        const double d = distance(p, c);
        if (d < bestD) {
            bestD = d;
            best = c;
        }
    }
    return best;
}

double projectParam(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (len2 < 1e-18)
        return 0.0;
    return ((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2;
}

bool lineLineIntersection(QPointF a1, QPointF a2, QPointF b1, QPointF b2, QPointF *out, double *ta, double *tb)
{
    const QPointF r = a2 - a1;
    const QPointF s = b2 - b1;
    const double denom = r.x() * s.y() - r.y() * s.x();
    const double scale = std::max(1e-12, std::hypot(r.x(), r.y()) * std::hypot(s.x(), s.y()));
    if (std::abs(denom) / scale < 1e-12)
        return false;
    const QPointF q = b1 - a1;
    const double t = (q.x() * s.y() - q.y() * s.x()) / denom;
    const double u = (q.x() * r.y() - q.y() * r.x()) / denom;
    if (out)
        *out = a1 + r * t;
    if (ta)
        *ta = t;
    if (tb)
        *tb = u;
    return true;
}

QVector<QPointF> lineCircleIntersections(QPointF a, QPointF b, QPointF c, double r)
{
    QVector<QPointF> out;
    const QPointF d = b - a;
    const double len2 = d.x() * d.x() + d.y() * d.y();
    if (len2 < 1e-18 || r <= 0)
        return out;
    const QPointF f = a - c;
    const double B = 2.0 * (f.x() * d.x() + f.y() * d.y());
    const double C = f.x() * f.x() + f.y() * f.y() - r * r;
    double disc = B * B - 4.0 * len2 * C;
    const double eps = 1e-12 * std::max(1.0, B * B);
    if (disc < -eps)
        return out;
    if (std::abs(disc) <= eps) {
        out.append(a + d * (-B / (2.0 * len2)));
        return out;
    }
    disc = std::sqrt(disc);
    out.append(a + d * ((-B - disc) / (2.0 * len2)));
    out.append(a + d * ((-B + disc) / (2.0 * len2)));
    return out;
}

QVector<QPointF> circleCircleIntersections(QPointF c1, double r1, QPointF c2, double r2)
{
    QVector<QPointF> out;
    const double d = distance(c1, c2);
    if (d < 1e-12 || d > r1 + r2 + 1e-9 || d < std::abs(r1 - r2) - 1e-9)
        return out;
    const double a = (r1 * r1 - r2 * r2 + d * d) / (2.0 * d);
    const double h2 = r1 * r1 - a * a;
    const QPointF u = (c2 - c1) / d;
    const QPointF m = c1 + u * a;
    if (h2 <= 1e-12) {
        out.append(m);
        return out;
    }
    const double h = std::sqrt(h2);
    const QPointF n(-u.y(), u.x());
    out.append(m + n * h);
    out.append(m - n * h);
    return out;
}

QPointF reflectPoint(QPointF p, QPointF axisA, QPointF axisB)
{
    const QPointF foot = axisA + (axisB - axisA) * projectParam(p, axisA, axisB);
    return foot * 2.0 - p;
}

QPointF rotatePoint(QPointF p, QPointF center, double deg)
{
    const double r = degToRad(deg);
    const double c = std::cos(r), s = std::sin(r);
    const QPointF d = p - center;
    return center + QPointF(d.x() * c - d.y() * s, d.x() * s + d.y() * c);
}

} // namespace fab::geom
