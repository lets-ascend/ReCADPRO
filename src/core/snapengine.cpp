#include "snapengine.h"

#include "document.h"
#include "geometry.h"
#include "intersect.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab {

namespace {

int tierOf(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint:
    case SnapKind::Center:
    case SnapKind::Intersection:
        return 1;
    case SnapKind::Midpoint:
    case SnapKind::Quadrant:
        return 2;
    case SnapKind::Perpendicular:
        return 3;
    case SnapKind::Nearest:
        return 4;
    case SnapKind::Grid:
        return 5;
    case SnapKind::None:
        break;
    }
    return 99;
}

int subRankOf(SnapKind kind)
{
    switch (kind) {
    case SnapKind::Endpoint: return 0;
    case SnapKind::Center: return 1;
    case SnapKind::Intersection: return 2;
    case SnapKind::Midpoint: return 0;
    case SnapKind::Quadrant: return 1;
    default: return 0;
    }
}

bool inArcSweepSym(double angle, double startDeg, double spanDeg)
{
    constexpr double kAngEps = 1e-6;
    if (std::abs(spanDeg) >= 360.0 - kAngEps)
        return true;
    if (geom::angleInSweep(angle, startDeg, spanDeg))
        return true;
    if (spanDeg >= 0.0)
        return geom::normalizeDeg(startDeg - angle) <= kAngEps;
    return geom::normalizeDeg(angle - startDeg) <= kAngEps;
}

} // namespace

SnapResult findSnap(const Document &doc, QPointF mm, double radiusMm, const SnapSettings &settings,
                    const std::optional<QPointF> &anchor, const QSet<EntityId> &exclude)
{
    SnapResult best;
    if (radiusMm < 0.0 || !std::isfinite(radiusMm) || !std::isfinite(mm.x()) || !std::isfinite(mm.y()))
        return best;

    int bestTier = 99;
    int bestSubRank = 99;
    double bestDist = std::numeric_limits<double>::infinity();

    auto consider = [&](QPointF pos, SnapKind kind, QVector<EntityRef> refs, double maxDist) {
        const double d = geom::distance(pos, mm);
        if (d > maxDist)
            return;
        const int tier = tierOf(kind);
        const int sub = subRankOf(kind);
        if (tier < bestTier
            || (tier == bestTier && (d < bestDist - 1e-9 || (std::abs(d - bestDist) <= 1e-9 && sub < bestSubRank)))) {
            bestTier = tier;
            bestSubRank = sub;
            bestDist = d;
            best.pos = pos;
            best.kind = kind;
            best.refs = std::move(refs);
        }
    };

    QVector<EntityId> nearbyIds = doc.entitiesNear(mm, radiusMm, true);
    std::sort(nearbyIds.begin(), nearbyIds.end());

    struct NearbyEntry {
        EntityId id = 0;
        const Entity *entity = nullptr;
    };
    QVector<NearbyEntry> nearby;
    nearby.reserve(nearbyIds.size());
    QSet<EntityId> nearbySet;
    for (EntityId id : nearbyIds) {
        if (exclude.contains(id) || nearbySet.contains(id))
            continue;
        const Entity *e = doc.entity(id);
        if (!e || !e->isValid())
            continue;
        nearbySet.insert(id);
        nearby.append({id, e});
    }

    // 1. Intrinsic snap points (Endpoint, Center, Midpoint, Quadrant).
    if (settings.endpoint || settings.center || settings.midpoint || settings.quadrant) {
        for (const NearbyEntry &ne : nearby) {
            for (const SnapPoint &sp : ne.entity->snapPoints()) {
                switch (sp.kind) {
                case SnapKind::Endpoint:
                    if (settings.endpoint)
                        consider(sp.pos, SnapKind::Endpoint, {EntityRef{ne.id, sp.handle}}, radiusMm);
                    break;
                case SnapKind::Center:
                    if (settings.center)
                        consider(sp.pos, SnapKind::Center, {EntityRef{ne.id, sp.handle}}, radiusMm);
                    break;
                case SnapKind::Midpoint:
                    if (settings.midpoint)
                        consider(sp.pos, SnapKind::Midpoint, {}, radiusMm);
                    break;
                case SnapKind::Quadrant:
                    if (settings.quadrant)
                        consider(sp.pos, SnapKind::Quadrant, {}, radiusMm);
                    break;
                default:
                    break;
                }
            }
        }

        // An Arc's curve bounding box may not enclose its centre point; scan visible arcs for Center snaps.
        if (settings.center) {
            for (const Layer &layer : doc.layers()) {
                if (!layer.visible)
                    continue;
                for (const Entity &e : layer.entities) {
                    if (e.type != EntityType::Arc || nearbySet.contains(e.id) || exclude.contains(e.id) || !e.isValid())
                        continue;
                    consider(e.pts[0], SnapKind::Center, {EntityRef{e.id, 0}}, radiusMm);
                }
            }
        }
    }

    // 2. Curve-curve intersections among nearby visible entities.
    if (settings.intersection) {
        const int n = int(nearby.size());
        for (int i = 0; i < n; ++i) {
            if (!nearby[i].entity->isCurve())
                continue;
            for (int j = i + 1; j < n; ++j) {
                if (!nearby[j].entity->isCurve())
                    continue;
                const QVector<QPointF> pts = intersect(*nearby[i].entity, *nearby[j].entity);
                for (const QPointF &pt : pts) {
                    consider(pt, SnapKind::Intersection,
                             {EntityRef{nearby[i].id, -1}, EntityRef{nearby[j].id, -1}}, radiusMm);
                }
            }
        }
    }

    // 3. Perpendicular foot from `anchor` onto nearby lines, circles and arcs.
    if (bestTier > 2 && settings.perpendicular && anchor.has_value()
        && std::isfinite(anchor->x()) && std::isfinite(anchor->y())) {
        const QPointF anc = *anchor;
        for (const NearbyEntry &ne : nearby) {
            const Entity &e = *ne.entity;
            if (e.type == EntityType::Line) {
                const double len = geom::distance(e.pts[0], e.pts[1]);
                if (len < 1e-12)
                    continue;
                const double t = geom::projectParam(anc, e.pts[0], e.pts[1]);
                if (t < -1e-7 || t > 1.0 + 1e-7)
                    continue;
                const QPointF foot = e.pts[0] + (e.pts[1] - e.pts[0]) * std::clamp(t, 0.0, 1.0);
                if (geom::distance(anc, foot) >= 1e-6)
                    consider(foot, SnapKind::Perpendicular, {EntityRef{ne.id, -1}}, radiusMm);
            } else if (e.type == EntityType::Circle || e.type == EntityType::Arc) {
                const QPointF c = e.pts[0];
                const double r = e.radius;
                const double d = geom::distance(anc, c);
                auto tryCircleFoot = [&](QPointF foot) {
                    if (geom::distance(anc, foot) < 1e-6)
                        return;
                    if (e.type == EntityType::Arc && !inArcSweepSym(geom::angleDeg(c, foot), e.startDeg, e.spanDeg))
                        return;
                    consider(foot, SnapKind::Perpendicular, {EntityRef{ne.id, -1}}, radiusMm);
                };
                if (d < 1e-9) {
                    const double dMm = geom::distance(mm, c);
                    if (dMm > 1e-9)
                        tryCircleFoot(c + (mm - c) * (r / dMm));
                } else {
                    const QPointF u = (anc - c) / d;
                    tryCircleFoot(c + u * r);
                    tryCircleFoot(c - u * r);
                }
            }
        }
    }

    // 4. Nearest point on curve.
    if (bestTier > 3 && settings.nearest) {
        for (const NearbyEntry &ne : nearby) {
            if (!ne.entity->isCurve())
                continue;
            const QPointF np = ne.entity->nearestPoint(mm);
            consider(np, SnapKind::Nearest, {EntityRef{ne.id, -1}}, radiusMm);
        }
    }

    // 5. Grid snap (falls back to max(radiusMm, gridMm * 0.6) when no object snap hit).
    if (bestTier > 4 && settings.grid && settings.gridMm > 0.0 && std::isfinite(settings.gridMm)) {
        const QPointF gp = geom::snapToGrid(mm, settings.gridMm);
        const double maxGridDist = std::max(radiusMm, settings.gridMm * 0.6);
        consider(gp, SnapKind::Grid, {}, maxGridDist);
    }

    return best;
}

} // namespace fab
