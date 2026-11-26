#pragma once

#include "document.h"

#include <QVector>

// Modification tools. Each returns an EditResult for Document::applyEdit (one
// undo step). New entities/constraints get ids from doc.allocate*Id(). On
// failure, EditResult::error explains why (shown to the user).
namespace fab::modify {

// Removes the portion of `target` around `pick` bounded by the nearest
// intersections with other visible curves (splitting it when the portion is
// interior). Without intersections the whole entity is deleted. Constraints
// referencing the target are dropped.
EditResult trim(const Document &doc, EntityId target, QPointF pickMm);

// Extends the end of a line/arc/open polyline nearest to `pick` until it meets
// the closest other curve in that direction.
EditResult extend(const Document &doc, EntityId target, QPointF pickMm);

// Parallel copy at `distanceMm` on the side of `sideMm` (line, circle, arc,
// polyline). Circles/arcs shrink or grow; fails if the radius would vanish.
EditResult offset(const Document &doc, EntityId target, double distanceMm, QPointF sideMm);

// Rounds the corner between two lines with a tangent arc of `radiusMm`. The
// picks choose which side of each line to keep. Lines are trimmed to the
// tangent points; coincident + tangent constraints join the pieces.
EditResult fillet(const Document &doc, EntityId a, EntityId b, double radiusMm, QPointF pickA, QPointF pickB);

// Mirrored copies across the axis a->b (originals kept).
EditResult mirror(const Document &doc, const QVector<EntityId> &ids, QPointF axisA, QPointF axisB);

// `count` total instances (including the original) spaced by `step`.
EditResult linearPattern(const Document &doc, const QVector<EntityId> &ids, QPointF step, int count);

// `count` total instances around `center` spread evenly over `totalAngleDeg`
// (360 = full circle, no duplicate at the end).
EditResult circularPattern(const Document &doc, const QVector<EntityId> &ids, QPointF center, int count,
                           double totalAngleDeg);

} // namespace fab::modify
