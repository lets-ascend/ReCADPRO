#include "intersect.h"

#include "geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab {

namespace {

constexpr double kParamTol = 1e-7;
constexpr double kDistTol = 1e-7;
constexpr double kDedupTol = 1e-6;

struct SegPrim {
    QPointF a;
    QPointF b;
    bool infinite = false;
};

struct CircPrim {
    QPointF center;
    double radius = 0.0;
    bool isArc = false;
    double startDeg = 0.0;
    double spanDeg = 360.0;
};

bool inSweepSymmetric(double angle, double startDeg, double spanDeg)
{
    constexpr double kAngEps = 1e-6;
    if (std::abs(spanDeg) >= 360.0 - kAngEps)
        return true;
    if (geom::angleInSweep(angle, startDeg, spanDeg))
        return true;
    // Symmetric tolerance at startDeg (geom::angleInSweep handles startDeg + spanDeg + eps).
    if (spanDeg >= 0.0)
        return geom::normalizeDeg(startDeg - angle) <= kAngEps;
    return geom::normalizeDeg(angle - startDeg) <= kAngEps;
}

void appendUnique(QVector<QPointF> &pts, QPointF p)
{
    for (const QPointF &existing : pts) {
        if (geom::distance(existing, p) < kDedupTol)
            return;
    }
    pts.append(p);
}

QRectF segBounds(const SegPrim &s)
{
    return QRectF(QPointF(std::min(s.a.x(), s.b.x()) - kDistTol, std::min(s.a.y(), s.b.y()) - kDistTol),
                  QPointF(std::max(s.a.x(), s.b.x()) + kDistTol, std::max(s.a.y(), s.b.y()) + kDistTol));
}

QRectF circBounds(const CircPrim &c)
{
    const double r = c.radius + kDistTol;
    return QRectF(c.center.x() - r, c.center.y() - r, 2.0 * r, 2.0 * r);
}

bool rectTouches(const QRectF &a, const QRectF &b)
{
    return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
}

void intersectSegSeg(const SegPrim &s1, const SegPrim &s2, QVector<QPointF> &out)
{
    if (!s1.infinite && !s2.infinite && !rectTouches(segBounds(s1), segBounds(s2)))
        return;

    const double len1 = geom::distance(s1.a, s1.b);
    const double len2 = geom::distance(s2.a, s2.b);
    if (len1 < 1e-12 || len2 < 1e-12)
        return;

    QPointF pt;
    double t1 = 0.0;
    double t2 = 0.0;
    if (geom::lineLineIntersection(s1.a, s1.b, s2.a, s2.b, &pt, &t1, &t2)) {
        if (!s1.infinite && (t1 < -kParamTol || t1 > 1.0 + kParamTol))
            return;
        if (!s2.infinite && (t2 < -kParamTol || t2 > 1.0 + kParamTol))
            return;
        if (!s1.infinite)
            pt = s1.a + (s1.b - s1.a) * std::clamp(t1, 0.0, 1.0);
        appendUnique(out, pt);
        return;
    }

    // Collinear finite segments meeting at a single shared endpoint.
    if (!s1.infinite && !s2.infinite) {
        const QPointF u = (s1.b - s1.a) / len1;
        const QPointF v = s2.a - s1.a;
        const double perpDist = std::abs(v.x() * u.y() - v.y() * u.x());
        if (perpDist <= kDistTol) {
            double p0 = (v.x() * u.x() + v.y() * u.y()) / len1;
            const QPointF v2 = s2.b - s1.a;
            double p1 = (v2.x() * u.x() + v2.y() * u.y()) / len1;
            if (p0 > p1)
                std::swap(p0, p1);
            const double lo = std::max(0.0, p0);
            const double hi = std::min(1.0, p1);
            if (lo <= hi + kParamTol && (hi - lo) * len1 <= kDedupTol) {
                const double t = std::clamp(0.5 * (lo + hi), 0.0, 1.0);
                appendUnique(out, s1.a + (s1.b - s1.a) * t);
            }
        }
    }
}

void intersectSegCirc(const SegPrim &s, const CircPrim &c, QVector<QPointF> &out)
{
    if (c.radius <= 0.0)
        return;
    if (!s.infinite && !rectTouches(segBounds(s), circBounds(c)))
        return;

    const QPointF ab = s.b - s.a;
    const double len = std::hypot(ab.x(), ab.y());
    if (len < 1e-12)
        return;

    const QPointF u = ab / len;
    const QPointF ac = c.center - s.a;
    const double proj = ac.x() * u.x() + ac.y() * u.y();
    const QPointF foot = s.a + u * proj;
    const double h = geom::distance(c.center, foot);

    if (h > c.radius + kDistTol)
        return;

    auto accept = [&](double along) {
        const double t = along / len;
        if (!s.infinite && (t < -kParamTol || t > 1.0 + kParamTol))
            return;
        const QPointF p = s.a + u * (s.infinite ? along : std::clamp(t, 0.0, 1.0) * len);
        if (c.isArc && !inSweepSymmetric(geom::angleDeg(c.center, p), c.startDeg, c.spanDeg))
            return;
        appendUnique(out, p);
    };

    const double diff = c.radius * c.radius - h * h;
    if (diff <= 1e-14 * std::max(1.0, c.radius * c.radius)) {
        accept(proj);
        return;
    }

    const double halfChord = std::sqrt(diff);
    accept(proj - halfChord);
    accept(proj + halfChord);
}

void intersectCircCirc(const CircPrim &c1, const CircPrim &c2, QVector<QPointF> &out)
{
    if (c1.radius <= 0.0 || c2.radius <= 0.0)
        return;
    if (!rectTouches(circBounds(c1), circBounds(c2)))
        return;

    const double d = geom::distance(c1.center, c2.center);
    if (d < 1e-12)
        return; // Concentric or identical circles have 0 or infinite intersections.
    if (d > c1.radius + c2.radius + kDistTol || d < std::abs(c1.radius - c2.radius) - kDistTol)
        return;

    const double a = (c1.radius * c1.radius - c2.radius * c2.radius + d * d) / (2.0 * d);
    const double h2 = c1.radius * c1.radius - a * a;
    const QPointF u = (c2.center - c1.center) / d;
    const QPointF mid = c1.center + u * a;

    auto accept = [&](QPointF p) {
        if (c1.isArc && !inSweepSymmetric(geom::angleDeg(c1.center, p), c1.startDeg, c1.spanDeg))
            return;
        if (c2.isArc && !inSweepSymmetric(geom::angleDeg(c2.center, p), c2.startDeg, c2.spanDeg))
            return;
        appendUnique(out, p);
    };

    if (h2 <= 1e-14 * std::max(1.0, c1.radius * c1.radius)) {
        accept(mid);
        return;
    }

    const double h = std::sqrt(h2);
    const QPointF n(-u.y(), u.x());
    accept(mid + n * h);
    accept(mid - n * h);
}

void extractPrims(const Entity &e, bool extended, QVector<SegPrim> &segs, QVector<CircPrim> &circs)
{
    if (!e.isValid() || !e.isCurve())
        return;

    switch (e.type) {
    case EntityType::Line:
        segs.append({e.pts[0], e.pts[1], extended});
        break;
    case EntityType::Circle:
        circs.append({e.pts[0], e.radius, false, 0.0, 360.0});
        break;
    case EntityType::Arc:
        circs.append({e.pts[0], e.radius, !extended, e.startDeg, e.spanDeg});
        break;
    case EntityType::Polyline: {
        const int n = int(e.pts.size());
        for (int i = 1; i < n; ++i)
            segs.append({e.pts[i - 1], e.pts[i], false});
        if (e.closed && n > 2)
            segs.append({e.pts.last(), e.pts.first(), false});
        break;
    }
    case EntityType::Stroke: {
        const int n = int(e.pts.size());
        for (int i = 1; i < n; ++i)
            segs.append({e.pts[i - 1], e.pts[i], false});
        break;
    }
    case EntityType::Point:
    case EntityType::Text:
        break;
    }
}

QVector<QPointF> intersectImpl(const Entity &a, const Entity &b, bool extended)
{
    QVector<QPointF> out;
    if (!a.isValid() || !b.isValid() || !a.isCurve() || !b.isCurve())
        return out;

    if (!extended) {
        const QRectF ba = a.bounds().adjusted(-kDistTol, -kDistTol, kDistTol, kDistTol);
        const QRectF bb = b.bounds().adjusted(-kDistTol, -kDistTol, kDistTol, kDistTol);
        if (!rectTouches(ba, bb))
            return out;
    }

    QVector<SegPrim> segsA, segsB;
    QVector<CircPrim> circsA, circsB;
    extractPrims(a, extended, segsA, circsA);
    extractPrims(b, extended, segsB, circsB);

    for (const SegPrim &sa : segsA) {
        for (const SegPrim &sb : segsB)
            intersectSegSeg(sa, sb, out);
        for (const CircPrim &cb : circsB)
            intersectSegCirc(sa, cb, out);
    }
    for (const CircPrim &ca : circsA) {
        for (const SegPrim &sb : segsB)
            intersectSegCirc(sb, ca, out);
        for (const CircPrim &cb : circsB)
            intersectCircCirc(ca, cb, out);
    }

    return out;
}

} // namespace

QVector<QPointF> intersect(const Entity &a, const Entity &b)
{
    return intersectImpl(a, b, false);
}

QVector<QPointF> intersectExtended(const Entity &a, const Entity &b)
{
    return intersectImpl(a, b, true);
}

double curveParameter(const Entity &e, QPointF p)
{
    if (!e.isValid() || !e.isCurve())
        return 0.0;

    switch (e.type) {
    case EntityType::Line: {
        const double len = geom::distance(e.pts[0], e.pts[1]);
        if (len < 1e-12)
            return 0.0;
        const double t = std::clamp(geom::projectParam(p, e.pts[0], e.pts[1]), 0.0, 1.0);
        return t * len;
    }
    case EntityType::Polyline:
    case EntityType::Stroke: {
        const int n = int(e.pts.size());
        if (n < 2)
            return 0.0;
        const bool closed = (e.type == EntityType::Polyline && e.closed && n > 2);
        const int segCount = closed ? n : (n - 1);
        double cumLen = 0.0;
        double bestDist = std::numeric_limits<double>::infinity();
        double bestParam = 0.0;
        for (int i = 0; i < segCount; ++i) {
            const QPointF a = e.pts[i];
            const QPointF b = e.pts[(i + 1) % n];
            const double segLen = geom::distance(a, b);
            const double t = (segLen > 1e-12) ? std::clamp(geom::projectParam(p, a, b), 0.0, 1.0) : 0.0;
            const QPointF q = a + (b - a) * t;
            const double d = geom::distance(p, q);
            if (d < bestDist) {
                bestDist = d;
                bestParam = cumLen + t * segLen;
            }
            cumLen += segLen;
        }
        return bestParam;
    }
    case EntityType::Arc: {
        const double absSpan = std::abs(e.spanDeg);
        const double ang = geom::angleDeg(e.pts[0], p);
        const double travel = (e.spanDeg >= 0.0) ? geom::normalizeDeg(ang - e.startDeg)
                                                 : geom::normalizeDeg(e.startDeg - ang);
        if (absSpan >= 360.0)
            return travel;
        if (travel <= absSpan)
            return travel;
        // Clamp points outside the sweep to the nearer angular endpoint.
        const double gapMid = 180.0 + 0.5 * absSpan;
        return (travel > gapMid) ? 0.0 : absSpan;
    }
    case EntityType::Circle:
        return geom::normalizeDeg(geom::angleDeg(e.pts[0], p));
    case EntityType::Point:
    case EntityType::Text:
        break;
    }
    return 0.0;
}

} // namespace fab
