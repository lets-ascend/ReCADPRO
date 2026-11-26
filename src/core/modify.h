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

// Bevels the corner between two non-parallel lines at distances `distAMm` and
// `distBMm` from their intersection, joining the bevel segment with Coincident
// constraints.
EditResult chamfer(const Document &doc, EntityId a, EntityId b, double distAMm, double distBMm, QPointF pickA,
                   QPointF pickB);

// Splits `target` at the point on the curve nearest `splitMm` (Circles split
// into two 180-degree arcs; closed Polylines open at `splitMm`).
EditResult split(const Document &doc, EntityId target, QPointF splitMm);

// Welds connected Lines, Arcs, and open Polylines whose endpoints meet within
// `toleranceMm` into continuous Polylines (automatically closed when loops
// complete) for clean CAM toolpaths.
EditResult join(const Document &doc, const QVector<EntityId> &ids, double toleranceMm = 0.1);

// Rotates `ids` around `center` by `angleDeg` (clockwise in screen y-down;
// pass -deg for counter-clockwise display angles). Replaces in-place unless
// `keepOriginals` is true.
EditResult rotate(const Document &doc, const QVector<EntityId> &ids, QPointF center, double angleDeg,
                  bool keepOriginals = false);

// Uniformly scales `ids` around `origin` by `factor > 0`.
EditResult scale(const Document &doc, const QVector<EntityId> &ids, QPointF origin, double factor,
                 bool keepOriginals = false);

// Point-to-point precision copy of `ids` shifted by `delta`.
EditResult copyTranslate(const Document &doc, const QVector<EntityId> &ids, QPointF delta);

} // namespace fab::modify
