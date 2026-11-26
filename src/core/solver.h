#pragma once

#include "constraint.h"
#include "entity.h"

#include <QHash>
#include <QVector>

namespace fab {

enum class DofState { Under, Full, Over };
enum class ConstraintState { Ok, Redundant, Conflicting };

// Soft target used while dragging a handle: the solver keeps all hard
// constraints satisfied and pulls the referenced point towards `target`.
struct DragTarget {
    EntityRef ref;
    QPointF target;
};

struct SolveOptions {
    int maxIterations = 60;
    double tolerance = 1e-9; // on the squared residual norm
    QVector<DragTarget> drags;
    bool computeStatus = true;
};

struct SolveResult {
    bool converged = true;
    int iterations = 0;
    double residual = 0.0;
    QVector<Entity> changed;                  // entities whose geometry moved
    QHash<EntityId, DofState> entityState;    // one entry per entity passed in
    QHash<ConstraintId, ConstraintState> constraintState;
    int dof = 0;                              // remaining degrees of freedom
    DofState overall = DofState::Under;
};

// Iterative Gauss-Newton / dogleg (Levenberg-Marquardt damped) geometric
// constraint solver. Independent constraint clusters are solved separately.
// Non-parametric entities (strokes, text) are passed through as Full.
class Solver
{
public:
    static SolveResult solve(const QVector<Entity> &entities, const QVector<Constraint> &constraints,
                             const SolveOptions &options = {});
    static int parameterCount(const Entity &e);
};

} // namespace fab
