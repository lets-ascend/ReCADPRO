#pragma once

#include <QHash>
#include <QPointF>
#include <QRectF>
#include <QVector>

#include <memory>

namespace fab {

// Loose region quadtree over item bounding boxes for O(log n) hit-testing and
// snap queries. Items whose bounds leave the world rectangle go to an
// overflow list so nothing is ever lost.
class QuadTree
{
public:
    explicit QuadTree(const QRectF &world = QRectF(-5000, -5000, 10000, 10000), int maxDepth = 12,
                      int nodeCapacity = 8);
    ~QuadTree();
    QuadTree(const QuadTree &) = delete;
    QuadTree &operator=(const QuadTree &) = delete;

    void clear();
    void insert(quint64 id, const QRectF &bounds);
    bool remove(quint64 id);
    void update(quint64 id, const QRectF &bounds);
    bool contains(quint64 id) const { return m_bounds.contains(id); }
    QRectF boundsOf(quint64 id) const { return m_bounds.value(id); }
    int size() const { return m_bounds.size(); }

    // Items whose bounds intersect `area` (or touch it).
    QVector<quint64> query(const QRectF &area) const;
    // Items whose bounds come within `radius` of `center`.
    QVector<quint64> queryRadius(QPointF center, double radius) const;

private:
    struct Node;
    void insertInto(Node *node, quint64 id, const QRectF &b, int depth);
    void collect(const Node *node, const QRectF &area, QVector<quint64> &out) const;
    bool removeFrom(Node *node, quint64 id, const QRectF &b);

    QRectF m_world;
    int m_maxDepth;
    int m_capacity;
    std::unique_ptr<Node> m_root;
    QVector<quint64> m_overflow;
    QHash<quint64, QRectF> m_bounds;
};

} // namespace fab
