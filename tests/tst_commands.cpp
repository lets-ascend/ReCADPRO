#include "document.h"

#include <QRandomGenerator>
#include <QTest>
#include <QUndoStack>

using namespace fab;

namespace {

struct Snapshot {
    QVector<QVector<Entity>> layers;
    QVector<Constraint> constraints;
};

Snapshot snapshot(const Document &doc)
{
    Snapshot s;
    for (const Layer &l : doc.layers())
        s.layers.append(l.entities);
    s.constraints = doc.constraints();
    return s;
}

bool same(const Snapshot &a, const Snapshot &b)
{
    if (a.layers.size() != b.layers.size() || a.constraints.size() != b.constraints.size())
        return false;
    for (int i = 0; i < a.layers.size(); ++i) {
        if (a.layers[i].size() != b.layers[i].size())
            return false;
        for (int j = 0; j < a.layers[i].size(); ++j) {
            if (a.layers[i][j].id != b.layers[i][j].id || !a.layers[i][j].sameAs(b.layers[i][j]))
                return false;
        }
    }
    for (int i = 0; i < a.constraints.size(); ++i) {
        if (a.constraints[i].id != b.constraints[i].id || !a.constraints[i].sameAs(b.constraints[i]))
            return false;
    }
    return true;
}

} // namespace

class TstCommands : public QObject
{
    Q_OBJECT
private slots:
    void undoRedoAdd()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({0, 0}, {10, 10})});
        const Snapshot after = snapshot(doc);
        doc.undoStack()->undo();
        QCOMPARE(doc.entityCount(), 0);
        doc.undoStack()->redo();
        QVERIFY(same(snapshot(doc), after));
    }

    void undoDoesNotWipeDrawing()
    {
        Document doc;
        for (int i = 0; i < 5; ++i)
            doc.addEntities({Entity::makeLine({0, double(i)}, {10, double(i)})});
        doc.undoStack()->undo();
        QCOMPARE(doc.entityCount(), 4);
    }

    void removeRestoresOrderAndConstraints()
    {
        Document doc;
        for (int i = 0; i < 6; ++i)
            doc.addEntities({Entity::makeLine({0, double(i)}, {10, double(i)})});
        const QVector<EntityId> ids = doc.allEntityIds();
        Constraint c;
        c.type = ConstraintType::Parallel;
        c.refs = {EntityRef{ids[1], -1}, EntityRef{ids[3], -1}};
        QVERIFY(doc.addConstraint(c));
        const Snapshot before = snapshot(doc);
        doc.removeEntities({ids[4], ids[1], ids[2]});
        QCOMPARE(doc.entityCount(), 3);
        QCOMPARE(doc.constraints().size(), 0); // referencing constraint went too
        doc.undoStack()->undo();
        QVERIFY(same(snapshot(doc), before));
    }

    void moveUndoIsExact()
    {
        Document doc;
        doc.addEntities({Entity::makeCircle({12.3456, 7.891}, 3.3), Entity::makeLine({0.1, 0.2}, {0.3, 0.7})});
        const Snapshot before = snapshot(doc);
        doc.translateEntities(doc.allEntityIds(), QPointF(0.1, 0.7));
        QVERIFY(!same(snapshot(doc), before));
        doc.undoStack()->undo();
        QVERIFY(same(snapshot(doc), before));
    }

    void addEntitiesWithConstraintsIsOneStep()
    {
        Document doc;
        Entity a = Entity::makeLine({0, 0}, {10, 0});
        Entity b = Entity::makeLine({10, 0}, {10, 10});
        a.id = doc.allocateEntityId();
        b.id = doc.allocateEntityId();
        Constraint c;
        c.type = ConstraintType::Coincident;
        c.refs = {EntityRef{a.id, 1}, EntityRef{b.id, 0}};
        const int before = doc.undoStack()->count();
        QVERIFY(doc.addEntities({a, b}, QStringLiteral("Corner"), {c}));
        QCOMPARE(doc.undoStack()->count(), before + 1);
        QCOMPARE(doc.constraints().size(), 1);
        doc.undoStack()->undo();
        QCOMPARE(doc.entityCount(), 0);
        QCOMPARE(doc.constraints().size(), 0);
    }

    void constraintValueUndo()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({0, 0}, {10, 0})});
        const EntityId id = doc.allEntityIds().first();
        Constraint c;
        c.type = ConstraintType::Length;
        c.refs = {EntityRef{id, -1}};
        c.value = 10;
        const ConstraintId cid = doc.addConstraint(c);
        QVERIFY(cid);
        QVERIFY(doc.setConstraintValue(cid, 25));
        QCOMPARE(doc.constraint(cid)->value, 25.0);
        doc.undoStack()->undo();
        QCOMPARE(doc.constraint(cid)->value, 10.0);
    }

    void applyEditIsOneStep()
    {
        Document doc;
        doc.addEntities({Entity::makeLine({0, 0}, {10, 0})});
        const EntityId id = doc.allEntityIds().first();
        EditResult edit;
        edit.removed = {id};
        Entity a = Entity::makeLine({0, 0}, {4, 0});
        a.id = doc.allocateEntityId();
        Entity b = Entity::makeLine({6, 0}, {10, 0});
        b.id = doc.allocateEntityId();
        edit.added = {PlacedEntity{0, a}, PlacedEntity{0, b}};
        const int before = doc.undoStack()->count();
        QVERIFY(doc.applyEdit(edit, QStringLiteral("Trim")));
        QCOMPARE(doc.undoStack()->count(), before + 1);
        QCOMPARE(doc.entityCount(), 2);
        QVERIFY(doc.entity(a.id));
        doc.undoStack()->undo();
        QCOMPARE(doc.entityCount(), 1);
        QVERIFY(doc.entity(id));
    }

    void layerCommandsUndo()
    {
        Document doc;
        const int initial = doc.layerCount();
        doc.addLayer(QStringLiteral("Engrave"));
        doc.addEntities({Entity::makeLine({0, 5}, {10, 5})});
        doc.renameLayer(initial, QStringLiteral("Engrave 2"));
        doc.moveLayer(initial, 0);
        QCOMPARE(doc.layer(0).name, QStringLiteral("Engrave 2"));
        while (doc.undoStack()->canUndo())
            doc.undoStack()->undo();
        QCOMPARE(doc.layerCount(), initial);
        QCOMPARE(doc.entityCount(), 0);
        while (doc.undoStack()->canRedo())
            doc.undoStack()->redo();
        QCOMPARE(doc.layer(0).name, QStringLiteral("Engrave 2"));
        QCOMPARE(doc.entityCount(), 1);
    }

    void stressThousandSteps()
    {
        Document doc;
        QRandomGenerator rng(42);
        QVector<Snapshot> states;
        states.append(snapshot(doc));
        for (int step = 0; step < 1000; ++step) {
            const int op = rng.bounded(10);
            const QVector<EntityId> ids = doc.allEntityIds();
            if (op < 6 || ids.isEmpty()) {
                const double x = rng.bounded(200.0), y = rng.bounded(200.0);
                doc.addEntities({Entity::makeLine({x, y}, {x + 5, y + 5})});
            } else if (op < 8) {
                doc.removeEntities({ids[rng.bounded(int(ids.size()))]});
            } else {
                doc.translateEntities({ids[rng.bounded(int(ids.size()))]}, QPointF(rng.bounded(3.0) + 0.1, 1.0));
            }
            states.append(snapshot(doc));
        }
        QCOMPARE(doc.undoStack()->count(), 1000);
        for (int i = states.size() - 2; i >= 0; --i) {
            doc.undoStack()->undo();
            QVERIFY2(same(snapshot(doc), states[i]), qPrintable(QStringLiteral("state %1").arg(i)));
        }
        for (int i = 1; i < states.size(); ++i) {
            doc.undoStack()->redo();
            QVERIFY(same(snapshot(doc), states[i]));
        }
        // The spatial index tracks every mutation.
        QCOMPARE(doc.index().size(), doc.entityCount());
    }
};

QTEST_GUILESS_MAIN(TstCommands)
#include "tst_commands.moc"
