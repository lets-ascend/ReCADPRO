#pragma once

#include "entity.h"

#include <QString>
#include <QVector>

#include <functional>
#include <optional>

namespace fab {

// Geometric and dimensional sketch constraints (Onshape-style).
//
// Reference conventions (see EntityRef for handle numbering):
//   Coincident         (point, point)            or (point, curve[-1])  point-on-curve
//   Horizontal         (line[-1])                or (point, point)
//   Vertical           (line[-1])                or (point, point)
//   Parallel           (line, line)
//   Perpendicular      (line, line)
//   Tangent            (line, circle|arc)        or (circle|arc, circle|arc)
//   Equal              (line, line) lengths      or (circle|arc, circle|arc) radii
//   Concentric         (circle|arc, circle|arc)  or (point, circle|arc)
//   Fixed              (entity[-1]) all params   or (point) that point
//   Distance           (point, point)            value = mm
//   PointLineDistance  (point, line[-1])         value = mm
//   Length             (line[-1])                value = mm
//   Radius             (circle|arc)              value = mm
//   Diameter           (circle|arc)              value = mm
//   Angle              (line, line)              value = degrees in [0, 180]
enum class ConstraintType {
    Coincident,
    Horizontal,
    Vertical,
    Parallel,
    Perpendicular,
    Tangent,
    Equal,
    Concentric,
    Fixed,
    Distance,
    PointLineDistance,
    Length,
    Radius,
    Diameter,
    Angle,
};

QString constraintTypeName(ConstraintType type);
bool constraintTypeFromName(const QString &name, ConstraintType *type);
bool isDimensional(ConstraintType type);

struct Constraint {
    ConstraintId id = 0;
    ConstraintType type = ConstraintType::Coincident;
    QVector<EntityRef> refs;
    double value = 0.0;     // dimensional constraints only (mm or degrees)
    QPointF labelOffsetMm;  // dimension label placement relative to its default spot

    bool isDimensional() const { return fab::isDimensional(type); }
    bool references(EntityId id) const;
    bool sameAs(const Constraint &o) const; // ignores id
};

using EntityLookup = std::function<const Entity *(EntityId)>;

// True when `refs` are valid operands for `type` (right count, kinds and
// handles). Used by the UI to enable constraint buttons for a selection.
bool constraintApplicable(ConstraintType type, const QVector<EntityRef> &refs, const EntityLookup &lookup);

// Current geometric value a dimensional constraint would hold if added now
// (mm or degrees). nullopt for non-dimensional or inapplicable constraints.
std::optional<double> measureConstraint(ConstraintType type, const QVector<EntityRef> &refs,
                                        const EntityLookup &lookup);

} // namespace fab
