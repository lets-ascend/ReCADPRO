#include "annotations.h"
#include "document.h"
#include "geometry.h"

#include <QTest>

#include <cmath>

using namespace fab;

class TstAnnotations : public QObject
{
    Q_OBJECT
private slots:
    void formatLabelsAndPageUnits()
    {
        Document doc;
        Constraint c;
        c.type = ConstraintType::Length;
        c.value = 42.0;
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("42.0 mm"));

        c.type = ConstraintType::Radius;
        c.value = 12.5;
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("R 12.5 mm"));

        c.type = ConstraintType::Diameter;
        c.value = 25.0;
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("\u00D8 25.0 mm"));

        c.type = ConstraintType::Angle;
        c.value = 30.0;
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("30.0\u00B0"));

        // Page scale and unit affect length dimensions, not angles.
        PageSetup page = doc.page();
        page.unit = Unit::Centimetre;
        page.drawingScale = 2.0; // 1 paper mm == 2 real mm == 0.2 cm
        doc.setPage(page);

        c.type = ConstraintType::Distance;
        c.value = 25.0; // 50 real mm == 5.00 cm
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("5.00 cm"));

        c.type = ConstraintType::Radius;
        c.value = 10.0; // 20 real mm == 2.00 cm
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("R 2.00 cm"));

        c.type = ConstraintType::Angle;
        c.value = 60.0;
        QCOMPARE(formatDimensionLabel(doc, c), QStringLiteral("60.0\u00B0"));
    }

    void allDimensionalTypesAndReadableAngles()
    {
        Document doc;
        Entity l1 = Entity::makeLine({10, 20}, {50, 20});
        Entity l2 = Entity::makeLine({10, 20}, {10, 55});
        // Upside-down / steep lines to verify readable text angles in (-90, 90].
        Entity lUpsideDown = Entity::makeLine({100, 80}, {60, 40}); // angle -135 deg -> +45 deg
        Entity lDownVert = Entity::makeLine({120, 90}, {120, 40});  // angle -90 deg -> +90 deg
        Entity pt = Entity::makePoint({30, 5});
        Entity circ = Entity::makeCircle({150, 50}, 12.5);
        Entity arc = Entity::makeArc({200, 50}, 15.0, 0.0, 90.0);

        l1.id = doc.allocateEntityId();
        l2.id = doc.allocateEntityId();
        lUpsideDown.id = doc.allocateEntityId();
        lDownVert.id = doc.allocateEntityId();
        pt.id = doc.allocateEntityId();
        circ.id = doc.allocateEntityId();
        arc.id = doc.allocateEntityId();
        QVERIFY(doc.addEntities({l1, l2, lUpsideDown, lDownVert, pt, circ, arc}));

        auto addDim = [&](ConstraintType t, const QVector<EntityRef> &refs, double val) -> ConstraintId {
            Constraint c;
            c.type = t;
            c.refs = refs;
            c.value = val;
            return doc.addConstraint(c);
        };

        const ConstraintId idLen = addDim(ConstraintType::Length, {{l1.id, -1}}, 40.0);
        const ConstraintId idDist = addDim(ConstraintType::Distance, {{l1.id, 0}, {l2.id, 1}}, 35.0);
        const ConstraintId idPld = addDim(ConstraintType::PointLineDistance, {{pt.id, 0}, {l1.id, -1}}, 15.0);
        const ConstraintId idRad = addDim(ConstraintType::Radius, {{circ.id, -1}}, 12.5);
        const ConstraintId idDia = addDim(ConstraintType::Diameter, {{arc.id, -1}}, 30.0);
        const ConstraintId idAng = addDim(ConstraintType::Angle, {{l1.id, -1}, {l2.id, -1}}, 90.0);
        QVERIFY(idLen && idDist && idPld && idRad && idDia && idAng);
        QVERIFY(addDim(ConstraintType::Length, {{lUpsideDown.id, -1}}, 56.57) != 0);
        QVERIFY(addDim(ConstraintType::Length, {{lDownVert.id, -1}}, 50.0) != 0);

        const QVector<DimensionGraphic> dims = buildDimensionGraphics(doc, 3.5);
        QCOMPARE(dims.size(), 8);

        QHash<ConstraintId, DimensionGraphic> byId;
        for (const DimensionGraphic &dg : dims) {
            byId.insert(dg.id, dg);
            QVERIFY(!dg.lines.isEmpty());
            QVERIFY(!dg.arrows.isEmpty());
            QVERIFY(!dg.label.isEmpty());
            QVERIFY(dg.labelRect.contains(dg.labelPos));
            QVERIFY2(dg.labelAngleDeg > -90.0 && dg.labelAngleDeg <= 90.0,
                     qPrintable(QStringLiteral("angle %1 out of (-90, 90]").arg(dg.labelAngleDeg)));
        }

        QCOMPARE(byId[idLen].arrows.size(), 2);
        QCOMPARE(byId[idDist].arrows.size(), 2);
        QCOMPARE(byId[idPld].arrows.size(), 2);
        QCOMPARE(byId[idRad].arrows.size(), 1);
        QCOMPARE(byId[idDia].arrows.size(), 2);
        QCOMPARE(byId[idAng].arrows.size(), 2);
        QCOMPARE(byId[idRad].label, QStringLiteral("R 12.5 mm"));
        QCOMPARE(byId[idDia].label, QStringLiteral("\u00D8 30.0 mm"));
        QCOMPARE(byId[idAng].label, QStringLiteral("90.0\u00B0"));
    }

    void labelOffsetDraggingAndHitTest()
    {
        Document doc;
        Entity line = Entity::makeLine({20, 50}, {80, 50});
        line.id = doc.allocateEntityId();
        QVERIFY(doc.addEntities({line}));

        Constraint c;
        c.type = ConstraintType::Length;
        c.refs = {{line.id, -1}};
        c.value = 60.0;
        const ConstraintId cid = doc.addConstraint(c);
        QVERIFY(cid != 0);

        const QVector<DimensionGraphic> before = buildDimensionGraphics(doc, 3.5);
        QCOMPARE(before.size(), 1);
        const QPointF origPos = before[0].labelPos;

        // Hit-test succeeds on label and on dimension line, fails far away.
        QCOMPARE(dimensionAt(doc, origPos, 1.0), cid);
        QCOMPARE(dimensionAt(doc, before[0].lines.first().p1(), 1.0), cid);
        QCOMPARE(dimensionAt(doc, QPointF(200, 200), 2.0), ConstraintId(0));

        // Dragging the label offset moves labelPos by the exact delta.
        const QPointF delta(12.0, -18.5);
        QVERIFY(doc.setConstraintLabelOffset(cid, delta));

        const QVector<DimensionGraphic> after = buildDimensionGraphics(doc, 3.5);
        QCOMPARE(after.size(), 1);
        QVERIFY(geom::distance(after[0].labelPos, origPos + delta) < 1e-9);
        QCOMPARE(dimensionAt(doc, after[0].labelPos, 1.0), cid);
        QCOMPARE(dimensionAt(doc, origPos, 0.5), ConstraintId(0));

        // Hiding the layer hides the dimension from both rendering and hit-testing.
        doc.setLayerVisible(0, false);
        QVERIFY(buildDimensionGraphics(doc, 3.5).isEmpty());
        QCOMPARE(dimensionAt(doc, after[0].labelPos, 5.0), ConstraintId(0));
    }

    void constraintGlyphsAndScreenScaling()
    {
        Document doc;
        Entity l1 = Entity::makeLine({0, 0}, {40, 0});
        Entity l2 = Entity::makeLine({40, 0}, {40, 30});
        Entity l3 = Entity::makeLine({0, 20}, {40, 20});
        Entity c1 = Entity::makeCircle({80, 20}, 10.0);
        Entity c2 = Entity::makeCircle({100, 20}, 10.0);
        for (Entity *e : {&l1, &l2, &l3, &c1, &c2})
            e->id = doc.allocateEntityId();
        QVERIFY(doc.addEntities({l1, l2, l3, c1, c2}));

        auto add = [&](ConstraintType t, const QVector<EntityRef> &refs, double val = 0.0) {
            Constraint c;
            c.type = t;
            c.refs = refs;
            c.value = val;
            QVERIFY(doc.addConstraint(c) != 0);
        };

        add(ConstraintType::Coincident, {{l1.id, 1}, {l2.id, 0}});
        add(ConstraintType::Horizontal, {{l1.id, -1}});
        add(ConstraintType::Vertical, {{l2.id, -1}});
        add(ConstraintType::Parallel, {{l1.id, -1}, {l3.id, -1}});
        add(ConstraintType::Perpendicular, {{l1.id, -1}, {l2.id, -1}});
        add(ConstraintType::Tangent, {{c1.id, -1}, {c2.id, -1}});
        add(ConstraintType::Equal, {{c1.id, -1}, {c2.id, -1}});
        add(ConstraintType::Concentric, {{l2.id, 1}, {c1.id, -1}});
        add(ConstraintType::Fixed, {{l1.id, 0}});
        // Dimensional constraint must not appear in glyphs.
        add(ConstraintType::Length, {{l1.id, -1}}, 40.0);

        const QVector<ConstraintGlyph> gSmall = buildConstraintGlyphs(doc, 0.1);
        const QVector<ConstraintGlyph> gLarge = buildConstraintGlyphs(doc, 0.2);
        QCOMPARE(gSmall.size(), 9);
        QCOMPARE(gLarge.size(), 9);

        QHash<ConstraintType, QString> symbols;
        for (const ConstraintGlyph &g : gSmall)
            symbols.insert(g.type, g.symbol);

        QCOMPARE(symbols.value(ConstraintType::Coincident), QStringLiteral("\u2022"));
        QCOMPARE(symbols.value(ConstraintType::Horizontal), QStringLiteral("H"));
        QCOMPARE(symbols.value(ConstraintType::Vertical), QStringLiteral("V"));
        QCOMPARE(symbols.value(ConstraintType::Parallel), QStringLiteral("\u2225"));
        QCOMPARE(symbols.value(ConstraintType::Perpendicular), QStringLiteral("\u27C2"));
        QCOMPARE(symbols.value(ConstraintType::Tangent), QStringLiteral("T"));
        QCOMPARE(symbols.value(ConstraintType::Equal), QStringLiteral("="));
        QCOMPARE(symbols.value(ConstraintType::Concentric), QStringLiteral("\u25CE"));
        QCOMPARE(symbols.value(ConstraintType::Fixed), QStringLiteral("\u2316"));

        // Fixed glyph at (0, 0) scales its offset linearly with mmPerPx.
        for (int i = 0; i < gSmall.size(); ++i) {
            if (gSmall[i].type == ConstraintType::Fixed) {
                const double d1 = geom::distance({0, 0}, gSmall[i].anchorMm);
                const double d2 = geom::distance({0, 0}, gLarge[i].anchorMm);
                QVERIFY(d1 > 0.5);
                QVERIFY(std::abs(d2 - 2.0 * d1) < 1e-9);
            }
        }

        // Parallel and Horizontal both sit near l1's midpoint but stagger without colliding.
        for (int i = 0; i < gSmall.size(); ++i) {
            for (int j = i + 1; j < gSmall.size(); ++j)
                QVERIFY(geom::distance(gSmall[i].anchorMm, gSmall[j].anchorMm) > 0.5);
        }
    }
};

QTEST_GUILESS_MAIN(TstAnnotations)
#include "tst_annotations.moc"
