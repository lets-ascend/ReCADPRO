#include "quadtree.h"

#include <QVarLengthArray>

#include <algorithm>
#include <array>
#include <cmath>

namespace fab {

namespace {

bool isFiniteRect(const QRectF &r)
{
    return std::isfinite(r.left()) && std::isfinite(r.right()) && std::isfinite(r.top()) && std::isfinite(r.bottom());
}

bool touches(const QRectF &a, const QRectF &b)
{
    // Inclusive test so zero-area bounds (points, axis-aligned lines) work.
    return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
}

bool containsRect(const QRectF &outer, const QRectF &inner)
{
    return isFiniteRect(inner) && inner.left() >= outer.left() && inner.right() <= outer.right()
        && inner.top() >= outer.top() && inner.bottom() <= outer.bottom();
}

QRectF normalizedBounds(const QRectF &r)
{
    return r.normalized();
}

} // namespace

struct QuadTree::Node {
    QRectF rect;
    QVector<quint64> items; // items that straddle children or live in a leaf
    std::array<std::unique_ptr<Node>, 4> children;
    bool isLeaf() const { return !children[0]; }
};

QuadTree::QuadTree(const QRectF &world, int maxDepth, int nodeCapacity)
    : m_world(world.normalized())
    , m_maxDepth(std::clamp(maxDepth, 0, 32))
    , m_capacity(std::max(1, nodeCapacity))
{
    clear();
}

QuadTree::~QuadTree() = default;

void QuadTree::clear()
{
    m_root = std::make_unique<Node>();
    m_root->rect = m_world;
    m_overflow.clear();
    m_bounds.clear();
}

void QuadTree::insert(quint64 id, const QRectF &boundsIn)
{
    if (m_bounds.contains(id))
        remove(id);
    const QRectF b = normalizedBounds(boundsIn);
    m_bounds.insert(id, b);
    if (!containsRect(m_world, b)) {
        m_overflow.append(id);
        return;
    }
    insertInto(m_root.get(), id, b, 0);
}

void QuadTree::insertInto(Node *node, quint64 id, const QRectF &b, int depth)
{
    for (;;) {
        if (node->isLeaf()) {
            if (node->items.size() < m_capacity || depth >= m_maxDepth) {
                node->items.append(id);
                return;
            }
            // Split and push down whatever fits entirely in one child.
            const QRectF r = node->rect;
            const QPointF c = r.center();
            node->children[0] = std::make_unique<Node>();
            node->children[0]->rect = QRectF(r.topLeft(), c);
            node->children[1] = std::make_unique<Node>();
            node->children[1]->rect = QRectF(QPointF(c.x(), r.top()), QPointF(r.right(), c.y()));
            node->children[2] = std::make_unique<Node>();
            node->children[2]->rect = QRectF(QPointF(r.left(), c.y()), QPointF(c.x(), r.bottom()));
            node->children[3] = std::make_unique<Node>();
            node->children[3]->rect = QRectF(c, r.bottomRight());
            const QVector<quint64> old = std::move(node->items);
            node->items.clear();
            for (quint64 other : old) {
                const QRectF ob = m_bounds.value(other);
                Node *target = nullptr;
                for (auto &child : node->children) {
                    if (containsRect(child->rect, ob)) {
                        target = child.get();
                        break;
                    }
                }
                if (target)
                    target->items.append(other); // children are fresh leaves; capacity rechecked later
                else
                    node->items.append(other);
            }
        }
        Node *next = nullptr;
        for (auto &child : node->children) {
            if (containsRect(child->rect, b)) {
                next = child.get();
                break;
            }
        }
        if (!next) {
            node->items.append(id);
            return;
        }
        node = next;
        ++depth;
    }
}

bool QuadTree::remove(quint64 id)
{
    auto it = m_bounds.find(id);
    if (it == m_bounds.end())
        return false;
    const QRectF b = it.value();
    m_bounds.erase(it);
    if (m_overflow.removeOne(id))
        return true;
    return removeFrom(m_root.get(), id, b);
}

bool QuadTree::removeFrom(Node *node, quint64 id, const QRectF &b)
{
    QVarLengthArray<Node *, 34> path;
    bool removed = false;
    while (node) {
        path.append(node);
        if (node->items.removeOne(id)) {
            removed = true;
            break;
        }
        if (node->isLeaf())
            break;
        Node *next = nullptr;
        for (auto &child : node->children) {
            if (containsRect(child->rect, b)) {
                next = child.get();
                break;
            }
        }
        node = next;
    }
    if (!removed)
        return false;

    // Prune empty leaf subtrees from bottom up.
    for (int i = int(path.size()) - 1; i >= 0; --i) {
        Node *cur = path[i];
        if (cur->isLeaf())
            continue;
        bool allEmptyLeaves = true;
        for (const auto &child : cur->children) {
            if (!child->isLeaf() || !child->items.isEmpty()) {
                allEmptyLeaves = false;
                break;
            }
        }
        if (allEmptyLeaves)
            cur->children = {};
        else
            break;
    }
    return true;
}

void QuadTree::update(quint64 id, const QRectF &bounds)
{
    remove(id);
    insert(id, bounds);
}

QVector<quint64> QuadTree::query(const QRectF &areaIn) const
{
    if (!isFiniteRect(areaIn))
        return {};
    const QRectF area = areaIn.normalized();
    QVector<quint64> out;
    collect(m_root.get(), area, out);
    for (quint64 id : m_overflow) {
        if (touches(m_bounds.value(id), area))
            out.append(id);
    }
    return out;
}

void QuadTree::collect(const Node *node, const QRectF &area, QVector<quint64> &out) const
{
    if (!touches(node->rect, area))
        return;
    for (quint64 id : node->items) {
        if (touches(m_bounds.value(id), area))
            out.append(id);
    }
    if (!node->isLeaf()) {
        for (const auto &child : node->children)
            collect(child.get(), area, out);
    }
}

QVector<quint64> QuadTree::queryRadius(QPointF center, double radius) const
{
    if (radius < 0.0 || !std::isfinite(radius) || !std::isfinite(center.x()) || !std::isfinite(center.y()))
        return {};
    const QRectF area(center.x() - radius, center.y() - radius, 2.0 * radius, 2.0 * radius);
    const QVector<quint64> candidates = query(area);
    QVector<quint64> out;
    out.reserve(candidates.size());
    const double r2 = radius * radius;
    for (quint64 id : candidates) {
        const QRectF b = m_bounds.value(id);
        const double dx = std::max({b.left() - center.x(), 0.0, center.x() - b.right()});
        const double dy = std::max({b.top() - center.y(), 0.0, center.y() - b.bottom()});
        if (dx * dx + dy * dy <= r2)
            out.append(id);
    }
    return out;
}

} // namespace fab
