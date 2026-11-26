#include "constraint.h"

namespace fab {

QString constraintTypeName(ConstraintType type)
{
    switch (type) {
    case ConstraintType::Coincident: return QStringLiteral("coincident");
    case ConstraintType::Horizontal: return QStringLiteral("horizontal");
    case ConstraintType::Vertical: return QStringLiteral("vertical");
    case ConstraintType::Parallel: return QStringLiteral("parallel");
    case ConstraintType::Perpendicular: return QStringLiteral("perpendicular");
    case ConstraintType::Tangent: return QStringLiteral("tangent");
    case ConstraintType::Equal: return QStringLiteral("equal");
    case ConstraintType::Concentric: return QStringLiteral("concentric");
    case ConstraintType::Fixed: return QStringLiteral("fixed");
    case ConstraintType::Distance: return QStringLiteral("distance");
    case ConstraintType::PointLineDistance: return QStringLiteral("pointLineDistance");
    case ConstraintType::Length: return QStringLiteral("length");
    case ConstraintType::Radius: return QStringLiteral("radius");
    case ConstraintType::Diameter: return QStringLiteral("diameter");
    case ConstraintType::Angle: return QStringLiteral("angle");
    }
    return {};
}

bool constraintTypeFromName(const QString &name, ConstraintType *type)
{
    for (int i = 0; i <= int(ConstraintType::Angle); ++i) {
        const auto t = ConstraintType(i);
        if (constraintTypeName(t) == name) {
            if (type)
                *type = t;
            return true;
        }
    }
    return false;
}

bool isDimensional(ConstraintType type)
{
    switch (type) {
    case ConstraintType::Distance:
    case ConstraintType::PointLineDistance:
    case ConstraintType::Length:
    case ConstraintType::Radius:
    case ConstraintType::Diameter:
    case ConstraintType::Angle: return true;
    default: return false;
    }
}

bool Constraint::references(EntityId id) const
{
    for (const EntityRef &r : refs) {
        if (r.entity == id)
            return true;
    }
    return false;
}

bool Constraint::sameAs(const Constraint &o) const
{
    return type == o.type && refs == o.refs && value == o.value && labelOffsetMm == o.labelOffsetMm;
}

} // namespace fab
