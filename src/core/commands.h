#pragma once

#include "document.h"

#include <QUndoCommand>

namespace fab {

class AddEntitiesCmd : public QUndoCommand
{
public:
    AddEntitiesCmd(Document *doc, QVector<PlacedEntity> entities, const QString &text, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    QVector<PlacedEntity> m_entities;
};

// Removes entities together with every constraint that references them.
class RemoveEntitiesCmd : public QUndoCommand
{
public:
    RemoveEntitiesCmd(Document *doc, QVector<EntityId> ids, const QString &text, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    struct EntityRecord {
        LayerId layer;
        int index;
        Entity entity;
    };
    struct ConstraintRecord {
        int index;
        Constraint constraint;
    };
    Document *m_doc;
    QVector<EntityId> m_ids;
    QVector<EntityRecord> m_entities;
    QVector<ConstraintRecord> m_constraints;
    bool m_captured = false;
};

// Swaps whole entity snapshots so undo restores bit-exact geometry.
class ReplaceEntitiesCmd : public QUndoCommand
{
public:
    ReplaceEntitiesCmd(Document *doc, QVector<Entity> before, QVector<Entity> after, const QString &text,
                       QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    QVector<Entity> m_before;
    QVector<Entity> m_after;
};

class MoveEntitiesToLayerCmd : public QUndoCommand
{
public:
    MoveEntitiesToLayerCmd(Document *doc, QVector<EntityId> ids, LayerId target, const QString &text);
    void redo() override;
    void undo() override;

private:
    struct Record {
        LayerId layer;
        int index;
        Entity entity;
    };
    Document *m_doc;
    QVector<EntityId> m_ids;
    LayerId m_target;
    QVector<Record> m_records;
    bool m_captured = false;
};

class AddConstraintsCmd : public QUndoCommand
{
public:
    AddConstraintsCmd(Document *doc, QVector<Constraint> constraints, const QString &text,
                      QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    QVector<Constraint> m_constraints;
};

class RemoveConstraintsCmd : public QUndoCommand
{
public:
    RemoveConstraintsCmd(Document *doc, QVector<ConstraintId> ids, const QString &text,
                         QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    struct Record {
        int index;
        Constraint constraint;
    };
    Document *m_doc;
    QVector<ConstraintId> m_ids;
    QVector<Record> m_records;
    bool m_captured = false;
};

class ReplaceConstraintsCmd : public QUndoCommand
{
public:
    ReplaceConstraintsCmd(Document *doc, QVector<Constraint> before, QVector<Constraint> after, const QString &text,
                          QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    QVector<Constraint> m_before;
    QVector<Constraint> m_after;
};

class AddLayerCmd : public QUndoCommand
{
public:
    AddLayerCmd(Document *doc, int index, Layer layer);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    int m_index;
    Layer m_layer;
    int m_prevActive;
};

class RemoveLayerCmd : public QUndoCommand
{
public:
    RemoveLayerCmd(Document *doc, int index, QUndoCommand *parent = nullptr);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    int m_index;
    Layer m_layer;
    int m_prevActive;
};

class LayerPropsCmd : public QUndoCommand
{
public:
    LayerPropsCmd(Document *doc, int index, Layer before, Layer after, const QString &text);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    int m_index;
    Layer m_before;
    Layer m_after;
};

class MoveLayerCmd : public QUndoCommand
{
public:
    MoveLayerCmd(Document *doc, int from, int to);
    void redo() override;
    void undo() override;

private:
    Document *m_doc;
    int m_from;
    int m_to;
};

} // namespace fab
