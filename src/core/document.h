#pragma once

#include "constraint.h"
#include "entity.h"
#include "quadtree.h"
#include "solver.h"
#include "units.h"

#include <QColor>
#include <QObject>
#include <QSet>
#include <QVector>

#include <optional>

class QUndoStack;

namespace fab {

// CAM operation a fabrication layer maps to.
enum class CamOp { Cut, Score, Bend, Pocket, Construction, Notes, Custom };
QString camOpName(CamOp op);
CamOp camOpFromName(const QString &name);

struct Layer {
    LayerId id = 0;
    QString name;
    QColor color = QColor(0, 0, 0);
    double lineWeightMm = 0.25;
    bool dashed = false;
    bool visible = true;
    bool locked = false;
    CamOp op = CamOp::Custom;
    QVector<Entity> entities;

    // Properties only (no entities), for undoable layer edits.
    bool samePropsAs(const Layer &o) const;
};

// The six stock fabrication layers (ids unassigned).
QVector<Layer> fabricationPresetLayers();
// Line-weight presets, hairline to heavy (mm).
const QVector<double> &lineWeightPresets();

struct EntityLocation {
    int layerIndex = -1;
    int entityIndex = -1;
    bool isValid() const { return layerIndex >= 0 && entityIndex >= 0; }
};

struct PlacedEntity {
    LayerId layer = 0; // 0 = active layer
    Entity entity;     // id must be pre-assigned (Document::allocateEntityId)
};

// A batch of changes produced by a modification tool (trim, offset, ...).
struct EditResult {
    QVector<EntityId> removed;
    QVector<Entity> modified;   // replace by id
    QVector<PlacedEntity> added;
    QVector<ConstraintId> removedConstraints;
    QVector<Constraint> addedConstraints; // ids pre-assigned (allocateConstraintId)
    QString error;

    bool isEmpty() const
    {
        return removed.isEmpty() && modified.isEmpty() && added.isEmpty() && removedConstraints.isEmpty()
            && addedConstraints.isEmpty();
    }
    bool ok() const { return error.isEmpty() && !isEmpty(); }
};

// Camera state persisted with a project.
struct ViewState {
    double pxPerMm = 0.0; // 0 = not set (fit to page)
    QPointF offsetPx;
    bool isSet() const { return pxPerMm > 0.0; }
};

// The single source of truth for a drawing. Every editing call is one undo
// step: it pushes commands inside a macro and then re-solves constraints, so
// the solver's geometry updates are undone together with the edit.
class Document : public QObject
{
    Q_OBJECT
public:
    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    // --- state -----------------------------------------------------------
    const PageSetup &page() const { return m_page; }
    void setPage(const PageSetup &page);
    ViewState view() const { return m_view; }
    void setView(const ViewState &v) { m_view = v; }

    const QVector<Layer> &layers() const { return m_layers; }
    int layerCount() const { return m_layers.size(); }
    const Layer &layer(int index) const { return m_layers.at(index); }
    int indexOfLayer(LayerId id) const;
    int activeLayerIndex() const { return m_active; }
    void setActiveLayerIndex(int index);
    const Layer *layerOf(EntityId id) const;

    const QVector<Constraint> &constraints() const { return m_constraints; }
    const Constraint *constraint(ConstraintId id) const;
    QVector<ConstraintId> constraintsReferencing(EntityId id) const;

    QUndoStack *undoStack() const { return m_undo; }
    const SolveResult &status() const { return m_status; }
    const QuadTree &index() const { return m_index; }

    // --- queries ---------------------------------------------------------
    const Entity *entity(EntityId id) const;
    EntityLookup lookup() const;
    EntityLocation locate(EntityId id) const;
    // Topmost visible, unlocked entity within tol.
    EntityId hitTest(QPointF mm, double tolMm) const;
    QVector<EntityId> entitiesNear(QPointF mm, double radiusMm, bool includeLocked = true) const;
    QVector<EntityId> entitiesInRect(const QRectF &mm) const;
    int entityCount() const;
    QVector<EntityId> allEntityIds() const;
    QVector<Entity> allEntities() const;
    QRectF contentBounds() const;
    bool isActiveLayerEditable() const;
    bool isEditable(EntityId id) const; // on a visible, unlocked layer

    // --- undoable editing API (each call == one undo step) ----------------
    bool addEntities(const QVector<Entity> &entities, const QString &text = QString(),
                     const QVector<Constraint> &constraints = {});
    bool removeEntities(const QVector<EntityId> &ids, const QString &text = QString());
    bool replaceEntities(const QVector<Entity> &entities, const QString &text = QString());
    bool translateEntities(const QVector<EntityId> &ids, QPointF delta);
    bool setConstruction(const QVector<EntityId> &ids, bool construction);
    bool moveEntitiesToLayer(const QVector<EntityId> &ids, int layerIndex);
    bool clearAll();
    ConstraintId addConstraint(const Constraint &c, const QString &text = QString());
    bool removeConstraints(const QVector<ConstraintId> &ids, const QString &text = QString());
    bool setConstraintValue(ConstraintId id, double value);
    bool setConstraintLabelOffset(ConstraintId id, QPointF offsetMm);
    bool applyEdit(const EditResult &edit, const QString &text);
    // Commit a handle drag: solve with drag targets and push the result.
    bool commitDrag(const QVector<DragTarget> &targets, const QString &text = QString());
    // Solve with drag targets without changing the document (live preview).
    SolveResult previewDrag(const QVector<DragTarget> &targets) const;

    int addLayer(const QString &name = QString());
    int addLayer(const Layer &props);
    bool removeLayer(int index);
    bool renameLayer(int index, const QString &name);
    bool moveLayer(int from, int to);
    bool setLayerProps(int index, const Layer &props); // name/colour/weight/dash/op

    // Non-undoable view-ish layer properties.
    void setLayerVisible(int index, bool visible);
    void setLayerLocked(int index, bool locked);

    // Empty document with the fabrication preset layers; clears history.
    void reset(const PageSetup &page = PageSetup());

    // --- id allocation ----------------------------------------------------
    EntityId allocateEntityId() const { return ++m_lastEntityId; }
    ConstraintId allocateConstraintId() const { return ++m_lastConstraintId; }
    LayerId allocateLayerId() const { return ++m_lastLayerId; }

    // --- raw mutators (commands and the project loader only) --------------
    void rawInsertEntity(LayerId layer, int index, const Entity &entity);
    bool rawRemoveEntity(EntityId id, Entity *removed = nullptr, LayerId *layer = nullptr, int *index = nullptr);
    bool rawReplaceEntity(const Entity &entity);
    void rawInsertConstraint(int index, const Constraint &c);
    bool rawRemoveConstraint(ConstraintId id, Constraint *removed = nullptr, int *index = nullptr);
    bool rawReplaceConstraint(const Constraint &c);
    void rawInsertLayer(int index, const Layer &layer);
    Layer rawRemoveLayer(int index);
    void rawSetLayerProps(int index, const Layer &props);
    void rawMoveLayer(int from, int to);
    void loadContent(const PageSetup &page, const QVector<Layer> &layers, const QVector<Constraint> &constraints,
                     int activeLayer, const ViewState &view);

    // Groups many raw changes into a single contentChanged emission.
    void beginChange();
    void endChange();

    // Recomputes constraint status without changing geometry.
    void refreshStatus();

signals:
    void contentChanged(const QRectF &dirtyMm); // null rect == everything
    void constraintsChanged();
    void layersChanged();
    void activeLayerChanged();
    void pageChanged();
    void statusChanged();

private:
    friend class EditMacro;
    void solveAndPush();
    void markDirty(const QRectF &rect);
    void rebuildIndex();

    PageSetup m_page;
    ViewState m_view;
    QVector<Layer> m_layers;
    QVector<Constraint> m_constraints;
    int m_active = 0;
    QUndoStack *m_undo = nullptr;
    QuadTree m_index;
    SolveResult m_status;
    mutable EntityId m_lastEntityId = 0;
    mutable ConstraintId m_lastConstraintId = 0;
    mutable LayerId m_lastLayerId = 0;
    int m_changeDepth = 0;
    bool m_statusFresh = false;
    bool m_pendingDirty = false;
    bool m_pendingFull = false;
    QRectF m_pendingRect;
};

class ChangeGuard
{
public:
    explicit ChangeGuard(Document *doc) : m_doc(doc) { m_doc->beginChange(); }
    ~ChangeGuard() { m_doc->endChange(); }
    ChangeGuard(const ChangeGuard &) = delete;
    ChangeGuard &operator=(const ChangeGuard &) = delete;

private:
    Document *m_doc;
};

} // namespace fab
