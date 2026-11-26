#include "commands.h"

#include <QCoreApplication>

#include <algorithm>

namespace fab {

namespace {
QString tr(const char *s)
{
    return QCoreApplication::translate("fab::commands", s);
}
} // namespace

// --- entities -------------------------------------------------------------------

AddEntitiesCmd::AddEntitiesCmd(Document *doc, QVector<PlacedEntity> entities, const QString &text,
                               QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_entities(std::move(entities))
{
    const LayerId active = doc->layer(doc->activeLayerIndex()).id;
    for (PlacedEntity &p : m_entities) {
        if (p.layer == 0)
            p.layer = active;
        if (p.entity.id == 0)
            p.entity.id = doc->allocateEntityId();
    }
}

void AddEntitiesCmd::redo()
{
    ChangeGuard guard(m_doc);
    for (const PlacedEntity &p : m_entities) {
        const int li = m_doc->indexOfLayer(p.layer);
        if (li >= 0)
            m_doc->rawInsertEntity(p.layer, m_doc->layer(li).entities.size(), p.entity);
    }
}

void AddEntitiesCmd::undo()
{
    ChangeGuard guard(m_doc);
    for (auto it = m_entities.crbegin(); it != m_entities.crend(); ++it)
        m_doc->rawRemoveEntity(it->entity.id);
}

RemoveEntitiesCmd::RemoveEntitiesCmd(Document *doc, QVector<EntityId> ids, const QString &text, QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_ids(std::move(ids))
{
}

void RemoveEntitiesCmd::redo()
{
    ChangeGuard guard(m_doc);
    if (!m_captured) {
        const QSet<EntityId> idSet(m_ids.cbegin(), m_ids.cend());
        for (EntityId id : m_ids) {
            const EntityLocation loc = m_doc->locate(id);
            if (!loc.isValid())
                continue;
            const Layer &l = m_doc->layer(loc.layerIndex);
            m_entities.append({l.id, loc.entityIndex, l.entities[loc.entityIndex]});
        }
        std::sort(m_entities.begin(), m_entities.end(), [](const EntityRecord &a, const EntityRecord &b) {
            return a.layer != b.layer ? a.layer < b.layer : a.index < b.index;
        });
        const QVector<Constraint> &cs = m_doc->constraints();
        for (int i = 0; i < cs.size(); ++i) {
            for (const EntityRef &r : cs[i].refs) {
                if (idSet.contains(r.entity)) {
                    m_constraints.append({i, cs[i]});
                    break;
                }
            }
        }
        m_captured = true;
    }
    for (auto it = m_constraints.crbegin(); it != m_constraints.crend(); ++it)
        m_doc->rawRemoveConstraint(it->constraint.id);
    for (auto it = m_entities.crbegin(); it != m_entities.crend(); ++it)
        m_doc->rawRemoveEntity(it->entity.id);
}

void RemoveEntitiesCmd::undo()
{
    ChangeGuard guard(m_doc);
    for (const EntityRecord &r : m_entities)
        m_doc->rawInsertEntity(r.layer, r.index, r.entity);
    for (const ConstraintRecord &r : m_constraints)
        m_doc->rawInsertConstraint(r.index, r.constraint);
}

ReplaceEntitiesCmd::ReplaceEntitiesCmd(Document *doc, QVector<Entity> before, QVector<Entity> after,
                                       const QString &text, QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void ReplaceEntitiesCmd::redo()
{
    ChangeGuard guard(m_doc);
    for (const Entity &e : m_after)
        m_doc->rawReplaceEntity(e);
}

void ReplaceEntitiesCmd::undo()
{
    ChangeGuard guard(m_doc);
    for (const Entity &e : m_before)
        m_doc->rawReplaceEntity(e);
}

MoveEntitiesToLayerCmd::MoveEntitiesToLayerCmd(Document *doc, QVector<EntityId> ids, LayerId target,
                                               const QString &text)
    : QUndoCommand(text)
    , m_doc(doc)
    , m_ids(std::move(ids))
    , m_target(target)
{
}

void MoveEntitiesToLayerCmd::redo()
{
    ChangeGuard guard(m_doc);
    if (!m_captured) {
        for (EntityId id : m_ids) {
            const EntityLocation loc = m_doc->locate(id);
            if (!loc.isValid() || m_doc->layer(loc.layerIndex).id == m_target)
                continue;
            const Layer &l = m_doc->layer(loc.layerIndex);
            m_records.append({l.id, loc.entityIndex, l.entities[loc.entityIndex]});
        }
        std::sort(m_records.begin(), m_records.end(), [](const Record &a, const Record &b) {
            return a.layer != b.layer ? a.layer < b.layer : a.index < b.index;
        });
        m_captured = true;
    }
    for (auto it = m_records.crbegin(); it != m_records.crend(); ++it)
        m_doc->rawRemoveEntity(it->entity.id);
    const int ti = m_doc->indexOfLayer(m_target);
    for (const Record &r : m_records)
        m_doc->rawInsertEntity(m_target, ti >= 0 ? m_doc->layer(ti).entities.size() : 0, r.entity);
}

void MoveEntitiesToLayerCmd::undo()
{
    ChangeGuard guard(m_doc);
    for (auto it = m_records.crbegin(); it != m_records.crend(); ++it)
        m_doc->rawRemoveEntity(it->entity.id);
    for (const Record &r : m_records)
        m_doc->rawInsertEntity(r.layer, r.index, r.entity);
}

// --- constraints ------------------------------------------------------------------

AddConstraintsCmd::AddConstraintsCmd(Document *doc, QVector<Constraint> constraints, const QString &text,
                                     QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_constraints(std::move(constraints))
{
    for (Constraint &c : m_constraints) {
        if (c.id == 0)
            c.id = doc->allocateConstraintId();
    }
}

void AddConstraintsCmd::redo()
{
    for (const Constraint &c : m_constraints)
        m_doc->rawInsertConstraint(m_doc->constraints().size(), c);
}

void AddConstraintsCmd::undo()
{
    for (auto it = m_constraints.crbegin(); it != m_constraints.crend(); ++it)
        m_doc->rawRemoveConstraint(it->id);
}

RemoveConstraintsCmd::RemoveConstraintsCmd(Document *doc, QVector<ConstraintId> ids, const QString &text,
                                           QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_ids(std::move(ids))
{
}

void RemoveConstraintsCmd::redo()
{
    if (!m_captured) {
        const QSet<ConstraintId> idSet(m_ids.cbegin(), m_ids.cend());
        const QVector<Constraint> &cs = m_doc->constraints();
        for (int i = 0; i < cs.size(); ++i) {
            if (idSet.contains(cs[i].id))
                m_records.append({i, cs[i]});
        }
        m_captured = true;
    }
    for (auto it = m_records.crbegin(); it != m_records.crend(); ++it)
        m_doc->rawRemoveConstraint(it->constraint.id);
}

void RemoveConstraintsCmd::undo()
{
    for (const Record &r : m_records)
        m_doc->rawInsertConstraint(r.index, r.constraint);
}

ReplaceConstraintsCmd::ReplaceConstraintsCmd(Document *doc, QVector<Constraint> before, QVector<Constraint> after,
                                             const QString &text, QUndoCommand *parent)
    : QUndoCommand(text, parent)
    , m_doc(doc)
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void ReplaceConstraintsCmd::redo()
{
    for (const Constraint &c : m_after)
        m_doc->rawReplaceConstraint(c);
}

void ReplaceConstraintsCmd::undo()
{
    for (const Constraint &c : m_before)
        m_doc->rawReplaceConstraint(c);
}

// --- layers -----------------------------------------------------------------------

AddLayerCmd::AddLayerCmd(Document *doc, int index, Layer layer)
    : QUndoCommand(tr("Add layer"))
    , m_doc(doc)
    , m_index(index)
    , m_layer(std::move(layer))
    , m_prevActive(doc->activeLayerIndex())
{
}

void AddLayerCmd::redo()
{
    m_doc->rawInsertLayer(m_index, m_layer);
    m_doc->setActiveLayerIndex(m_index);
}

void AddLayerCmd::undo()
{
    m_layer = m_doc->rawRemoveLayer(m_index);
    m_doc->setActiveLayerIndex(m_prevActive);
}

RemoveLayerCmd::RemoveLayerCmd(Document *doc, int index, QUndoCommand *parent)
    : QUndoCommand(tr("Delete layer"), parent)
    , m_doc(doc)
    , m_index(index)
    , m_prevActive(doc->activeLayerIndex())
{
}

void RemoveLayerCmd::redo()
{
    m_layer = m_doc->rawRemoveLayer(m_index);
    int active = m_prevActive;
    if (m_prevActive > m_index)
        active = m_prevActive - 1;
    else if (m_prevActive == m_index)
        active = std::max(0, m_index - 1);
    m_doc->setActiveLayerIndex(active);
}

void RemoveLayerCmd::undo()
{
    m_doc->rawInsertLayer(m_index, m_layer);
    m_doc->setActiveLayerIndex(m_prevActive);
}

LayerPropsCmd::LayerPropsCmd(Document *doc, int index, Layer before, Layer after, const QString &text)
    : QUndoCommand(text)
    , m_doc(doc)
    , m_index(index)
    , m_before(std::move(before))
    , m_after(std::move(after))
{
}

void LayerPropsCmd::redo()
{
    m_doc->rawSetLayerProps(m_index, m_after);
}

void LayerPropsCmd::undo()
{
    m_doc->rawSetLayerProps(m_index, m_before);
}

MoveLayerCmd::MoveLayerCmd(Document *doc, int from, int to)
    : QUndoCommand(tr("Reorder layers"))
    , m_doc(doc)
    , m_from(from)
    , m_to(to)
{
}

void MoveLayerCmd::redo()
{
    m_doc->rawMoveLayer(m_from, m_to);
}

void MoveLayerCmd::undo()
{
    m_doc->rawMoveLayer(m_to, m_from);
}

} // namespace fab
