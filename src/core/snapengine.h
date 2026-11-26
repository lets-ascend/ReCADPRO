#pragma once

#include "entity.h"

#include <QSet>
#include <QVector>

#include <optional>

namespace fab {

class Document;

struct SnapSettings {
    bool endpoint = true;
    bool midpoint = true;
    bool center = true;
    bool quadrant = true;
    bool intersection = true;
    bool perpendicular = true;
    bool nearest = false; // point-on-curve
    bool grid = false;
    double gridMm = 5.0;
};

struct SnapResult {
    QPointF pos;
    SnapKind kind = SnapKind::None;
    // What the snap locked onto, for auto-constraints:
    //   Endpoint/Center -> {entity, handle};  Intersection -> {a,-1},{b,-1}
    //   Nearest/Perpendicular -> {entity,-1};  Midpoint/Quadrant/Grid -> {}
    QVector<EntityRef> refs;
    bool isValid() const { return kind != SnapKind::None; }
};

// Finds the best snap within radiusMm of mm using the document's QuadTree.
// Priority: endpoint/center/intersection > midpoint/quadrant > perpendicular
// (needs `anchor`, the start of the segment being drawn) > nearest > grid.
// Entities on hidden layers and ids in `exclude` are ignored.
SnapResult findSnap(const Document &doc, QPointF mm, double radiusMm, const SnapSettings &settings,
                    const std::optional<QPointF> &anchor = std::nullopt, const QSet<EntityId> &exclude = {});

} // namespace fab
