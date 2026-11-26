#include "solver.h"

#include "geometry.h"

#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab {

namespace {

// Forward-mode sparse Dual number for exact analytic Jacobians without heap allocations.
// Each constraint touches at most 2 parametric entities (<= 10 parameters).
struct Dual {
    static constexpr int kMaxTerms = 16;
    double val = 0.0;
    int n = 0;
    int idx[kMaxTerms] = {};
    double d[kMaxTerms] = {};

    static Dual constant(double v)
    {
        Dual out;
        out.val = v;
        return out;
    }

    static Dual variable(double v, int col)
    {
        Dual out;
        out.val = v;
        if (col >= 0) {
            out.n = 1;
            out.idx[0] = col;
            out.d[0] = 1.0;
        }
        return out;
    }

    void addTerm(int col, double deriv)
    {
        if (col < 0 || deriv == 0.0)
            return;
        for (int i = 0; i < n; ++i) {
            if (idx[i] == col) {
                d[i] += deriv;
                return;
            }
        }
        if (n < kMaxTerms) {
            idx[n] = col;
            d[n] = deriv;
            ++n;
        }
    }
};

Dual operator+(const Dual &a, const Dual &b)
{
    Dual out = a;
    out.val += b.val;
    for (int i = 0; i < b.n; ++i)
        out.addTerm(b.idx[i], b.d[i]);
    return out;
}

Dual operator-(const Dual &a, const Dual &b)
{
    Dual out = a;
    out.val -= b.val;
    for (int i = 0; i < b.n; ++i)
        out.addTerm(b.idx[i], -b.d[i]);
    return out;
}

Dual operator-(const Dual &a, double s)
{
    Dual out = a;
    out.val -= s;
    return out;
}

Dual operator*(double s, const Dual &a)
{
    if (s == 0.0)
        return Dual::constant(0.0);
    Dual out = a;
    out.val *= s;
    for (int i = 0; i < out.n; ++i)
        out.d[i] *= s;
    return out;
}

Dual operator*(const Dual &a, const Dual &b)
{
    Dual out;
    out.val = a.val * b.val;
    for (int i = 0; i < a.n; ++i)
        out.addTerm(a.idx[i], a.d[i] * b.val);
    for (int i = 0; i < b.n; ++i)
        out.addTerm(b.idx[i], a.val * b.d[i]);
    return out;
}

Dual operator/(const Dual &a, const Dual &b)
{
    const double inv = 1.0 / b.val;
    const double inv2 = inv * inv;
    Dual out;
    out.val = a.val * inv;
    for (int i = 0; i < a.n; ++i)
        out.addTerm(a.idx[i], a.d[i] * inv);
    for (int i = 0; i < b.n; ++i)
        out.addTerm(b.idx[i], -a.val * b.d[i] * inv2);
    return out;
}

Dual dualSin(const Dual &a)
{
    Dual out = a;
    const double c = std::cos(a.val);
    out.val = std::sin(a.val);
    for (int i = 0; i < out.n; ++i)
        out.d[i] *= c;
    return out;
}

Dual dualCos(const Dual &a)
{
    Dual out = a;
    const double ms = -std::sin(a.val);
    out.val = std::cos(a.val);
    for (int i = 0; i < out.n; ++i)
        out.d[i] *= ms;
    return out;
}

Dual dualHypot(const Dual &dx, const Dual &dy)
{
    const double r = std::hypot(dx.val, dy.val);
    Dual out;
    out.val = r;
    if (r < 1e-12) {
        // Non-zero unit subgradient so coincident points can separate cleanly.
        for (int i = 0; i < dx.n; ++i)
            out.addTerm(dx.idx[i], dx.d[i]);
        return out;
    }
    const double ux = dx.val / r;
    const double uy = dy.val / r;
    for (int i = 0; i < dx.n; ++i)
        out.addTerm(dx.idx[i], ux * dx.d[i]);
    for (int i = 0; i < dy.n; ++i)
        out.addTerm(dy.idx[i], uy * dy.d[i]);
    return out;
}

Dual dualAtan2(const Dual &y, const Dual &x)
{
    const double denom = x.val * x.val + y.val * y.val;
    if (denom < 1e-24)
        return Dual::constant(0.0);
    Dual out;
    out.val = std::atan2(y.val, x.val);
    const double cx = x.val / denom;
    const double cy = -y.val / denom;
    for (int i = 0; i < y.n; ++i)
        out.addTerm(y.idx[i], cx * y.d[i]);
    for (int i = 0; i < x.n; ++i)
        out.addTerm(x.idx[i], cy * x.d[i]);
    return out;
}

struct DualPoint {
    Dual x;
    Dual y;
};

struct UnionFind {
    QVector<int> parent;
    explicit UnionFind(int n) : parent(n)
    {
        for (int i = 0; i < n; ++i)
            parent[i] = i;
    }
    int find(int x)
    {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void unite(int a, int b)
    {
        a = find(a);
        b = find(b);
        if (a != b)
            parent[b] = a;
    }
};

enum class SharedTangentKind {
    None,
    LineArcEndpoint,    // arc endpoint (1|2) is Coincident with the line (0|1|-1)
    LineCircleEndpoint, // line endpoint (0|1) is Coincident with the circle/arc (-1)
    ArcArcEndpoints,    // two arcs share a Coincident endpoint pair (1|2, 1|2)
};

struct PreparedConstraint {
    int inputIndex = -1;
    Constraint c;
    double signHint = 1.0;
    int tangencyMode = 0; // 0 = external, +1 = internal (r0 >= r1), -1 = internal (r1 > r0)
    SharedTangentKind sharedTangent = SharedTangentKind::None;
    EntityId tanEntityA = 0;
    EntityId tanEntityB = 0;
    int tanHandleA = -1;
    int tanHandleB = -1;
    QPointF fixedPoint;
    bool duplicateWholeFixed = false;
};

struct EntitySlot {
    int entityIdx = -1;
    Entity orig;
    bool frozen = false;
    int paramOffset = -1; // >= 0 if !frozen
    int paramCount = 0;
    QVector<double> fixedParams;
    bool origArcPositive = true;
};

QVector<double> packEntityParams(const Entity &e)
{
    switch (e.type) {
    case EntityType::Point:
        return {e.pts[0].x(), e.pts[0].y()};
    case EntityType::Line:
        return {e.pts[0].x(), e.pts[0].y(), e.pts[1].x(), e.pts[1].y()};
    case EntityType::Circle:
        return {e.pts[0].x(), e.pts[0].y(), e.radius};
    case EntityType::Arc: {
        const double a0 = geom::degToRad(e.startDeg);
        const double a1 = geom::degToRad(e.startDeg + e.spanDeg);
        return {e.pts[0].x(), e.pts[0].y(), e.radius, a0, a1};
    }
    case EntityType::Polyline: {
        QVector<double> out;
        out.reserve(e.pts.size() * 2);
        for (const QPointF &pt : e.pts) {
            out.append(pt.x());
            out.append(pt.y());
        }
        return out;
    }
    default:
        return {};
    }
}

Entity unpackEntityParams(const EntitySlot &slot, const QVector<double> &x)
{
    if (slot.frozen)
        return slot.orig;

    auto p = [&](int k) { return x[slot.paramOffset + k]; };
    Entity out = slot.orig;

    switch (out.type) {
    case EntityType::Point:
        out.pts[0] = QPointF(p(0), p(1));
        break;
    case EntityType::Line:
        out.pts[0] = QPointF(p(0), p(1));
        out.pts[1] = QPointF(p(2), p(3));
        break;
    case EntityType::Circle:
        out.pts[0] = QPointF(p(0), p(1));
        out.radius = std::max(1e-6, std::abs(p(2)));
        break;
    case EntityType::Arc: {
        out.pts[0] = QPointF(p(0), p(1));
        out.radius = std::max(1e-6, std::abs(p(2)));
        const double a0 = p(3);
        const double a1 = p(4);
        out.startDeg = geom::radToDeg(a0);
        double span = std::fmod(geom::radToDeg(a1 - a0), 360.0);
        if (slot.origArcPositive) {
            if (span <= 1e-9)
                span += 360.0;
            span = std::min(360.0, span);
        } else {
            if (span >= -1e-9)
                span -= 360.0;
            span = std::max(-360.0, span);
        }
        out.spanDeg = span;
        break;
    }
    case EntityType::Polyline:
        for (int i = 0; i < out.pts.size(); ++i)
            out.pts[i] = QPointF(p(2 * i), p(2 * i + 1));
        break;
    default:
        break;
    }
    return out;
}

double maxGeometryDeltaMm(const Entity &a, const Entity &b)
{
    if (a.type != b.type || a.pts.size() != b.pts.size())
        return 1.0;
    double d = 0.0;
    for (int i = 0; i < a.pts.size(); ++i)
        d = std::max(d, geom::distance(a.pts[i], b.pts[i]));
    if (a.type == EntityType::Circle) {
        d = std::max(d, std::abs(a.radius - b.radius));
    } else if (a.type == EntityType::Arc) {
        d = std::max(d, std::abs(a.radius - b.radius));
        d = std::max(d, geom::distance(a.handlePos(1), b.handlePos(1)));
        d = std::max(d, geom::distance(a.handlePos(2), b.handlePos(2)));
        const double rAvg = 0.5 * (a.radius + b.radius);
        d = std::max(d, rAvg * geom::degToRad(std::abs(a.spanDeg - b.spanDeg)));
    }
    return d;
}

Dual evalParam(const EntitySlot &slot, int k, const QVector<double> &x)
{
    if (slot.frozen)
        return Dual::constant(slot.fixedParams[k]);
    return Dual::variable(x[slot.paramOffset + k], slot.paramOffset + k);
}

DualPoint evalHandle(const EntitySlot &slot, int handle, const QVector<double> &x)
{
    switch (slot.orig.type) {
    case EntityType::Point:
    case EntityType::Circle:
        return {evalParam(slot, 0, x), evalParam(slot, 1, x)};
    case EntityType::Line:
        if (handle == 1)
            return {evalParam(slot, 2, x), evalParam(slot, 3, x)};
        return {evalParam(slot, 0, x), evalParam(slot, 1, x)};
    case EntityType::Arc: {
        const Dual cx = evalParam(slot, 0, x);
        const Dual cy = evalParam(slot, 1, x);
        if (handle == 1) {
            const Dual r = evalParam(slot, 2, x);
            const Dual a0 = evalParam(slot, 3, x);
            return {cx + r * dualCos(a0), cy + r * dualSin(a0)};
        }
        if (handle == 2) {
            const Dual r = evalParam(slot, 2, x);
            const Dual a1 = evalParam(slot, 4, x);
            return {cx + r * dualCos(a1), cy + r * dualSin(a1)};
        }
        return {cx, cy};
    }
    case EntityType::Polyline: {
        const int h = std::clamp(handle, 0, int(slot.orig.pts.size()) - 1);
        return {evalParam(slot, 2 * h, x), evalParam(slot, 2 * h + 1, x)};
    }
    default:
        return {Dual::constant(0.0), Dual::constant(0.0)};
    }
}

Dual evalRadius(const EntitySlot &slot, const QVector<double> &x)
{
    return evalParam(slot, 2, x);
}

Dual signedPointLineDist(const DualPoint &p, const DualPoint &a, const DualPoint &b)
{
    const Dual dx = b.x - a.x;
    const Dual dy = b.y - a.y;
    const double lenVal = std::hypot(dx.val, dy.val);
    if (lenVal < 1e-12)
        return p.y - a.y;
    const Dual len = dualHypot(dx, dy);
    return ((p.x - a.x) * dy - (p.y - a.y) * dx) / len;
}

double initialSignedPointLineDist(QPointF p, const Entity &line)
{
    const QPointF a = line.pts[0];
    const QPointF b = line.pts[1];
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double len = std::hypot(dx, dy);
    if (len < 1e-12)
        return 0.0;
    return ((p.x() - a.x()) * dy - (p.y() - a.y()) * dx) / len;
}

void evalConstraintEquations(const PreparedConstraint &pc, const QHash<EntityId, int> &slotById,
                             const QVector<EntitySlot> &entSlots, const QVector<double> &x, QVector<Dual> &eqs)
{
    const Constraint &c = pc.c;
    const EntityRef &r0 = c.refs[0];
    const EntitySlot &s0 = entSlots[slotById.value(r0.entity)];
    const EntitySlot *s1 = c.refs.size() > 1 ? &entSlots[slotById.value(c.refs[1].entity)] : nullptr;

    switch (c.type) {
    case ConstraintType::Coincident: {
        const EntityRef &r1 = c.refs[1];
        if (r0.isPoint() && r1.isPoint()) {
            const DualPoint p0 = evalHandle(s0, r0.handle, x);
            const DualPoint p1 = evalHandle(*s1, r1.handle, x);
            eqs.append(p0.x - p1.x);
            eqs.append(p0.y - p1.y);
        } else {
            const bool firstPt = r0.isPoint();
            const DualPoint p = firstPt ? evalHandle(s0, r0.handle, x) : evalHandle(*s1, r1.handle, x);
            const EntitySlot &curve = firstPt ? *s1 : s0;
            if (curve.orig.type == EntityType::Line) {
                eqs.append(signedPointLineDist(p, evalHandle(curve, 0, x), evalHandle(curve, 1, x)));
            } else {
                const DualPoint ctr = evalHandle(curve, 0, x);
                const Dual rad = evalRadius(curve, x);
                eqs.append(dualHypot(p.x - ctr.x, p.y - ctr.y) - rad);
            }
        }
        break;
    }

    case ConstraintType::Horizontal: {
        if (c.refs.size() == 1) {
            const DualPoint a = evalHandle(s0, 0, x);
            const DualPoint b = evalHandle(s0, 1, x);
            eqs.append(b.y - a.y);
        } else {
            const DualPoint p0 = evalHandle(s0, r0.handle, x);
            const DualPoint p1 = evalHandle(*s1, c.refs[1].handle, x);
            eqs.append(p1.y - p0.y);
        }
        break;
    }

    case ConstraintType::Vertical: {
        if (c.refs.size() == 1) {
            const DualPoint a = evalHandle(s0, 0, x);
            const DualPoint b = evalHandle(s0, 1, x);
            eqs.append(b.x - a.x);
        } else {
            const DualPoint p0 = evalHandle(s0, r0.handle, x);
            const DualPoint p1 = evalHandle(*s1, c.refs[1].handle, x);
            eqs.append(p1.x - p0.x);
        }
        break;
    }

    case ConstraintType::Parallel: {
        const DualPoint a0 = evalHandle(s0, 0, x), a1 = evalHandle(s0, 1, x);
        const DualPoint b0 = evalHandle(*s1, 0, x), b1 = evalHandle(*s1, 1, x);
        const Dual ux = a1.x - a0.x, uy = a1.y - a0.y;
        const Dual vx = b1.x - b0.x, vy = b1.y - b0.y;
        const Dual cross = ux * vy - uy * vx;
        const Dual dot = pc.signHint * (ux * vx + uy * vy);
        eqs.append(10.0 * dualAtan2(cross, dot));
        break;
    }

    case ConstraintType::Perpendicular: {
        const DualPoint a0 = evalHandle(s0, 0, x), a1 = evalHandle(s0, 1, x);
        const DualPoint b0 = evalHandle(*s1, 0, x), b1 = evalHandle(*s1, 1, x);
        const Dual ux = a1.x - a0.x, uy = a1.y - a0.y;
        const Dual vx = b1.x - b0.x, vy = b1.y - b0.y;
        const Dual sinDelta = (-pc.signHint) * (ux * vx + uy * vy);
        const Dual cosDelta = pc.signHint * (ux * vy - uy * vx);
        eqs.append(10.0 * dualAtan2(sinDelta, cosDelta));
        break;
    }

    case ConstraintType::Tangent: {
        if (pc.sharedTangent == SharedTangentKind::LineArcEndpoint) {
            const EntitySlot &line = entSlots[slotById.value(pc.tanEntityA)];
            const EntitySlot &arc = entSlots[slotById.value(pc.tanEntityB)];
            const DualPoint l0 = evalHandle(line, 0, x), l1 = evalHandle(line, 1, x);
            const Dual ux = l1.x - l0.x, uy = l1.y - l0.y;
            const Dual ang = evalParam(arc, pc.tanHandleB == 1 ? 3 : 4, x);
            const Dual rx = dualCos(ang), ry = dualSin(ang);
            const Dual sinDelta = (-pc.signHint) * (ux * rx + uy * ry);
            const Dual cosDelta = pc.signHint * (ux * ry - uy * rx);
            eqs.append(10.0 * dualAtan2(sinDelta, cosDelta));
            break;
        }
        if (pc.sharedTangent == SharedTangentKind::LineCircleEndpoint) {
            const EntitySlot &line = entSlots[slotById.value(pc.tanEntityA)];
            const EntitySlot &circ = entSlots[slotById.value(pc.tanEntityB)];
            const DualPoint l0 = evalHandle(line, 0, x), l1 = evalHandle(line, 1, x);
            const Dual ux = l1.x - l0.x, uy = l1.y - l0.y;
            const DualPoint pt = evalHandle(line, pc.tanHandleA, x);
            const DualPoint ctr = evalHandle(circ, 0, x);
            const Dual rx = pt.x - ctr.x, ry = pt.y - ctr.y;
            const Dual sinDelta = (-pc.signHint) * (ux * rx + uy * ry);
            const Dual cosDelta = pc.signHint * (ux * ry - uy * rx);
            eqs.append(10.0 * dualAtan2(sinDelta, cosDelta));
            break;
        }
        if (pc.sharedTangent == SharedTangentKind::ArcArcEndpoints) {
            const EntitySlot &arcA = entSlots[slotById.value(pc.tanEntityA)];
            const EntitySlot &arcB = entSlots[slotById.value(pc.tanEntityB)];
            const Dual aA = evalParam(arcA, pc.tanHandleA == 1 ? 3 : 4, x);
            const Dual aB = evalParam(arcB, pc.tanHandleB == 1 ? 3 : 4, x);
            const Dual rxA = dualCos(aA), ryA = dualSin(aA);
            const Dual rxB = dualCos(aB), ryB = dualSin(aB);
            eqs.append(10.0 * dualAtan2(rxA * ryB - ryA * rxB, pc.signHint * (rxA * rxB + ryA * ryB)));
            break;
        }

        const bool firstLine = (s0.orig.type == EntityType::Line);
        const bool secondLine = (s1->orig.type == EntityType::Line);
        if (firstLine || secondLine) {
            const EntitySlot &line = firstLine ? s0 : *s1;
            const EntitySlot &circ = firstLine ? *s1 : s0;
            const DualPoint ctr = evalHandle(circ, 0, x);
            const Dual rad = evalRadius(circ, x);
            const Dual sd = signedPointLineDist(ctr, evalHandle(line, 0, x), evalHandle(line, 1, x));
            eqs.append(pc.signHint * sd - rad);
        } else {
            const DualPoint c0 = evalHandle(s0, 0, x);
            const DualPoint c1 = evalHandle(*s1, 0, x);
            const Dual rA = evalRadius(s0, x);
            const Dual rB = evalRadius(*s1, x);
            const Dual dist = dualHypot(c1.x - c0.x, c1.y - c0.y);
            if (pc.tangencyMode == 0)
                eqs.append(dist - (rA + rB));
            else if (pc.tangencyMode > 0)
                eqs.append(dist - (rA - rB));
            else
                eqs.append(dist - (rB - rA));
        }
        break;
    }

    case ConstraintType::Equal: {
        if (s0.orig.type == EntityType::Line) {
            const DualPoint a0 = evalHandle(s0, 0, x), a1 = evalHandle(s0, 1, x);
            const DualPoint b0 = evalHandle(*s1, 0, x), b1 = evalHandle(*s1, 1, x);
            eqs.append(dualHypot(a1.x - a0.x, a1.y - a0.y) - dualHypot(b1.x - b0.x, b1.y - b0.y));
        } else {
            eqs.append(evalRadius(s0, x) - evalRadius(*s1, x));
        }
        break;
    }

    case ConstraintType::Concentric: {
        const DualPoint p0 = r0.isPoint() ? evalHandle(s0, r0.handle, x) : evalHandle(s0, 0, x);
        const DualPoint p1 = c.refs[1].isPoint() ? evalHandle(*s1, c.refs[1].handle, x) : evalHandle(*s1, 0, x);
        eqs.append(p0.x - p1.x);
        eqs.append(p0.y - p1.y);
        break;
    }

    case ConstraintType::Fixed: {
        if (r0.handle >= 0) {
            const DualPoint p = evalHandle(s0, r0.handle, x);
            eqs.append(p.x - pc.fixedPoint.x());
            eqs.append(p.y - pc.fixedPoint.y());
        } else if (pc.duplicateWholeFixed) {
            // Second Fixed on an already-frozen entity is a redundant zero equation.
            eqs.append(Dual::constant(0.0));
        }
        break;
    }

    case ConstraintType::Distance: {
        const DualPoint p0 = evalHandle(s0, r0.handle, x);
        const DualPoint p1 = evalHandle(*s1, c.refs[1].handle, x);
        eqs.append(dualHypot(p1.x - p0.x, p1.y - p0.y) - c.value);
        break;
    }

    case ConstraintType::PointLineDistance: {
        const bool firstPt = r0.isPoint();
        const DualPoint p = firstPt ? evalHandle(s0, r0.handle, x) : evalHandle(*s1, c.refs[1].handle, x);
        const EntitySlot &line = firstPt ? *s1 : s0;
        const Dual sd = signedPointLineDist(p, evalHandle(line, 0, x), evalHandle(line, 1, x));
        eqs.append(pc.signHint * sd - c.value);
        break;
    }

    case ConstraintType::Length: {
        const DualPoint a = evalHandle(s0, 0, x);
        const DualPoint b = evalHandle(s0, 1, x);
        eqs.append(dualHypot(b.x - a.x, b.y - a.y) - c.value);
        break;
    }

    case ConstraintType::Radius:
        eqs.append(evalRadius(s0, x) - c.value);
        break;

    case ConstraintType::Diameter:
        eqs.append(2.0 * evalRadius(s0, x) - c.value);
        break;

    case ConstraintType::Angle: {
        const DualPoint a0 = evalHandle(s0, 0, x), a1 = evalHandle(s0, 1, x);
        const DualPoint b0 = evalHandle(*s1, 0, x), b1 = evalHandle(*s1, 1, x);
        const Dual ux = a1.x - a0.x, uy = a1.y - a0.y;
        const Dual vx = b1.x - b0.x, vy = b1.y - b0.y;
        const Dual cross = ux * vy - uy * vx;
        const Dual dot = ux * vx + uy * vy;
        const double target = pc.signHint * geom::degToRad(c.value);
        const double ct = std::cos(target);
        const double st = std::sin(target);
        const Dual sinDelta = ct * cross - st * dot;
        const Dual cosDelta = ct * dot + st * cross;
        eqs.append(10.0 * dualAtan2(sinDelta, cosDelta));
        break;
    }
    }
}

bool solveCholesky(int n, const QVector<double> &H, double lambda, const QVector<double> &negG, QVector<double> *dx)
{
    QVector<double> L(n * n, 0.0);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j <= i; ++j) {
            double sum = H[i * n + j];
            if (i == j)
                sum += lambda;
            for (int k = 0; k < j; ++k)
                sum -= L[i * n + k] * L[j * n + k];
            if (i == j) {
                if (!(sum > 1e-30) || !std::isfinite(sum))
                    return false;
                L[i * n + j] = std::sqrt(sum);
            } else {
                L[i * n + j] = sum / L[j * n + j];
            }
        }
    }

    dx->resize(n);
    for (int i = 0; i < n; ++i) {
        double sum = negG[i];
        for (int k = 0; k < i; ++k)
            sum -= L[i * n + k] * (*dx)[k];
        (*dx)[i] = sum / L[i * n + i];
    }
    for (int i = n - 1; i >= 0; --i) {
        double sum = (*dx)[i];
        for (int k = i + 1; k < n; ++k)
            sum -= L[k * n + i] * (*dx)[k];
        (*dx)[i] = sum / L[i * n + i];
    }
    return true;
}

void clampPositiveRadii(const QVector<EntitySlot> &entSlots, QVector<double> &x)
{
    for (const EntitySlot &s : entSlots) {
        if (s.frozen)
            continue;
        if (s.orig.type == EntityType::Circle || s.orig.type == EntityType::Arc) {
            double &r = x[s.paramOffset + 2];
            if (r < 1e-6)
                r = 1e-6;
        }
    }
}

struct SoftRowSpec {
    int slotIdx = 0;
    int handle = 0;
    QPointF target;
};

int runLevenbergMarquardt(int nFree, const QVector<EntitySlot> &entSlots, const QHash<EntityId, int> &slotById,
                          const QVector<PreparedConstraint> &pcs, const QVector<SoftRowSpec> &softRows,
                          int maxIter, double stopHardSq, bool hasSoft, QVector<double> &x)
{
    if (nFree == 0 || maxIter <= 0)
        return 0;

    constexpr double kSoftWeight = 1e-2;

    auto evaluateAll = [&](const QVector<double> &vec, QVector<Dual> &eqs, double *hardSqOut, double *totalSqOut) {
        eqs.clear();
        for (const PreparedConstraint &pc : pcs)
            evalConstraintEquations(pc, slotById, entSlots, vec, eqs);
        double hardSq = 0.0;
        for (const Dual &eq : eqs)
            hardSq += eq.val * eq.val;
        double totalSq = hardSq;
        for (const SoftRowSpec &sr : softRows) {
            const DualPoint p = evalHandle(entSlots[sr.slotIdx], sr.handle, vec);
            const Dual rx = kSoftWeight * (p.x - sr.target.x());
            const Dual ry = kSoftWeight * (p.y - sr.target.y());
            totalSq += rx.val * rx.val + ry.val * ry.val;
            eqs.append(rx);
            eqs.append(ry);
        }
        if (hardSqOut)
            *hardSqOut = hardSq;
        if (totalSqOut)
            *totalSqOut = totalSq;
    };

    auto buildNormalEqs = [&](const QVector<Dual> &eqs, QVector<double> &H, QVector<double> &negG, double *gradInf) {
        H.fill(0.0, nFree * nFree);
        negG.fill(0.0, nFree);
        for (const Dual &eq : eqs) {
            for (int a = 0; a < eq.n; ++a) {
                const int ia = eq.idx[a];
                const double da = eq.d[a];
                negG[ia] -= da * eq.val;
                for (int b = 0; b <= a; ++b) {
                    const int ib = eq.idx[b];
                    const double prod = da * eq.d[b];
                    H[ia * nFree + ib] += prod;
                    if (ia != ib)
                        H[ib * nFree + ia] += prod;
                }
            }
        }
        double gMax = 0.0;
        for (int i = 0; i < nFree; ++i)
            gMax = std::max(gMax, std::abs(negG[i]));
        if (gradInf)
            *gradInf = gMax;
    };

    QVector<Dual> eqs, trialEqs;
    double hardSq = 0.0, totalSq = 0.0;
    evaluateAll(x, eqs, &hardSq, &totalSq);
    if (eqs.isEmpty() || (!hasSoft && hardSq <= stopHardSq))
        return 0;

    QVector<double> H, negG, dx, xTrial;
    double gradInf = 0.0;
    buildNormalEqs(eqs, H, negG, &gradInf);
    if (gradInf < 1e-13)
        return 0;

    double maxDiag = 1.0;
    for (int i = 0; i < nFree; ++i)
        maxDiag = std::max(maxDiag, H[i * nFree + i]);
    double lambda = 1e-8 * maxDiag;
    double nu = 2.0;

    int iter = 0;
    for (; iter < maxIter; ++iter) {
        if (!hasSoft && hardSq <= stopHardSq)
            break;
        if (gradInf < 1e-13)
            break;

        bool accepted = false;
        for (int sub = 0; sub < 14; ++sub) {
            if (!solveCholesky(nFree, H, lambda, negG, &dx)) {
                lambda = std::max(lambda * 10.0, 1e-12);
                continue;
            }

            double stepNormSq = 0.0;
            for (double v : dx)
                stepNormSq += v * v;
            const double stepNorm = std::sqrt(stepNormSq);
            if (stepNorm < 1e-13 * (1.0 + std::sqrt(double(nFree)))) {
                accepted = false;
                iter += 1;
                return iter;
            }

            xTrial.resize(nFree);
            for (int i = 0; i < nFree; ++i)
                xTrial[i] = x[i] + dx[i];
            clampPositiveRadii(entSlots, xTrial);

            double trialHardSq = 0.0, trialTotalSq = 0.0;
            evaluateAll(xTrial, trialEqs, &trialHardSq, &trialTotalSq);

            // Predicted decrease in 0.5 * ||r||^2 for actual step delta = xTrial - x.
            double pred = 0.0;
            for (int i = 0; i < nFree; ++i) {
                const double di = xTrial[i] - x[i];
                pred += 0.5 * di * (lambda * di + negG[i]);
            }
            const double actual = 0.5 * (totalSq - trialTotalSq);

            if (actual > 0.0 && pred > 0.0) {
                const double rho = actual / pred;
                x = xTrial;
                eqs.swap(trialEqs);
                hardSq = trialHardSq;
                totalSq = trialTotalSq;
                buildNormalEqs(eqs, H, negG, &gradInf);
                const double factor = std::max(1.0 / 3.0, 1.0 - std::pow(2.0 * rho - 1.0, 3));
                lambda = std::max(1e-13, lambda * factor);
                nu = 2.0;
                accepted = true;
                if (hasSoft && stepNorm < 1e-10)
                    return iter + 1;
                break;
            }

            lambda *= nu;
            nu *= 2.0;
            if (lambda > 1e16)
                break;
        }

        if (!accepted)
            break;
    }

    return iter;
}

} // namespace

int Solver::parameterCount(const Entity &e)
{
    switch (e.type) {
    case EntityType::Point: return 2;
    case EntityType::Line: return 4;
    case EntityType::Circle: return 3;
    case EntityType::Arc: return 5;
    case EntityType::Polyline: return int(e.pts.size()) * 2;
    default: return 0;
    }
}

SolveResult Solver::solve(const QVector<Entity> &entities, const QVector<Constraint> &constraints,
                          const SolveOptions &options)
{
    SolveResult result;
    result.converged = true;
    result.iterations = 0;
    result.residual = 0.0;
    result.dof = 0;
    result.overall = DofState::Under;

    const int numEntities = entities.size();
    QHash<EntityId, int> entityIdxById;
    entityIdxById.reserve(numEntities);
    bool hasAnyParametric = false;

    for (int i = 0; i < numEntities; ++i) {
        entityIdxById.insert(entities[i].id, i);
        if (entities[i].isParametric())
            hasAnyParametric = true;
        result.entityState.insert(entities[i].id, entities[i].isParametric() ? DofState::Under : DofState::Full);
    }

    const EntityLookup lookup = [&](EntityId id) -> const Entity * {
        const auto it = entityIdxById.constFind(id);
        return it != entityIdxById.cend() ? &entities[it.value()] : nullptr;
    };

    // Validate constraints and link entities via union-find.
    UnionFind uf(numEntities);
    QVector<bool> inConstraint(numEntities, false);
    QVector<PreparedConstraint> validConstraints;
    validConstraints.reserve(constraints.size());

    QSet<EntityId> frozenEntities;
    bool anyOverEntity = false;

    for (int ci = 0; ci < constraints.size(); ++ci) {
        const Constraint &c = constraints[ci];
        result.constraintState.insert(c.id, ConstraintState::Ok);

        if (!constraintApplicable(c.type, c.refs, lookup)) {
            result.constraintState.insert(c.id, ConstraintState::Conflicting);
            for (const EntityRef &r : c.refs) {
                if (entityIdxById.contains(r.entity) && entities[entityIdxById.value(r.entity)].isParametric()) {
                    result.entityState.insert(r.entity, DofState::Over);
                    anyOverEntity = true;
                }
            }
            result.converged = false;
            continue;
        }

        const int i0 = entityIdxById.value(c.refs[0].entity);
        inConstraint[i0] = true;
        if (c.refs.size() > 1) {
            const int i1 = entityIdxById.value(c.refs[1].entity);
            inConstraint[i1] = true;
            uf.unite(i0, i1);
        }

        PreparedConstraint pc;
        pc.inputIndex = ci;
        pc.c = c;

        const Entity &e0 = entities[i0];
        const Entity *e1 = c.refs.size() > 1 ? &entities[entityIdxById.value(c.refs[1].entity)] : nullptr;

        switch (c.type) {
        case ConstraintType::Fixed:
            if (c.refs[0].handle == -1) {
                if (frozenEntities.contains(e0.id))
                    pc.duplicateWholeFixed = true;
                else
                    frozenEntities.insert(e0.id);
            } else {
                pc.fixedPoint = e0.handlePos(c.refs[0].handle);
            }
            break;

        case ConstraintType::Parallel: {
            const QPointF u = e0.pts[1] - e0.pts[0];
            const QPointF v = e1->pts[1] - e1->pts[0];
            pc.signHint = (u.x() * v.x() + u.y() * v.y() >= 0.0) ? 1.0 : -1.0;
            break;
        }

        case ConstraintType::Perpendicular: {
            const QPointF u = e0.pts[1] - e0.pts[0];
            const QPointF v = e1->pts[1] - e1->pts[0];
            pc.signHint = (u.x() * v.y() - u.y() * v.x() >= 0.0) ? 1.0 : -1.0;
            break;
        }

        case ConstraintType::Angle: {
            const QPointF u = e0.pts[1] - e0.pts[0];
            const QPointF v = e1->pts[1] - e1->pts[0];
            const double phi = std::atan2(u.x() * v.y() - u.y() * v.x(), u.x() * v.x() + u.y() * v.y());
            pc.signHint = (phi >= 0.0) ? 1.0 : -1.0;
            break;
        }

        case ConstraintType::Tangent: {
            if (e0.type == EntityType::Line || e1->type == EntityType::Line) {
                const Entity &line = (e0.type == EntityType::Line) ? e0 : *e1;
                const Entity &circ = (e0.type == EntityType::Line) ? *e1 : e0;
                const double sd = initialSignedPointLineDist(circ.pts[0], line);
                pc.signHint = (sd >= 0.0) ? 1.0 : -1.0;
            } else {
                const double d = geom::distance(e0.pts[0], e1->pts[0]);
                const double r0 = e0.radius;
                const double r1 = e1->radius;
                const double errExt = std::abs(d - (r0 + r1));
                const double errInt = std::abs(d - std::abs(r0 - r1));
                if (std::abs(r0 - r1) > 1e-6 && d < std::max(r0, r1) && errInt < errExt)
                    pc.tangencyMode = (r0 >= r1) ? 1 : -1;
                else
                    pc.tangencyMode = 0;
            }
            break;
        }

        case ConstraintType::PointLineDistance: {
            const bool firstPt = c.refs[0].isPoint();
            const QPointF p = firstPt ? e0.handlePos(c.refs[0].handle) : e1->handlePos(c.refs[1].handle);
            const Entity &line = firstPt ? *e1 : e0;
            const double sd = initialSignedPointLineDist(p, line);
            pc.signHint = (sd >= 0.0) ? 1.0 : -1.0;
            break;
        }

        default:
            break;
        }

        validConstraints.append(pc);
    }

    // Upgrade Tangent constraints that share a Coincident endpoint to first-order perpendicularity/collinearity
    // so tangent fillets (Coincident + Tangent) maintain full Jacobian rank and quadratic convergence.
    for (PreparedConstraint &pc : validConstraints) {
        if (pc.c.type != ConstraintType::Tangent)
            continue;
        const Entity &e0 = entities[entityIdxById.value(pc.c.refs[0].entity)];
        const Entity &e1 = entities[entityIdxById.value(pc.c.refs[1].entity)];

        if (e0.type == EntityType::Line || e1.type == EntityType::Line) {
            const Entity &line = (e0.type == EntityType::Line) ? e0 : e1;
            const Entity &circ = (e0.type == EntityType::Line) ? e1 : e0;
            const QPointF u = line.pts[1] - line.pts[0];

            for (const PreparedConstraint &other : validConstraints) {
                if (other.c.type != ConstraintType::Coincident)
                    continue;
                const EntityRef &a = other.c.refs[0];
                const EntityRef &b = other.c.refs[1];
                if (circ.type == EntityType::Arc) {
                    int arcH = -1;
                    if (a.entity == circ.id && (a.handle == 1 || a.handle == 2) && b.entity == line.id)
                        arcH = a.handle;
                    else if (b.entity == circ.id && (b.handle == 1 || b.handle == 2) && a.entity == line.id)
                        arcH = b.handle;
                    if (arcH > 0) {
                        const double ang = geom::degToRad(arcH == 1 ? circ.startDeg : circ.startDeg + circ.spanDeg);
                        const QPointF rDir(std::cos(ang), std::sin(ang));
                        pc.sharedTangent = SharedTangentKind::LineArcEndpoint;
                        pc.tanEntityA = line.id;
                        pc.tanEntityB = circ.id;
                        pc.tanHandleB = arcH;
                        pc.signHint = (u.x() * rDir.y() - u.y() * rDir.x() >= 0.0) ? 1.0 : -1.0;
                        break;
                    }
                }
                int lineH = -1;
                if (a.entity == line.id && a.handle >= 0 && b.entity == circ.id && b.handle == -1)
                    lineH = a.handle;
                else if (b.entity == line.id && b.handle >= 0 && a.entity == circ.id && a.handle == -1)
                    lineH = b.handle;
                if (lineH >= 0) {
                    const QPointF rel = line.pts[lineH] - circ.pts[0];
                    pc.sharedTangent = SharedTangentKind::LineCircleEndpoint;
                    pc.tanEntityA = line.id;
                    pc.tanEntityB = circ.id;
                    pc.tanHandleA = lineH;
                    pc.signHint = (u.x() * rel.y() - u.y() * rel.x() >= 0.0) ? 1.0 : -1.0;
                    break;
                }
            }
        } else if (e0.type == EntityType::Arc && e1.type == EntityType::Arc) {
            for (const PreparedConstraint &other : validConstraints) {
                if (other.c.type != ConstraintType::Coincident)
                    continue;
                const EntityRef &a = other.c.refs[0];
                const EntityRef &b = other.c.refs[1];
                int h0 = -1, h1 = -1;
                if (a.entity == e0.id && b.entity == e1.id && (a.handle == 1 || a.handle == 2)
                    && (b.handle == 1 || b.handle == 2)) {
                    h0 = a.handle;
                    h1 = b.handle;
                } else if (b.entity == e0.id && a.entity == e1.id && (b.handle == 1 || b.handle == 2)
                           && (a.handle == 1 || a.handle == 2)) {
                    h0 = b.handle;
                    h1 = a.handle;
                }
                if (h0 > 0 && h1 > 0) {
                    const double ang0 = geom::degToRad(h0 == 1 ? e0.startDeg : e0.startDeg + e0.spanDeg);
                    const double ang1 = geom::degToRad(h1 == 1 ? e1.startDeg : e1.startDeg + e1.spanDeg);
                    const double dot = std::cos(ang0) * std::cos(ang1) + std::sin(ang0) * std::sin(ang1);
                    pc.sharedTangent = SharedTangentKind::ArcArcEndpoints;
                    pc.tanEntityA = e0.id;
                    pc.tanEntityB = e1.id;
                    pc.tanHandleA = h0;
                    pc.tanHandleB = h1;
                    pc.signHint = (dot >= 0.0) ? 1.0 : -1.0;
                    break;
                }
            }
        }
    }

    // Working copy of entities so we can gather changed ones in input order.
    QVector<Entity> solvedEntities = entities;

    // Handle unconstrained entities (and non-parametric entities): never moved unless dragged directly.
    QHash<int, QVector<DragTarget>> clusterDrags;
    for (int i = 0; i < numEntities; ++i) {
        if (entities[i].isParametric() && !inConstraint[i])
            result.dof += parameterCount(entities[i]);
    }

    for (const DragTarget &dt : options.drags) {
        const auto it = entityIdxById.constFind(dt.ref.entity);
        if (it == entityIdxById.cend())
            continue;
        const int ei = it.value();
        if (!entities[ei].isParametric() || !inConstraint[ei]) {
            Entity &m = solvedEntities[ei];
            if (dt.ref.handle == -1) {
                if (m.handleCount() > 0)
                    m.translate(dt.target - m.handlePos(0));
            } else if (dt.ref.handle >= 0 && dt.ref.handle < m.handleCount()) {
                m.setHandlePos(dt.ref.handle, dt.target);
            }
        } else {
            clusterDrags[uf.find(ei)].append(dt);
        }
    }

    // Group constrained parametric entities and constraints by cluster root.
    QHash<int, QVector<int>> clusterEntities;
    QHash<int, QVector<int>> clusterConstraints;
    for (int i = 0; i < numEntities; ++i) {
        if (entities[i].isParametric() && inConstraint[i])
            clusterEntities[uf.find(i)].append(i);
    }
    for (int pci = 0; pci < validConstraints.size(); ++pci) {
        const int root = uf.find(entityIdxById.value(validConstraints[pci].c.refs[0].entity));
        clusterConstraints[root].append(pci);
    }

    double totalHardSq = 0.0;
    int maxIterationsUsed = 0;

    // Solve each independent cluster separately.
    QVector<int> roots = clusterEntities.keys().toVector();
    std::sort(roots.begin(), roots.end());

    for (int root : roots) {
        const QVector<int> &entIndices = clusterEntities[root];
        const QVector<int> &pcIndices = clusterConstraints[root];
        const QVector<DragTarget> drags = clusterDrags.value(root);

        QVector<EntitySlot> entSlots;
        entSlots.reserve(entIndices.size());
        QHash<EntityId, int> slotById;
        slotById.reserve(entIndices.size());

        QVector<double> x;
        for (int ei : entIndices) {
            EntitySlot slot;
            slot.entityIdx = ei;
            slot.orig = entities[ei];
            slot.frozen = frozenEntities.contains(slot.orig.id);
            slot.paramCount = parameterCount(slot.orig);
            slot.origArcPositive = (slot.orig.spanDeg >= 0.0);
            const QVector<double> packed = packEntityParams(slot.orig);
            if (slot.frozen) {
                slot.fixedParams = packed;
            } else {
                slot.paramOffset = x.size();
                x += packed;
            }
            slotById.insert(slot.orig.id, entSlots.size());
            entSlots.append(slot);
        }

        const int nFree = x.size();
        QVector<PreparedConstraint> pcs;
        pcs.reserve(pcIndices.size());
        for (int pci : pcIndices)
            pcs.append(validConstraints[pci]);

        QVector<SoftRowSpec> softRows;
        for (const DragTarget &dt : drags) {
            const int si = slotById.value(dt.ref.entity, -1);
            if (si < 0 || entSlots[si].frozen)
                continue;
            const Entity &orig = entSlots[si].orig;
            if (dt.ref.handle >= 0 && dt.ref.handle < orig.handleCount()) {
                softRows.append({si, dt.ref.handle, dt.target});
            } else if (dt.ref.handle == -1 && orig.handleCount() > 0) {
                const QPointF delta = dt.target - orig.handlePos(0);
                for (int h = 0; h < orig.handleCount(); ++h)
                    softRows.append({si, h, orig.handlePos(h) + delta});
            }
        }

        const double tightStopSq = std::min(options.tolerance * 1e-6, 1e-20);
        int usedIter = 0;
        if (!softRows.isEmpty()) {
            // Phase 1: solve with soft drag targets.
            usedIter = runLevenbergMarquardt(nFree, entSlots, slotById, pcs, softRows, options.maxIterations,
                                             tightStopSq, true, x);
            // Phase 2: minimum-norm Gauss-Newton polish on hard constraints only so hard residuals hit machine zero.
            const int polishBudget = std::max(8, options.maxIterations / 4);
            usedIter += runLevenbergMarquardt(nFree, entSlots, slotById, pcs, {}, polishBudget, tightStopSq, false, x);
            usedIter = std::min(usedIter, options.maxIterations);
        } else {
            usedIter = runLevenbergMarquardt(nFree, entSlots, slotById, pcs, {}, options.maxIterations, tightStopSq,
                                             false, x);
        }
        maxIterationsUsed = std::max(maxIterationsUsed, usedIter);

        // Evaluate hard constraints at final solution for residual & status analysis.
        QVector<Dual> hardEqs;
        QVector<int> eqOwnerPc; // index into `pcs`
        for (int i = 0; i < pcs.size(); ++i) {
            const int before = hardEqs.size();
            evalConstraintEquations(pcs[i], slotById, entSlots, x, hardEqs);
            for (int r = before; r < hardEqs.size(); ++r)
                eqOwnerPc.append(i);
        }

        double clusterHardSq = 0.0;
        for (const Dual &eq : hardEqs)
            clusterHardSq += eq.val * eq.val;
        totalHardSq += clusterHardSq;

        if (clusterHardSq > options.tolerance)
            result.converged = false;

        // Write back updated entity geometry if moved at all.
        const QVector<double> xInit = [&]() {
            QVector<double> v;
            for (const EntitySlot &s : entSlots) {
                if (!s.frozen)
                    v += packEntityParams(s.orig);
            }
            return v;
        }();
        double maxParamDiff = 0.0;
        for (int i = 0; i < nFree; ++i)
            maxParamDiff = std::max(maxParamDiff, std::abs(x[i] - xInit[i]));

        if (maxParamDiff > 1e-13) {
            for (const EntitySlot &s : entSlots) {
                if (!s.frozen)
                    solvedEntities[s.entityIdx] = unpackEntityParams(s, x);
            }
        }

        if (options.computeStatus) {
            // Orthonormalize hard Jacobian rows via two-pass Modified Gram-Schmidt
            // (equivalent accuracy to Householder QR) to detect dependent rows & null space.
            const int m = hardEqs.size();
            QVector<QVector<double>> Q;
            Q.reserve(std::min(m, nFree));
            int rank = 0;
            bool clusterHasConflict = false;

            for (int r = 0; r < m; ++r) {
                const Dual &eq = hardEqs[r];
                QVector<double> v(nFree, 0.0);
                double origNormSq = 0.0;
                for (int k = 0; k < eq.n; ++k) {
                    v[eq.idx[k]] = eq.d[k];
                    origNormSq += eq.d[k] * eq.d[k];
                }
                const double origNorm = std::sqrt(origNormSq);

                double remNorm = 0.0;
                if (origNorm > 1e-11 && nFree > 0) {
                    for (int pass = 0; pass < 2; ++pass) {
                        for (int q = 0; q < rank; ++q) {
                            const QVector<double> &qk = Q[q];
                            double dot = 0.0;
                            for (int c = 0; c < nFree; ++c)
                                dot += v[c] * qk[c];
                            for (int c = 0; c < nFree; ++c)
                                v[c] -= dot * qk[c];
                        }
                    }
                    double remSq = 0.0;
                    for (int c = 0; c < nFree; ++c)
                        remSq += v[c] * v[c];
                    remNorm = std::sqrt(remSq);
                }

                const bool independent = (origNorm > 1e-11) && (remNorm > 1e-6 * origNorm);
                if (independent) {
                    const double inv = 1.0 / remNorm;
                    for (int c = 0; c < nFree; ++c)
                        v[c] *= inv;
                    Q.append(std::move(v));
                    ++rank;
                } else {
                    const PreparedConstraint &owner = pcs[eqOwnerPc[r]];
                    const ConstraintState cur = result.constraintState.value(owner.c.id, ConstraintState::Ok);
                    const ConstraintState next =
                        (std::abs(eq.val) > 1e-5) ? ConstraintState::Conflicting : ConstraintState::Redundant;
                    if (next == ConstraintState::Conflicting || cur == ConstraintState::Ok)
                        result.constraintState.insert(owner.c.id, next);
                    if (next == ConstraintState::Conflicting) {
                        result.converged = false;
                        clusterHasConflict = true;
                    }
                }
            }

            // If nonlinear geometry is incompatible (e.g. non-intersecting circles) and stopped before
            // exact Jacobian rank drop, mark unsatisfied constraints as Conflicting.
            if (!clusterHasConflict && clusterHardSq > 1e-6) {
                for (int r = m - 1; r >= 0; --r) {
                    if (std::abs(hardEqs[r].val) > 1e-5) {
                        const PreparedConstraint &owner = pcs[eqOwnerPc[r]];
                        result.constraintState.insert(owner.c.id, ConstraintState::Conflicting);
                        result.converged = false;
                        break;
                    }
                }
            }

            result.dof += (nFree - rank);

            // Per-parameter null-space mobility: ||P_null e_p|| = sqrt(max(0, 1 - sum_q Q[q][p]^2)).
            QVector<double> rowSpaceNormSq(nFree, 0.0);
            for (int q = 0; q < rank; ++q) {
                const QVector<double> &qk = Q[q];
                for (int p = 0; p < nFree; ++p)
                    rowSpaceNormSq[p] += qk[p] * qk[p];
            }

            for (const EntitySlot &s : entSlots) {
                bool under = false;
                if (!s.frozen) {
                    for (int k = 0; k < s.paramCount; ++k) {
                        const double nullSq = std::max(0.0, 1.0 - rowSpaceNormSq[s.paramOffset + k]);
                        if (std::sqrt(nullSq) > 1e-5) {
                            under = true;
                            break;
                        }
                    }
                }
                result.entityState.insert(s.orig.id, under ? DofState::Under : DofState::Full);
            }

            // Entities touched by Redundant or Conflicting constraints become Over.
            for (const PreparedConstraint &pc : pcs) {
                const ConstraintState st = result.constraintState.value(pc.c.id, ConstraintState::Ok);
                if (st == ConstraintState::Redundant || st == ConstraintState::Conflicting) {
                    for (const EntityRef &ref : pc.c.refs) {
                        result.entityState.insert(ref.entity, DofState::Over);
                        anyOverEntity = true;
                    }
                }
            }
        }
    }

    result.iterations = maxIterationsUsed;
    result.residual = totalHardSq;

    // Collect only entities whose geometry actually changed (> 1e-9 mm).
    for (int i = 0; i < numEntities; ++i) {
        if (maxGeometryDeltaMm(entities[i], solvedEntities[i]) > 1e-9)
            result.changed.append(solvedEntities[i]);
    }

    if (options.computeStatus) {
        if (anyOverEntity)
            result.overall = DofState::Over;
        else if (result.dof == 0 && hasAnyParametric)
            result.overall = DofState::Full;
        else
            result.overall = DofState::Under;
    }

    return result;
}

} // namespace fab
