#include "document.h"
#include "geometry.h"

#include <QSignalSpy>
#include <QTest>
#include <QUndoStack>

using namespace fab;

class TstDocument : public QObject
{
    Q_OBJECT
private slots:
    void freshDocumentHasFabricationLayers()
    {
        Document doc;
        QCOMPARE(doc.layerCount(), 6);
        QCOMPARE(doc.layer(0).name, QStringLiteral("Cut / Through"));
        QCOMPARE(doc.layer(0).color, QColor(QStringLiteral("#E60000")));
        QCOMPARE(doc.layer(1).color, QColor(QStringLiteral("#0044CC")));
        QCOMPARE(doc.layer(2).color, QColor(QStringLiteral("#008822")));
        QCOMPARE(doc.layer(3).color, QColor(QStringLiteral("#D96B00")));
        QCOMPARE(doc.layer(4).color, QColor(QStringLiteral("#7A7A7A")));
        QVERIFY(doc.layer(4).dashed);
        QCOMPARE(doc.layer(5).color, QColor(QStringLiteral("#800080")));
        QCOMPARE(doc.layer(0).op, CamOp::Cut);
        QCOMPARE(doc.entityCount(), 0);
        QVERIFY(doc.isActiveLayerEditable());
        QCOMPARE(lineWeightPresets().first(), 0.13);
        QCOMPARE(lineWeightPresets().last(), 1.0);
    }

    void addAndHitTestEveryType_data()
    {
        QTest::addColumn<int>("type");
        QTest::addColumn<QPointF>("onShape");
        QTest::addColumn<QPointF>("offShape");
        QTest::newRow("point") << int(EntityType::Point) << QPointF(5, 5.2) << QPointF(5, 8);
        QTest::newRow("line") << int(EntityType::Line) << QPointF(50, 50) << QPointF(50, 60);
        QTest::newRow("circle") << int(EntityType::Circle) << QPointF(110, 50) << QPointF(100, 50);
        QTest::newRow("arc") << int(EntityType::Arc) << QPointF(150, 40) << QPointF(150, 60);
        QTest::newRow("polyline") << int(EntityType::Polyline) << QPointF(205, 10) << QPointF(205, 30);
        QTest::newRow("text") << int(EntityType::Text) << QPointF(12, 102) << QPointF(5, 90);
        QTest::newRow("stroke") << int(EntityType::Stroke) << QPointF(60, 150) << QPointF(60, 160);
    }

    void addAndHitTestEveryType()
    {
        QFETCH(int, type);
        QFETCH(QPointF, onShape);
        QFETCH(QPointF, offShape);
        Entity e;
        switch (EntityType(type)) {
        case EntityType::Point: e = Entity::makePoint({5, 5}); break;
        case EntityType::Line: e = Entity::makeLine({0, 50}, {100, 50}); break;
        case EntityType::Circle: e = Entity::makeCircle({100, 50}, 10); break;
        case EntityType::Arc: e = Entity::makeArc({150, 50}, 10, 180, 180); break; // upper half (y down)
        case EntityType::Polyline: e = Entity::makePolyline({{200, 10}, {210, 10}, {210, 20}}, false); break;
        case EntityType::Text: e = Entity::makeText({10, 100}, QStringLiteral("Hello"), 5); break;
        case EntityType::Stroke: e = Entity::makeStroke({{50, 150}, {60, 150}, {70, 150}}, {1.f, 1.f, 1.f}); break;
        }
        QVERIFY(e.isValid());
        Document doc;
        QVERIFY(doc.addEntities({e}));
        QCOMPARE(doc.entityCount(), 1);
        const EntityId id = doc.allEntityIds().first();
        QVERIFY(id != 0);
        QCOMPARE(doc.hitTest(onShape, 1.0), id);
        QCOMPARE(doc.hitTest(offShape, 1.0), EntityId(0));
        QCOMPARE(doc.index().size(), 1);
    }

    void handles()
    {
        Entity arc = Entity::makeArc({0, 0}, 10, 0, 90);
        QCOMPARE(arc.handleCount(), 3);
        QVERIFY(geom::distance(arc.handlePos(1), {10, 0}) < 1e-9);
        QVERIFY(geom::distance(arc.handlePos(2), {0, 10}) < 1e-9);
        arc.setHandlePos(2, {0, 20}); // drags radius and end
        QVERIFY(qAbs(arc.radius - 20) < 1e-9);
        Entity line = Entity::makeLine({0, 0}, {10, 0});
        line.setHandlePos(1, {5, 5});
        QCOMPARE(line.pts[1], QPointF(5, 5));
    }

    void arcConstruction()
    {
        Entity arc;
        QVERIFY(Entity::makeArcThrough({0, 0}, {10, -10}, {20, 0}, &arc));
        QVERIFY(qAbs(arc.radius - 10.0) < 1e-9);
        QVERIFY(qAbs(qAbs(arc.spanDeg) - 180.0) < 1e-6);
        QVERIFY(arc.hitTest({10, -10}, 0.1));
        QVERIFY(!arc.hitTest({10, 10}, 0.1));
        QVERIFY(!Entity::makeArcThrough({0, 0}, {5, 0}, {10, 0}, &arc));
        Entity c;
        QVERIFY(Entity::makeArcCenter({0, 0}, {10, 0}, {0, 10}, true, &c));
        QVERIFY(qAbs(c.spanDeg - 90.0) < 1e-9);
        QVERIFY(Entity::makeArcCenter({0, 0}, {10, 0}, {0, 10}, false, &c));
        QVERIFY(qAbs(c.spanDeg + 270.0) < 1e-9);
    }

    void mirrorTransformFlipsArc()
    {
        Entity arc = Entity::makeArc({10, 0}, 5, 0, 90);
        QTransform mirrorX(-1, 0, 0, 1, 0, 0); // mirror across y axis
        arc.transform(mirrorX);
        QVERIFY(geom::distance(arc.pts[0], {-10, 0}) < 1e-9);
        QVERIFY(qAbs(arc.radius - 5) < 1e-9);
        QVERIFY(arc.spanDeg < 0); // direction flips under a mirror
    }

    void rectSelectionUsesIndex()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({10, 10}, {20, 10}), Entity::makeLine({100, 100}, {120, 100})});
        QCOMPARE(doc.entitiesInRect(QRectF(0, 0, 50, 50)).size(), 1);
    }

    void lockedAndHiddenLayers()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({0, 0}, {10, 0})});
        doc.setLayerLocked(0, true);
        QVERIFY(!doc.isActiveLayerEditable());
        QVERIFY(!doc.addEntities({Entity::makeLine({0, 5}, {10, 5})}));
        QCOMPARE(doc.hitTest({5, 0}, 1), EntityId(0));
        doc.setLayerLocked(0, false);
        doc.setLayerVisible(0, false);
        QCOMPARE(doc.hitTest({5, 0}, 1), EntityId(0));
    }

    void layerPropsUndoable()
    {
        Document doc;
        Layer props = doc.layer(0);
        props.color = QColor(1, 2, 3);
        props.lineWeightMm = 0.7;
        props.name = QStringLiteral("Laser cut");
        QVERIFY(doc.setLayerProps(0, props));
        QCOMPARE(doc.layer(0).color, QColor(1, 2, 3));
        doc.undoStack()->undo();
        QCOMPARE(doc.layer(0).color, QColor(QStringLiteral("#E60000")));
        QCOMPARE(doc.layer(0).name, QStringLiteral("Cut / Through"));
    }

    void removingLayerDropsItsConstraints()
    {
        Document doc;
        doc.setActiveLayerIndex(1);
        doc.addEntities({Entity::makeLine({0, 0}, {10, 1})});
        const EntityId id = doc.allEntityIds().first();
        Constraint c;
        c.type = ConstraintType::Horizontal;
        c.refs = {EntityRef{id, -1}};
        QVERIFY(doc.addConstraint(c) != 0);
        QCOMPARE(doc.constraints().size(), 1);
        QVERIFY(doc.removeLayer(1));
        QCOMPARE(doc.constraints().size(), 0);
        doc.undoStack()->undo();
        QCOMPARE(doc.constraints().size(), 1);
        QCOMPARE(doc.entityCount(), 1);
    }

    void contentChangedIsBatched()
    {
        Document doc;
        QSignalSpy spy(&doc, &Document::contentChanged);
        QVector<Entity> many;
        for (int i = 0; i < 50; ++i)
            many.append(Entity::makeLine({0, double(i)}, {10, double(i)}));
        doc.addEntities(many);
        QCOMPARE(spy.count(), 1);
    }

    void moveToLayer()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({0, 0}, {10, 0})});
        const EntityId id = doc.allEntityIds().first();
        QVERIFY(doc.moveEntitiesToLayer({id}, 2));
        QCOMPARE(doc.locate(id).layerIndex, 2);
        doc.undoStack()->undo();
        QCOMPARE(doc.locate(id).layerIndex, 0);
    }
};

QTEST_GUILESS_MAIN(TstDocument)
#include "tst_document.moc"
