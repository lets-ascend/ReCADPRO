#include "constraint.h"

#include "geometry.h"

#include <algorithm>
#include <cmath>

namespace fab {

namespace {

bool isPointRef(const EntityRef &r, const Entity *e)
{
    return r.handle >= 0 && r.handle < e->handleCount();
}

bool isLineRef(const EntityRef &r, const Entity *e)
{
    return r.handle == -1 && e->type == EntityType::Line;
}

bool isCircleOrArcRef(const EntityRef &r, const Entity *e)
{
    return r.handle == -1 && (e->type == EntityType::Circle || e->type == EntityType::Arc);
}

bool isPointOnCurveRef(const EntityRef &r, const Entity *e)
{
    return r.handle == -1
        && (e->type == EntityType::Line || e->type == EntityType::Circle || e->type == EntityType::Arc);
}

} // namespace

bool constraintApplicable(ConstraintType type, const QVector<EntityRef> &refs, const EntityLookup &lookup)
{
    if (!lookup || refs.isEmpty() || refs.size() > 2)
        return false;

    const Entity *ents[2] = {nullptr, nullptr};
    for (int i = 0; i < refs.size(); ++i) {
        const EntityRef &r = refs[i];
        if (r.entity == 0)
            return false;
        const Entity *e = lookup(r.entity);
        if (!e || !e->isValid() || !e->isParametric())
            return false;
        if (r.handle < -1 || r.handle >= e->handleCount())
            return false;
        ents[i] = e;
    }

    if (refs.size() == 2 && refs[0] == refs[1])
        return false;

    const EntityRef &r0 = refs[0];
    const Entity *e0 = ents[0];

    switch (type) {
    case ConstraintType::Coincident: {
        if (refs.size() != 2)
            return false;
        const EntityRef &r1 = refs[1];
        const Entity *e1 = ents[1];
        if (isPointRef(r0, e0) && isPointRef(r1, e1))
            return true;
        if (r0.entity == r1.entity)
            return false;
        return (isPointRef(r0, e0) && isPointOnCurveRef(r1, e1))
            || (isPointOnCurveRef(r0, e0) && isPointRef(r1, e1));
    }

    case ConstraintType::Horizontal:
    case ConstraintType::Vertical:
        if (refs.size() == 1)
            return isLineRef(r0, e0);
        return isPointRef(r0, e0) && isPointRef(refs[1], ents[1]);

    case ConstraintType::Parallel:
    case ConstraintType::Perpendicular:
    case ConstraintType::Angle:
        return refs.size() == 2 && r0.entity != refs[1].entity && isLineRef(r0, e0) && isLineRef(refs[1], ents[1]);

    case ConstraintType::Tangent: {
        if (refs.size() != 2 || r0.entity == refs[1].entity)
            return false;
        const EntityRef &r1 = refs[1];
        const Entity *e1 = ents[1];
        return (isLineRef(r0, e0) && isCircleOrArcRef(r1, e1))
            || (isCircleOrArcRef(r0, e0) && isLineRef(r1, e1))
            || (isCircleOrArcRef(r0, e0) && isCircleOrArcRef(r1, e1));
    }

    case ConstraintType::Equal: {
        if (refs.size() != 2 || r0.entity == refs[1].entity)
            return false;
        const EntityRef &r1 = refs[1];
        const Entity *e1 = ents[1];
        return (isLineRef(r0, e0) && isLineRef(r1, e1))
            || (isCircleOrArcRef(r0, e0) && isCircleOrArcRef(r1, e1));
    }

    case ConstraintType::Concentric: {
        if (refs.size() != 2 || r0.entity == refs[1].entity)
            return false;
        const EntityRef &r1 = refs[1];
        const Entity *e1 = ents[1];
        return (isCircleOrArcRef(r0, e0) && isCircleOrArcRef(r1, e1))
            || (isPointRef(r0, e0) && isCircleOrArcRef(r1, e1))
            || (isCircleOrArcRef(r0, e0) && isPointRef(r1, e1));
    }

    case ConstraintType::Fixed:
        return refs.size() == 1 && (r0.handle == -1 || isPointRef(r0, e0));

    case ConstraintType::Distance:
        return refs.size() == 2 && isPointRef(r0, e0) && isPointRef(refs[1], ents[1]);

    case ConstraintType::PointLineDistance: {
        if (refs.size() != 2 || r0.entity == refs[1].entity)
            return false;
        const EntityRef &r1 = refs[1];
        const Entity *e1 = ents[1];
        return (isPointRef(r0, e0) && isLineRef(r1, e1)) || (isLineRef(r0, e0) && isPointRef(r1, e1));
    }

    case ConstraintType::Length:
        return refs.size() == 1 && isLineRef(r0, e0);

    case ConstraintType::Radius:
    case ConstraintType::Diameter:
        return refs.size() == 1 && isCircleOrArcRef(r0, e0);
    }

    return false;
}

std::optional<double> measureConstraint(ConstraintType type, const QVector<EntityRef> &refs,
                                        const EntityLookup &lookup)
{
    if (!isDimensional(type) || !constraintApplicable(type, refs, lookup))
        return std::nullopt;

    const Entity *e0 = lookup(refs[0].entity);
    const Entity *e1 = refs.size() > 1 ? lookup(refs[1].entity) : nullptr;

    switch (type) {
    case ConstraintType::Distance:
        return geom::distance(e0->handlePos(refs[0].handle), e1->handlePos(refs[1].handle));

    case ConstraintType::PointLineDistance: {
        const bool firstIsPoint = refs[0].isPoint();
        const QPointF p = firstIsPoint ? e0->handlePos(refs[0].handle) : e1->handlePos(refs[1].handle);
        const Entity *line = firstIsPoint ? e1 : e0;
        const QPointF a = line->pts[0];
        const QPointF b = line->pts[1];
        const double dx = b.x() - a.x();
        const double dy = b.y() - a.y();
        const double len = std::hypot(dx, dy);
        if (len < 1e-12)
            return std::nullopt;
        return std::abs((p.x() - a.x()) * dy - (p.y() - a.y()) * dx) / len;
    }

    case ConstraintType::Length:
        return geom::distance(e0->pts[0], e0->pts[1]);

    case ConstraintType::Radius:
        return e0->radius;

    case ConstraintType::Diameter:
        return 2.0 * e0->radius;

    case ConstraintType::Angle: {
        const QPointF d0 = e0->pts[1] - e0->pts[0];
        const QPointF d1 = e1->pts[1] - e1->pts[0];
        const double len0 = std::hypot(d0.x(), d0.y());
        const double len1 = std::hypot(d1.x(), d1.y());
        if (len0 < 1e-12 || len1 < 1e-12)
            return std::nullopt;
        const double cross = std::abs(d0.x() * d1.y() - d0.y() * d1.x());
        const double dot = d0.x() * d1.x() + d0.y() * d1.y();
        return std::clamp(geom::radToDeg(std::atan2(cross, dot)), 0.0, 180.0);
    }

    default:
        return std::nullopt;
    }
}

} // namespace fab
