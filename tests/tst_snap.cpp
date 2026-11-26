#include "document.h"
#include "geometry.h"
#include "snapengine.h"
#include "units.h"

#include <QTest>

#include <cmath>

using namespace fab;

namespace {

SnapSettings noneEnabled()
{
    SnapSettings s;
    s.endpoint = false;
    s.midpoint = false;
    s.center = false;
    s.quadrant = false;
    s.intersection = false;
    s.perpendicular = false;
    s.nearest = false;
    s.grid = false;
    return s;
}

} // namespace

class TstSnap : public QObject
{
    Q_OBJECT
private slots:
    void endpointMidpointCenterQuadrantAndRefs()
    {
        Document doc;
        doc.addEntities({
            Entity::makeLine({10, 20}, {30, 20}),
            Entity::makeCircle({80, 50}, 15.0),
            Entity::makeArc({150, 50}, 40.0, -20.0, 40.0), // narrow sweep: centre (150,50) is ~37mm outside curve bounds!
        });
        const QVector<EntityId> ids = doc.allEntityIds();
        const EntityId lineId = ids[0];
        const EntityId circId = ids[1];
        const EntityId arcId = ids[2];

        SnapSettings s = noneEnabled();
        s.endpoint = true;
        SnapResult r = findSnap(doc, {10.8, 20.5}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Endpoint);
        QVERIFY(geom::distance(r.pos, {10, 20}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{lineId, 0}}));

        r = findSnap(doc, {29.5, 19.6}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Endpoint);
        QCOMPARE(r.refs, (QVector<EntityRef>{{lineId, 1}}));

        // Midpoint has empty refs
        s = noneEnabled();
        s.midpoint = true;
        r = findSnap(doc, {20.3, 20.4}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Midpoint);
        QVERIFY(geom::distance(r.pos, {20, 20}) < 1e-9);
        QVERIFY(r.refs.isEmpty());

        // Circle centre & narrow-arc centre -> {id, 0}
        s = noneEnabled();
        s.center = true;
        r = findSnap(doc, {80.5, 49.5}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Center);
        QVERIFY(geom::distance(r.pos, {80, 50}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{circId, 0}}));

        r = findSnap(doc, {150.6, 50.4}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Center);
        QVERIFY(geom::distance(r.pos, {150, 50}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{arcId, 0}}));

        // Quadrant -> empty refs
        s = noneEnabled();
        s.quadrant = true;
        r = findSnap(doc, {95.4, 50.2}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Quadrant);
        QVERIFY(geom::distance(r.pos, {95, 50}) < 1e-9);
        QVERIFY(r.refs.isEmpty());
    }

    void intersectionPerpendicularAndNearest()
    {
        Document doc;
        doc.addEntities({
            Entity::makeLine({0, 0}, {40, 0}),
            Entity::makeLine({25, -20}, {25, 20}),
            Entity::makeCircle({80, 0}, 10.0),
        });
        const QVector<EntityId> ids = doc.allEntityIds();
        const EntityId hLine = ids[0];
        const EntityId vLine = ids[1];
        const EntityId circ = ids[2];

        // Intersection -> two curve refs {idA, -1}, {idB, -1}
        SnapSettings s = noneEnabled();
        s.intersection = true;
        SnapResult r = findSnap(doc, {25.4, 0.3}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Intersection);
        QVERIFY(geom::distance(r.pos, {25, 0}) < 1e-9);
        QCOMPARE(r.refs.size(), 2);
        QCOMPARE(r.refs[0], (EntityRef{hLine, -1}));
        QCOMPARE(r.refs[1], (EntityRef{vLine, -1}));

        // Perpendicular onto line requires anchor
        s = noneEnabled();
        s.perpendicular = true;
        QVERIFY(!findSnap(doc, {12.2, 0.3}, 2.0, s, std::nullopt).isValid());
        r = findSnap(doc, {12.2, 0.3}, 2.0, s, QPointF(12.0, 15.0));
        QCOMPARE(r.kind, SnapKind::Perpendicular);
        QVERIFY(geom::distance(r.pos, {12.0, 0.0}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{hLine, -1}}));

        // Perpendicular onto circle from anchor (80, 30) -> normal foot at (80, 10)
        r = findSnap(doc, {80.4, 9.7}, 2.0, s, QPointF(80.0, 30.0));
        QCOMPARE(r.kind, SnapKind::Perpendicular);
        QVERIFY(geom::distance(r.pos, {80.0, 10.0}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{circ, -1}}));

        // Nearest point on curve -> {id, -1}
        s = noneEnabled();
        s.nearest = true;
        r = findSnap(doc, {17.3, 1.1}, 2.0, s);
        QCOMPARE(r.kind, SnapKind::Nearest);
        QVERIFY(geom::distance(r.pos, {17.3, 0.0}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{hLine, -1}}));
    }

    void priorityTierOrderingAndDistanceTieBreak()
    {
        Document doc;
        // Short line from (0,0) to (4,0): endpoint at (0,0), midpoint at (2,0)
        doc.addEntities({Entity::makeLine({0, 0}, {4, 0})});
        const EntityId lineId = doc.allEntityIds().first();

        SnapSettings s;
        s.nearest = true;
        s.grid = true;
        s.gridMm = 1.0;

        // Cursor at (1.8, 0.0) with radius 2.5:
        // Endpoint (0,0) is 1.8mm away (Tier 1); Midpoint (2,0) is 0.2mm away (Tier 2);
        // Nearest (1.8,0) is 0.0mm away (Tier 4); Grid (2,0) is 0.2mm away (Tier 5).
        // Tier 1 Endpoint MUST win over closer Midpoint/Nearest/Grid!
        SnapResult r = findSnap(doc, {1.8, 0.0}, 2.5, s);
        QCOMPARE(r.kind, SnapKind::Endpoint);
        QVERIFY(geom::distance(r.pos, {0, 0}) < 1e-9);

        // Disable Tier 1: Midpoint (Tier 2) beats Perpendicular (Tier 3), Nearest (Tier 4), Grid (Tier 5)
        s.endpoint = false;
        s.center = false;
        s.intersection = false;
        r = findSnap(doc, {1.8, 0.0}, 2.5, s, QPointF(1.7, 10.0));
        QCOMPARE(r.kind, SnapKind::Midpoint);
        QVERIFY(geom::distance(r.pos, {2, 0}) < 1e-9);

        // Disable Tier 2: Perpendicular (Tier 3) beats Nearest (Tier 4) and Grid (Tier 5)
        s.midpoint = false;
        s.quadrant = false;
        r = findSnap(doc, {1.8, 0.0}, 2.5, s, QPointF(1.7, 10.0));
        QCOMPARE(r.kind, SnapKind::Perpendicular);
        QVERIFY(geom::distance(r.pos, {1.7, 0.0}) < 1e-9);

        // Disable Tier 3: Nearest (Tier 4) beats Grid (Tier 5)
        s.perpendicular = false;
        r = findSnap(doc, {1.8, 0.2}, 2.5, s);
        QCOMPARE(r.kind, SnapKind::Nearest);
        QVERIFY(geom::distance(r.pos, {1.8, 0.0}) < 1e-9);
        QCOMPARE(r.refs, (QVector<EntityRef>{{lineId, -1}}));

        // Within Tier 1: closer Intersection beats farther Endpoint
        doc.addEntities({Entity::makeLine({2.2, -5}, {2.2, 5})});
        SnapSettings tier1 = noneEnabled();
        tier1.endpoint = true;
        tier1.intersection = true;
        r = findSnap(doc, {2.0, 0.0}, 2.5, tier1);
        QCOMPARE(r.kind, SnapKind::Intersection);
        QVERIFY(geom::distance(r.pos, {2.2, 0.0}) < 1e-9);
    }

    void hiddenExcludedAndLockedLayerBehaviour()
    {
        Document doc;
        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makePoint({10, 10})});
        const EntityId id0 = doc.allEntityIds().first();

        doc.setActiveLayerIndex(1);
        doc.addEntities({Entity::makePoint({20, 20})});
        const EntityId id1 = doc.allEntityIds().last();

        SnapSettings s = noneEnabled();
        s.endpoint = true;

        // Locked visible layer IS still snappable (reference geometry)
        doc.setLayerLocked(0, true);
        QCOMPARE(findSnap(doc, {10.2, 10.1}, 2.0, s).kind, SnapKind::Endpoint);

        // Hidden layer is NOT snappable
        doc.setLayerVisible(0, false);
        QVERIFY(!findSnap(doc, {10.2, 10.1}, 2.0, s).isValid());

        // Excluded entity id is NOT snappable
        QVERIFY(!findSnap(doc, {20.1, 20.1}, 2.0, s, std::nullopt, {id1}).isValid());
        Q_UNUSED(id0);
    }

    void gridSizesMetricAndImperial_data()
    {
        QTest::addColumn<double>("gridMm");
        QTest::newRow("1mm") << 1.0;
        QTest::newRow("5mm") << 5.0;
        QTest::newRow("10mm") << 10.0;
        QTest::newRow("1/16in") << (kMmPerInch / 16.0);
        QTest::newRow("1/8in") << (kMmPerInch / 8.0);
        QTest::newRow("1/4in") << (kMmPerInch / 4.0);
    }

    void gridSizesMetricAndImperial()
    {
        QFETCH(double, gridMm);
        Document doc;

        SnapSettings s = noneEnabled();
        s.grid = true;
        s.gridMm = gridMm;

        // Probe near (3 * g, -2 * g) with an offset of (0.35 * g, -0.35 * g):
        // distance = 0.495 * g <= 0.6 * g, so responsive grid fallback snaps even when radiusMm is small (0.5mm)!
        const QPointF expected(3.0 * gridMm, -2.0 * gridMm);
        const QPointF probe = expected + QPointF(0.35 * gridMm, -0.35 * gridMm);
        const SnapResult r = findSnap(doc, probe, 0.5, s);
        QCOMPARE(r.kind, SnapKind::Grid);
        QVERIFY(geom::distance(r.pos, expected) < 1e-9);
        QVERIFY(r.refs.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstSnap)
#include "tst_snap.moc"
