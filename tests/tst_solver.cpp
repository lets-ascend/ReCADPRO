#include "constraint.h"
#include "document.h"
#include "geometry.h"
#include "solver.h"

#include <QTest>
#include <QUndoStack>

#include <cmath>

using namespace fab;

namespace {

Constraint makeC(ConstraintId id, ConstraintType type, const QVector<EntityRef> &refs, double val = 0.0)
{
    Constraint c;
    c.id = id;
    c.type = type;
    c.refs = refs;
    c.value = val;
    return c;
}

QHash<EntityId, Entity> applyChanges(const QVector<Entity> &orig, const SolveResult &res)
{
    QHash<EntityId, Entity> map;
    for (const Entity &e : orig)
        map.insert(e.id, e);
    for (const Entity &e : res.changed)
        map.insert(e.id, e);
    return map;
}

} // namespace

class TstSolver : public QObject
{
    Q_OBJECT
private slots:
    void parameterCountsAndEmptySolve()
    {
        QCOMPARE(Solver::parameterCount(Entity::makePoint({1, 2})), 2);
        QCOMPARE(Solver::parameterCount(Entity::makeLine({0, 0}, {10, 0})), 4);
        QCOMPARE(Solver::parameterCount(Entity::makeCircle({0, 0}, 5)), 3);
        QCOMPARE(Solver::parameterCount(Entity::makeArc({0, 0}, 5, 0, 90)), 5);
        QCOMPARE(Solver::parameterCount(Entity::makePolyline({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, true)), 8);
        QCOMPARE(Solver::parameterCount(Entity::makeStroke({{0, 0}, {5, 5}}, {1.f, 1.f})), 0);
        QCOMPARE(Solver::parameterCount(Entity::makeText({0, 0}, QStringLiteral("Hi"), 3.5)), 0);

        const SolveResult empty = Solver::solve({}, {});
        QVERIFY(empty.converged);
        QCOMPARE(empty.dof, 0);
        QCOMPARE(empty.overall, DofState::Under);
        QVERIFY(empty.changed.isEmpty());

        Entity stroke = Entity::makeStroke({{0, 0}, {10, 10}}, {0.5f, 0.5f});
        stroke.id = 1;
        Entity text = Entity::makeText({5, 5}, QStringLiteral("Note"), 4.0);
        text.id = 2;
        const SolveResult nonParam = Solver::solve({stroke, text}, {});
        QVERIFY(nonParam.converged);
        QCOMPARE(nonParam.dof, 0);
        QCOMPARE(nonParam.entityState.value(1), DofState::Full);
        QCOMPARE(nonParam.entityState.value(2), DofState::Full);
        QCOMPARE(nonParam.overall, DofState::Under);
        QVERIFY(nonParam.changed.isEmpty());
    }

    void constraintApplicableAndMeasure()
    {
        Entity pt = Entity::makePoint({10, 15});
        pt.id = 1;
        Entity l1 = Entity::makeLine({0, 0}, {20, 0});
        l1.id = 2;
        Entity l2 = Entity::makeLine({0, 0}, {10, 10 * std::sqrt(3.0)}); // 60 deg
        l2.id = 3;
        Entity circ = Entity::makeCircle({30, 40}, 12.5);
        circ.id = 4;
        Entity arc = Entity::makeArc({0, 0}, 8.0, 0.0, 90.0);
        arc.id = 5;
        Entity poly = Entity::makePolyline({{0, 0}, {10, 0}, {10, 10}}, false);
        poly.id = 6;
        Entity stroke = Entity::makeStroke({{0, 0}, {5, 5}}, {1.f, 1.f});
        stroke.id = 7;

        const QVector<Entity> all = {pt, l1, l2, circ, arc, poly, stroke};
        const EntityLookup lookup = [&](EntityId id) -> const Entity * {
            for (const Entity &e : all) {
                if (e.id == id)
                    return &e;
            }
            return nullptr;
        };

        // Valid cases (including reversed operand order for asymmetric constraints).
        QVERIFY(constraintApplicable(ConstraintType::Coincident, {{1, 0}, {2, 1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Coincident, {{1, 0}, {2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Coincident, {{4, -1}, {1, 0}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Coincident, {{1, 0}, {5, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Horizontal, {{2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Horizontal, {{1, 0}, {5, 2}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Vertical, {{2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Parallel, {{2, -1}, {3, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Perpendicular, {{2, -1}, {3, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Tangent, {{2, -1}, {4, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Tangent, {{5, -1}, {2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Tangent, {{4, -1}, {5, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Equal, {{2, -1}, {3, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Equal, {{4, -1}, {5, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Concentric, {{4, -1}, {5, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Concentric, {{1, 0}, {4, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Concentric, {{5, -1}, {1, 0}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Fixed, {{2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Fixed, {{6, 2}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Distance, {{1, 0}, {2, 1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::PointLineDistance, {{1, 0}, {2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::PointLineDistance, {{2, -1}, {1, 0}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Length, {{2, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Radius, {{4, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Diameter, {{5, -1}}, lookup));
        QVERIFY(constraintApplicable(ConstraintType::Angle, {{2, -1}, {3, -1}}, lookup));

        // Invalid cases: wrong count, out-of-range handles, duplicate refs, non-parametric, wrong kinds.
        QVERIFY(!constraintApplicable(ConstraintType::Horizontal, {}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Horizontal, {{4, -1}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Coincident, {{1, 0}, {1, 0}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Coincident, {{2, 0}, {2, -1}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Coincident, {{1, 0}, {6, -1}}, lookup)); // polyline body not curve[-1]
        QVERIFY(!constraintApplicable(ConstraintType::Parallel, {{2, -1}, {2, -1}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Parallel, {{2, 0}, {3, 0}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Equal, {{2, -1}, {4, -1}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Fixed, {{2, 5}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Fixed, {{2, -2}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Fixed, {{7, -1}}, lookup)); // stroke not parametric
        QVERIFY(!constraintApplicable(ConstraintType::Fixed, {{999, -1}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Length, {{2, 0}}, lookup));
        QVERIFY(!constraintApplicable(ConstraintType::Radius, {{4, 0}}, lookup));

        // Measurements.
        QVERIFY(!measureConstraint(ConstraintType::Horizontal, {{2, -1}}, lookup).has_value());
        QVERIFY(!measureConstraint(ConstraintType::Length, {{4, -1}}, lookup).has_value());
        QVERIFY(std::abs(*measureConstraint(ConstraintType::Length, {{2, -1}}, lookup) - 20.0) < 1e-9);
        QVERIFY(std::abs(*measureConstraint(ConstraintType::Radius, {{4, -1}}, lookup) - 12.5) < 1e-9);
        QVERIFY(std::abs(*measureConstraint(ConstraintType::Diameter, {{5, -1}}, lookup) - 16.0) < 1e-9);
        QVERIFY(std::abs(*measureConstraint(ConstraintType::PointLineDistance, {{1, 0}, {2, -1}}, lookup) - 15.0) < 1e-9);
        QVERIFY(std::abs(*measureConstraint(ConstraintType::Distance, {{5, 1}, {5, 2}}, lookup) - 8.0 * std::sqrt(2.0))
                < 1e-9);
        QVERIFY(std::abs(*measureConstraint(ConstraintType::Angle, {{2, -1}, {3, -1}}, lookup) - 60.0) < 1e-9);
    }

    void fullyConstrainedRectangleRedundancyAndConflict()
    {
        // Skewed initial quadrilateral -> solved into exact 60 x 35 rectangle anchored at (10, 20).
        Entity b = Entity::makeLine({11, 21}, {68, 24});
        b.id = 1;
        Entity r = Entity::makeLine({72, 22}, {69, 58});
        r.id = 2;
        Entity t = Entity::makeLine({71, 56}, {8, 53});
        t.id = 3;
        Entity l = Entity::makeLine({12, 54}, {9, 19});
        l.id = 4;
        const QVector<Entity> ents = {b, r, t, l};

        QVector<Constraint> cs = {
            makeC(1, ConstraintType::Coincident, {{1, 1}, {2, 0}}),
            makeC(2, ConstraintType::Coincident, {{2, 1}, {3, 0}}),
            makeC(3, ConstraintType::Coincident, {{3, 1}, {4, 0}}),
            makeC(4, ConstraintType::Coincident, {{4, 1}, {1, 0}}),
            makeC(5, ConstraintType::Horizontal, {{1, -1}}),
            makeC(6, ConstraintType::Horizontal, {{3, -1}}),
            makeC(7, ConstraintType::Vertical, {{2, -1}}),
            makeC(8, ConstraintType::Vertical, {{4, -1}}),
            makeC(9, ConstraintType::Fixed, {{1, 0}}), // pins (11, 21)
            makeC(10, ConstraintType::Length, {{1, -1}}, 60.0),
            makeC(11, ConstraintType::Length, {{2, -1}}, 35.0),
        };

        const SolveResult res = Solver::solve(ents, cs);
        QVERIFY(res.converged);
        QVERIFY(res.residual < 1e-12);
        QCOMPARE(res.dof, 0);
        QCOMPARE(res.overall, DofState::Full);
        for (EntityId id : {EntityId(1), EntityId(2), EntityId(3), EntityId(4)})
            QCOMPARE(res.entityState.value(id), DofState::Full);
        for (const Constraint &c : cs)
            QCOMPARE(res.constraintState.value(c.id), ConstraintState::Ok);

        const auto solved = applyChanges(ents, res);
        QVERIFY(geom::distance(solved[1].pts[0], {11, 21}) < 1e-7);
        QVERIFY(geom::distance(solved[1].pts[1], {71, 21}) < 1e-7);
        QVERIFY(geom::distance(solved[2].pts[1], {71, 56}) < 1e-7);
        QVERIFY(geom::distance(solved[3].pts[1], {11, 56}) < 1e-7);

        // Adding a redundant Equal(top, bottom) marks it Redundant and touched entities Over.
        QVector<Constraint> redCs = cs;
        redCs.append(makeC(12, ConstraintType::Length, {{3, -1}}, 60.0));
        const SolveResult redRes = Solver::solve(ents, redCs);
        QVERIFY(redRes.converged);
        QCOMPARE(redRes.constraintState.value(12), ConstraintState::Redundant);
        QCOMPARE(redRes.entityState.value(3), DofState::Over);
        QCOMPARE(redRes.overall, DofState::Over);

        // Changing that extra Length to 80.0 creates a genuine conflict.
        QVector<Constraint> confCs = cs;
        confCs.append(makeC(13, ConstraintType::Length, {{3, -1}}, 80.0));
        const SolveResult confRes = Solver::solve(ents, confCs);
        QVERIFY(!confRes.converged);
        QCOMPARE(confRes.constraintState.value(13), ConstraintState::Conflicting);
        QCOMPARE(confRes.entityState.value(3), DofState::Over);
        QCOMPARE(confRes.overall, DofState::Over);
    }

    void pointOnLineCircleArcAndPointLineDistance()
    {
        Entity axis = Entity::makeLine({0, 10}, {50, 10});
        axis.id = 1;
        Entity circ = Entity::makeCircle({20, 10}, 25.0);
        circ.id = 2;
        Entity pt = Entity::makePoint({32, 30}); // positive y side
        pt.id = 3;
        Entity arc = Entity::makeArc({0, 0}, 10.0, 0.0, 90.0);
        arc.id = 4;
        Entity ptOnArc = Entity::makePoint({6, 6});
        ptOnArc.id = 5;

        const QVector<Entity> ents = {axis, circ, pt, arc, ptOnArc};
        const QVector<Constraint> cs = {
            makeC(1, ConstraintType::Fixed, {{1, -1}}),
            makeC(2, ConstraintType::Fixed, {{2, -1}}),
            makeC(3, ConstraintType::Coincident, {{3, 0}, {2, -1}}),          // |pt - (20,10)| = 25
            makeC(4, ConstraintType::PointLineDistance, {{3, 0}, {1, -1}}, 15.0), // |pt.y - 10| = 15 => y = 25, x = 40
            makeC(5, ConstraintType::Fixed, {{4, -1}}),
            makeC(6, ConstraintType::Coincident, {{5, 0}, {4, -1}}),
            makeC(7, ConstraintType::Horizontal, {{5, 0}, {4, 0}}),           // y = 0 => ptOnArc = (10, 0)
        };

        const SolveResult res = Solver::solve(ents, cs);
        QVERIFY(res.converged);
        QCOMPARE(res.dof, 0);
        QCOMPARE(res.overall, DofState::Full);
        const auto solved = applyChanges(ents, res);
        QVERIFY(geom::distance(solved[3].pts[0], {40.0, 25.0}) < 1e-7);
        QVERIFY(geom::distance(solved[5].pts[0], {10.0, 0.0}) < 1e-7);
    }

    void parallelPerpendicularAndAngleFromOrthogonalStarts()
    {
        // Two initially perpendicular lines constrained Parallel must not stall at zero gradient.
        Entity a = Entity::makeLine({0, 0}, {20, 0});
        a.id = 1;
        Entity b = Entity::makeLine({5, 5}, {5, 25});
        b.id = 2;
        const SolveResult parRes = Solver::solve(
            {a, b},
            {makeC(1, ConstraintType::Fixed, {{1, -1}}), makeC(2, ConstraintType::Fixed, {{2, 0}}),
             makeC(3, ConstraintType::Length, {{2, -1}}, 20.0), makeC(4, ConstraintType::Parallel, {{1, -1}, {2, -1}})});
        QVERIFY(parRes.converged);
        const auto parSolved = applyChanges({a, b}, parRes);
        QVERIFY(std::abs(parSolved[2].pts[1].y() - parSolved[2].pts[0].y()) < 1e-7);
        QVERIFY(std::abs(geom::distance(parSolved[2].pts[0], parSolved[2].pts[1]) - 20.0) < 1e-7);

        // Two initially parallel lines constrained Perpendicular must also converge cleanly.
        Entity c = Entity::makeLine({0, 10}, {20, 10});
        c.id = 3;
        const SolveResult perpRes = Solver::solve(
            {a, c},
            {makeC(1, ConstraintType::Fixed, {{1, -1}}), makeC(2, ConstraintType::Fixed, {{3, 0}}),
             makeC(3, ConstraintType::Length, {{3, -1}}, 20.0),
             makeC(4, ConstraintType::Perpendicular, {{1, -1}, {3, -1}})});
        QVERIFY(perpRes.converged);
        const auto perpSolved = applyChanges({a, c}, perpRes);
        QVERIFY(std::abs(perpSolved[3].pts[1].x() - perpSolved[3].pts[0].x()) < 1e-7);

        // Angle constraint at 45 degrees and 135 degrees.
        Entity d = Entity::makeLine({0, 0}, {18, 3});
        d.id = 4;
        const SolveResult angRes = Solver::solve(
            {a, d},
            {makeC(1, ConstraintType::Fixed, {{1, -1}}), makeC(2, ConstraintType::Fixed, {{4, 0}}),
             makeC(3, ConstraintType::Length, {{4, -1}}, 20.0),
             makeC(4, ConstraintType::Angle, {{1, -1}, {4, -1}}, 135.0)});
        QVERIFY(angRes.converged);
        const auto angSolved = applyChanges({a, d}, angRes);
        const QPointF expectedEnd(-20.0 * std::cos(geom::degToRad(45.0)), 20.0 * std::sin(geom::degToRad(45.0)));
        QVERIFY(geom::distance(angSolved[4].pts[1], expectedEnd) < 1e-6);
    }

    void tangencyLineCircleExternalAndInternalCircles()
    {
        // 1. Line-circle tangency keeping initial side (even starting near/on line).
        Entity line = Entity::makeLine({0, 0}, {100, 0});
        line.id = 1;
        Entity circ = Entity::makeCircle({30, 4}, 12.0);
        circ.id = 2;
        const SolveResult lcRes = Solver::solve(
            {line, circ},
            {makeC(1, ConstraintType::Fixed, {{1, -1}}), makeC(2, ConstraintType::Radius, {{2, -1}}, 12.0),
             makeC(3, ConstraintType::Vertical, {{2, 0}, {1, 0}}), // cx = 0
             makeC(4, ConstraintType::Tangent, {{1, -1}, {2, -1}})});
        QVERIFY(lcRes.converged);
        const auto lcSolved = applyChanges({line, circ}, lcRes);
        QVERIFY(geom::distance(lcSolved[2].pts[0], {0.0, 12.0}) < 1e-7);

        // 2. External circle-circle tangency: |c2 - c1| = r1 + r2 = 30.
        Entity c1 = Entity::makeCircle({0, 0}, 20.0);
        c1.id = 10;
        Entity c2 = Entity::makeCircle({26, 0}, 10.0);
        c2.id = 11;
        const SolveResult extRes = Solver::solve(
            {c1, c2},
            {makeC(1, ConstraintType::Fixed, {{10, -1}}), makeC(2, ConstraintType::Radius, {{11, -1}}, 10.0),
             makeC(3, ConstraintType::Horizontal, {{10, 0}, {11, 0}}),
             makeC(4, ConstraintType::Tangent, {{10, -1}, {11, -1}})});
        QVERIFY(extRes.converged);
        const auto extSolved = applyChanges({c1, c2}, extRes);
        QVERIFY(geom::distance(extSolved[11].pts[0], {30.0, 0.0}) < 1e-7);

        // 3. Internal circle-circle tangency: c3 starts inside c1 at (12, 0), r3 = 5 => |c3 - c1| = 20 - 5 = 15.
        Entity c3 = Entity::makeCircle({12, 0}, 5.0);
        c3.id = 12;
        const SolveResult intRes = Solver::solve(
            {c1, c3},
            {makeC(1, ConstraintType::Fixed, {{10, -1}}), makeC(2, ConstraintType::Diameter, {{12, -1}}, 10.0),
             makeC(3, ConstraintType::Horizontal, {{10, 0}, {12, 0}}),
             makeC(4, ConstraintType::Tangent, {{10, -1}, {12, -1}})});
        QVERIFY(intRes.converged);
        const auto intSolved = applyChanges({c1, c3}, intRes);
        QVERIFY(geom::distance(intSolved[12].pts[0], {15.0, 0.0}) < 1e-7);
        QVERIFY(std::abs(intSolved[12].radius - 5.0) < 1e-7);
    }

    void arcEndpointsFilletAndSpanSignPreservation()
    {
        // Right-angle corner filleted by an arc of radius 10:
        // Horizontal line (0,0)->(30,0), CW arc (span > 0) from (30,0) to (40,10) with centre (30,10),
        // Vertical line (40,10)->(40,40). Perturb initial positions and solve!
        Entity l1 = Entity::makeLine({0, 0}, {27, 1});
        l1.id = 1;
        Entity arcCw = Entity::makeArc({28, 12}, 9.0, -80.0, 85.0); // positive span
        arcCw.id = 2;
        Entity l2 = Entity::makeLine({39, 13}, {41, 40});
        l2.id = 3;

        const QVector<Entity> ents = {l1, arcCw, l2};
        const QVector<Constraint> cs = {
            makeC(1, ConstraintType::Fixed, {{1, 0}}),
            makeC(2, ConstraintType::Horizontal, {{1, -1}}),
            makeC(3, ConstraintType::Length, {{1, -1}}, 30.0),
            makeC(4, ConstraintType::Coincident, {{1, 1}, {2, 1}}), // l1.end == arc.start
            makeC(5, ConstraintType::Tangent, {{1, -1}, {2, -1}}),
            makeC(6, ConstraintType::Radius, {{2, -1}}, 10.0),
            makeC(7, ConstraintType::Coincident, {{2, 2}, {3, 0}}), // arc.end == l2.start
            makeC(8, ConstraintType::Tangent, {{3, -1}, {2, -1}}),
            makeC(9, ConstraintType::Vertical, {{3, -1}}),
            makeC(10, ConstraintType::Length, {{3, -1}}, 30.0),
        };

        const SolveResult res = Solver::solve(ents, cs);
        QVERIFY(res.converged);
        QCOMPARE(res.dof, 0);
        QCOMPARE(res.overall, DofState::Full);

        const auto solved = applyChanges(ents, res);
        const Entity &sa = solved[2];
        QVERIFY(sa.spanDeg > 0.0 && sa.spanDeg <= 360.0);
        QVERIFY(std::abs(sa.spanDeg - 90.0) < 1e-6);
        QVERIFY(geom::distance(sa.pts[0], {30.0, 10.0}) < 1e-6);
        QVERIFY(geom::distance(sa.handlePos(1), {30.0, 0.0}) < 1e-6);
        QVERIFY(geom::distance(sa.handlePos(2), {40.0, 10.0}) < 1e-6);
        QVERIFY(geom::distance(solved[3].pts[1], {40.0, 40.0}) < 1e-6);

        // Negative span arc keeps its negative span sign and |span| in (0, 360].
        Entity arcCcw = Entity::makeArc({2, -1}, 8.0, 85.0, -80.0);
        arcCcw.id = 10;
        Entity ptS = Entity::makePoint({0, 10});
        ptS.id = 11;
        Entity ptE = Entity::makePoint({10, 0});
        ptE.id = 12;
        const SolveResult ccwRes = Solver::solve(
            {arcCcw, ptS, ptE},
            {makeC(1, ConstraintType::Fixed, {{11, -1}}), makeC(2, ConstraintType::Fixed, {{12, -1}}),
             makeC(3, ConstraintType::Fixed, {{10, 0}}), // pin centre at (2, -1)? Wait: let centre move to (0,0)
             makeC(4, ConstraintType::Radius, {{10, -1}}, 10.0),
             makeC(5, ConstraintType::Coincident, {{10, 1}, {11, 0}}),
             makeC(6, ConstraintType::Coincident, {{10, 2}, {12, 0}})});
        // Wait: above fixed (10,0) at (2,-1) cannot reach (0,10) and (10,0) with r=10 — test conflict!
        QVERIFY(!ccwRes.converged);
        QCOMPARE(ccwRes.overall, DofState::Over);

        // Now allow centre at (0, 0) via Concentric with origin point!
        Entity origin = Entity::makePoint({0, 0});
        origin.id = 13;
        const SolveResult ccwOk = Solver::solve(
            {arcCcw, ptS, ptE, origin},
            {makeC(1, ConstraintType::Fixed, {{11, -1}}), makeC(2, ConstraintType::Fixed, {{12, -1}}),
             makeC(3, ConstraintType::Fixed, {{13, -1}}),
             makeC(4, ConstraintType::Concentric, {{13, 0}, {10, -1}}),
             makeC(5, ConstraintType::Radius, {{10, -1}}, 10.0),
             makeC(6, ConstraintType::Coincident, {{10, 1}, {11, 0}}),
             makeC(7, ConstraintType::Coincident, {{10, 2}, {12, 0}})});
        QVERIFY(ccwOk.converged);
        const Entity &saCcw = applyChanges({arcCcw, ptS, ptE, origin}, ccwOk)[10];
        QVERIFY(saCcw.spanDeg < 0.0 && std::abs(saCcw.spanDeg) <= 360.0);
        QVERIFY(std::abs(saCcw.spanDeg - (-90.0)) < 1e-6);
        QVERIFY(geom::distance(saCcw.handlePos(1), {0.0, 10.0}) < 1e-6);
        QVERIFY(geom::distance(saCcw.handlePos(2), {10.0, 0.0}) < 1e-6);
    }

    void polylineAndIndependentClusters()
    {
        // Cluster 1: 3-vertex L-shaped polyline, fully constrained (6 params, 6 eq -> DOF 0).
        Entity poly = Entity::makePolyline({{1, 1}, {18, 3}, {19, 28}}, false);
        poly.id = 1;
        // Cluster 2: two equal concentric circles with free shared centre & radius (3 DOF).
        Entity c1 = Entity::makeCircle({100, 100}, 10.0);
        c1.id = 2;
        Entity c2 = Entity::makeCircle({105, 98}, 14.0);
        c2.id = 3;
        // Unconstrained line: 4 DOF, must NOT move at all.
        Entity freeLine = Entity::makeLine({200, 50}, {230, 70});
        freeLine.id = 4;

        const QVector<Entity> ents = {poly, c1, c2, freeLine};
        const QVector<Constraint> cs = {
            makeC(1, ConstraintType::Fixed, {{1, 0}}),                 // pins vertex 0 at (1, 1) [2 eq]
            makeC(2, ConstraintType::Horizontal, {{1, 0}, {1, 1}}),    // y1 = 1 [1 eq]
            makeC(3, ConstraintType::Distance, {{1, 0}, {1, 1}}, 20.0), // x1 = 21 [1 eq]
            makeC(4, ConstraintType::Vertical, {{1, 1}, {1, 2}}),      // x2 = 21 [1 eq]
            makeC(5, ConstraintType::Distance, {{1, 1}, {1, 2}}, 30.0), // y2 = 31 [1 eq]
            makeC(6, ConstraintType::Concentric, {{2, -1}, {3, -1}}),  // [2 eq]
            makeC(7, ConstraintType::Equal, {{2, -1}, {3, -1}}),       // [1 eq]
        };

        const SolveResult res = Solver::solve(ents, cs);
        QVERIFY(res.converged);
        // DOF = 0 (poly) + (6 - 3 = 3) (circles) + 4 (freeLine) = 7.
        QCOMPARE(res.dof, 7);
        QCOMPARE(res.entityState.value(1), DofState::Full);
        QCOMPARE(res.entityState.value(2), DofState::Under);
        QCOMPARE(res.entityState.value(3), DofState::Under);
        QCOMPARE(res.entityState.value(4), DofState::Under);
        QCOMPARE(res.overall, DofState::Under);

        // freeLine was not touched and must not appear in res.changed.
        for (const Entity &ch : res.changed)
            QVERIFY(ch.id != 4);

        const auto solved = applyChanges(ents, res);
        QVERIFY(geom::distance(solved[1].pts[0], {1.0, 1.0}) < 1e-7);
        QVERIFY(geom::distance(solved[1].pts[1], {21.0, 1.0}) < 1e-7);
        QVERIFY(geom::distance(solved[1].pts[2], {21.0, 31.0}) < 1e-7);
        QVERIFY(geom::distance(solved[2].pts[0], solved[3].pts[0]) < 1e-7);
        QVERIFY(std::abs(solved[2].radius - solved[3].radius) < 1e-7);
    }

    void softDraggingConstrainedAndUnconstrained()
    {
        // Crank arm: pivot fixed at (0, 0), length = 50, initially at (50, 0), dragged far out to (0, 200).
        // Hard constraints must win: end lands at (0, 50) with exact length 50.0.
        Entity crank = Entity::makeLine({0, 0}, {50, 0});
        crank.id = 1;
        Entity freeLine = Entity::makeLine({10, 10}, {20, 10});
        freeLine.id = 2;
        Entity wholeDragLine = Entity::makeLine({5, 5}, {15, 5});
        wholeDragLine.id = 3;

        SolveOptions opt;
        opt.drags = {
            DragTarget{{1, 1}, QPointF(0, 200)},
            DragTarget{{2, 1}, QPointF(25, 30)},
            DragTarget{{3, -1}, QPointF(105, 105)}, // translates whole unconstrained entity by (100, 100)
        };

        const SolveResult res = Solver::solve(
            {crank, freeLine, wholeDragLine},
            {makeC(1, ConstraintType::Fixed, {{1, 0}}), makeC(2, ConstraintType::Length, {{1, -1}}, 50.0)}, opt);

        QVERIFY(res.converged);
        QVERIFY(res.residual < 1e-12);
        const auto solved = applyChanges({crank, freeLine, wholeDragLine}, res);
        QVERIFY(geom::distance(solved[1].pts[0], {0.0, 0.0}) < 1e-9);
        QVERIFY(geom::distance(solved[1].pts[1], {0.0, 50.0}) < 1e-5);
        QVERIFY(std::abs(geom::distance(solved[1].pts[0], solved[1].pts[1]) - 50.0) < 1e-9);

        QCOMPARE(solved[2].pts[0], QPointF(10, 10));
        QCOMPARE(solved[2].pts[1], QPointF(25, 30));

        QCOMPARE(solved[3].pts[0], QPointF(105, 105));
        QCOMPARE(solved[3].pts[1], QPointF(115, 105));
    }

    void equilateralTriangleFixedWholeAndNonIntersectingCircles()
    {
        // 1. Equilateral triangle via Equal(line, line) + Length = 20: apex lands at (10, 10*sqrt(3)).
        Entity s1 = Entity::makeLine({0, 0}, {18, 1});
        s1.id = 1;
        Entity s2 = Entity::makeLine({19, 2}, {9, 16});
        s2.id = 2;
        Entity s3 = Entity::makeLine({8, 15}, {1, -1});
        s3.id = 3;
        const QVector<Entity> tri = {s1, s2, s3};
        const SolveResult triRes = Solver::solve(
            tri,
            {makeC(1, ConstraintType::Fixed, {{1, 0}}),
             makeC(2, ConstraintType::Horizontal, {{1, -1}}),
             makeC(3, ConstraintType::Length, {{1, -1}}, 20.0),
             makeC(4, ConstraintType::Coincident, {{1, 1}, {2, 0}}),
             makeC(5, ConstraintType::Coincident, {{2, 1}, {3, 0}}),
             makeC(6, ConstraintType::Coincident, {{3, 1}, {1, 0}}),
             makeC(7, ConstraintType::Equal, {{1, -1}, {2, -1}}),
             makeC(8, ConstraintType::Equal, {{2, -1}, {3, -1}})});
        QVERIFY(triRes.converged);
        QCOMPARE(triRes.dof, 0);
        QCOMPARE(triRes.overall, DofState::Full);
        const auto triSolved = applyChanges(tri, triRes);
        QVERIFY(geom::distance(triSolved[2].pts[1], {10.0, 10.0 * std::sqrt(3.0)}) < 1e-6);

        // 2. Fixed whole entity freezes all parameters; duplicate Fixed(-1) is Redundant -> Over.
        SolveOptions dragOpt;
        dragOpt.drags = {DragTarget{{1, 1}, QPointF(99, 99)}};
        const SolveResult fixedRes = Solver::solve({s1}, {makeC(1, ConstraintType::Fixed, {{1, -1}})}, dragOpt);
        QVERIFY(fixedRes.converged);
        QCOMPARE(fixedRes.dof, 0);
        QCOMPARE(fixedRes.entityState.value(1), DofState::Full);
        QCOMPARE(fixedRes.overall, DofState::Full);
        QVERIFY(fixedRes.changed.isEmpty());

        const SolveResult dupFixed = Solver::solve(
            {s1}, {makeC(1, ConstraintType::Fixed, {{1, -1}}), makeC(2, ConstraintType::Fixed, {{1, -1}})});
        QCOMPARE(dupFixed.constraintState.value(2), ConstraintState::Redundant);
        QCOMPARE(dupFixed.entityState.value(1), DofState::Over);
        QCOMPARE(dupFixed.overall, DofState::Over);

        // 3. Point constrained onto two non-intersecting fixed circles -> Conflicting & Over.
        Entity cA = Entity::makeCircle({0, 0}, 5.0);
        cA.id = 10;
        Entity cB = Entity::makeCircle({20, 0}, 5.0);
        cB.id = 11;
        Entity pt = Entity::makePoint({10, 4});
        pt.id = 12;
        const SolveResult disjRes = Solver::solve(
            {cA, cB, pt},
            {makeC(1, ConstraintType::Fixed, {{10, -1}}), makeC(2, ConstraintType::Fixed, {{11, -1}}),
             makeC(3, ConstraintType::Coincident, {{12, 0}, {10, -1}}),
             makeC(4, ConstraintType::Coincident, {{12, 0}, {11, -1}})});
        QVERIFY(!disjRes.converged);
        QCOMPARE(disjRes.entityState.value(12), DofState::Over);
        QCOMPARE(disjRes.overall, DofState::Over);
        QVERIFY(disjRes.constraintState.values().contains(ConstraintState::Conflicting));

        // 4. Dragging non-parametric Stroke and Text directly moves them while keeping DofState::Full.
        Entity stroke = Entity::makeStroke({{0, 0}, {10, 0}}, {1.f, 1.f});
        stroke.id = 20;
        Entity text = Entity::makeText({5, 5}, QStringLiteral("Fab"), 3.5);
        text.id = 21;
        SolveOptions npDrag;
        npDrag.drags = {DragTarget{{20, 1}, QPointF(10, 15)}, DragTarget{{21, -1}, QPointF(30, 40)}};
        const SolveResult npRes = Solver::solve({stroke, text}, {}, npDrag);
        QCOMPARE(npRes.dof, 0);
        QCOMPARE(npRes.entityState.value(20), DofState::Full);
        QCOMPARE(npRes.entityState.value(21), DofState::Full);
        const auto npSolved = applyChanges({stroke, text}, npRes);
        QCOMPARE(npSolved[20].pts[1], QPointF(10, 15));
        QCOMPARE(npSolved[21].pts[0], QPointF(30, 40));
    }

    void documentSolveAndUndoIntegration()
    {
        Document doc;
        Entity l = Entity::makeLine({0, 0}, {25, 7});
        l.id = doc.allocateEntityId();
        QVERIFY(doc.addEntities({l}));
        QCOMPARE(doc.status().overall, DofState::Under);
        QCOMPARE(doc.status().dof, 4);

        QVERIFY(doc.addConstraint(makeC(0, ConstraintType::Fixed, {{l.id, 0}})) != 0);
        QVERIFY(doc.addConstraint(makeC(0, ConstraintType::Horizontal, {{l.id, -1}})) != 0);
        const ConstraintId lenId = doc.addConstraint(makeC(0, ConstraintType::Length, {{l.id, -1}}, 40.0));
        QVERIFY(lenId != 0);

        QCOMPARE(doc.status().dof, 0);
        QCOMPARE(doc.status().overall, DofState::Full);
        QVERIFY(geom::distance(doc.entity(l.id)->pts[1], {40.0, 0.0}) < 1e-7);

        QVERIFY(doc.setConstraintValue(lenId, 75.0));
        QVERIFY(geom::distance(doc.entity(l.id)->pts[1], {75.0, 0.0}) < 1e-7);

        doc.undoStack()->undo();
        QVERIFY(geom::distance(doc.entity(l.id)->pts[1], {40.0, 0.0}) < 1e-7);
        QCOMPARE(doc.status().overall, DofState::Full);
    }
};

QTEST_GUILESS_MAIN(TstSolver)
#include "tst_solver.moc"
