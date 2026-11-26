#include "quadtree.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QSet>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace fab;

namespace {

bool bruteTouches(const QRectF &aIn, const QRectF &bIn)
{
    const QRectF a = aIn.normalized();
    const QRectF b = bIn.normalized();
    return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
}

bool bruteWithinRadius(const QRectF &bIn, QPointF c, double r)
{
    const QRectF b = bIn.normalized();
    const double dx = std::max({b.left() - c.x(), 0.0, c.x() - b.right()});
    const double dy = std::max({b.top() - c.y(), 0.0, c.y() - b.bottom()});
    return dx * dx + dy * dy <= r * r;
}

QSet<quint64> toSet(const QVector<quint64> &v)
{
    return QSet<quint64>(v.cbegin(), v.cend());
}

} // namespace

class TstQuadtree : public QObject
{
    Q_OBJECT
private slots:
    void basicInsertQueryRemove()
    {
        QuadTree qt(QRectF(-100, -100, 200, 200), 8, 4);
        QCOMPARE(qt.size(), 0);
        QVERIFY(!qt.contains(1));

        qt.insert(1, QRectF(10, 10, 20, 20));
        qt.insert(2, QRectF(-50, -50, 10, 10));
        QCOMPARE(qt.size(), 2);
        QVERIFY(qt.contains(1));
        QCOMPARE(qt.boundsOf(1), QRectF(10, 10, 20, 20));

        QCOMPARE(toSet(qt.query(QRectF(0, 0, 15, 15))), QSet<quint64>{1});
        QCOMPARE(toSet(qt.query(QRectF(-60, -60, 100, 100))), (QSet<quint64>{1, 2}));

        // Re-inserting an existing id replaces its bounds without duplicating.
        qt.insert(1, QRectF(60, 60, 5, 5));
        QCOMPARE(qt.size(), 2);
        QVERIFY(qt.query(QRectF(0, 0, 35, 35)).isEmpty());
        QCOMPARE(toSet(qt.query(QRectF(58, 58, 10, 10))), QSet<quint64>{1});

        QVERIFY(qt.remove(1));
        QVERIFY(!qt.remove(1));
        QCOMPARE(qt.size(), 1);
        qt.clear();
        QCOMPARE(qt.size(), 0);
    }

    void zeroAreaPointsAndLines()
    {
        QuadTree qt;
        qt.insert(10, QRectF(0, 0, 0, 0));     // origin point
        qt.insert(11, QRectF(25, 40, 0, 0));   // general point
        qt.insert(12, QRectF(10, 20, 30, 0));  // horizontal segment
        qt.insert(13, QRectF(15, -10, 0, 50)); // vertical segment

        QCOMPARE(toSet(qt.queryRadius(QPointF(0, 0), 0.0)), QSet<quint64>{10});
        QCOMPARE(toSet(qt.queryRadius(QPointF(25, 40), 0.0)), QSet<quint64>{11});
        QCOMPARE(toSet(qt.query(QRectF(25, 20, 0, 0))), QSet<quint64>{12});
        QCOMPARE(toSet(qt.queryRadius(QPointF(15, 20), 0.0)), (QSet<quint64>{12, 13}));
    }

    void unnormalizedBoundsAndQueries()
    {
        QuadTree qt;
        qt.insert(1, QRectF(30, 40, -20, -15)); // normalized: [10..30] x [25..40]
        QCOMPARE(qt.boundsOf(1), QRectF(10, 25, 20, 15));
        QCOMPARE(toSet(qt.query(QRectF(25, 35, -10, -5))), QSet<quint64>{1});
    }

    void overflowItemsOutsideWorld()
    {
        QuadTree qt(QRectF(-100, -100, 200, 200), 6, 4);
        qt.insert(1, QRectF(500, 500, 10, 10));  // wholly outside
        qt.insert(2, QRectF(90, 0, 20, 10));     // straddles world boundary
        qt.insert(3, QRectF(10, 10, 5, 5));      // inside

        QCOMPARE(qt.size(), 3);
        QCOMPARE(toSet(qt.queryRadius(QPointF(505, 505), 2.0)), QSet<quint64>{1});
        QCOMPARE(toSet(qt.queryRadius(QPointF(105, 5), 2.0)), QSet<quint64>{2});

        // Update from overflow into world and back out.
        qt.update(1, QRectF(0, 0, 5, 5));
        QVERIFY(qt.queryRadius(QPointF(505, 505), 10.0).isEmpty());
        QCOMPARE(toSet(qt.queryRadius(QPointF(2, 2), 2.0)), QSet<quint64>{1});

        qt.update(3, QRectF(-9000, -9000, 4, 4));
        QCOMPARE(toSet(qt.queryRadius(QPointF(-8998, -8998), 3.0)), QSet<quint64>{3});
        QVERIFY(qt.remove(1));
        QVERIFY(qt.remove(2));
        QVERIFY(qt.remove(3));
        QCOMPARE(qt.size(), 0);
    }

    void edgeQueriesAndDeepSplitCollapse()
    {
        QuadTree qt(QRectF(-500, -500, 1000, 1000), 12, 2);
        // Insert 30 identical points forcing splits all the way to maxDepth.
        for (quint64 i = 1; i <= 30; ++i)
            qt.insert(i, QRectF(12.34, 56.78, 0.0, 0.0));
        QCOMPARE(qt.size(), 30);
        QCOMPARE(qt.queryRadius(QPointF(12.34, 56.78), 0.01).size(), 30);

        // Invalid queries return empty cleanly.
        QVERIFY(qt.queryRadius(QPointF(12.34, 56.78), -1.0).isEmpty());
        QVERIFY(qt.queryRadius(QPointF(12.34, 56.78), std::numeric_limits<double>::quiet_NaN()).isEmpty());

        for (quint64 i = 1; i <= 30; ++i)
            QVERIFY(qt.remove(i));
        QCOMPARE(qt.size(), 0);
        QVERIFY(qt.query(QRectF(-500, -500, 1000, 1000)).isEmpty());
    }

    void matchesBruteForce2000ItemsAndSubMsBenchmark()
    {
        QuadTree qt(QRectF(-5000, -5000, 10000, 10000), 12, 8);
        QRandomGenerator rng(20261126u);
        QHash<quint64, QRectF> items;
        items.reserve(2000);

        for (quint64 id = 1; id <= 2000; ++id) {
            const int kind = rng.bounded(10);
            double x = rng.bounded(9600.0) - 4800.0;
            double y = rng.bounded(9600.0) - 4800.0;
            double w = 0.0;
            double h = 0.0;
            if (kind == 0) {
                // Zero-area point
                w = 0.0;
                h = 0.0;
            } else if (kind == 1) {
                // Overflow item outside world
                x = 5200.0 + rng.bounded(500.0);
                y = -5300.0 - rng.bounded(500.0);
                w = rng.bounded(20.0);
                h = rng.bounded(20.0);
            } else if (kind < 5) {
                // Axis-aligned segment or small entity
                w = rng.bounded(15.0);
                h = (kind == 2) ? 0.0 : rng.bounded(15.0);
            } else {
                // Medium CAD entity bounds
                w = 1.0 + rng.bounded(120.0);
                h = 1.0 + rng.bounded(120.0);
            }
            const QRectF b(x, y, w, h);
            qt.insert(id, b);
            items.insert(id, b.normalized());
        }

        // Mutate 200 items via update and remove/reinsert to exercise tree updates.
        for (quint64 id = 1; id <= 200; ++id) {
            const QRectF b(rng.bounded(8000.0) - 4000.0, rng.bounded(8000.0) - 4000.0,
                           rng.bounded(40.0), rng.bounded(40.0));
            qt.update(id, b);
            items.insert(id, b.normalized());
        }
        QCOMPARE(qt.size(), 2000);

        // Verify 100 random rect queries against brute force.
        for (int q = 0; q < 100; ++q) {
            const QRectF area(rng.bounded(10400.0) - 5200.0, rng.bounded(10400.0) - 5200.0,
                              rng.bounded(600.0), rng.bounded(600.0));
            QSet<quint64> expected;
            for (auto it = items.cbegin(); it != items.cend(); ++it) {
                if (bruteTouches(it.value(), area))
                    expected.insert(it.key());
            }
            const QVector<quint64> got = qt.query(area);
            QCOMPARE(got.size(), expected.size());
            QCOMPARE(toSet(got), expected);
        }

        // Verify 100 random radius queries against brute force.
        for (int q = 0; q < 100; ++q) {
            const QPointF center(rng.bounded(10400.0) - 5200.0, rng.bounded(10400.0) - 5200.0);
            const double radius = rng.bounded(250.0);
            QSet<quint64> expected;
            for (auto it = items.cbegin(); it != items.cend(); ++it) {
                if (bruteWithinRadius(it.value(), center, radius))
                    expected.insert(it.key());
            }
            const QVector<quint64> got = qt.queryRadius(center, radius);
            QCOMPARE(got.size(), expected.size());
            QCOMPARE(toSet(got), expected);
        }

        // Sub-millisecond query benchmark across 1,000 realistic hit/snap radius queries.
        QVector<QPointF> queryPts;
        queryPts.reserve(1000);
        for (int i = 0; i < 1000; ++i)
            queryPts.append(QPointF(rng.bounded(9000.0) - 4500.0, rng.bounded(9000.0) - 4500.0));

        int totalHits = 0;
        QElapsedTimer timer;
        timer.start();
        for (const QPointF &pt : queryPts)
            totalHits += qt.queryRadius(pt, 5.0).size();
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double avgMs = (double(elapsedNs) / 1e6) / double(queryPts.size());
        QVERIFY2(totalHits >= 0, "prevent dead-code elimination");
        QVERIFY2(avgMs < 1.0, qPrintable(QStringLiteral("Average query took %1 ms (>= 1 ms)").arg(avgMs)));
    }
};

QTEST_GUILESS_MAIN(TstQuadtree)
#include "tst_quadtree.moc"
