#include "geometry.h"
#include "intersect.h"

#include <QTest>

#include <cmath>

using namespace fab;

namespace {

bool containsPt(const QVector<QPointF> &pts, QPointF target, double tol = 1e-5)
{
    for (const QPointF &p : pts) {
        if (geom::distance(p, target) <= tol)
            return true;
    }
    return false;
}

} // namespace

class TstIntersect : public QObject
{
    Q_OBJECT
private slots:
    void lineLineFiniteAndExtended()
    {
        const Entity a = Entity::makeLine({0, 0}, {10, 10});
        const Entity b = Entity::makeLine({0, 10}, {10, 0});
        const QVector<QPointF> hits = intersect(a, b);
        QCOMPARE(hits.size(), 1);
        QVERIFY(containsPt(hits, {5, 5}, 1e-9));

        // T-junction right at endpoint t = 0
        const Entity c = Entity::makeLine({5, 5}, {15, 5});
        const QVector<QPointF> tHit = intersect(a, c);
        QCOMPARE(tHit.size(), 1);
        QVERIFY(containsPt(tHit, {5, 5}, 1e-9));

        // Disjoint segments whose infinite extensions meet at (10, 0)
        const Entity d1 = Entity::makeLine({0, 0}, {4, 0});
        const Entity d2 = Entity::makeLine({10, -5}, {10, -1});
        QVERIFY(intersect(d1, d2).isEmpty());
        const QVector<QPointF> ext = intersectExtended(d1, d2);
        QCOMPARE(ext.size(), 1);
        QVERIFY(containsPt(ext, {10, 0}, 1e-9));

        // Parallel and overlapping collinear lines
        const Entity p1 = Entity::makeLine({0, 0}, {10, 0});
        const Entity p2 = Entity::makeLine({0, 5}, {10, 5});
        const Entity p3 = Entity::makeLine({3, 0}, {7, 0});
        QVERIFY(intersect(p1, p2).isEmpty());
        QVERIFY(intersectExtended(p1, p2).isEmpty());
        QVERIFY(intersect(p1, p3).isEmpty());
    }

    void lineCircleAndTangentEdgeCase()
    {
        const Entity circle = Entity::makeCircle({50, 50}, 10.0);

        // Secant through centre: hits (40, 50) and (60, 50)
        const Entity secant = Entity::makeLine({0, 50}, {100, 50});
        const QVector<QPointF> sHits = intersect(secant, circle);
        QCOMPARE(sHits.size(), 2);
        QVERIFY(containsPt(sHits, {40, 50}));
        QVERIFY(containsPt(sHits, {60, 50}));

        // Half-inside segment: 1 finite hit, 2 extended hits
        const Entity half = Entity::makeLine({50, 50}, {100, 50});
        QCOMPARE(intersect(half, circle).size(), 1);
        QVERIFY(containsPt(intersect(half, circle), {60, 50}));
        QCOMPARE(intersectExtended(half, circle).size(), 2);

        // Tangent line starting directly at the tangent foot (B == 0 case)
        const Entity tangent = Entity::makeLine({50, 60}, {90, 60});
        const QVector<QPointF> tHits = intersect(tangent, circle);
        QCOMPARE(tHits.size(), 1);
        QVERIFY(containsPt(tHits, {50, 60}, 1e-6));

        // Miss
        const Entity miss = Entity::makeLine({0, 70}, {100, 70});
        QVERIFY(intersect(miss, circle).isEmpty());
    }

    void arcSweepFilteringCwCcwAndWrapAround()
    {
        // CW arc from 0 deg to +90 deg: quadrant (+x, +y)
        const Entity cwArc = Entity::makeArc({0, 0}, 10.0, 0.0, 90.0);
        const Entity diagPos = Entity::makeLine({-20, -20}, {20, 20}); // 45 deg and 225 deg
        const QVector<QPointF> hits = intersect(diagPos, cwArc);
        QCOMPARE(hits.size(), 1);
        const double s = 10.0 / std::sqrt(2.0);
        QVERIFY(containsPt(hits, {s, s}));
        // Extended treats arc as full circle -> 2 hits
        QCOMPARE(intersectExtended(diagPos, cwArc).size(), 2);

        // CCW (negative span) arc from 45 deg by -90 deg (sweeps 45 -> 0 -> -45)
        const Entity ccwArc = Entity::makeArc({0, 0}, 10.0, 45.0, -90.0);
        const Entity xAxis = Entity::makeLine({0, 0}, {20, 0});
        const QVector<QPointF> xHits = intersect(xAxis, ccwArc);
        QCOMPARE(xHits.size(), 1);
        QVERIFY(containsPt(xHits, {10, 0}));

        // Exact intersection at startDeg and endDeg boundaries
        const QPointF startPt = cwArc.handlePos(1);
        const QPointF endPt = cwArc.handlePos(2);
        const Entity throughStart = Entity::makeLine(startPt + QPointF(-5, -3), startPt + QPointF(5, 3));
        const Entity throughEnd = Entity::makeLine(endPt + QPointF(-3, -5), endPt + QPointF(3, 5));
        QVERIFY(containsPt(intersect(throughStart, cwArc), startPt));
        QVERIFY(containsPt(intersect(throughEnd, cwArc), endPt));
    }

    void circleCircleAndArcArc()
    {
        // Two circles radius 10 at (0,0) and (12,0) -> x = 6, y = +-8
        const Entity c1 = Entity::makeCircle({0, 0}, 10.0);
        const Entity c2 = Entity::makeCircle({12, 0}, 10.0);
        const QVector<QPointF> hits = intersect(c1, c2);
        QCOMPARE(hits.size(), 2);
        QVERIFY(containsPt(hits, {6, 8}));
        QVERIFY(containsPt(hits, {6, -8}));

        // External tangency
        const Entity cExt = Entity::makeCircle({20, 0}, 10.0);
        const QVector<QPointF> extHits = intersect(c1, cExt);
        QCOMPARE(extHits.size(), 1);
        QVERIFY(containsPt(extHits, {10, 0}));

        // Internal tangency
        const Entity cInt = Entity::makeCircle({5, 0}, 5.0);
        const QVector<QPointF> intHits = intersect(c1, cInt);
        QCOMPARE(intHits.size(), 1);
        QVERIFY(containsPt(intHits, {10, 0}));

        // Concentric -> empty
        const Entity cConc = Entity::makeCircle({0, 0}, 5.0);
        QVERIFY(intersect(c1, cConc).isEmpty());

        // Arc-Arc filtering keeps only the +y intersection (6, 8)
        const Entity a1 = Entity::makeArc({0, 0}, 10.0, 0.0, 180.0);
        const Entity a2 = Entity::makeArc({12, 0}, 10.0, 0.0, 180.0);
        const QVector<QPointF> aaHits = intersect(a1, a2);
        QCOMPARE(aaHits.size(), 1);
        QVERIFY(containsPt(aaHits, {6, 8}));
        QCOMPARE(intersectExtended(a1, a2).size(), 2);
    }

    void polylineStrokeAndVertexDeduplication()
    {
        // Closed square [0, 10] x [0, 10]
        const Entity sq = Entity::makePolyline({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);

        // Diagonal line passing directly through shared vertices (0,0) and (10,10): must deduplicate!
        const Entity diag = Entity::makeLine({-5, -5}, {15, 15});
        const QVector<QPointF> vHits = intersect(sq, diag);
        QCOMPARE(vHits.size(), 2);
        QVERIFY(containsPt(vHits, {0, 0}));
        QVERIFY(containsPt(vHits, {10, 10}));

        // Circle centred at (5, 0) with radius 3 cuts top edge of square at (2, 0) and (8, 0)
        const Entity circ = Entity::makeCircle({5, 0}, 3.0);
        const QVector<QPointF> cHits = intersect(sq, circ);
        QCOMPARE(cHits.size(), 2);
        QVERIFY(containsPt(cHits, {2, 0}));
        QVERIFY(containsPt(cHits, {8, 0}));

        // Stroke vs Line
        const Entity stroke = Entity::makeStroke({{0, 5}, {4, 5}, {8, 5}, {12, 5}}, {0.5f, 0.6f, 0.7f, 0.8f});
        const Entity vLine = Entity::makeLine({4, 0}, {4, 10}); // hits right at sample (4, 5)
        const QVector<QPointF> stHits = intersect(stroke, vLine);
        QCOMPARE(stHits.size(), 1);
        QVERIFY(containsPt(stHits, {4, 5}));
    }

    void nonCurvesNeverIntersect()
    {
        const Entity pt = Entity::makePoint({5, 5});
        const Entity txt = Entity::makeText({0, 0}, QStringLiteral("FabCAD"), 4.0);
        const Entity line = Entity::makeLine({0, 0}, {10, 10});
        const Entity circ = Entity::makeCircle({5, 5}, 5.0);

        QVERIFY(intersect(pt, line).isEmpty());
        QVERIFY(intersect(txt, line).isEmpty());
        QVERIFY(intersect(txt, circ).isEmpty());
        QVERIFY(intersectExtended(pt, line).isEmpty());
        QVERIFY(intersectExtended(txt, line).isEmpty());
    }

    void curveParameterMonotonicAcrossAllCurveTypes()
    {
        // Line
        const Entity line = Entity::makeLine({10, 20}, {13, 24}); // length 5
        QVERIFY(std::abs(curveParameter(line, {10, 20}) - 0.0) < 1e-9);
        QVERIFY(std::abs(curveParameter(line, {11.5, 22}) - 2.5) < 1e-9);
        QVERIFY(std::abs(curveParameter(line, {13, 24}) - 5.0) < 1e-9);

        // Open and closed Polyline
        const Entity poly = Entity::makePolyline({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
        QVERIFY(std::abs(curveParameter(poly, {0, 0}) - 0.0) < 1e-9);
        QVERIFY(std::abs(curveParameter(poly, {5, 0}) - 5.0) < 1e-9);
        QVERIFY(std::abs(curveParameter(poly, {10, 4}) - 14.0) < 1e-9);
        QVERIFY(std::abs(curveParameter(poly, {0, 3}) - 37.0) < 1e-9);

        // Arc (positive and negative sweep)
        const Entity arcCw = Entity::makeArc({0, 0}, 10.0, 30.0, 120.0);
        QVERIFY(std::abs(curveParameter(arcCw, geom::pointAtAngle({0, 0}, 10.0, 30.0)) - 0.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(arcCw, geom::pointAtAngle({0, 0}, 10.0, 75.0)) - 45.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(arcCw, geom::pointAtAngle({0, 0}, 10.0, 150.0)) - 120.0) < 1e-6);

        const Entity arcCcw = Entity::makeArc({0, 0}, 10.0, 30.0, -90.0); // 30 -> -60 (300)
        QVERIFY(std::abs(curveParameter(arcCcw, geom::pointAtAngle({0, 0}, 10.0, 30.0)) - 0.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(arcCcw, geom::pointAtAngle({0, 0}, 10.0, 0.0)) - 30.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(arcCcw, geom::pointAtAngle({0, 0}, 10.0, 300.0)) - 90.0) < 1e-6);

        // Circle: 0..360
        const Entity circ = Entity::makeCircle({5, 5}, 8.0);
        QVERIFY(std::abs(curveParameter(circ, {13, 5}) - 0.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(circ, {5, 13}) - 90.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(circ, {-3, 5}) - 180.0) < 1e-6);
        QVERIFY(std::abs(curveParameter(circ, {5, -3}) - 270.0) < 1e-6);
    }
};

QTEST_GUILESS_MAIN(TstIntersect)
#include "tst_intersect.moc"
