#include "modify.h"

#include "geometry.h"
#include "intersect.h"

#include <QPolygonF>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab::modify {

namespace {

EditResult fail(const QString &msg)
{
    EditResult r;
    r.error = msg;
    return r;
}

void appendUniquePt(QVector<QPointF> &pts, QPointF p, double tol = 1e-6)
{
    for (const QPointF &q : pts) {
        if (geom::distance(q, p) <= tol)
            return;
    }
    pts.append(p);
}

QVector<double> dedupSortedOpen(QVector<double> vals, double minVal, double maxVal, double eps)
{
    std::sort(vals.begin(), vals.end());
    QVector<double> out;
    for (double v : vals) {
        if (v <= minVal + eps || v >= maxVal - eps)
            continue;
        if (out.isEmpty() || v - out.last() > eps)
            out.append(v);
    }
    return out;
}

QVector<double> dedupSortedCyclic(QVector<double> vals, double period, double eps)
{
    for (double &v : vals) {
        v = std::fmod(v, period);
        if (v < 0.0)
            v += period;
        if (v >= period)
            v -= period;
    }
    std::sort(vals.begin(), vals.end());
    QVector<double> out;
    for (double v : vals) {
        if (out.isEmpty() || v - out.last() > eps)
            out.append(v);
    }
    if (out.size() >= 2 && (period - out.last() + out.first()) <= eps)
        out.removeLast();
    return out;
}

Entity makeSubLine(const Entity &src, double s0, double s1)
{
    const double len = std::max(1e-12, src.length());
    const QPointF a = src.pts[0] + (src.pts[1] - src.pts[0]) * (s0 / len);
    const QPointF b = src.pts[0] + (src.pts[1] - src.pts[0]) * (s1 / len);
    Entity out = Entity::makeLine(a, b);
    out.construction = src.construction;
    return out;
}

Entity makeSubArc(const Entity &src, double s0, double s1)
{
    const double sign = (src.spanDeg >= 0.0) ? 1.0 : -1.0;
    const double start = geom::normalizeDeg(src.startDeg + sign * s0);
    const double span = sign * (s1 - s0);
    Entity out = Entity::makeArc(src.pts[0], src.radius, start, span);
    out.construction = src.construction;
    return out;
}

// Extracts an open polyline/stroke along arc-length [s0, s1] of `src` (treating closed polylines as n segments).
Entity extractSubSegments(const Entity &src, double s0, double s1)
{
    const int n = int(src.pts.size());
    const bool closed = (src.type == EntityType::Polyline && src.closed && n > 2);
    const int segCount = closed ? n : (n - 1);

    QVector<QPointF> pts;
    QVector<float> pressures;
    const bool hasPressure = (src.type == EntityType::Stroke && src.pressure.size() == src.pts.size());

    auto pushSample = [&](QPointF p, float pr) {
        if (pts.isEmpty() || geom::distance(pts.last(), p) > 1e-7) {
            pts.append(p);
            if (hasPressure)
                pressures.append(pr);
        }
    };

    double cum = 0.0;
    for (int i = 0; i < segCount; ++i) {
        const QPointF a = src.pts[i];
        const QPointF b = src.pts[(i + 1) % n];
        const double segLen = geom::distance(a, b);
        if (segLen < 1e-12)
            continue;
        const double lo = std::max(s0, cum);
        const double hi = std::min(s1, cum + segLen);
        if (hi > lo + 1e-9) {
            const double t0 = (lo - cum) / segLen;
            const double t1 = (hi - cum) / segLen;
            const float p0 = hasPressure
                ? float(src.pressure[i] + (src.pressure[(i + 1) % n] - src.pressure[i]) * t0)
                : 0.0f;
            const float p1 = hasPressure
                ? float(src.pressure[i] + (src.pressure[(i + 1) % n] - src.pressure[i]) * t1)
                : 0.0f;
            pushSample(a + (b - a) * t0, p0);
            pushSample(a + (b - a) * t1, p1);
        }
        cum += segLen;
    }

    Entity out = (src.type == EntityType::Stroke) ? Entity::makeStroke(pts, pressures)
                                                  : Entity::makePolyline(pts, false);
    out.construction = src.construction;
    return out;
}

Entity reflectEntity(const Entity &src, QPointF axisA, QPointF axisB)
{
    Entity out = src;
    switch (src.type) {
    case EntityType::Circle:
        out.pts[0] = geom::reflectPoint(src.pts[0], axisA, axisB);
        break;
    case EntityType::Arc: {
        const QPointF newCenter = geom::reflectPoint(src.pts[0], axisA, axisB);
        const QPointF newStart = geom::reflectPoint(src.handlePos(1), axisA, axisB);
        out.pts[0] = newCenter;
        out.startDeg = geom::angleDeg(newCenter, newStart);
        out.spanDeg = -src.spanDeg;
        break;
    }
    default:
        for (QPointF &p : out.pts)
            p = geom::reflectPoint(p, axisA, axisB);
        break;
    }
    return out;
}

Entity rotateEntity(const Entity &src, QPointF center, double deg)
{
    Entity out = src;
    switch (src.type) {
    case EntityType::Circle:
        out.pts[0] = geom::rotatePoint(src.pts[0], center, deg);
        break;
    case EntityType::Arc:
        out.pts[0] = geom::rotatePoint(src.pts[0], center, deg);
        out.startDeg = geom::normalizeDeg(src.startDeg + deg);
        break;
    default:
        for (QPointF &p : out.pts)
            p = geom::rotatePoint(p, center, deg);
        break;
    }
    return out;
}

} // namespace

EditResult trim(const Document &doc, EntityId target, QPointF pickMm)
{
    const Entity *ent = doc.entity(target);
    if (!ent || !ent->isValid())
        return fail(QStringLiteral("Entity not found"));
    if (!doc.isEditable(target))
        return fail(QStringLiteral("Entity is on a locked or hidden layer"));
    if (!ent->isCurve())
        return fail(QStringLiteral("Cannot trim a non-curve entity"));

    const Layer *srcLayer = doc.layerOf(target);
    const LayerId srcLayerId = srcLayer ? srcLayer->id : 0;
    const QVector<ConstraintId> refConstraints = doc.constraintsReferencing(target);

    QVector<QPointF> cutPts;
    const QRectF queryBox = ent->bounds().adjusted(-1e-3, -1e-3, 1e-3, 1e-3);
    for (quint64 otherId : doc.index().query(queryBox)) {
        if (otherId == target)
            continue;
        const Layer *ol = doc.layerOf(otherId);
        if (!ol || !ol->visible)
            continue;
        const Entity *other = doc.entity(otherId);
        if (!other || !other->isValid() || !other->isCurve())
            continue;
        for (const QPointF &pt : intersect(*ent, *other))
            appendUniquePt(cutPts, pt);
    }

    EditResult res;
    res.removedConstraints = refConstraints;

    // Closed Circle -> trims to an Arc (or deletes when fewer than 2 distinct cuts).
    if (ent->type == EntityType::Circle) {
        const double degEps = std::min(1e-4, geom::radToDeg(1e-5 / std::max(1e-6, ent->radius)));
        QVector<double> raw;
        raw.reserve(cutPts.size());
        for (const QPointF &pt : cutPts)
            raw.append(curveParameter(*ent, pt));
        const QVector<double> cuts = dedupSortedCyclic(std::move(raw), 360.0, degEps);
        if (cuts.size() < 2) {
            res.removed = {target};
            return res;
        }

        const double sPick = curveParameter(*ent, pickMm);
        const int k = int(cuts.size());
        int chosen = 0;
        for (int i = 0; i < k; ++i) {
            const double a = cuts[i];
            const double b = (i + 1 < k) ? cuts[i + 1] : (cuts[0] + 360.0);
            const double span = b - a;
            if (geom::normalizeDeg(sPick - a) <= span + 1e-6) {
                chosen = i;
                break;
            }
        }
        const double a = cuts[chosen];
        const double b = (chosen + 1 < k) ? cuts[chosen + 1] : (cuts[0] + 360.0);
        Entity arc = Entity::makeArc(ent->pts[0], ent->radius, geom::normalizeDeg(b), 360.0 - (b - a));
        arc.construction = ent->construction;
        arc.id = doc.allocateEntityId();
        res.removed = {target};
        res.added = {PlacedEntity{srcLayerId, arc}};
        return res;
    }

    // Closed Polyline -> trims to a single open Polyline (or deletes when fewer than 2 distinct cuts).
    if (ent->type == EntityType::Polyline && ent->closed && ent->pts.size() > 2) {
        const double totalLen = ent->length();
        constexpr double kLenEps = 1e-5;
        if (totalLen <= 2.0 * kLenEps) {
            res.removed = {target};
            return res;
        }
        QVector<double> raw;
        raw.reserve(cutPts.size());
        for (const QPointF &pt : cutPts)
            raw.append(curveParameter(*ent, pt));
        const QVector<double> cuts = dedupSortedCyclic(std::move(raw), totalLen, kLenEps);
        if (cuts.size() < 2) {
            res.removed = {target};
            return res;
        }

        const int k = int(cuts.size());
        int chosen = 0;
        double bestDist = std::numeric_limits<double>::infinity();
        for (int i = 0; i < k; ++i) {
            Entity cand;
            if (i + 1 < k) {
                cand = extractSubSegments(*ent, cuts[i], cuts[i + 1]);
            } else {
                Entity tail = extractSubSegments(*ent, cuts[k - 1], totalLen);
                Entity head = extractSubSegments(*ent, 0.0, cuts[0]);
                QVector<QPointF> joined = tail.pts;
                for (const QPointF &p : head.pts) {
                    if (joined.isEmpty() || geom::distance(joined.last(), p) > 1e-7)
                        joined.append(p);
                }
                cand = Entity::makePolyline(joined, false);
            }
            const double d = cand.distanceTo(pickMm);
            if (d < bestDist) {
                bestDist = d;
                chosen = i;
            }
        }

        Entity kept;
        if (chosen == k - 1) {
            kept = extractSubSegments(*ent, cuts[0], cuts[k - 1]);
        } else {
            Entity part1 = extractSubSegments(*ent, cuts[chosen + 1], totalLen);
            Entity part2 = extractSubSegments(*ent, 0.0, cuts[chosen]);
            QVector<QPointF> joined = part1.pts;
            for (const QPointF &p : part2.pts) {
                if (joined.isEmpty() || geom::distance(joined.last(), p) > 1e-7)
                    joined.append(p);
            }
            kept = Entity::makePolyline(joined, false);
            kept.construction = ent->construction;
        }
        if (!kept.isValid()) {
            res.removed = {target};
            return res;
        }
        kept.id = target;
        res.modified = {kept};
        return res;
    }

    // Open curves: Line, Arc, open Polyline, Stroke.
    const bool isArc = (ent->type == EntityType::Arc);
    const double totalP = isArc ? std::abs(ent->spanDeg) : ent->length();
    const double pEps = isArc ? std::min(1e-4, geom::radToDeg(1e-5 / std::max(1e-6, ent->radius))) : 1e-5;
    if (totalP <= 2.0 * pEps) {
        res.removed = {target};
        return res;
    }

    QVector<double> raw;
    raw.reserve(cutPts.size());
    for (const QPointF &pt : cutPts)
        raw.append(curveParameter(*ent, pt));
    const QVector<double> interior = dedupSortedOpen(std::move(raw), 0.0, totalP, pEps);
    if (interior.isEmpty()) {
        res.removed = {target};
        return res;
    }

    QVector<double> params;
    params.reserve(interior.size() + 2);
    params.append(0.0);
    for (double v : interior)
        params.append(v);
    params.append(totalP);

    auto buildSlice = [&](double s0, double s1) -> Entity {
        if (ent->type == EntityType::Line)
            return makeSubLine(*ent, s0, s1);
        if (ent->type == EntityType::Arc)
            return makeSubArc(*ent, s0, s1);
        return extractSubSegments(*ent, s0, s1);
    };

    int chosen = 0;
    double bestDist = std::numeric_limits<double>::infinity();
    const int numIntervals = int(params.size()) - 1;
    for (int i = 0; i < numIntervals; ++i) {
        const Entity slice = buildSlice(params[i], params[i + 1]);
        const double d = slice.distanceTo(pickMm);
        if (d < bestDist) {
            bestDist = d;
            chosen = i;
        }
    }

    if (chosen == 0) {
        Entity kept = buildSlice(params[1], totalP);
        kept.id = target;
        res.modified = {kept};
        return res;
    }
    if (chosen == numIntervals - 1) {
        Entity kept = buildSlice(0.0, params[chosen]);
        kept.id = target;
        res.modified = {kept};
        return res;
    }

    Entity left = buildSlice(0.0, params[chosen]);
    Entity right = buildSlice(params[chosen + 1], totalP);
    left.id = doc.allocateEntityId();
    right.id = doc.allocateEntityId();
    res.removed = {target};
    res.added = {PlacedEntity{srcLayerId, left}, PlacedEntity{srcLayerId, right}};
    return res;
}

EditResult extend(const Document &doc, EntityId target, QPointF pickMm)
{
    const Entity *ent = doc.entity(target);
    if (!ent || !ent->isValid())
        return fail(QStringLiteral("Entity not found"));
    if (!doc.isEditable(target))
        return fail(QStringLiteral("Entity is on a locked or hidden layer"));

    if (ent->type == EntityType::Polyline && ent->closed)
        return fail(QStringLiteral("Cannot extend a closed polyline"));
    if (ent->type != EntityType::Line && ent->type != EntityType::Arc && ent->type != EntityType::Polyline)
        return fail(QStringLiteral("Entity type cannot be extended"));

    auto dropConflictingConstraints = [&](int movedHandle) {
        QVector<ConstraintId> out;
        for (const Constraint &c : doc.constraints()) {
            if (!c.references(target))
                continue;
            if (c.type == ConstraintType::Length || c.type == ConstraintType::Fixed) {
                out.append(c.id);
                continue;
            }
            for (const EntityRef &r : c.refs) {
                if (r.entity == target && r.handle == movedHandle) {
                    out.append(c.id);
                    break;
                }
            }
        }
        return out;
    };

    if (ent->type == EntityType::Line || ent->type == EntityType::Polyline) {
        const bool isLine = (ent->type == EntityType::Line);
        const QPointF pStart = ent->pts.first();
        const QPointF pEnd = ent->pts.last();
        const bool extendStart = (geom::distance(pickMm, pStart) < geom::distance(pickMm, pEnd));

        const QPointF segFrom = extendStart ? ent->pts[1] : ent->pts[ent->pts.size() - 2];
        const QPointF movingPt = extendStart ? pStart : pEnd;
        const QPointF segVec = movingPt - segFrom;
        const double segLen = std::hypot(segVec.x(), segVec.y());
        if (segLen < 1e-12)
            return fail(QStringLiteral("Degenerate segment cannot be extended"));
        const QPointF dir = segVec / segLen;

        const Entity probe = Entity::makeLine(segFrom, movingPt);
        double bestDist = std::numeric_limits<double>::infinity();
        QPointF bestHit;
        bool found = false;

        for (const Layer &layer : doc.layers()) {
            if (!layer.visible)
                continue;
            for (const Entity &other : layer.entities) {
                if (other.id == target || !other.isValid() || !other.isCurve())
                    continue;
                for (const QPointF &hit : intersectExtended(probe, other)) {
                    if (other.distanceTo(hit) > 1e-5)
                        continue;
                    const QPointF delta = hit - movingPt;
                    const double forward = delta.x() * dir.x() + delta.y() * dir.y();
                    if (forward > 1e-5 && forward < bestDist) {
                        bestDist = forward;
                        bestHit = hit;
                        found = true;
                    }
                }
            }
        }

        if (!found)
            return fail(QStringLiteral("No boundary curve found along continuation"));

        Entity updated = *ent;
        const int movedHandle = extendStart ? 0 : int(updated.pts.size()) - 1;
        updated.pts[movedHandle] = bestHit;
        EditResult res;
        res.removedConstraints = dropConflictingConstraints(isLine ? movedHandle : movedHandle);
        res.modified = {updated};
        return res;
    }

    // EntityType::Arc
    const double absSpan = std::abs(ent->spanDeg);
    if (absSpan >= 360.0 - 1e-4)
        return fail(QStringLiteral("Arc already spans a full circle"));

    const QPointF pStart = ent->handlePos(1);
    const QPointF pEnd = ent->handlePos(2);
    const bool extendStart = (geom::distance(pickMm, pStart) < geom::distance(pickMm, pEnd));
    const double sign = (ent->spanDeg >= 0.0) ? 1.0 : -1.0;
    const double endDeg = ent->startDeg + ent->spanDeg;
    const double maxExtraDeg = 360.0 - absSpan;
    const double degMin = std::min(1e-4, geom::radToDeg(1e-5 / std::max(1e-6, ent->radius)));

    double bestExtra = std::numeric_limits<double>::infinity();
    bool found = false;

    const double r = ent->radius;
    const QRectF circBox(ent->pts[0].x() - r - 1e-3, ent->pts[0].y() - r - 1e-3, 2.0 * r + 2e-3, 2.0 * r + 2e-3);
    for (quint64 otherId : doc.index().query(circBox)) {
        if (otherId == target)
            continue;
        const Layer *ol = doc.layerOf(otherId);
        if (!ol || !ol->visible)
            continue;
        const Entity *other = doc.entity(otherId);
        if (!other || !other->isValid() || !other->isCurve())
            continue;
        for (const QPointF &hit : intersectExtended(*ent, *other)) {
            if (other->distanceTo(hit) > 1e-5)
                continue;
            const double ang = geom::angleDeg(ent->pts[0], hit);
            double extra = 0.0;
            if (extendStart) {
                extra = (sign > 0.0) ? geom::normalizeDeg(ent->startDeg - ang)
                                     : geom::normalizeDeg(ang - ent->startDeg);
            } else {
                extra = (sign > 0.0) ? geom::normalizeDeg(ang - endDeg)
                                     : geom::normalizeDeg(endDeg - ang);
            }
            if (extra > degMin && extra < maxExtraDeg - degMin && extra < bestExtra) {
                bestExtra = extra;
                found = true;
            }
        }
    }

    if (!found)
        return fail(QStringLiteral("No boundary curve found along arc continuation"));

    Entity updated = *ent;
    if (extendStart) {
        updated.startDeg = geom::normalizeDeg(ent->startDeg - sign * bestExtra);
        updated.spanDeg = ent->spanDeg + sign * bestExtra;
    } else {
        updated.spanDeg = ent->spanDeg + sign * bestExtra;
    }

    EditResult res;
    res.removedConstraints = dropConflictingConstraints(extendStart ? 1 : 2);
    res.modified = {updated};
    return res;
}

EditResult offset(const Document &doc, EntityId target, double distanceMm, QPointF sideMm)
{
    if (!(distanceMm > 1e-9) || !std::isfinite(distanceMm))
        return fail(QStringLiteral("Offset distance must be positive"));

    const Entity *ent = doc.entity(target);
    if (!ent || !ent->isValid())
        return fail(QStringLiteral("Entity not found"));
    if (!doc.isEditable(target))
        return fail(QStringLiteral("Entity is on a locked or hidden layer"));

    const Layer *srcLayer = doc.layerOf(target);
    const LayerId srcLayerId = srcLayer ? srcLayer->id : 0;

    switch (ent->type) {
    case EntityType::Line: {
        const QPointF d = ent->pts[1] - ent->pts[0];
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-12)
            return fail(QStringLiteral("Cannot offset a zero-length line"));
        const QPointF n(-d.y() / len, d.x() / len);
        const QPointF rel = sideMm - ent->pts[0];
        const double side = (rel.x() * n.x() + rel.y() * n.y() < 0.0) ? -1.0 : 1.0;
        const QPointF shift = n * (side * distanceMm);
        Entity copy = Entity::makeLine(ent->pts[0] + shift, ent->pts[1] + shift);
        copy.construction = ent->construction;
        copy.id = doc.allocateEntityId();
        EditResult res;
        res.added = {PlacedEntity{srcLayerId, copy}};
        return res;
    }
    case EntityType::Circle:
    case EntityType::Arc: {
        const double distToCenter = geom::distance(sideMm, ent->pts[0]);
        const double newRadius = (distToCenter >= ent->radius) ? (ent->radius + distanceMm)
                                                               : (ent->radius - distanceMm);
        if (newRadius <= 1e-9)
            return fail(QStringLiteral("Offset radius must remain positive"));
        Entity copy = (ent->type == EntityType::Circle)
            ? Entity::makeCircle(ent->pts[0], newRadius)
            : Entity::makeArc(ent->pts[0], newRadius, ent->startDeg, ent->spanDeg);
        copy.construction = ent->construction;
        copy.id = doc.allocateEntityId();
        EditResult res;
        res.added = {PlacedEntity{srcLayerId, copy}};
        return res;
    }
    case EntityType::Polyline: {
        QVector<QPointF> pts;
        pts.reserve(ent->pts.size());
        for (const QPointF &p : ent->pts) {
            if (pts.isEmpty() || geom::distance(pts.last(), p) > 1e-9)
                pts.append(p);
        }
        const bool closed = ent->closed;
        if (closed && pts.size() >= 2 && geom::distance(pts.first(), pts.last()) <= 1e-9)
            pts.removeLast();

        const int n = int(pts.size());
        if ((!closed && n < 2) || (closed && n < 3))
            return fail(QStringLiteral("Polyline has too few distinct vertices to offset"));

        const int segCount = closed ? n : (n - 1);
        QVector<QPointF> normals(segCount);
        for (int i = 0; i < segCount; ++i) {
            const QPointF d = pts[(i + 1) % n] - pts[i];
            const double len = std::hypot(d.x(), d.y());
            if (len < 1e-12)
                return fail(QStringLiteral("Degenerate polyline segment"));
            normals[i] = QPointF(-d.y() / len, d.x() / len);
        }

        double sideSign = 1.0;
        if (closed) {
            const double sArea = geom::signedArea(pts);
            if (std::abs(sArea) < 1e-12)
                return fail(QStringLiteral("Degenerate closed polyline"));
            const double outwardSign = (sArea >= 0.0) ? -1.0 : 1.0;
            const bool inside = QPolygonF(pts).containsPoint(sideMm, Qt::OddEvenFill);
            sideSign = inside ? -outwardSign : outwardSign;
        } else {
            int bestSeg = 0;
            double bestT = 0.0;
            double bestD = std::numeric_limits<double>::infinity();
            for (int i = 0; i < segCount; ++i) {
                const double t = std::clamp(geom::projectParam(sideMm, pts[i], pts[i + 1]), 0.0, 1.0);
                const QPointF q = pts[i] + (pts[i + 1] - pts[i]) * t;
                const double d = geom::distance(sideMm, q);
                if (d < bestD) {
                    bestD = d;
                    bestSeg = i;
                    bestT = t;
                }
            }
            QPointF refNormal = normals[bestSeg];
            if (bestT <= 1e-6 && bestSeg > 0)
                refNormal = normals[bestSeg - 1] + normals[bestSeg];
            else if (bestT >= 1.0 - 1e-6 && bestSeg + 1 < segCount)
                refNormal = normals[bestSeg] + normals[bestSeg + 1];
            if (std::hypot(refNormal.x(), refNormal.y()) < 1e-9)
                refNormal = normals[bestSeg];
            const QPointF q = pts[bestSeg] + (pts[bestSeg + 1] - pts[bestSeg]) * bestT;
            const QPointF rel = sideMm - q;
            sideSign = (rel.x() * refNormal.x() + rel.y() * refNormal.y() < 0.0) ? -1.0 : 1.0;
        }

        auto miterJoin = [&](QPointF vtx, QPointF nPrev, QPointF nNext, QVector<QPointF> &outPts) {
            const QPointF mPrev = nPrev * sideSign;
            const QPointF mNext = nNext * sideSign;
            const double denom = 1.0 + (mPrev.x() * mNext.x() + mPrev.y() * mNext.y());
            if (denom < 1e-3) {
                // Near-180 degree reversal: bevel instead of an unbounded spike.
                outPts.append(vtx + mPrev * distanceMm);
                outPts.append(vtx + mNext * distanceMm);
                return;
            }
            outPts.append(vtx + (mPrev + mNext) * (distanceMm / denom));
        };

        QVector<QPointF> outPts;
        outPts.reserve(n + 2);
        if (!closed) {
            outPts.append(pts.first() + normals.first() * (sideSign * distanceMm));
            for (int i = 1; i < n - 1; ++i)
                miterJoin(pts[i], normals[i - 1], normals[i], outPts);
            outPts.append(pts.last() + normals.last() * (sideSign * distanceMm));
        } else {
            for (int i = 0; i < n; ++i)
                miterJoin(pts[i], normals[(i + n - 1) % n], normals[i], outPts);

            const double origArea = geom::signedArea(pts);
            const double newArea = geom::signedArea(outPts);
            if (std::abs(newArea) < 1e-9 || origArea * newArea <= 0.0)
                return fail(QStringLiteral("Offset distance collapses the closed polyline"));
            if (int(outPts.size()) == n) {
                bool anyForwardEdge = false;
                for (int i = 0; i < n; ++i) {
                    const QPointF e0 = pts[(i + 1) % n] - pts[i];
                    const QPointF e1 = outPts[(i + 1) % n] - outPts[i];
                    if (e0.x() * e1.x() + e0.y() * e1.y() > 1e-9) {
                        anyForwardEdge = true;
                        break;
                    }
                }
                if (!anyForwardEdge)
                    return fail(QStringLiteral("Offset distance inverts the closed polyline"));
            }
        }

        Entity copy = Entity::makePolyline(outPts, closed);
        copy.construction = ent->construction;
        copy.id = doc.allocateEntityId();
        EditResult res;
        res.added = {PlacedEntity{srcLayerId, copy}};
        return res;
    }
    default:
        return fail(QStringLiteral("Entity type does not support offset"));
    }
}

EditResult fillet(const Document &doc, EntityId a, EntityId b, double radiusMm, QPointF pickA, QPointF pickB)
{
    if (a == b)
        return fail(QStringLiteral("Select two distinct lines to fillet"));
    if (!(radiusMm > 1e-9) || !std::isfinite(radiusMm))
        return fail(QStringLiteral("Fillet radius must be positive"));

    const Entity *entA = doc.entity(a);
    const Entity *entB = doc.entity(b);
    if (!entA || !entB || !entA->isValid() || !entB->isValid())
        return fail(QStringLiteral("Line entity not found"));
    if (entA->type != EntityType::Line || entB->type != EntityType::Line)
        return fail(QStringLiteral("Fillet requires two line entities"));
    if (!doc.isEditable(a) || !doc.isEditable(b))
        return fail(QStringLiteral("Lines must be on visible, unlocked layers"));

    QPointF corner;
    if (!geom::lineLineIntersection(entA->pts[0], entA->pts[1], entB->pts[0], entB->pts[1], &corner))
        return fail(QStringLiteral("Cannot fillet parallel lines"));

    auto rayFromCorner = [&](const Entity &line, QPointF pick, QPointF *unitDir) -> bool {
        const QPointF foot = line.pts[0] + (line.pts[1] - line.pts[0]) * geom::projectParam(pick, line.pts[0], line.pts[1]);
        QPointF v = foot - corner;
        double len = std::hypot(v.x(), v.y());
        if (len < 1e-9) {
            v = (line.pts[0] + line.pts[1]) * 0.5 - corner;
            len = std::hypot(v.x(), v.y());
        }
        if (len < 1e-9)
            return false;
        *unitDir = v / len;
        return true;
    };

    QPointF uA, uB;
    if (!rayFromCorner(*entA, pickA, &uA) || !rayFromCorner(*entB, pickB, &uB))
        return fail(QStringLiteral("Ambiguous pick point at corner"));

    const double cosTheta = std::clamp(uA.x() * uB.x() + uA.y() * uB.y(), -1.0, 1.0);
    const double halfAngle = 0.5 * std::acos(cosTheta);
    if (halfAngle <= 1e-7 || halfAngle >= 0.5 * geom::kPi - 1e-7)
        return fail(QStringLiteral("Lines are nearly collinear or parallel"));

    const double tanDist = radiusMm / std::tan(halfAngle);
    const double centerDist = radiusMm / std::sin(halfAngle);
    QPointF bisector = uA + uB;
    const double bisLen = std::hypot(bisector.x(), bisector.y());
    if (bisLen < 1e-9)
        return fail(QStringLiteral("Lines are nearly collinear"));
    bisector /= bisLen;

    const QPointF tanA = corner + uA * tanDist;
    const QPointF tanB = corner + uB * tanDist;
    const QPointF center = corner + bisector * centerDist;

    auto trimLineToTangent = [&](const Entity &line, QPointF u, QPointF tanPt, Entity *outLine, int *trimHandle) -> bool {
        const QPointF d0 = line.pts[0] - corner;
        const QPointF d1 = line.pts[1] - corner;
        const double s0 = d0.x() * u.x() + d0.y() * u.y();
        const double s1 = d1.x() * u.x() + d1.y() * u.y();
        const double sKeep = std::max(s0, s1);
        if (sKeep <= tanDist + 1e-6)
            return false;
        *outLine = line;
        *trimHandle = (s0 <= s1) ? 0 : 1;
        outLine->pts[*trimHandle] = tanPt;
        return true;
    };

    Entity modA, modB;
    int handleA = 0, handleB = 0;
    if (!trimLineToTangent(*entA, uA, tanA, &modA, &handleA)
        || !trimLineToTangent(*entB, uB, tanB, &modB, &handleB)) {
        return fail(QStringLiteral("Fillet radius is too large for the selected lines"));
    }

    const double a0 = geom::angleDeg(center, tanA);
    const double a1 = geom::angleDeg(center, tanB);
    const double cwSpan = geom::normalizeDeg(a1 - a0);
    const double spanDeg = (cwSpan <= 180.0) ? cwSpan : (cwSpan - 360.0);

    const Layer *layerA = doc.layerOf(a);
    const LayerId srcLayerId = layerA ? layerA->id : 0;

    Entity arc = Entity::makeArc(center, radiusMm, a0, spanDeg);
    arc.construction = entA->construction && entB->construction;
    arc.id = doc.allocateEntityId();

    EditResult res;
    res.modified = {modA, modB};
    res.added = {PlacedEntity{srcLayerId, arc}};

    // Drop existing point constraints on the trimmed corner handles and fixed-length constraints on modified lines.
    const EntityRef trimmedRefA{a, handleA};
    const EntityRef trimmedRefB{b, handleB};
    for (const Constraint &c : doc.constraints()) {
        bool drop = false;
        if ((c.type == ConstraintType::Length || c.type == ConstraintType::Fixed)
            && (c.references(a) || c.references(b))) {
            drop = true;
        } else {
            for (const EntityRef &r : c.refs) {
                if (r == trimmedRefA || r == trimmedRefB) {
                    drop = true;
                    break;
                }
            }
        }
        if (drop)
            res.removedConstraints.append(c.id);
    }

    auto makeConstraint = [&](ConstraintType type, QVector<EntityRef> refs) {
        Constraint c;
        c.id = doc.allocateConstraintId();
        c.type = type;
        c.refs = std::move(refs);
        return c;
    };

    res.addedConstraints.append(makeConstraint(ConstraintType::Coincident, {EntityRef{a, handleA}, EntityRef{arc.id, 1}}));
    res.addedConstraints.append(makeConstraint(ConstraintType::Coincident, {EntityRef{b, handleB}, EntityRef{arc.id, 2}}));
    res.addedConstraints.append(makeConstraint(ConstraintType::Tangent, {EntityRef{a, -1}, EntityRef{arc.id, -1}}));
    res.addedConstraints.append(makeConstraint(ConstraintType::Tangent, {EntityRef{b, -1}, EntityRef{arc.id, -1}}));

    return res;
}

EditResult mirror(const Document &doc, const QVector<EntityId> &ids, QPointF axisA, QPointF axisB)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("No entities selected to mirror"));
    if (!std::isfinite(axisA.x()) || !std::isfinite(axisA.y())
        || !std::isfinite(axisB.x()) || !std::isfinite(axisB.y())
        || geom::distance(axisA, axisB) < 1e-9) {
        return fail(QStringLiteral("Mirror axis points must be distinct"));
    }

    EditResult res;
    QSet<EntityId> seen;
    for (EntityId id : ids) {
        if (seen.contains(id))
            continue;
        seen.insert(id);
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid())
            return fail(QStringLiteral("Entity not found"));
        if (!doc.isEditable(id))
            return fail(QStringLiteral("Entity is on a locked or hidden layer"));
        const Layer *srcLayer = doc.layerOf(id);
        const LayerId srcLayerId = srcLayer ? srcLayer->id : 0;

        Entity copy = reflectEntity(*ent, axisA, axisB);
        copy.construction = ent->construction;
        copy.id = doc.allocateEntityId();
        res.added.append(PlacedEntity{srcLayerId, copy});
    }

    if (res.added.isEmpty())
        return fail(QStringLiteral("No valid entities to mirror"));
    return res;
}

EditResult linearPattern(const Document &doc, const QVector<EntityId> &ids, QPointF step, int count)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("No entities selected for linear pattern"));
    if (count < 2 || count > 10000)
        return fail(QStringLiteral("Pattern count must be at least 2"));
    if (!std::isfinite(step.x()) || !std::isfinite(step.y()) || std::hypot(step.x(), step.y()) < 1e-9)
        return fail(QStringLiteral("Pattern step must be non-zero"));

    struct SourceItem {
        LayerId layerId;
        const Entity *entity;
    };
    QVector<SourceItem> sources;
    QSet<EntityId> seen;
    for (EntityId id : ids) {
        if (seen.contains(id))
            continue;
        seen.insert(id);
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid())
            return fail(QStringLiteral("Entity not found"));
        if (!doc.isEditable(id))
            return fail(QStringLiteral("Entity is on a locked or hidden layer"));
        const Layer *srcLayer = doc.layerOf(id);
        sources.append({srcLayer ? srcLayer->id : 0, ent});
    }
    if (sources.isEmpty())
        return fail(QStringLiteral("No valid entities for linear pattern"));

    EditResult res;
    res.added.reserve(sources.size() * (count - 1));
    for (int k = 1; k < count; ++k) {
        const QPointF delta = step * double(k);
        for (const SourceItem &src : sources) {
            Entity copy = *src.entity;
            copy.translate(delta);
            copy.construction = src.entity->construction;
            copy.id = doc.allocateEntityId();
            res.added.append(PlacedEntity{src.layerId, copy});
        }
    }
    return res;
}

EditResult circularPattern(const Document &doc, const QVector<EntityId> &ids, QPointF center, int count,
                           double totalAngleDeg)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("No entities selected for circular pattern"));
    if (count < 2 || count > 10000)
        return fail(QStringLiteral("Pattern count must be at least 2"));
    if (!std::isfinite(center.x()) || !std::isfinite(center.y())
        || !std::isfinite(totalAngleDeg) || std::abs(totalAngleDeg) < 1e-9) {
        return fail(QStringLiteral("Total pattern angle must be non-zero"));
    }

    struct SourceItem {
        LayerId layerId;
        const Entity *entity;
    };
    QVector<SourceItem> sources;
    QSet<EntityId> seen;
    for (EntityId id : ids) {
        if (seen.contains(id))
            continue;
        seen.insert(id);
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid())
            return fail(QStringLiteral("Entity not found"));
        if (!doc.isEditable(id))
            return fail(QStringLiteral("Entity is on a locked or hidden layer"));
        const Layer *srcLayer = doc.layerOf(id);
        sources.append({srcLayer ? srcLayer->id : 0, ent});
    }
    if (sources.isEmpty())
        return fail(QStringLiteral("No valid entities for circular pattern"));

    const bool fullCircle = (std::abs(std::abs(totalAngleDeg) - 360.0) <= 1e-6);
    const double stepDeg = fullCircle ? (totalAngleDeg / double(count))
                                      : (totalAngleDeg / double(count - 1));

    EditResult res;
    res.added.reserve(sources.size() * (count - 1));
    for (int k = 1; k < count; ++k) {
        const double deg = stepDeg * double(k);
        for (const SourceItem &src : sources) {
            Entity copy = rotateEntity(*src.entity, center, deg);
            copy.construction = src.entity->construction;
            copy.id = doc.allocateEntityId();
            res.added.append(PlacedEntity{src.layerId, copy});
        }
    }
    return res;
}

EditResult chamfer(const Document &doc, EntityId a, EntityId b, double distAMm, double distBMm, QPointF pickA,
                   QPointF pickB)
{
    if (a == b)
        return fail(QStringLiteral("Select two distinct lines to chamfer"));
    if (!(distAMm > 1e-9) || !(distBMm > 1e-9) || !std::isfinite(distAMm) || !std::isfinite(distBMm))
        return fail(QStringLiteral("Chamfer distance must be positive"));

    const Entity *entA = doc.entity(a);
    const Entity *entB = doc.entity(b);
    if (!entA || !entB || !entA->isValid() || !entB->isValid())
        return fail(QStringLiteral("Line entity not found"));
    if (entA->type != EntityType::Line || entB->type != EntityType::Line)
        return fail(QStringLiteral("Chamfer requires two line entities"));
    if (!doc.isEditable(a) || !doc.isEditable(b))
        return fail(QStringLiteral("Lines must be on visible, unlocked layers"));

    QPointF corner;
    if (!geom::lineLineIntersection(entA->pts[0], entA->pts[1], entB->pts[0], entB->pts[1], &corner))
        return fail(QStringLiteral("Cannot chamfer parallel lines"));

    auto rayFromCorner = [&](const Entity &line, QPointF pick, QPointF *unitDir) -> bool {
        const QPointF foot =
            line.pts[0] + (line.pts[1] - line.pts[0]) * geom::projectParam(pick, line.pts[0], line.pts[1]);
        QPointF v = foot - corner;
        double len = std::hypot(v.x(), v.y());
        if (len < 1e-9) {
            v = (line.pts[0] + line.pts[1]) * 0.5 - corner;
            len = std::hypot(v.x(), v.y());
        }
        if (len < 1e-9)
            return false;
        *unitDir = v / len;
        return true;
    };

    QPointF uA, uB;
    if (!rayFromCorner(*entA, pickA, &uA) || !rayFromCorner(*entB, pickB, &uB))
        return fail(QStringLiteral("Ambiguous pick point at corner"));

    const double cosTheta = std::clamp(uA.x() * uB.x() + uA.y() * uB.y(), -1.0, 1.0);
    if (std::abs(cosTheta) >= 1.0 - 1e-8)
        return fail(QStringLiteral("Lines are collinear"));

    const QPointF ptA = corner + uA * distAMm;
    const QPointF ptB = corner + uB * distBMm;

    auto trimLineToPt = [&](const Entity &line, QPointF u, double dReq, QPointF cutPt, Entity *outLine,
                            int *trimHandle) -> bool {
        const QPointF d0 = line.pts[0] - corner;
        const QPointF d1 = line.pts[1] - corner;
        const double s0 = d0.x() * u.x() + d0.y() * u.y();
        const double s1 = d1.x() * u.x() + d1.y() * u.y();
        if (std::max(s0, s1) <= dReq + 1e-6)
            return false;
        *outLine = line;
        *trimHandle = (s0 <= s1) ? 0 : 1;
        outLine->pts[*trimHandle] = cutPt;
        return true;
    };

    Entity modA, modB;
    int handleA = 0, handleB = 0;
    if (!trimLineToPt(*entA, uA, distAMm, ptA, &modA, &handleA)
        || !trimLineToPt(*entB, uB, distBMm, ptB, &modB, &handleB)) {
        return fail(QStringLiteral("Chamfer distance is too large for the selected lines"));
    }

    const Layer *layerA = doc.layerOf(a);
    const LayerId srcLayerId = layerA ? layerA->id : 0;

    Entity bevel = Entity::makeLine(ptA, ptB);
    bevel.construction = entA->construction && entB->construction;
    bevel.id = doc.allocateEntityId();

    EditResult res;
    res.modified = {modA, modB};
    res.added = {PlacedEntity{srcLayerId, bevel}};

    const EntityRef trimmedRefA{a, handleA};
    const EntityRef trimmedRefB{b, handleB};
    for (const Constraint &c : doc.constraints()) {
        bool drop = false;
        if ((c.type == ConstraintType::Length || c.type == ConstraintType::Fixed)
            && (c.references(a) || c.references(b))) {
            drop = true;
        } else {
            for (const EntityRef &r : c.refs) {
                if (r == trimmedRefA || r == trimmedRefB) {
                    drop = true;
                    break;
                }
            }
        }
        if (drop)
            res.removedConstraints.append(c.id);
    }

    Constraint c1;
    c1.id = doc.allocateConstraintId();
    c1.type = ConstraintType::Coincident;
    c1.refs = {EntityRef{a, handleA}, EntityRef{bevel.id, 0}};

    Constraint c2;
    c2.id = doc.allocateConstraintId();
    c2.type = ConstraintType::Coincident;
    c2.refs = {EntityRef{b, handleB}, EntityRef{bevel.id, 1}};

    res.addedConstraints = {c1, c2};
    return res;
}

EditResult split(const Document &doc, EntityId target, QPointF splitMm)
{
    const Entity *ent = doc.entity(target);
    if (!ent || !ent->isValid())
        return fail(QStringLiteral("Curve not found"));
    if (!doc.isEditable(target))
        return fail(QStringLiteral("Entity is on a locked or hidden layer"));
    if (!ent->isCurve())
        return fail(QStringLiteral("Only curves can be split"));

    const Layer *srcLayer = doc.layerOf(target);
    const LayerId srcLayerId = srcLayer ? srcLayer->id : 0;
    const QPointF pt = ent->nearestPoint(splitMm);

    EditResult res;
    auto dropSizingConstraints = [&]() {
        for (const Constraint &c : doc.constraints()) {
            if (c.references(target))
                res.removedConstraints.append(c.id);
        }
    };

    switch (ent->type) {
    case EntityType::Line: {
        const double total = ent->length();
        const double s = curveParameter(*ent, pt);
        if (s <= 1e-4 || s >= total - 1e-4)
            return fail(QStringLiteral("Pick an interior point on the line to split"));
        Entity first = makeSubLine(*ent, 0.0, s);
        first.id = ent->id;
        Entity second = makeSubLine(*ent, s, total);
        second.id = doc.allocateEntityId();
        dropSizingConstraints();
        res.modified = {first};
        res.added = {PlacedEntity{srcLayerId, second}};
        return res;
    }
    case EntityType::Arc: {
        const double totalDeg = std::abs(ent->spanDeg);
        const double s = curveParameter(*ent, pt);
        if (s <= 1e-3 || s >= totalDeg - 1e-3)
            return fail(QStringLiteral("Pick an interior point on the arc to split"));
        Entity first = makeSubArc(*ent, 0.0, s);
        first.id = ent->id;
        Entity second = makeSubArc(*ent, s, totalDeg);
        second.id = doc.allocateEntityId();
        dropSizingConstraints();
        res.modified = {first};
        res.added = {PlacedEntity{srcLayerId, second}};
        return res;
    }
    case EntityType::Circle: {
        const double a0 = geom::angleDeg(ent->pts[0], pt);
        Entity half1 = Entity::makeArc(ent->pts[0], ent->radius, a0, 180.0);
        half1.construction = ent->construction;
        half1.id = doc.allocateEntityId();
        Entity half2 = Entity::makeArc(ent->pts[0], ent->radius, geom::normalizeDeg(a0 + 180.0), 180.0);
        half2.construction = ent->construction;
        half2.id = doc.allocateEntityId();
        dropSizingConstraints();
        res.removed = {ent->id};
        res.added = {PlacedEntity{srcLayerId, half1}, PlacedEntity{srcLayerId, half2}};
        return res;
    }
    case EntityType::Polyline:
    case EntityType::Stroke: {
        const double total = ent->length();
        const double s = curveParameter(*ent, pt);
        if (ent->type == EntityType::Polyline && ent->closed) {
            Entity part1 = extractSubSegments(*ent, s, total);
            Entity part2 = extractSubSegments(*ent, 0.0, s);
            QVector<QPointF> loop = part1.pts;
            for (int i = 1; i < part2.pts.size(); ++i)
                loop.append(part2.pts[i]);
            Entity opened = Entity::makePolyline(loop, false);
            opened.construction = ent->construction;
            opened.id = ent->id;
            dropSizingConstraints();
            res.modified = {opened};
            return res;
        }
        if (s <= 1e-4 || s >= total - 1e-4)
            return fail(QStringLiteral("Pick an interior point on the curve to split"));
        Entity first = extractSubSegments(*ent, 0.0, s);
        first.id = ent->id;
        Entity second = extractSubSegments(*ent, s, total);
        second.id = doc.allocateEntityId();
        dropSizingConstraints();
        res.modified = {first};
        res.added = {PlacedEntity{srcLayerId, second}};
        return res;
    }
    default:
        return fail(QStringLiteral("Cannot split this entity"));
    }
}

EditResult join(const Document &doc, const QVector<EntityId> &ids, double toleranceMm)
{
    struct ChainSeg {
        EntityId id = 0;
        LayerId layerId = 0;
        bool construction = false;
        QVector<QPointF> pts;
        bool used = false;
    };

    QVector<ChainSeg> segs;
    QSet<EntityId> seen;
    for (EntityId id : ids) {
        if (seen.contains(id))
            continue;
        seen.insert(id);
        const Entity *e = doc.entity(id);
        if (!e || !e->isValid() || !doc.isEditable(id))
            continue;
        if (e->type != EntityType::Line && e->type != EntityType::Arc
            && !(e->type == EntityType::Polyline && !e->closed)) {
            continue;
        }
        const QVector<QPointF> poly = e->polyline(2.5);
        if (poly.size() < 2)
            continue;
        const Layer *l = doc.layerOf(id);
        segs.append({id, l ? l->id : 0, e->construction, poly, false});
    }

    if (segs.size() < 2)
        return fail(QStringLiteral("Select at least 2 connected lines, arcs, or open polylines to join"));

    const double tol = std::max(1e-4, toleranceMm);
    EditResult res;
    int mergedCount = 0;

    for (int seed = 0; seed < segs.size(); ++seed) {
        if (segs[seed].used)
            continue;
        segs[seed].used = true;
        QVector<QPointF> chain = segs[seed].pts;
        QVector<EntityId> consumed = {segs[seed].id};

        bool grew = true;
        while (grew) {
            grew = false;
            for (int j = 0; j < segs.size(); ++j) {
                if (segs[j].used)
                    continue;
                const QPointF s0 = segs[j].pts.first();
                const QPointF s1 = segs[j].pts.last();
                if (geom::distance(chain.last(), s0) <= tol) {
                    for (int k = 1; k < segs[j].pts.size(); ++k)
                        chain.append(segs[j].pts[k]);
                    segs[j].used = true;
                    consumed.append(segs[j].id);
                    grew = true;
                } else if (geom::distance(chain.last(), s1) <= tol) {
                    for (int k = int(segs[j].pts.size()) - 2; k >= 0; --k)
                        chain.append(segs[j].pts[k]);
                    segs[j].used = true;
                    consumed.append(segs[j].id);
                    grew = true;
                } else if (geom::distance(chain.first(), s1) <= tol) {
                    QVector<QPointF> head = segs[j].pts;
                    head.removeLast();
                    chain = head + chain;
                    segs[j].used = true;
                    consumed.append(segs[j].id);
                    grew = true;
                } else if (geom::distance(chain.first(), s0) <= tol) {
                    QVector<QPointF> head;
                    for (int k = int(segs[j].pts.size()) - 1; k >= 1; --k)
                        head.append(segs[j].pts[k]);
                    chain = head + chain;
                    segs[j].used = true;
                    consumed.append(segs[j].id);
                    grew = true;
                }
            }
        }

        if (consumed.size() < 2)
            continue;

        mergedCount += consumed.size();
        bool closed = false;
        if (chain.size() >= 4 && geom::distance(chain.first(), chain.last()) <= tol) {
            chain.removeLast();
            closed = true;
        }
        Entity welded = Entity::makePolyline(chain, closed);
        welded.construction = segs[seed].construction;
        welded.id = doc.allocateEntityId();
        res.added.append(PlacedEntity{segs[seed].layerId, welded});
        for (EntityId cid : consumed)
            res.removed.append(cid);
    }

    if (mergedCount == 0)
        return fail(QStringLiteral("Selected endpoints do not meet within join tolerance"));
    return res;
}

EditResult rotate(const Document &doc, const QVector<EntityId> &ids, QPointF center, double angleDeg,
                  bool keepOriginals)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("Select entities to rotate"));
    if (!std::isfinite(angleDeg) || std::abs(angleDeg) < 1e-9)
        return fail(QStringLiteral("Rotation angle must be non-zero"));

    EditResult res;
    QSet<EntityId> targetSet;
    for (EntityId id : ids) {
        if (targetSet.contains(id))
            continue;
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid())
            return fail(QStringLiteral("Entity not found"));
        if (!doc.isEditable(id))
            return fail(QStringLiteral("Entity is on a locked or hidden layer"));
        targetSet.insert(id);

        Entity rot = rotateEntity(*ent, center, angleDeg);
        rot.construction = ent->construction;
        if (keepOriginals) {
            const Layer *l = doc.layerOf(id);
            rot.id = doc.allocateEntityId();
            res.added.append(PlacedEntity{l ? l->id : 0, rot});
        } else {
            rot.id = ent->id;
            res.modified.append(rot);
        }
    }

    if (!keepOriginals) {
        for (const Constraint &c : doc.constraints()) {
            bool touches = false;
            for (const EntityRef &r : c.refs) {
                if (targetSet.contains(r.entity))
                    touches = true;
            }
            if (touches
                && (c.type == ConstraintType::Horizontal || c.type == ConstraintType::Vertical
                    || c.type == ConstraintType::Fixed)) {
                res.removedConstraints.append(c.id);
            }
        }
    }
    return res;
}

EditResult scale(const Document &doc, const QVector<EntityId> &ids, QPointF origin, double factor, bool keepOriginals)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("Select entities to scale"));
    if (!std::isfinite(factor) || factor <= 1e-6 || factor > 1e6)
        return fail(QStringLiteral("Scale factor must be positive"));
    if (std::abs(factor - 1.0) < 1e-9 && !keepOriginals)
        return fail(QStringLiteral("Scale factor is already 1.0"));

    EditResult res;
    QSet<EntityId> targetSet;
    for (EntityId id : ids) {
        if (targetSet.contains(id))
            continue;
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid())
            return fail(QStringLiteral("Entity not found"));
        if (!doc.isEditable(id))
            return fail(QStringLiteral("Entity is on a locked or hidden layer"));
        targetSet.insert(id);

        Entity sc = *ent;
        for (QPointF &p : sc.pts)
            p = origin + (p - origin) * factor;
        if (sc.type == EntityType::Circle || sc.type == EntityType::Arc)
            sc.radius *= factor;
        if (sc.type == EntityType::Text)
            sc.textSizeMm = std::clamp(sc.textSizeMm * factor, 0.5, 200.0);

        if (keepOriginals) {
            const Layer *l = doc.layerOf(id);
            sc.id = doc.allocateEntityId();
            res.added.append(PlacedEntity{l ? l->id : 0, sc});
        } else {
            sc.id = ent->id;
            res.modified.append(sc);
        }
    }

    if (!keepOriginals) {
        for (const Constraint &c : doc.constraints()) {
            bool touches = false;
            for (const EntityRef &r : c.refs) {
                if (targetSet.contains(r.entity))
                    touches = true;
            }
            if (touches && (c.isDimensional() || c.type == ConstraintType::Fixed))
                res.removedConstraints.append(c.id);
        }
    }
    return res;
}

EditResult copyTranslate(const Document &doc, const QVector<EntityId> &ids, QPointF delta)
{
    if (ids.isEmpty())
        return fail(QStringLiteral("Select entities to copy"));
    if (std::hypot(delta.x(), delta.y()) < 1e-9)
        return fail(QStringLiteral("Copy displacement is zero"));

    EditResult res;
    QSet<EntityId> seen;
    for (EntityId id : ids) {
        if (seen.contains(id))
            continue;
        seen.insert(id);
        const Entity *ent = doc.entity(id);
        if (!ent || !ent->isValid() || !doc.isEditable(id))
            continue;
        const Layer *l = doc.layerOf(id);
        Entity cp = *ent;
        cp.translate(delta);
        cp.id = doc.allocateEntityId();
        res.added.append(PlacedEntity{l ? l->id : 0, cp});
    }
    if (res.added.isEmpty())
        return fail(QStringLiteral("No editable entities to copy"));
    return res;
}

} // namespace fab::modify
