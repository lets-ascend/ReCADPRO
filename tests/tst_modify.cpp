#include "document.h"
#include "geometry.h"
#include "modify.h"

#include <QTest>
#include <QUndoStack>

#include <cmath>

using namespace fab;

namespace {

struct DocSnapshot {
    QVector<QVector<Entity>> layers;
    QVector<Constraint> constraints;
};

DocSnapshot capture(const Document &doc)
{
    DocSnapshot s;
    for (const Layer &l : doc.layers())
        s.layers.append(l.entities);
    s.constraints = doc.constraints();
    return s;
}

bool matchesSnapshot(const Document &doc, const DocSnapshot &s)
{
    if (doc.layerCount() != s.layers.size() || doc.constraints().size() != s.constraints.size())
        return false;
    for (int i = 0; i < s.layers.size(); ++i) {
        const auto &ents = doc.layer(i).entities;
        if (ents.size() != s.layers[i].size())
            return false;
        for (int j = 0; j < ents.size(); ++j) {
            if (ents[j].id != s.layers[i][j].id || !ents[j].sameAs(s.layers[i][j]))
                return false;
        }
    }
    for (int i = 0; i < s.constraints.size(); ++i) {
        if (doc.constraints()[i].id != s.constraints[i].id || !doc.constraints()[i].sameAs(s.constraints[i]))
            return false;
    }
    return true;
}

} // namespace

class TstModify : public QObject
{
    Q_OBJECT
private slots:
    void trimLineUncutEndAndInteriorSplit()
    {
        Document doc;
        doc.setActiveLayerIndex(2); // Bend / Fold layer
        Entity line = Entity::makeLine({0, 10}, {30, 10});
        line.construction = true;
        doc.addEntities({line});
        const EntityId lineId = doc.allEntityIds().first();

        Constraint hc;
        hc.type = ConstraintType::Horizontal;
        hc.refs = {EntityRef{lineId, -1}};
        QVERIFY(doc.addConstraint(hc) != 0);

        // 1. Uncut line: whole entity and referencing constraint removed; undo restores both.
        const DocSnapshot snapUncut = capture(doc);
        EditResult rUncut = modify::trim(doc, lineId, {15, 10});
        QVERIFY(rUncut.ok());
        QVERIFY(doc.applyEdit(rUncut, QStringLiteral("Trim")));
        QCOMPARE(doc.entityCount(), 0);
        QCOMPARE(doc.constraints().size(), 0);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, snapUncut));

        // 2. Add two cutters at x = 10 and x = 20 on layer 0; trim interior [10, 20] of line on layer 2.
        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makeLine({10, 0}, {10, 20}), Entity::makeLine({20, 0}, {20, 20})});
        const DocSnapshot snapBeforeSplit = capture(doc);

        EditResult rSplit = modify::trim(doc, lineId, {15, 10});
        QVERIFY(rSplit.ok());
        QVERIFY(doc.applyEdit(rSplit, QStringLiteral("Trim")));
        QCOMPARE(doc.layer(2).entities.size(), 2);
        QCOMPARE(doc.constraints().size(), 0);
        for (const Entity &piece : doc.layer(2).entities) {
            QCOMPARE(piece.type, EntityType::Line);
            QVERIFY(piece.construction);
            QVERIFY(std::abs(piece.length() - 10.0) < 1e-6);
        }
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, snapBeforeSplit));

        // 3. Trim right overhang [20, 30] -> single line [0, 20] remains on layer 2.
        EditResult rEnd = modify::trim(doc, lineId, {26, 10});
        QVERIFY(rEnd.ok());
        QVERIFY(doc.applyEdit(rEnd, QStringLiteral("Trim")));
        QCOMPARE(doc.layer(2).entities.size(), 1);
        QVERIFY(std::abs(doc.layer(2).entities[0].length() - 20.0) < 1e-6);
        QVERIFY(doc.layer(2).entities[0].construction);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, snapBeforeSplit));
    }

    void trimCircleAndArc()
    {
        Document doc;
        doc.setActiveLayerIndex(1);
        doc.addEntities({Entity::makeCircle({0, 0}, 10.0)});
        const EntityId circId = doc.allEntityIds().first();

        // Line through (+x) at (10, 0) and (+y) at (0, 10): cuts circle at 0 deg and 90 deg.
        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makeLine({15, -5}, {-5, 15})});
        const DocSnapshot before = capture(doc);

        // Pick at 45 deg (7.07, 7.07): removes [0, 90] quadrant, leaving a 270 deg arc on layer 1.
        EditResult r = modify::trim(doc, circId, {7.07, 7.07});
        QVERIFY(r.ok());
        QVERIFY(doc.applyEdit(r, QStringLiteral("Trim circle")));
        QCOMPARE(doc.layer(1).entities.size(), 1);
        const Entity &arc = doc.layer(1).entities[0];
        QCOMPARE(arc.type, EntityType::Arc);
        QVERIFY(std::abs(arc.radius - 10.0) < 1e-6);
        QVERIFY(std::abs(std::abs(arc.spanDeg) - 270.0) < 1e-4);
        QVERIFY(!arc.hitTest({7.071, 7.071}, 0.5));
        QVERIFY(arc.hitTest({-7.071, -7.071}, 0.1));

        // Now split that 270 deg arc in its interior with y = 0 (at 180 deg) and x = 0 (at 270 deg).
        const EntityId arcId = arc.id;
        doc.addEntities({Entity::makeLine({-15, 0}, {0, 0}), Entity::makeLine({0, -15}, {0, 0})});
        EditResult rArcSplit = modify::trim(doc, arcId, {-7.07, -7.07}); // quadrant [180, 270]
        QVERIFY(rArcSplit.ok());
        QVERIFY(doc.applyEdit(rArcSplit, QStringLiteral("Trim arc")));
        QCOMPARE(doc.layer(1).entities.size(), 2);
        for (const Entity &sub : doc.layer(1).entities) {
            QCOMPARE(sub.type, EntityType::Arc);
            QVERIFY(std::abs(std::abs(sub.spanDeg) - 90.0) < 1e-4);
        }

        // Undo all the way back to Circle
        doc.undoStack()->undo();
        doc.undoStack()->undo();
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));
    }

    void trimClosedAndOpenPolylines()
    {
        Document doc;
        // Closed 20x10 rectangle cut vertically at x = 10 -> opens into a 40mm U-shaped polyline
        doc.addEntities({
            Entity::makePolyline({{0, 0}, {20, 0}, {20, 10}, {0, 10}}, true),
            Entity::makeLine({10, -5}, {10, 15}),
        });
        const EntityId rectId = doc.allEntityIds().first();
        const DocSnapshot before = capture(doc);

        EditResult r = modify::trim(doc, rectId, {20, 5}); // trim right half
        QVERIFY(r.ok());
        QVERIFY(doc.applyEdit(r, QStringLiteral("Trim polyline")));
        const Entity *trimmed = doc.entity(rectId);
        QVERIFY(trimmed != nullptr);
        QVERIFY(!trimmed->closed);
        QVERIFY(std::abs(trimmed->length() - 30.0) < 1e-5); // (10,10)->(0,10)->(0,0)->(10,0) = 10+10+10 = 30

        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));
    }

    void extendLineArcAndOpenPolyline()
    {
        Document doc;
        doc.addEntities({
            Entity::makeLine({0, 0}, {10, 0}),
            Entity::makeLine({20, -10}, {20, 10}),
            Entity::makeLine({25, -10}, {25, 10}),
            Entity::makeArc({0, 50}, 20.0, -45.0, 45.0), // ends at (20, 50); hits y = 60 at angle 30 deg
            Entity::makeLine({-30, 60}, {30, 60}),
            Entity::makePolyline({{0, -5}, {5, -5}, {12, -5}}, false),
        });
        const QVector<EntityId> ids = doc.allEntityIds();
        const EntityId lineId = ids[0];
        const EntityId arcId = ids[3];
        const EntityId polyId = ids[5];

        const DocSnapshot before = capture(doc);

        // Extend line right endpoint: hits closest boundary at x = 20 (before x = 25)
        EditResult rLine = modify::extend(doc, lineId, {9.5, 0});
        QVERIFY(rLine.ok());
        QVERIFY(doc.applyEdit(rLine, QStringLiteral("Extend line")));
        QVERIFY(geom::distance(doc.entity(lineId)->pts[1], {20, 0}) < 1e-6);

        // Extending again continues from x = 20 to the next boundary at x = 25
        EditResult rLine2 = modify::extend(doc, lineId, {19.8, 0});
        QVERIFY(rLine2.ok());
        QVERIFY(doc.applyEdit(rLine2, QStringLiteral("Extend line 2")));
        QVERIFY(geom::distance(doc.entity(lineId)->pts[1], {25, 0}) < 1e-6);

        // Extending left endpoint (-x) finds nothing -> error!
        EditResult rFail = modify::extend(doc, lineId, {0.2, 0});
        QVERIFY(!rFail.ok());
        QVERIFY(!rFail.error.isEmpty());

        // Extend arc CW end (currently at 0 deg = (20, 50)) until it hits y = 60 (angle = 30 deg -> span = 75 deg)
        EditResult rArc = modify::extend(doc, arcId, {20, 50});
        QVERIFY(rArc.ok());
        QVERIFY(doc.applyEdit(rArc, QStringLiteral("Extend arc")));
        QVERIFY(std::abs(doc.entity(arcId)->spanDeg - 75.0) < 1e-4);
        QVERIFY(std::abs(doc.entity(arcId)->handlePos(2).y() - 60.0) < 1e-5);

        // Extend open polyline end (12, -5) to closest vertical boundary at x = 20
        EditResult rPoly = modify::extend(doc, polyId, {11.8, -5});
        QVERIFY(rPoly.ok());
        QVERIFY(doc.applyEdit(rPoly, QStringLiteral("Extend polyline")));
        QVERIFY(geom::distance(doc.entity(polyId)->pts.last(), {20, -5}) < 1e-6);

        doc.undoStack()->undo();
        doc.undoStack()->undo();
        doc.undoStack()->undo();
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));
    }

    void offsetLineCircleArcAndPolylines()
    {
        Document doc;
        doc.setActiveLayerIndex(3);
        Entity srcLine = Entity::makeLine({0, 0}, {20, 0});
        srcLine.construction = true;
        doc.addEntities({
            srcLine,
            Entity::makeCircle({50, 50}, 10.0),
            Entity::makeArc({100, 50}, 10.0, 0.0, 90.0),
            Entity::makePolyline({{0, 0}, {10, 0}, {10, 10}}, false),
            Entity::makePolyline({{0, 20}, {20, 20}, {20, 30}, {0, 30}}, true), // 20x10 closed rect
        });
        const QVector<EntityId> ids = doc.allEntityIds();
        const int baseIndex = doc.undoStack()->index();
        const DocSnapshot before = capture(doc);

        // 1. Parallel line offset on +y side by 4mm
        EditResult rL = modify::offset(doc, ids[0], 4.0, {10, 8});
        QVERIFY(rL.ok());
        QVERIFY(doc.applyEdit(rL, QStringLiteral("Offset line")));
        const Entity &offLine = doc.layer(3).entities.last();
        QVERIFY(offLine.construction);
        QVERIFY(geom::distance(offLine.pts[0], {0, 4}) < 1e-6);
        QVERIFY(geom::distance(offLine.pts[1], {20, 4}) < 1e-6);

        // 2. Circle shrink (r - 3 = 7) and vanish failure (r - 10 = 0)
        EditResult rC = modify::offset(doc, ids[1], 3.0, {50, 50});
        QVERIFY(rC.ok());
        QVERIFY(doc.applyEdit(rC, QStringLiteral("Offset circle")));
        QVERIFY(std::abs(doc.layer(3).entities.last().radius - 7.0) < 1e-6);
        QVERIFY(!modify::offset(doc, ids[1], 10.0, {50, 50}).ok());
        QVERIFY(!modify::offset(doc, ids[1], 12.0, {50, 50}).ok());

        // 3. Arc grow (r + 5 = 15)
        EditResult rA = modify::offset(doc, ids[2], 5.0, {120, 70});
        QVERIFY(rA.ok());
        QVERIFY(doc.applyEdit(rA, QStringLiteral("Offset arc")));
        QVERIFY(std::abs(doc.layer(3).entities.last().radius - 15.0) < 1e-6);

        // 4. Open L-polyline outward miter offset by 2mm: (0,-2) -> (12,-2) -> (12,10)
        EditResult rOpen = modify::offset(doc, ids[3], 2.0, {5, -5});
        QVERIFY(rOpen.ok());
        QVERIFY(doc.applyEdit(rOpen, QStringLiteral("Offset open poly")));
        const Entity &offOpen = doc.layer(3).entities.last();
        QCOMPARE(offOpen.pts.size(), 3);
        QVERIFY(geom::distance(offOpen.pts[0], {0, -2}) < 1e-6);
        QVERIFY(geom::distance(offOpen.pts[1], {12, -2}) < 1e-6);
        QVERIFY(geom::distance(offOpen.pts[2], {12, 10}) < 1e-6);

        // 5. Closed 20x10 rectangle inward offset by 2mm -> 16x6 (area = 96), and collapse error at d = 5mm
        EditResult rClosedIn = modify::offset(doc, ids[4], 2.0, {10, 25});
        QVERIFY(rClosedIn.ok());
        QVERIFY(doc.applyEdit(rClosedIn, QStringLiteral("Offset closed poly")));
        const Entity &offClosed = doc.layer(3).entities.last();
        QVERIFY(offClosed.closed);
        QVERIFY(std::abs(offClosed.area() - 96.0) < 1e-5);
        QVERIFY(!modify::offset(doc, ids[4], 5.0, {10, 25}).ok());
        QVERIFY(!modify::offset(doc, ids[4], 6.0, {10, 25}).ok());

        while (doc.undoStack()->index() > baseIndex)
            doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));
    }

    void filletCornerQuadrantsAndConstraints()
    {
        Document doc;
        Entity a = Entity::makeLine({0, 0}, {20, 0});
        Entity b = Entity::makeLine({0, 0}, {0, 20});
        a.id = doc.allocateEntityId();
        b.id = doc.allocateEntityId();
        Constraint cornerCoin;
        cornerCoin.type = ConstraintType::Coincident;
        cornerCoin.refs = {EntityRef{a.id, 0}, EntityRef{b.id, 0}};
        QVERIFY(doc.addEntities({a, b}, QStringLiteral("L corner"), {cornerCoin}));

        const DocSnapshot before = capture(doc);

        // Radius too large fails cleanly
        QVERIFY(!modify::fillet(doc, a.id, b.id, 25.0, {15, 0}, {0, 15}).ok());
        // Parallel lines fail cleanly
        doc.addEntities({Entity::makeLine({0, 5}, {20, 5})});
        const EntityId parallelId = doc.allEntityIds().last();
        QVERIFY(!modify::fillet(doc, a.id, parallelId, 2.0, {10, 0}, {10, 5}).ok());
        doc.undoStack()->undo();

        // Valid 5mm fillet on the L-corner
        EditResult r = modify::fillet(doc, a.id, b.id, 5.0, {15, 0}, {0, 15});
        QVERIFY(r.ok());
        QCOMPARE(r.removedConstraints.size(), 1); // old corner Coincident removed
        QCOMPARE(r.addedConstraints.size(), 4);   // 2 Coincident + 2 Tangent added

        const int undoBefore = doc.undoStack()->index();
        QVERIFY(doc.applyEdit(r, QStringLiteral("Fillet")));
        QCOMPARE(doc.undoStack()->index(), undoBefore + 1);
        QCOMPARE(doc.entityCount(), 3);
        QCOMPARE(doc.constraints().size(), 4);
        QVERIFY(doc.status().converged);

        const Entity *modA = doc.entity(a.id);
        const Entity *modB = doc.entity(b.id);
        QVERIFY(geom::distance(modA->pts[0], {5, 0}) < 1e-6);
        QVERIFY(geom::distance(modA->pts[1], {20, 0}) < 1e-6);
        QVERIFY(geom::distance(modB->pts[0], {0, 5}) < 1e-6);
        QVERIFY(geom::distance(modB->pts[1], {0, 20}) < 1e-6);

        const Entity &arc = r.added.first().entity;
        QVERIFY(geom::distance(arc.pts[0], {5, 5}) < 1e-6);
        QVERIFY(std::abs(arc.radius - 5.0) < 1e-6);
        QVERIFY(std::abs(std::abs(arc.spanDeg) - 90.0) < 1e-6);
        QVERIFY(geom::distance(arc.handlePos(1), {5, 0}) < 1e-6);
        QVERIFY(geom::distance(arc.handlePos(2), {0, 5}) < 1e-6);

        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));

        // X-crossing lines: pick (-x, -y) quadrant; and disjoint lines that extend to tangent points
        Document doc2;
        doc2.addEntities({Entity::makeLine({-20, 0}, {20, 0}), Entity::makeLine({0, -20}, {0, 20})});
        const EntityId xA = doc2.layer(0).entities[0].id;
        const EntityId xB = doc2.layer(0).entities[1].id;
        EditResult rQuad = modify::fillet(doc2, xA, xB, 4.0, {-15, 0}, {0, -15});
        QVERIFY(rQuad.ok());
        QVERIFY(doc2.applyEdit(rQuad, QStringLiteral("Fillet (-x,-y)")));
        QVERIFY(geom::distance(rQuad.added.first().entity.pts[0], {-4, -4}) < 1e-5);
        QVERIFY(geom::distance(doc2.entity(xA)->pts[1], {-4, 0}) < 1e-5);
        QVERIFY(geom::distance(doc2.entity(xB)->pts[1], {0, -4}) < 1e-5);

        Document doc3;
        doc3.addEntities({Entity::makeLine({8, 0}, {20, 0}), Entity::makeLine({0, 9}, {0, 20})});
        const EntityId dA = doc3.layer(0).entities[0].id;
        const EntityId dB = doc3.layer(0).entities[1].id;
        EditResult rExt = modify::fillet(doc3, dA, dB, 5.0, {15, 0}, {0, 15});
        QVERIFY(rExt.ok());
        QVERIFY(doc3.applyEdit(rExt, QStringLiteral("Fillet disjoint")));
        QVERIFY(geom::distance(doc3.entity(dA)->pts[0], {5, 0}) < 1e-5);
        QVERIFY(geom::distance(doc3.entity(dB)->pts[0], {0, 5}) < 1e-5);
    }

    void mirrorLinearAndCircularPatterns()
    {
        Document doc;
        doc.setActiveLayerIndex(1);
        Entity arc = Entity::makeArc({10, 0}, 5.0, 0.0, 90.0);
        arc.construction = true;
        doc.addEntities({arc});
        const EntityId arcId = doc.allEntityIds().first();

        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makeLine({10, 5}, {20, 5})});
        const EntityId lineId = doc.layer(0).entities.first().id;

        const DocSnapshot before = capture(doc);

        // 1. Mirror across y-axis (0,0)->(0,10): preserves each entity's source layer & flips arc sweep
        QVERIFY(!modify::mirror(doc, {arcId}, {5, 5}, {5, 5}).ok()); // degenerate axis
        EditResult rMir = modify::mirror(doc, {arcId, lineId}, {0, 0}, {0, 10});
        QVERIFY(rMir.ok());
        QVERIFY(doc.applyEdit(rMir, QStringLiteral("Mirror")));
        QCOMPARE(doc.layer(1).entities.size(), 2);
        QCOMPARE(doc.layer(0).entities.size(), 2);
        const Entity &mirArc = doc.layer(1).entities.last();
        QVERIFY(mirArc.construction);
        QVERIFY(geom::distance(mirArc.pts[0], {-10, 0}) < 1e-6);
        QVERIFY(std::abs(mirArc.spanDeg + 90.0) < 1e-6);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));

        // 2. Linear pattern: count = 4 total instances spaced by (15, -5)
        QVERIFY(!modify::linearPattern(doc, {lineId}, {15, -5}, 1).ok());
        QVERIFY(!modify::linearPattern(doc, {lineId}, {0, 0}, 3).ok());
        EditResult rLin = modify::linearPattern(doc, {lineId}, {15, -5}, 4);
        QVERIFY(rLin.ok());
        QVERIFY(doc.applyEdit(rLin, QStringLiteral("Linear pattern")));
        QCOMPARE(doc.layer(0).entities.size(), 4);
        QVERIFY(geom::distance(doc.layer(0).entities[3].pts[0], {55, -10}) < 1e-6);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));

        // 3. Circular pattern: 360 deg full circle with count = 4 -> 0, 90, 180, 270 deg (no duplicate at 360)
        QVERIFY(!modify::circularPattern(doc, {lineId}, {0, 0}, 1, 360.0).ok());
        QVERIFY(!modify::circularPattern(doc, {lineId}, {0, 0}, 4, 0.0).ok());
        EditResult rCircFull = modify::circularPattern(doc, {lineId}, {0, 0}, 4, 360.0);
        QVERIFY(rCircFull.ok());
        QVERIFY(doc.applyEdit(rCircFull, QStringLiteral("Circular pattern 360")));
        QCOMPARE(doc.layer(0).entities.size(), 4);
        // k = 2 (180 deg) maps (10, 5) -> (-10, -5)
        QVERIFY(geom::distance(doc.layer(0).entities[2].pts[0], {-10, -5}) < 1e-6);
        doc.undoStack()->undo();

        // 4. Circular pattern: partial 180 deg with count = 3 -> 0, 90, 180 deg
        EditResult rCircHalf = modify::circularPattern(doc, {lineId}, {0, 0}, 3, 180.0);
        QVERIFY(rCircHalf.ok());
        QVERIFY(doc.applyEdit(rCircHalf, QStringLiteral("Circular pattern 180")));
        QCOMPARE(doc.layer(0).entities.size(), 3);
        // k = 2 (last instance at 180 deg) maps (10, 5) -> (-10, -5)
        QVERIFY(geom::distance(doc.layer(0).entities[2].pts[0], {-10, -5}) < 1e-6);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));
    }

    void chamferSplitJoinRotateScaleCopy()
    {
        // 1. Chamfer an L-corner (0,0)-(20,0) and (0,0)-(0,20) by 4mm x 4mm
        Document doc;
        Entity a = Entity::makeLine({0, 0}, {20, 0});
        Entity b = Entity::makeLine({0, 0}, {0, 20});
        a.id = doc.allocateEntityId();
        b.id = doc.allocateEntityId();
        Constraint coin{0, ConstraintType::Coincident, {EntityRef{a.id, 0}, EntityRef{b.id, 0}}, 0.0, {}};
        QVERIFY(doc.addEntities({a, b}, QStringLiteral("Corner"), {coin}));
        const DocSnapshot before = capture(doc);

        EditResult rChamf = modify::chamfer(doc, a.id, b.id, 4.0, 4.0, {15, 0}, {0, 15});
        QVERIFY(rChamf.ok());
        QVERIFY(doc.applyEdit(rChamf, QStringLiteral("Chamfer")));
        QCOMPARE(doc.entityCount(), 3);
        QCOMPARE(doc.constraints().size(), 2);
        QVERIFY(doc.status().converged);
        QVERIFY(geom::distance(doc.entity(a.id)->pts[0], {4, 0}) < 1e-6);
        QVERIFY(geom::distance(doc.entity(b.id)->pts[0], {0, 4}) < 1e-6);
        doc.undoStack()->undo();
        QVERIFY(matchesSnapshot(doc, before));

        // 2. Split a line at midpoint and a circle into two 180-deg arcs
        EditResult rSplitLine = modify::split(doc, a.id, {10, 0});
        QVERIFY(rSplitLine.ok());
        QVERIFY(doc.applyEdit(rSplitLine, QStringLiteral("Split line")));
        QCOMPARE(doc.entityCount(), 3);
        QVERIFY(geom::distance(doc.entity(a.id)->pts[1], {10, 0}) < 1e-6);
        doc.undoStack()->undo();

        doc.addEntities({Entity::makeCircle({50, 50}, 10.0)});
        const EntityId circId = doc.allEntityIds().last();
        EditResult rSplitCirc = modify::split(doc, circId, {60, 50});
        QVERIFY(rSplitCirc.ok());
        QVERIFY(doc.applyEdit(rSplitCirc, QStringLiteral("Split circle")));
        QVERIFY(doc.entity(circId) == nullptr);
        QCOMPARE(rSplitCirc.added.size(), 2);

        // 3. Join / Weld 4 separate square edges into 1 closed Polyline of area 100
        Document jdoc;
        jdoc.addEntities({
            Entity::makeLine({0, 0}, {10, 0}),
            Entity::makeLine({10, 0}, {10, 10}),
            Entity::makeLine({0, 10}, {10, 10}), // reversed orientation to test auto-flip!
            Entity::makeLine({0, 10}, {0, 0}),
        });
        EditResult rJoin = modify::join(jdoc, jdoc.allEntityIds(), 0.05);
        QVERIFY(rJoin.ok());
        QVERIFY(jdoc.applyEdit(rJoin, QStringLiteral("Join square")));
        QCOMPARE(jdoc.entityCount(), 1);
        const Entity &welded = jdoc.layer(0).entities.first();
        QCOMPARE(welded.type, EntityType::Polyline);
        QVERIFY(welded.closed);
        QVERIFY(std::abs(welded.area() - 100.0) < 1e-5);

        // 4. Rotate (90 deg), Scale (2x), and CopyTranslate
        Document tdoc;
        tdoc.addEntities({Entity::makeLine({10, 0}, {20, 0})});
        const EntityId tid = tdoc.allEntityIds().first();
        EditResult rRot = modify::rotate(tdoc, {tid}, {0, 0}, 90.0, false);
        QVERIFY(rRot.ok());
        QVERIFY(tdoc.applyEdit(rRot, QStringLiteral("Rotate 90")));
        QVERIFY(geom::distance(tdoc.entity(tid)->pts[0], {0, 10}) < 1e-6);
        QVERIFY(geom::distance(tdoc.entity(tid)->pts[1], {0, 20}) < 1e-6);

        EditResult rScale = modify::scale(tdoc, {tid}, {0, 0}, 2.5, false);
        QVERIFY(rScale.ok());
        QVERIFY(tdoc.applyEdit(rScale, QStringLiteral("Scale 2.5x")));
        QVERIFY(geom::distance(tdoc.entity(tid)->pts[1], {0, 50}) < 1e-6);

        EditResult rCopy = modify::copyTranslate(tdoc, {tid}, {15, -5});
        QVERIFY(rCopy.ok());
        QVERIFY(tdoc.applyEdit(rCopy, QStringLiteral("Copy")));
        QCOMPARE(tdoc.entityCount(), 2);
    }
};

QTEST_GUILESS_MAIN(TstModify)
#include "tst_modify.moc"
