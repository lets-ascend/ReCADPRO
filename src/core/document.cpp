#include "document.h"

#include "commands.h"
#include "geometry.h"

#include <QUndoStack>

#include <algorithm>

namespace fab {

// One undo step: everything pushed between construction and destruction,
// followed by a constraint solve whose geometry changes join the same step.
class EditMacro
{
public:
    EditMacro(Document *doc, const QString &text) : m_doc(doc) { m_doc->m_undo->beginMacro(text); }
    ~EditMacro()
    {
        m_doc->solveAndPush();
        m_doc->m_undo->endMacro();
    }
    EditMacro(const EditMacro &) = delete;
    EditMacro &operator=(const EditMacro &) = delete;

private:
    Document *m_doc;
};

QString camOpName(CamOp op)
{
    switch (op) {
    case CamOp::Cut: return QStringLiteral("cut");
    case CamOp::Score: return QStringLiteral("score");
    case CamOp::Bend: return QStringLiteral("bend");
    case CamOp::Pocket: return QStringLiteral("pocket");
    case CamOp::Construction: return QStringLiteral("construction");
    case CamOp::Notes: return QStringLiteral("notes");
    case CamOp::Custom: return QStringLiteral("custom");
    }
    return QStringLiteral("custom");
}

CamOp camOpFromName(const QString &name)
{
    for (CamOp op : {CamOp::Cut, CamOp::Score, CamOp::Bend, CamOp::Pocket, CamOp::Construction, CamOp::Notes}) {
        if (camOpName(op) == name)
            return op;
    }
    return CamOp::Custom;
}

bool Layer::samePropsAs(const Layer &o) const
{
    return name == o.name && color == o.color && lineWeightMm == o.lineWeightMm && dashed == o.dashed
        && op == o.op;
}

QVector<Layer> fabricationPresetLayers()
{
    auto make = [](const QString &name, const char *hex, double weight, bool dashed, CamOp op) {
        Layer l;
        l.name = name;
        l.color = QColor(QLatin1String(hex));
        l.lineWeightMm = weight;
        l.dashed = dashed;
        l.op = op;
        return l;
    };
    return {
        make(QStringLiteral("Cut / Through"), "#E60000", 0.35, false, CamOp::Cut),
        make(QStringLiteral("Score / Etch"), "#0044CC", 0.25, false, CamOp::Score),
        make(QStringLiteral("Bend / Fold"), "#008822", 0.25, false, CamOp::Bend),
        make(QStringLiteral("Pocket / Raster"), "#D96B00", 0.25, false, CamOp::Pocket),
        make(QStringLiteral("Construction / Ref"), "#7A7A7A", 0.18, true, CamOp::Construction),
        make(QStringLiteral("Dimensions / Notes"), "#800080", 0.18, false, CamOp::Notes),
    };
}

const QVector<double> &lineWeightPresets()
{
    static const QVector<double> w = {0.13, 0.18, 0.25, 0.35, 0.5, 0.7, 1.0};
    return w;
}

Document::Document(QObject *parent)
    : QObject(parent)
    , m_undo(new QUndoStack(this))
{
    m_undo->setUndoLimit(1000);
    connect(m_undo, &QUndoStack::indexChanged, this, [this] {
        // Edits already solved inside their macro; only undo/redo and plain
        // commands need a fresh status.
        if (m_statusFresh) {
            m_statusFresh = false;
            return;
        }
        refreshStatus();
    });
    reset();
}

Document::~Document()
{
    m_undo->clear();
}

void Document::setPage(const PageSetup &page)
{
    if (m_page == page)
        return;
    m_page = page;
    emit pageChanged();
    markDirty(QRectF());
}

int Document::indexOfLayer(LayerId id) const
{
    for (int i = 0; i < m_layers.size(); ++i) {
        if (m_layers[i].id == id)
            return i;
    }
    return -1;
}

void Document::setActiveLayerIndex(int index)
{
    index = std::clamp(index, 0, std::max(0, static_cast<int>(m_layers.size()) - 1));
    if (index == m_active)
        return;
    m_active = index;
    emit activeLayerChanged();
}

const Layer *Document::layerOf(EntityId id) const
{
    const EntityLocation loc = locate(id);
    return loc.isValid() ? &m_layers[loc.layerIndex] : nullptr;
}

const Constraint *Document::constraint(ConstraintId id) const
{
    for (const Constraint &c : m_constraints) {
        if (c.id == id)
            return &c;
    }
    return nullptr;
}

QVector<ConstraintId> Document::constraintsReferencing(EntityId id) const
{
    QVector<ConstraintId> out;
    for (const Constraint &c : m_constraints) {
        if (c.references(id))
            out.append(c.id);
    }
    return out;
}

const Entity *Document::entity(EntityId id) const
{
    const EntityLocation loc = locate(id);
    return loc.isValid() ? &m_layers[loc.layerIndex].entities[loc.entityIndex] : nullptr;
}

EntityLookup Document::lookup() const
{
    return [this](EntityId id) { return entity(id); };
}

EntityLocation Document::locate(EntityId id) const
{
    for (int li = 0; li < m_layers.size(); ++li) {
        const auto &ents = m_layers[li].entities;
        for (int ei = 0; ei < ents.size(); ++ei) {
            if (ents[ei].id == id)
                return {li, ei};
        }
    }
    return {};
}

EntityId Document::hitTest(QPointF mm, double tolMm) const
{
    EntityId best = 0;
    double bestD = tolMm;
    int bestLayer = -1;
    for (quint64 id : m_index.queryRadius(mm, tolMm)) {
        const EntityLocation loc = locate(id);
        if (!loc.isValid())
            continue;
        const Layer &l = m_layers[loc.layerIndex];
        if (!l.visible || l.locked)
            continue;
        const double d = l.entities[loc.entityIndex].distanceTo(mm);
        // Prefer the closest; break ties towards upper layers.
        if (d < bestD - 1e-9 || (d <= bestD + 1e-9 && loc.layerIndex > bestLayer && d <= tolMm)) {
            best = id;
            bestD = d;
            bestLayer = loc.layerIndex;
        }
    }
    return best;
}

QVector<EntityId> Document::entitiesNear(QPointF mm, double radiusMm, bool includeLocked) const
{
    QVector<EntityId> out;
    for (quint64 id : m_index.queryRadius(mm, radiusMm)) {
        const Layer *l = layerOf(id);
        if (!l || !l->visible || (!includeLocked && l->locked))
            continue;
        out.append(id);
    }
    return out;
}

QVector<EntityId> Document::entitiesInRect(const QRectF &mm) const
{
    QVector<EntityId> out;
    const QRectF r = mm.normalized();
    for (quint64 id : m_index.query(r)) {
        const EntityLocation loc = locate(id);
        if (!loc.isValid())
            continue;
        const Layer &l = m_layers[loc.layerIndex];
        if (l.visible && !l.locked && l.entities[loc.entityIndex].isInside(r))
            out.append(id);
    }
    return out;
}

int Document::entityCount() const
{
    int n = 0;
    for (const Layer &l : m_layers)
        n += l.entities.size();
    return n;
}

QVector<EntityId> Document::allEntityIds() const
{
    QVector<EntityId> ids;
    for (const Layer &l : m_layers) {
        for (const Entity &e : l.entities)
            ids.append(e.id);
    }
    return ids;
}

QVector<Entity> Document::allEntities() const
{
    QVector<Entity> out;
    for (const Layer &l : m_layers)
        out += l.entities;
    return out;
}

QRectF Document::contentBounds() const
{
    QRectF r;
    for (const Layer &l : m_layers) {
        for (const Entity &e : l.entities)
            r = r.isNull() ? e.bounds() : r.united(e.bounds());
    }
    return r;
}

bool Document::isActiveLayerEditable() const
{
    if (m_active < 0 || m_active >= m_layers.size())
        return false;
    return m_layers[m_active].visible && !m_layers[m_active].locked;
}

bool Document::isEditable(EntityId id) const
{
    const Layer *l = layerOf(id);
    return l && l->visible && !l->locked;
}

// --- editing ----------------------------------------------------------------------

bool Document::addEntities(const QVector<Entity> &entities, const QString &text,
                           const QVector<Constraint> &constraints)
{
    if (entities.isEmpty() || !isActiveLayerEditable())
        return false;
    QVector<PlacedEntity> placed;
    for (const Entity &e : entities) {
        if (!e.isValid())
            continue;
        PlacedEntity p;
        p.entity = e;
        if (p.entity.id == 0)
            p.entity.id = allocateEntityId();
        placed.append(p);
    }
    if (placed.isEmpty())
        return false;
    EditMacro macro(this, text.isEmpty() ? tr("Add") : text);
    m_undo->push(new AddEntitiesCmd(this, placed, QString()));
    if (!constraints.isEmpty())
        m_undo->push(new AddConstraintsCmd(this, constraints, QString()));
    return true;
}

bool Document::removeEntities(const QVector<EntityId> &ids, const QString &text)
{
    QVector<EntityId> existing;
    for (EntityId id : ids) {
        if (locate(id).isValid())
            existing.append(id);
    }
    if (existing.isEmpty())
        return false;
    EditMacro macro(this, text.isEmpty() ? tr("Delete") : text);
    m_undo->push(new RemoveEntitiesCmd(this, existing, QString()));
    return true;
}

bool Document::replaceEntities(const QVector<Entity> &entities, const QString &text)
{
    QVector<Entity> before, after;
    for (const Entity &e : entities) {
        const Entity *old = entity(e.id);
        if (!old || old->sameAs(e))
            continue;
        before.append(*old);
        after.append(e);
    }
    if (after.isEmpty())
        return false;
    EditMacro macro(this, text.isEmpty() ? tr("Edit") : text);
    m_undo->push(new ReplaceEntitiesCmd(this, before, after, QString()));
    return true;
}

bool Document::translateEntities(const QVector<EntityId> &ids, QPointF delta)
{
    if (delta.isNull())
        return false;
    QVector<Entity> moved;
    for (EntityId id : ids) {
        if (const Entity *e = entity(id)) {
            Entity m = *e;
            m.translate(delta);
            moved.append(m);
        }
    }
    return replaceEntities(moved, tr("Move"));
}

bool Document::setConstruction(const QVector<EntityId> &ids, bool construction)
{
    QVector<Entity> changed;
    for (EntityId id : ids) {
        if (const Entity *e = entity(id); e && e->construction != construction) {
            Entity m = *e;
            m.construction = construction;
            changed.append(m);
        }
    }
    return replaceEntities(changed, construction ? tr("Make construction") : tr("Make regular"));
}

bool Document::moveEntitiesToLayer(const QVector<EntityId> &ids, int layerIndex)
{
    if (layerIndex < 0 || layerIndex >= m_layers.size() || ids.isEmpty())
        return false;
    EditMacro macro(this, tr("Move to layer"));
    m_undo->push(new MoveEntitiesToLayerCmd(this, ids, m_layers[layerIndex].id, QString()));
    return true;
}

bool Document::clearAll()
{
    return removeEntities(allEntityIds(), tr("Clear"));
}

ConstraintId Document::addConstraint(const Constraint &c, const QString &text)
{
    if (!constraintApplicable(c.type, c.refs, lookup()))
        return 0;
    Constraint copy = c;
    if (copy.id == 0)
        copy.id = allocateConstraintId();
    EditMacro macro(this, text.isEmpty() ? tr("Add %1").arg(constraintTypeName(c.type)) : text);
    m_undo->push(new AddConstraintsCmd(this, {copy}, QString()));
    return copy.id;
}

bool Document::removeConstraints(const QVector<ConstraintId> &ids, const QString &text)
{
    QVector<ConstraintId> existing;
    for (ConstraintId id : ids) {
        if (constraint(id))
            existing.append(id);
    }
    if (existing.isEmpty())
        return false;
    EditMacro macro(this, text.isEmpty() ? tr("Delete constraint") : text);
    m_undo->push(new RemoveConstraintsCmd(this, existing, QString()));
    return true;
}

bool Document::setConstraintValue(ConstraintId id, double value)
{
    const Constraint *c = constraint(id);
    if (!c || !c->isDimensional() || c->value == value)
        return false;
    Constraint after = *c;
    after.value = value;
    EditMacro macro(this, tr("Change dimension"));
    m_undo->push(new ReplaceConstraintsCmd(this, {*c}, {after}, QString()));
    return true;
}

bool Document::setConstraintLabelOffset(ConstraintId id, QPointF offsetMm)
{
    const Constraint *c = constraint(id);
    if (!c || c->labelOffsetMm == offsetMm)
        return false;
    Constraint after = *c;
    after.labelOffsetMm = offsetMm;
    m_undo->push(new ReplaceConstraintsCmd(this, {*c}, {after}, tr("Move dimension")));
    return true;
}

bool Document::applyEdit(const EditResult &edit, const QString &text)
{
    if (!edit.ok())
        return false;
    EditMacro macro(this, text);
    if (!edit.removedConstraints.isEmpty())
        m_undo->push(new RemoveConstraintsCmd(this, edit.removedConstraints, QString()));
    if (!edit.removed.isEmpty())
        m_undo->push(new RemoveEntitiesCmd(this, edit.removed, QString()));
    if (!edit.modified.isEmpty()) {
        QVector<Entity> before, after;
        for (const Entity &e : edit.modified) {
            if (const Entity *old = entity(e.id)) {
                before.append(*old);
                after.append(e);
            }
        }
        if (!after.isEmpty())
            m_undo->push(new ReplaceEntitiesCmd(this, before, after, QString()));
    }
    if (!edit.added.isEmpty())
        m_undo->push(new AddEntitiesCmd(this, edit.added, QString()));
    if (!edit.addedConstraints.isEmpty()) {
        QVector<Constraint> valid;
        for (const Constraint &c : edit.addedConstraints) {
            if (constraintApplicable(c.type, c.refs, lookup()))
                valid.append(c);
        }
        if (!valid.isEmpty())
            m_undo->push(new AddConstraintsCmd(this, valid, QString()));
    }
    return true;
}

bool Document::commitDrag(const QVector<DragTarget> &targets, const QString &text)
{
    if (targets.isEmpty())
        return false;
    const SolveResult r = previewDrag(targets);
    if (r.changed.isEmpty())
        return false;
    QVector<Entity> before;
    for (const Entity &e : r.changed) {
        if (const Entity *old = entity(e.id))
            before.append(*old);
    }
    EditMacro macro(this, text.isEmpty() ? tr("Drag") : text);
    m_undo->push(new ReplaceEntitiesCmd(this, before, r.changed, QString()));
    return true;
}

SolveResult Document::previewDrag(const QVector<DragTarget> &targets) const
{
    SolveOptions opt;
    opt.drags = targets;
    opt.computeStatus = false;
    QVector<Entity> ents = allEntities();
    // Entities without constraints simply follow the drag.
    SolveResult r = Solver::solve(ents, m_constraints, opt);
    return r;
}

int Document::addLayer(const QString &name)
{
    Layer l;
    l.name = name.isEmpty() ? tr("Layer %1").arg(m_layers.size() + 1) : name;
    return addLayer(l);
}

int Document::addLayer(const Layer &props)
{
    Layer l = props;
    l.entities.clear();
    l.id = allocateLayerId();
    if (l.name.isEmpty())
        l.name = tr("Layer %1").arg(m_layers.size() + 1);
    const int index = m_layers.size();
    m_undo->push(new AddLayerCmd(this, index, l));
    return index;
}

bool Document::removeLayer(int index)
{
    if (m_layers.size() <= 1 || index < 0 || index >= m_layers.size())
        return false;
    QSet<EntityId> ids;
    for (const Entity &e : m_layers[index].entities)
        ids.insert(e.id);
    QVector<ConstraintId> refs;
    for (const Constraint &c : m_constraints) {
        for (const EntityRef &r : c.refs) {
            if (ids.contains(r.entity)) {
                refs.append(c.id);
                break;
            }
        }
    }
    EditMacro macro(this, tr("Delete layer"));
    if (!refs.isEmpty())
        m_undo->push(new RemoveConstraintsCmd(this, refs, QString()));
    m_undo->push(new RemoveLayerCmd(this, index));
    return true;
}

bool Document::renameLayer(int index, const QString &name)
{
    if (index < 0 || index >= m_layers.size() || name.trimmed().isEmpty())
        return false;
    Layer after = m_layers[index];
    after.name = name.trimmed();
    return setLayerProps(index, after);
}

bool Document::moveLayer(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_layers.size() || to >= m_layers.size())
        return false;
    m_undo->push(new MoveLayerCmd(this, from, to));
    return true;
}

bool Document::setLayerProps(int index, const Layer &props)
{
    if (index < 0 || index >= m_layers.size() || m_layers[index].samePropsAs(props))
        return false;
    Layer before = m_layers[index];
    before.entities.clear();
    Layer after = props;
    after.entities.clear();
    m_undo->push(new LayerPropsCmd(this, index, before, after, tr("Edit layer")));
    return true;
}

void Document::setLayerVisible(int index, bool visible)
{
    if (index < 0 || index >= m_layers.size() || m_layers[index].visible == visible)
        return;
    m_layers[index].visible = visible;
    emit layersChanged();
    markDirty(QRectF());
}

void Document::setLayerLocked(int index, bool locked)
{
    if (index < 0 || index >= m_layers.size() || m_layers[index].locked == locked)
        return;
    m_layers[index].locked = locked;
    emit layersChanged();
}

void Document::reset(const PageSetup &page)
{
    m_undo->clear();
    m_page = page;
    m_view = ViewState();
    m_layers.clear();
    m_constraints.clear();
    for (Layer l : fabricationPresetLayers()) {
        l.id = allocateLayerId();
        m_layers.append(l);
    }
    m_active = 0;
    rebuildIndex();
    m_status = SolveResult();
    emit pageChanged();
    emit layersChanged();
    emit constraintsChanged();
    emit activeLayerChanged();
    emit statusChanged();
    markDirty(QRectF());
}

// --- raw mutators -----------------------------------------------------------------

void Document::rawInsertEntity(LayerId layer, int index, const Entity &entity)
{
    const int li = indexOfLayer(layer);
    if (li < 0)
        return;
    auto &ents = m_layers[li].entities;
    ents.insert(std::clamp(index, 0, static_cast<int>(ents.size())), entity);
    m_index.insert(entity.id, entity.bounds());
    m_lastEntityId = std::max(m_lastEntityId, entity.id);
    markDirty(entity.bounds());
}

bool Document::rawRemoveEntity(EntityId id, Entity *removed, LayerId *layer, int *index)
{
    const EntityLocation loc = locate(id);
    if (!loc.isValid())
        return false;
    if (layer)
        *layer = m_layers[loc.layerIndex].id;
    if (index)
        *index = loc.entityIndex;
    Entity e = m_layers[loc.layerIndex].entities.takeAt(loc.entityIndex);
    m_index.remove(id);
    markDirty(e.bounds());
    if (removed)
        *removed = std::move(e);
    return true;
}

bool Document::rawReplaceEntity(const Entity &entity)
{
    const EntityLocation loc = locate(entity.id);
    if (!loc.isValid())
        return false;
    Entity &slot = m_layers[loc.layerIndex].entities[loc.entityIndex];
    const QRectF old = slot.bounds();
    slot = entity;
    m_index.update(entity.id, entity.bounds());
    markDirty(old.united(entity.bounds()));
    return true;
}

void Document::rawInsertConstraint(int index, const Constraint &c)
{
    m_constraints.insert(std::clamp(index, 0, static_cast<int>(m_constraints.size())), c);
    m_lastConstraintId = std::max(m_lastConstraintId, c.id);
    emit constraintsChanged();
    markDirty(QRectF());
}

bool Document::rawRemoveConstraint(ConstraintId id, Constraint *removed, int *index)
{
    for (int i = 0; i < m_constraints.size(); ++i) {
        if (m_constraints[i].id == id) {
            if (removed)
                *removed = m_constraints[i];
            if (index)
                *index = i;
            m_constraints.removeAt(i);
            emit constraintsChanged();
            markDirty(QRectF());
            return true;
        }
    }
    return false;
}

bool Document::rawReplaceConstraint(const Constraint &c)
{
    for (Constraint &slot : m_constraints) {
        if (slot.id == c.id) {
            slot = c;
            emit constraintsChanged();
            markDirty(QRectF());
            return true;
        }
    }
    return false;
}

void Document::rawInsertLayer(int index, const Layer &layer)
{
    m_layers.insert(std::clamp(index, 0, static_cast<int>(m_layers.size())), layer);
    for (const Entity &e : layer.entities)
        m_index.insert(e.id, e.bounds());
    emit layersChanged();
    markDirty(QRectF());
}

Layer Document::rawRemoveLayer(int index)
{
    Layer l = m_layers.takeAt(index);
    for (const Entity &e : l.entities)
        m_index.remove(e.id);
    if (m_active >= m_layers.size()) {
        m_active = m_layers.size() - 1;
        emit activeLayerChanged();
    }
    emit layersChanged();
    markDirty(QRectF());
    return l;
}

void Document::rawSetLayerProps(int index, const Layer &props)
{
    if (index < 0 || index >= m_layers.size())
        return;
    Layer &l = m_layers[index];
    l.name = props.name;
    l.color = props.color;
    l.lineWeightMm = props.lineWeightMm;
    l.dashed = props.dashed;
    l.op = props.op;
    emit layersChanged();
    markDirty(QRectF());
}

void Document::rawMoveLayer(int from, int to)
{
    if (from < 0 || to < 0 || from >= m_layers.size() || to >= m_layers.size() || from == to)
        return;
    const LayerId activeId = m_layers[m_active].id;
    m_layers.move(from, to);
    m_active = indexOfLayer(activeId);
    emit layersChanged();
    emit activeLayerChanged();
    markDirty(QRectF());
}

void Document::loadContent(const PageSetup &page, const QVector<Layer> &layers,
                           const QVector<Constraint> &constraints, int activeLayer, const ViewState &view)
{
    m_undo->clear();
    m_page = page;
    m_view = view;
    m_layers = layers;
    m_constraints = constraints;
    if (m_layers.isEmpty()) {
        for (Layer l : fabricationPresetLayers()) {
            l.id = allocateLayerId();
            m_layers.append(l);
        }
    }
    for (const Layer &l : m_layers) {
        m_lastLayerId = std::max(m_lastLayerId, l.id);
        for (const Entity &e : l.entities)
            m_lastEntityId = std::max(m_lastEntityId, e.id);
    }
    for (const Constraint &c : m_constraints)
        m_lastConstraintId = std::max(m_lastConstraintId, c.id);
    m_active = std::clamp(activeLayer, 0, static_cast<int>(m_layers.size()) - 1);
    rebuildIndex();
    emit pageChanged();
    emit layersChanged();
    emit constraintsChanged();
    emit activeLayerChanged();
    markDirty(QRectF());
    refreshStatus();
}

void Document::beginChange()
{
    ++m_changeDepth;
}

void Document::endChange()
{
    if (--m_changeDepth > 0 || !m_pendingDirty)
        return;
    const QRectF r = m_pendingFull ? QRectF() : m_pendingRect;
    m_pendingDirty = false;
    m_pendingFull = false;
    m_pendingRect = QRectF();
    emit contentChanged(r);
}

void Document::markDirty(const QRectF &rect)
{
    if (m_changeDepth == 0) {
        emit contentChanged(rect);
        return;
    }
    m_pendingDirty = true;
    if (rect.isNull())
        m_pendingFull = true;
    else
        m_pendingRect = m_pendingRect.isNull() ? rect : m_pendingRect.united(rect);
}

void Document::rebuildIndex()
{
    m_index.clear();
    for (const Layer &l : m_layers) {
        for (const Entity &e : l.entities)
            m_index.insert(e.id, e.bounds());
    }
}

void Document::solveAndPush()
{
    SolveResult r = Solver::solve(allEntities(), m_constraints);
    if (!r.changed.isEmpty()) {
        QVector<Entity> before;
        QVector<Entity> after;
        for (const Entity &e : r.changed) {
            const Entity *old = entity(e.id);
            if (old && !old->sameAs(e)) {
                before.append(*old);
                after.append(e);
            }
        }
        if (!after.isEmpty())
            m_undo->push(new ReplaceEntitiesCmd(this, before, after, tr("Solve")));
    }
    r.changed.clear();
    m_status = r;
    m_statusFresh = true;
    emit statusChanged();
}

void Document::refreshStatus()
{
    SolveOptions opt;
    SolveResult r = Solver::solve(allEntities(), m_constraints, opt);
    r.changed.clear();
    m_status = r;
    emit statusChanged();
}

} // namespace fab
