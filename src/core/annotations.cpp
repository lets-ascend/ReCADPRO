#include "annotations.h"

#include "document.h"
#include "geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab {

namespace {

double readableAngleDeg(double deg)
{
    double a = std::fmod(deg, 360.0);
    if (a <= -180.0)
        a += 360.0;
    else if (a > 180.0)
        a -= 360.0;

    if (a <= -90.0)
        a += 180.0;
    else if (a > 90.0)
        a -= 180.0;
    return a;
}

QPointF unitNormalUp(QPointF a, QPointF b)
{
    const QPointF d = b - a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-9)
        return QPointF(0.0, -1.0);
    const QPointF t = d / len;
    // Pick the normal with non-positive y (upwards in y-down screen coordinates).
    QPointF n(t.y(), -t.x());
    if (n.y() > 1e-9 || (std::abs(n.y()) <= 1e-9 && n.x() < 0.0))
        n = -n;
    return n;
}

QPolygonF makeArrowhead(QPointF tip, QPointF dirIntoTip, double arrowLen, double arrowHalfWidth)
{
    const double len = std::hypot(dirIntoTip.x(), dirIntoTip.y());
    const QPointF u = len > 1e-9 ? (dirIntoTip / len) : QPointF(1.0, 0.0);
    const QPointF p(-u.y(), u.x());
    const QPointF base = tip - u * arrowLen;
    QPolygonF poly;
    poly.reserve(3);
    poly.append(tip);
    poly.append(base + p * arrowHalfWidth);
    poly.append(base - p * arrowHalfWidth);
    return poly;
}

QRectF makeLabelBox(QPointF center, const QString &label, double textSizeMm)
{
    const double s = std::max(0.5, textSizeMm);
    const double w = std::max(s * 1.4, double(label.size()) * s * 0.62 + s * 0.6);
    const double h = s * 1.35;
    return QRectF(center.x() - w * 0.5, center.y() - h * 0.5, w, h);
}

bool refsVisible(const Document &doc, const QVector<EntityRef> &refs)
{
    for (const EntityRef &r : refs) {
        const Layer *l = doc.layerOf(r.entity);
        if (!l || !l->visible)
            return false;
    }
    return true;
}

void buildLinearDim(QPointF p0, QPointF p1, const Constraint &c, double textSizeMm, DimensionGraphic &dg)
{
    const QPointF mid = (p0 + p1) * 0.5;
    const QPointF diff = p1 - p0;
    const double span = std::hypot(diff.x(), diff.y());
    const QPointF t = span > 1e-9 ? (diff / span) : QPointF(1.0, 0.0);
    const QPointF nUp = unitNormalUp(p0, p1);

    const double defaultStandOff = std::max(6.0, textSizeMm * 2.2);
    const QPointF defaultPos = mid + nUp * defaultStandOff;
    dg.labelPos = defaultPos + c.labelOffsetMm;
    dg.labelAngleDeg = readableAngleDeg(geom::angleDeg(p0, p1));
    dg.labelRect = makeLabelBox(dg.labelPos, dg.label, textSizeMm);

    const QPointF rel = dg.labelPos - mid;
    const double h = rel.x() * nUp.x() + rel.y() * nUp.y();
    const QPointF offsetVec = nUp * h;
    const QPointF d0 = p0 + offsetVec;
    const QPointF d1 = p1 + offsetVec;

    const double gap = std::min(std::abs(h) * 0.25, std::max(0.8, textSizeMm * 0.35));
    const double ext = std::max(1.0, textSizeMm * 0.45);
    if (std::abs(h) > 1e-6) {
        const QPointF sgnN = (h >= 0.0) ? nUp : -nUp;
        dg.lines.append(QLineF(p0 + sgnN * gap, d0 + sgnN * ext));
        dg.lines.append(QLineF(p1 + sgnN * gap, d1 + sgnN * ext));
    }
    dg.lines.append(QLineF(d0, d1));

    // Leader segment if label was dragged laterally outside [d0, d1].
    const double sAlong = rel.x() * t.x() + rel.y() * t.y();
    if (std::abs(sAlong) > span * 0.5 + 1e-3) {
        const QPointF nearEnd = (sAlong > 0.0) ? d1 : d0;
        dg.lines.append(QLineF(nearEnd, dg.labelPos));
    }

    const double arrowLen = std::max(1.2, textSizeMm * 0.75);
    const double arrowHalfW = arrowLen * 0.32;
    if (span >= arrowLen * 2.2) {
        dg.arrows.append(makeArrowhead(d0, -t, arrowLen, arrowHalfW));
        dg.arrows.append(makeArrowhead(d1, t, arrowLen, arrowHalfW));
    } else {
        // Outward arrows for tight dimensions.
        dg.arrows.append(makeArrowhead(d0, t, arrowLen, arrowHalfW));
        dg.arrows.append(makeArrowhead(d1, -t, arrowLen, arrowHalfW));
        dg.lines.append(QLineF(d0 - t * (arrowLen * 1.6), d0));
        dg.lines.append(QLineF(d1, d1 + t * (arrowLen * 1.6)));
    }
}

double distanceToRect(QPointF p, const QRectF &r)
{
    const double dx = std::max({r.left() - p.x(), 0.0, p.x() - r.right()});
    const double dy = std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()});
    return std::hypot(dx, dy);
}

QString glyphSymbol(ConstraintType type)
{
    switch (type) {
    case ConstraintType::Coincident: return QStringLiteral("\u2022");
    case ConstraintType::Horizontal: return QStringLiteral("H");
    case ConstraintType::Vertical: return QStringLiteral("V");
    case ConstraintType::Parallel: return QStringLiteral("\u2225");
    case ConstraintType::Perpendicular: return QStringLiteral("\u27C2");
    case ConstraintType::Tangent: return QStringLiteral("T");
    case ConstraintType::Equal: return QStringLiteral("=");
    case ConstraintType::Concentric: return QStringLiteral("\u25CE");
    case ConstraintType::Fixed: return QStringLiteral("\u2316");
    default: return {};
    }
}

QPointF entityMidpoint(const Entity &e)
{
    switch (e.type) {
    case EntityType::Point:
        return e.pts[0];
    case EntityType::Line:
        return (e.pts[0] + e.pts[1]) * 0.5;
    case EntityType::Circle:
        return geom::pointAtAngle(e.pts[0], e.radius, -45.0);
    case EntityType::Arc:
        return geom::pointAtAngle(e.pts[0], e.radius, e.startDeg + e.spanDeg * 0.5);
    case EntityType::Polyline:
        if (e.pts.size() >= 2)
            return (e.pts[0] + e.pts[1]) * 0.5;
        return e.pts.isEmpty() ? QPointF() : e.pts[0];
    default:
        return e.pts.isEmpty() ? QPointF() : e.pts[0];
    }
}

} // namespace

QString formatDimensionLabel(const Document &doc, const Constraint &c)
{
    switch (c.type) {
    case ConstraintType::Radius:
        return QStringLiteral("R ") + doc.page().formatLength(c.value);
    case ConstraintType::Diameter:
        return QStringLiteral("\u00D8 ") + doc.page().formatLength(c.value);
    case ConstraintType::Angle:
        return QString::number(c.value, 'f', 1) + QStringLiteral("\u00B0");
    default:
        return doc.page().formatLength(c.value);
    }
}

QVector<DimensionGraphic> buildDimensionGraphics(const Document &doc, double textSizeMm)
{
    QVector<DimensionGraphic> out;
    const double ts = std::max(0.5, textSizeMm);
    const double arrowLen = std::max(1.2, ts * 0.75);
    const double arrowHalfW = arrowLen * 0.32;
    const EntityLookup lookup = doc.lookup();

    for (const Constraint &c : doc.constraints()) {
        if (!c.isDimensional() || !constraintApplicable(c.type, c.refs, lookup) || !refsVisible(doc, c.refs))
            continue;

        DimensionGraphic dg;
        dg.id = c.id;
        dg.label = formatDimensionLabel(doc, c);

        const Entity *e0 = doc.entity(c.refs[0].entity);
        const Entity *e1 = c.refs.size() > 1 ? doc.entity(c.refs[1].entity) : nullptr;

        switch (c.type) {
        case ConstraintType::Length:
            buildLinearDim(e0->pts[0], e0->pts[1], c, ts, dg);
            break;

        case ConstraintType::Distance:
            buildLinearDim(e0->handlePos(c.refs[0].handle), e1->handlePos(c.refs[1].handle), c, ts, dg);
            break;

        case ConstraintType::PointLineDistance: {
            const bool firstPt = c.refs[0].isPoint();
            const QPointF p = firstPt ? e0->handlePos(c.refs[0].handle) : e1->handlePos(c.refs[1].handle);
            const Entity *line = firstPt ? e1 : e0;
            const QPointF a = line->pts[0];
            const QPointF b = line->pts[1];
            const QPointF ab = b - a;
            const double abLen = std::hypot(ab.x(), ab.y());
            const QPointF t = abLen > 1e-9 ? (ab / abLen) : QPointF(1.0, 0.0);
            const double param = geom::projectParam(p, a, b);
            const QPointF foot = a + ab * param;

            const QPointF defaultPos = (foot + p) * 0.5;
            dg.labelPos = defaultPos + c.labelOffsetMm;
            dg.labelAngleDeg = readableAngleDeg(geom::angleDeg(foot, p));
            dg.labelRect = makeLabelBox(dg.labelPos, dg.label, ts);

            const QPointF rel = dg.labelPos - defaultPos;
            const double sAlong = rel.x() * t.x() + rel.y() * t.y();
            const QPointF d0 = foot + t * sAlong;
            const QPointF d1 = p + t * sAlong;

            // Extension from line segment if d0 lies outside [a, b].
            const double paramD0 = geom::projectParam(d0, a, b);
            if (paramD0 < 0.0)
                dg.lines.append(QLineF(a, d0));
            else if (paramD0 > 1.0)
                dg.lines.append(QLineF(b, d0));

            if (std::abs(sAlong) > 1e-6)
                dg.lines.append(QLineF(p, d1));

            dg.lines.append(QLineF(d0, d1));
            const QPointF v = d1 - d0;
            const double dist = std::hypot(v.x(), v.y());
            const QPointF u = dist > 1e-9 ? (v / dist) : QPointF(-t.y(), t.x());
            if (dist >= arrowLen * 2.2) {
                dg.arrows.append(makeArrowhead(d0, -u, arrowLen, arrowHalfW));
                dg.arrows.append(makeArrowhead(d1, u, arrowLen, arrowHalfW));
            } else {
                dg.arrows.append(makeArrowhead(d0, u, arrowLen, arrowHalfW));
                dg.arrows.append(makeArrowhead(d1, -u, arrowLen, arrowHalfW));
            }
            break;
        }

        case ConstraintType::Radius: {
            const QPointF ctr = e0->pts[0];
            const double r = e0->radius;
            const double defDeg = (e0->type == EntityType::Arc) ? (e0->startDeg + e0->spanDeg * 0.5) : -45.0;
            const double standOff = std::max(6.0, ts * 2.2);
            const QPointF defaultPos = geom::pointAtAngle(ctr, r + standOff, defDeg);
            dg.labelPos = defaultPos + c.labelOffsetMm;
            dg.labelAngleDeg = 0.0;
            dg.labelRect = makeLabelBox(dg.labelPos, dg.label, ts);

            const QPointF dirVec = dg.labelPos - ctr;
            const double dLabel = std::hypot(dirVec.x(), dirVec.y());
            const QPointF u = dLabel > 1e-9 ? (dirVec / dLabel) : geom::pointAtAngle({0.0, 0.0}, 1.0, defDeg);
            const QPointF rim = ctr + u * r;

            dg.lines.append(QLineF(ctr, rim));
            if (dLabel > r)
                dg.lines.append(QLineF(rim, dg.labelPos));
            dg.arrows.append(makeArrowhead(rim, dLabel >= r ? -u : u, arrowLen, arrowHalfW));
            break;
        }

        case ConstraintType::Diameter: {
            const QPointF ctr = e0->pts[0];
            const double r = e0->radius;
            const double defDeg = (e0->type == EntityType::Arc) ? (e0->startDeg + e0->spanDeg * 0.5) : -45.0;
            const double standOff = std::max(7.0, ts * 2.5);
            const QPointF defaultPos = geom::pointAtAngle(ctr, r + standOff, defDeg);
            dg.labelPos = defaultPos + c.labelOffsetMm;
            dg.labelAngleDeg = 0.0;
            dg.labelRect = makeLabelBox(dg.labelPos, dg.label, ts);

            const QPointF dirVec = dg.labelPos - ctr;
            const double dLabel = std::hypot(dirVec.x(), dirVec.y());
            const QPointF u = dLabel > 1e-9 ? (dirVec / dLabel) : geom::pointAtAngle({0.0, 0.0}, 1.0, defDeg);
            const QPointF pA = ctr - u * r;
            const QPointF pB = ctr + u * r;

            dg.lines.append(QLineF(pA, pB));
            if (dLabel > r)
                dg.lines.append(QLineF(pB, dg.labelPos));
            dg.arrows.append(makeArrowhead(pA, -u, arrowLen, arrowHalfW));
            dg.arrows.append(makeArrowhead(pB, u, arrowLen, arrowHalfW));
            break;
        }

        case ConstraintType::Angle: {
            const QPointF a0 = e0->pts[0], a1 = e0->pts[1];
            const QPointF b0 = e1->pts[0], b1 = e1->pts[1];
            const QPointF mid1 = (a0 + a1) * 0.5;
            const QPointF mid2 = (b0 + b1) * 0.5;
            const QPointF midAll = (mid1 + mid2) * 0.5;

            QPointF vertex = midAll;
            if (!geom::lineLineIntersection(a0, a1, b0, b1, &vertex) || geom::distance(vertex, midAll) > 2000.0)
                vertex = midAll;

            QPointF d1 = a1 - a0;
            QPointF d2 = b1 - b0;
            const double l1 = std::hypot(d1.x(), d1.y());
            const double l2 = std::hypot(d2.x(), d2.y());
            d1 = l1 > 1e-9 ? (d1 / l1) : QPointF(1.0, 0.0);
            d2 = l2 > 1e-9 ? (d2 / l2) : QPointF(0.0, 1.0);

            const QPointF toMid1 = mid1 - vertex;
            const QPointF toMid2 = mid2 - vertex;
            const double orient =
                (d1.x() * toMid1.x() + d1.y() * toMid1.y()) + (d2.x() * toMid2.x() + d2.y() * toMid2.y());
            const double s = (orient >= 0.0) ? 1.0 : -1.0;
            const QPointF r1 = d1 * s;
            const QPointF r2 = d2 * s;

            QPointF bis = r1 + r2;
            const double bisLen = std::hypot(bis.x(), bis.y());
            bis = bisLen > 1e-6 ? (bis / bisLen) : QPointF(-r1.y(), r1.x());

            const double refDist = std::min(geom::distance(vertex, mid1), geom::distance(vertex, mid2));
            const double defArcR = std::clamp(refDist * 0.55, std::max(8.0, ts * 2.4), 40.0);
            const QPointF defaultPos = vertex + bis * (defArcR + ts * 1.1);
            dg.labelPos = defaultPos + c.labelOffsetMm;
            dg.labelAngleDeg = 0.0;
            dg.labelRect = makeLabelBox(dg.labelPos, dg.label, ts);

            const double arcR = std::max(ts * 1.6, geom::distance(vertex, dg.labelPos) - ts * 1.1);
            const double ang1 = geom::angleDeg({0.0, 0.0}, r1);
            const double ang2 = geom::angleDeg({0.0, 0.0}, r2);
            double spanDeg = std::fmod(ang2 - ang1, 360.0);
            if (spanDeg > 180.0)
                spanDeg -= 360.0;
            else if (spanDeg <= -180.0)
                spanDeg += 360.0;

            const QVector<QPointF> pts = arcPoints(vertex, arcR, ang1, spanDeg, 5.0);
            for (int i = 1; i < pts.size(); ++i)
                dg.lines.append(QLineF(pts[i - 1], pts[i]));

            if (pts.size() >= 2) {
                const double sgn = (spanDeg >= 0.0) ? 1.0 : -1.0;
                const QPointF tan1(-r1.y() * sgn, r1.x() * sgn);
                const QPointF tan2(-r2.y() * sgn, r2.x() * sgn);
                dg.arrows.append(makeArrowhead(pts.first(), -tan1, arrowLen, arrowHalfW));
                dg.arrows.append(makeArrowhead(pts.last(), tan2, arrowLen, arrowHalfW));
            }
            break;
        }

        default:
            break;
        }

        out.append(std::move(dg));
    }

    return out;
}

QVector<ConstraintGlyph> buildConstraintGlyphs(const Document &doc, double mmPerPx)
{
    QVector<ConstraintGlyph> out;
    const double px = (mmPerPx > 0.0) ? mmPerPx : 0.11;
    const double off = 14.0 * px;
    const double invSqrt2 = 0.70710678118654752;
    const EntityLookup lookup = doc.lookup();

    for (const Constraint &c : doc.constraints()) {
        if (c.isDimensional() || !constraintApplicable(c.type, c.refs, lookup) || !refsVisible(doc, c.refs))
            continue;

        const Entity *e0 = doc.entity(c.refs[0].entity);
        const Entity *e1 = c.refs.size() > 1 ? doc.entity(c.refs[1].entity) : nullptr;

        QPointF base;
        QPointF dir(invSqrt2, -invSqrt2);

        switch (c.type) {
        case ConstraintType::Coincident:
            if (c.refs[0].isPoint()) {
                base = e0->handlePos(c.refs[0].handle);
            } else {
                base = e1->handlePos(c.refs[1].handle);
            }
            dir = QPointF(invSqrt2, -invSqrt2);
            break;

        case ConstraintType::Horizontal:
        case ConstraintType::Vertical:
            if (c.refs.size() == 1) {
                base = (e0->pts[0] + e0->pts[1]) * 0.5;
                dir = unitNormalUp(e0->pts[0], e0->pts[1]);
            } else {
                const QPointF p0 = e0->handlePos(c.refs[0].handle);
                const QPointF p1 = e1->handlePos(c.refs[1].handle);
                base = (p0 + p1) * 0.5;
                dir = unitNormalUp(p0, p1);
            }
            break;

        case ConstraintType::Parallel:
            base = (e0->pts[0] + e0->pts[1]) * 0.5;
            dir = unitNormalUp(e0->pts[0], e0->pts[1]);
            break;

        case ConstraintType::Perpendicular: {
            const QPointF m0 = (e0->pts[0] + e0->pts[1]) * 0.5;
            const QPointF m1 = (e1->pts[0] + e1->pts[1]) * 0.5;
            QPointF inter = (m0 + m1) * 0.5;
            if (!geom::lineLineIntersection(e0->pts[0], e0->pts[1], e1->pts[0], e1->pts[1], &inter)
                || geom::distance(inter, (m0 + m1) * 0.5) > 200.0) {
                inter = (m0 + m1) * 0.5;
            }
            base = inter;
            dir = QPointF(invSqrt2, -invSqrt2);
            break;
        }

        case ConstraintType::Tangent: {
            if (e0->type == EntityType::Line || e1->type == EntityType::Line) {
                const Entity *line = (e0->type == EntityType::Line) ? e0 : e1;
                const Entity *circ = (e0->type == EntityType::Line) ? e1 : e0;
                const QPointF foot = geom::closestPointOnSegment(circ->pts[0], line->pts[0], line->pts[1]);
                base = foot;
                const QPointF away = foot - circ->pts[0];
                const double len = std::hypot(away.x(), away.y());
                dir = len > 1e-9 ? (away / len) : unitNormalUp(line->pts[0], line->pts[1]);
            } else {
                const QPointF d = e1->pts[0] - e0->pts[0];
                const double len = std::hypot(d.x(), d.y());
                const QPointF u = len > 1e-9 ? (d / len) : QPointF(1.0, 0.0);
                base = e0->pts[0] + u * e0->radius;
                dir = QPointF(-u.y(), u.x());
            }
            break;
        }

        case ConstraintType::Equal:
            if (e0->type == EntityType::Line) {
                base = (e0->pts[0] + e0->pts[1]) * 0.5;
                dir = unitNormalUp(e0->pts[0], e0->pts[1]);
            } else {
                base = entityMidpoint(*e0);
                const QPointF radial = base - e0->pts[0];
                const double len = std::hypot(radial.x(), radial.y());
                dir = len > 1e-9 ? (radial / len) : QPointF(invSqrt2, -invSqrt2);
            }
            break;

        case ConstraintType::Concentric:
            base = c.refs[0].isPoint() ? e0->handlePos(c.refs[0].handle) : e0->pts[0];
            dir = QPointF(invSqrt2, invSqrt2);
            break;

        case ConstraintType::Fixed:
            if (c.refs[0].isPoint())
                base = e0->handlePos(c.refs[0].handle);
            else
                base = entityMidpoint(*e0);
            dir = QPointF(-invSqrt2, -invSqrt2);
            break;

        default:
            continue;
        }

        QPointF anchor = base + dir * off;
        // Stagger glyphs sharing the same neighbourhood so multiple symbols stay legible.
        const double minSep = 11.0 * px;
        for (int attempt = 0; attempt < 8; ++attempt) {
            bool clash = false;
            for (const ConstraintGlyph &existing : out) {
                if (geom::distance(anchor, existing.anchorMm) < minSep) {
                    clash = true;
                    break;
                }
            }
            if (!clash)
                break;
            anchor += QPointF(13.0 * px, 0.0);
        }

        ConstraintGlyph g;
        g.id = c.id;
        g.type = c.type;
        g.anchorMm = anchor;
        g.symbol = glyphSymbol(c.type);
        out.append(std::move(g));
    }

    return out;
}

ConstraintId dimensionAt(const Document &doc, QPointF mm, double tolMm, double textSizeMm)
{
    const double tol = std::max(0.0, tolMm);
    const QVector<DimensionGraphic> dims = buildDimensionGraphics(doc, textSizeMm);

    ConstraintId bestId = 0;
    double bestDist = tol;

    for (const DimensionGraphic &dg : dims) {
        double d = distanceToRect(mm, dg.labelRect);

        if (std::abs(dg.labelAngleDeg) > 1e-6) {
            const QPointF local = geom::rotatePoint(mm, dg.labelPos, -dg.labelAngleDeg);
            d = std::min(d, distanceToRect(local, dg.labelRect));
        }

        for (const QLineF &line : dg.lines)
            d = std::min(d, geom::distanceToSegment(mm, line.p1(), line.p2()));

        for (const QPolygonF &arrow : dg.arrows) {
            if (arrow.containsPoint(mm, Qt::OddEvenFill)) {
                d = 0.0;
                break;
            }
            for (int i = 0; i < arrow.size(); ++i)
                d = std::min(d, geom::distanceToSegment(mm, arrow[i], arrow[(i + 1) % arrow.size()]));
        }

        if (d <= bestDist + 1e-9 && d <= tol) {
            bestDist = d;
            bestId = dg.id;
        }
    }

    return bestId;
}

} // namespace fab
