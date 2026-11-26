// Advanced CAD & fabrication sketch and inspection tools:
// Obround Slot, Regular Polygon, Smooth Spline, Rotated Ellipse,
// 2-Point & 3-Point Circle, XLine Construction Guide, and Measure/Area/Protractor.
#include "tool.h"

#include "document.h"
#include "geometry.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace fab::ui {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::ui", s);
}

// Centripetal Catmull-Rom spline interpolation through control points.
QVector<QPointF> sampleCatmullRom(const QVector<QPointF> &ctrl, bool closed, int subdivPerSpan = 12)
{
    const int n = ctrl.size();
    if (n < 2)
        return ctrl;
    if (n == 2 && !closed)
        return ctrl;

    auto knotStep = [](QPointF a, QPointF b) {
        return std::pow(std::max(1e-4, geom::distance(a, b)), 0.5);
    };

    auto ptAt = [&](int idx) -> QPointF {
        if (closed)
            return ctrl[(idx % n + n) % n];
        if (idx < 0)
            return ctrl[0] * 2.0 - ctrl[1];
        if (idx >= n)
            return ctrl[n - 1] * 2.0 - ctrl[n - 2];
        return ctrl[idx];
    };

    QVector<QPointF> out;
    const int spans = closed ? n : (n - 1);
    out.reserve(spans * subdivPerSpan + 1);

    for (int i = 0; i < spans; ++i) {
        const QPointF p0 = ptAt(i - 1);
        const QPointF p1 = ptAt(i);
        const QPointF p2 = ptAt(i + 1);
        const QPointF p3 = ptAt(i + 2);

        const double t0 = 0.0;
        const double t1 = t0 + knotStep(p0, p1);
        const double t2 = t1 + knotStep(p1, p2);
        const double t3 = t2 + knotStep(p2, p3);

        for (int s = 0; s < subdivPerSpan; ++s) {
            const double t = t1 + (t2 - t1) * (double(s) / subdivPerSpan);
            const QPointF A1 = p0 * ((t1 - t) / (t1 - t0)) + p1 * ((t - t0) / (t1 - t0));
            const QPointF A2 = p1 * ((t2 - t) / (t2 - t1)) + p2 * ((t - t1) / (t2 - t1));
            const QPointF A3 = p2 * ((t3 - t) / (t3 - t2)) + p3 * ((t - t2) / (t3 - t2));
            const QPointF B1 = A1 * ((t2 - t) / (t2 - t0)) + A2 * ((t - t0) / (t2 - t0));
            const QPointF B2 = A2 * ((t3 - t) / (t3 - t1)) + A3 * ((t - t1) / (t3 - t1));
            out.append(B1 * ((t2 - t) / (t2 - t1)) + B2 * ((t - t1) / (t2 - t1)));
        }
    }
    if (!closed)
        out.append(ctrl.last());
    return out;
}

// --- Full-Sheet XLine Construction Guide --------------------------------------

class XLineTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("xline"); }
    QString hint() const override
    {
        return tr("XLine Guide: drag or tap two points to place a full-sheet dashed construction line.");
    }
    bool isBusy() const override { return m_started; }

    void press(const ToolEvent &ev) override
    {
        if (!m_started) {
            if (!m_host.canEditActiveLayer())
                return;
            m_started = true;
            m_a = ev.mm;
            m_b = ev.mm;
            m_rawStart = ev.rawMm;
            m_axis = 0;
        } else {
            m_b = orthoAssist(m_host, m_a, ev, &m_axis);
        }
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = orthoAssist(m_host, m_a, ev, &m_axis);
        m_host.setReadout(QStringLiteral("\u2220 %1\u00B0").arg(geom::displayAngleDeg(m_a, m_b), 0, 'f', 1));
        m_host.updatePreview();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = orthoAssist(m_host, m_a, ev, &m_axis);
        if (geom::distance(m_rawStart, ev.rawMm) < 3.0 * m_host.mmPerPx())
            return;
        commit();
    }
    void finish() override
    {
        if (m_started)
            commit();
    }
    void cancel() override
    {
        m_started = false;
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_started)
            return;
        QPointF p0, p1;
        if (clippedLine(&p0, &p1))
            scene.addLine(p0, p1, true, 1.5);
        scene.addHandle(m_a);
        scene.addHandle(m_b);
    }

private:
    bool clippedLine(QPointF *outA, QPointF *outB) const
    {
        const QPointF d = m_b - m_a;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-6)
            return false;
        const QSizeF pg = doc()->page().sizeMm;
        const QRectF box(-20.0, -20.0, pg.width() + 40.0, pg.height() + 40.0);
        const double span = std::hypot(box.width(), box.height()) * 2.0;
        const QPointF u = d / len;
        QPointF c0 = m_a - u * span;
        QPointF c1 = m_a + u * span;
        // Liang-Barsky clip to sheet margin box
        double t0 = 0.0, t1 = 1.0;
        const double dx = c1.x() - c0.x(), dy = c1.y() - c0.y();
        auto clipEdge = [&](double p, double q) {
            if (std::abs(p) < 1e-12)
                return q >= 0.0;
            const double r = q / p;
            if (p < 0.0) {
                if (r > t1) return false;
                if (r > t0) t0 = r;
            } else {
                if (r < t0) return false;
                if (r < t1) t1 = r;
            }
            return true;
        };
        if (!clipEdge(-dx, c0.x() - box.left()) || !clipEdge(dx, box.right() - c0.x())
            || !clipEdge(-dy, c0.y() - box.top()) || !clipEdge(dy, box.bottom() - c0.y())) {
            return false;
        }
        *outA = c0 + QPointF(dx, dy) * t0;
        *outB = c0 + QPointF(dx, dy) * t1;
        return geom::distance(*outA, *outB) > 1.0;
    }

    void commit()
    {
        QPointF p0, p1;
        if (clippedLine(&p0, &p1)) {
            Entity e = Entity::makeLine(p0, p1);
            e.construction = true;
            e.id = doc()->allocateEntityId();
            QVector<Constraint> cs;
            if (m_axis == 1)
                cs.append(makeConstraint(ConstraintType::Horizontal, {{e.id, -1}}));
            else if (m_axis == 2)
                cs.append(makeConstraint(ConstraintType::Vertical, {{e.id, -1}}));
            doc()->addEntities({e}, tr("Add XLine guide"), cs);
        }
        m_started = false;
        m_host.setReadout(QString());
        m_host.updatePreview();
    }

    bool m_started = false;
    QPointF m_a, m_b, m_rawStart;
    int m_axis = 0;
};

// --- Smooth Catmull-Rom Spline ------------------------------------------------

class SplineTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("spline"); }
    QString hint() const override
    {
        return m_pts.isEmpty()
                   ? tr("Spline: tap through-points to sculpt a smooth curve.")
                   : tr("Spline: tap first point to close loop, or tap Done / double-tap to finish.");
    }
    bool isBusy() const override { return !m_pts.isEmpty(); }

    void press(const ToolEvent &ev) override
    {
        if (m_pts.isEmpty() && !m_host.canEditActiveLayer())
            return;
        const double tol = 14.0 * m_host.mmPerPx();
        if (m_pts.size() >= 3 && geom::distance(ev.rawMm, m_pts.first()) <= tol) {
            commit(true);
            return;
        }
        if (m_pts.size() >= 2 && geom::distance(ev.rawMm, m_pts.last()) <= tol) {
            commit(false);
            return;
        }
        m_pts.append(ev.mm);
        m_cursor = ev.mm;
        m_hasCursor = true;
        m_host.setReadout(tr("%1 spline pts").arg(m_pts.size()));
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_pts.isEmpty())
            return;
        m_cursor = ev.mm;
        m_hasCursor = true;
        m_host.updatePreview();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void doubleTap(const ToolEvent &) override { commit(false); }
    void finish() override { commit(false); }
    void cancel() override
    {
        m_pts.clear();
        m_hasCursor = false;
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_pts.isEmpty())
            return;
        QVector<QPointF> ctrl = m_pts;
        if (m_hasCursor && geom::distance(ctrl.last(), m_cursor) > 1.0 * m_host.mmPerPx())
            ctrl.append(m_cursor);
        const QVector<QPointF> sampled = sampleCatmullRom(ctrl, false, 12);
        scene.addPolyline(sampled, false, m_host.previewWeightMm());
        for (const QPointF &p : m_pts)
            scene.addHandle(p);
    }

private:
    void commit(bool closed)
    {
        if (m_pts.size() >= 2) {
            const QVector<QPointF> sampled = sampleCatmullRom(m_pts, closed, 14);
            doc()->addEntities({Entity::makePolyline(sampled, closed)}, tr("Draw spline"));
        }
        m_pts.clear();
        m_hasCursor = false;
        m_host.setReadout(QString());
        m_host.updatePreview();
    }

    QVector<QPointF> m_pts;
    QPointF m_cursor;
    bool m_hasCursor = false;
};

// --- Parametric Regular Polygon (3..36 sides, Inscribed / Circumscribed) ------

class PolygonTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("polygon"); }
    QString hint() const override
    {
        return tr("Polygon: drag from center to vertex/flat (set side count in top bar).");
    }
    bool isBusy() const override { return m_started; }

    void press(const ToolEvent &ev) override
    {
        if (!m_started) {
            if (!m_host.canEditActiveLayer())
                return;
            m_started = true;
            m_center = ev;
            m_rim = ev.mm;
        } else {
            m_rim = orthoAssist(m_host, m_center.mm, ev);
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_rim = orthoAssist(m_host, m_center.mm, ev);
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_rim = orthoAssist(m_host, m_center.mm, ev);
        if (geom::distance(m_center.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
            return;
        commit();
    }
    void finish() override
    {
        if (m_started)
            commit();
    }
    void cancel() override
    {
        m_started = false;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_started)
            return;
        const QVector<QPointF> v = vertices();
        if (v.size() >= 3)
            scene.addPolyline(v, true, m_host.previewWeightMm());
        scene.addLine(m_center.mm, m_rim, true);
        scene.addHandle(m_center.mm);
        scene.addHandle(m_rim);
    }

private:
    int sides() const { return std::clamp(int(std::round(m_host.toolParam(QStringLiteral("polygonSides")))), 3, 36); }
    bool circumscribed() const { return m_host.toolParam(QStringLiteral("polygonCircumscribed")) > 0.5; }

    QVector<QPointF> vertices() const
    {
        const int n = sides();
        const double d = geom::distance(m_center.mm, m_rim);
        if (d < 1e-4)
            return {};
        const double baseDeg = geom::angleDeg(m_center.mm, m_rim);
        const bool circum = circumscribed();
        const double r = circum ? (d / std::cos(geom::kPi / n)) : d;
        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double deg = baseDeg + (circum ? (i + 0.5) : double(i)) * (360.0 / n);
            pts.append(geom::pointAtAngle(m_center.mm, r, deg));
        }
        return pts;
    }

    void commit()
    {
        const QVector<QPointF> v = vertices();
        const int n = v.size();
        if (n >= 3 && geom::distance(m_center.mm, m_rim) >= std::max(0.3, 3.0 * m_host.mmPerPx())) {
            QVector<Entity> ents;
            ents.reserve(n + 1);
            for (int i = 0; i < n; ++i) {
                Entity seg = Entity::makeLine(v[i], v[(i + 1) % n]);
                seg.id = doc()->allocateEntityId();
                ents.append(seg);
            }
            QVector<Constraint> cs;
            for (int i = 0; i < n; ++i) {
                cs.append(makeConstraint(ConstraintType::Coincident,
                                         {{ents[i].id, 1}, {ents[(i + 1) % n].id, 0}}));
                if (i > 0)
                    cs.append(makeConstraint(ConstraintType::Equal, {{ents[0].id, -1}, {ents[i].id, -1}}));
            }
            Entity cPt = Entity::makePoint(m_center.mm);
            cPt.construction = true;
            cPt.id = doc()->allocateEntityId();
            appendSnapConstraints(cs, *doc(), EntityRef{cPt.id, 0}, m_center);
            ents.append(cPt);
            doc()->addEntities(ents, tr("Draw %1-gon").arg(n), cs);
        }
        m_started = false;
        changed();
    }

    void changed()
    {
        if (!m_started) {
            m_host.setReadout(QString());
        } else {
            const double d = geom::distance(m_center.mm, m_rim);
            m_host.setReadout(tr("%1-gon   %2 %3")
                                  .arg(sides())
                                  .arg(circumscribed() ? QStringLiteral("AF") : QStringLiteral("R"))
                                  .arg(doc()->page().formatLength(d * (circumscribed() ? 2.0 : 1.0))));
        }
        m_host.updatePreview();
    }

    bool m_started = false;
    ToolEvent m_center;
    QPointF m_rim;
};

// --- Parametric Obround Straight Slot (2 Lines + 2 Tangent 180° Arcs) ---------

class SlotTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("slot"); }
    QString hint() const override
    {
        return m_phase == Phase::Width
                   ? tr("Obround Slot: drag or tap to set the slot width / endcap radius.")
                   : tr("Obround Slot: drag center-to-center axis of the slot.");
    }
    bool isBusy() const override { return m_phase != Phase::Idle; }
    std::optional<QPointF> snapAnchor() const override
    {
        return m_phase == Phase::Axis ? std::optional<QPointF>(m_a.mm) : std::nullopt;
    }

    void press(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Idle) {
            if (!m_host.canEditActiveLayer())
                return;
            m_a = ev;
            m_b = ev.mm;
            m_phase = Phase::Axis;
        } else if (m_phase == Phase::Axis) {
            m_b = orthoAssist(m_host, m_a.mm, ev);
        } else {
            m_radius = std::max(0.2, geom::distanceToSegment(ev.mm, m_a.mm, m_b));
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Axis)
            m_b = orthoAssist(m_host, m_a.mm, ev);
        else if (m_phase == Phase::Width)
            m_radius = std::max(0.2, geom::distanceToSegment(ev.mm, m_a.mm, m_b));
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Axis) {
            m_b = orthoAssist(m_host, m_a.mm, ev);
            if (geom::distance(m_a.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
                return;
            m_radius = std::max(2.0, geom::distance(m_a.mm, m_b) * 0.2);
            m_phase = Phase::Width;
        } else if (m_phase == Phase::Width) {
            m_radius = std::max(0.2, geom::distanceToSegment(ev.mm, m_a.mm, m_b));
            commit();
        }
        changed();
    }
    void finish() override
    {
        if (m_phase == Phase::Width)
            commit();
        changed();
    }
    void cancel() override
    {
        m_phase = Phase::Idle;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_phase == Phase::Idle)
            return;
        scene.addLine(m_a.mm, m_b, true);
        scene.addHandle(m_a.mm);
        scene.addHandle(m_b);
        if (m_phase == Phase::Width) {
            for (const Entity &e : slotEntities())
                scene.addEntity(e, m_host.previewWeightMm());
        }
    }

private:
    enum class Phase { Idle, Axis, Width };

    QVector<Entity> slotEntities() const
    {
        const QPointF d = m_b - m_a.mm;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-4 || m_radius <= 1e-4)
            return {};
        const QPointF u = d / len;
        const QPointF n(-u.y(), u.x());
        const double a0 = geom::angleDeg({0, 0}, n);

        const Entity side1 = Entity::makeLine(m_a.mm + n * m_radius, m_b + n * m_radius);
        const Entity capB = Entity::makeArc(m_b, m_radius, a0, -180.0);
        const Entity side2 = Entity::makeLine(m_b - n * m_radius, m_a.mm - n * m_radius);
        const Entity capA = Entity::makeArc(m_a.mm, m_radius, geom::normalizeDeg(a0 + 180.0), -180.0);
        return {side1, capB, side2, capA};
    }

    void commit()
    {
        QVector<Entity> parts = slotEntities();
        if (parts.size() == 4) {
            for (Entity &e : parts)
                e.id = doc()->allocateEntityId();
            Entity axis = Entity::makeLine(m_a.mm, m_b);
            axis.construction = true;
            axis.id = doc()->allocateEntityId();
            parts.append(axis);

            // parts: [0]=side1, [1]=capB (handle 1 at +n, handle 2 at -n),
            //        [2]=side2, [3]=capA (handle 1 at -n, handle 2 at +n)
            QVector<Constraint> cs = {
                makeConstraint(ConstraintType::Coincident, {{parts[0].id, 1}, {parts[1].id, 1}}),
                makeConstraint(ConstraintType::Coincident, {{parts[1].id, 2}, {parts[2].id, 0}}),
                makeConstraint(ConstraintType::Coincident, {{parts[2].id, 1}, {parts[3].id, 1}}),
                makeConstraint(ConstraintType::Coincident, {{parts[3].id, 2}, {parts[0].id, 0}}),
                makeConstraint(ConstraintType::Tangent, {{parts[0].id, -1}, {parts[1].id, -1}}),
                makeConstraint(ConstraintType::Tangent, {{parts[2].id, -1}, {parts[1].id, -1}}),
                makeConstraint(ConstraintType::Tangent, {{parts[2].id, -1}, {parts[3].id, -1}}),
                makeConstraint(ConstraintType::Tangent, {{parts[0].id, -1}, {parts[3].id, -1}}),
                makeConstraint(ConstraintType::Equal, {{parts[1].id, -1}, {parts[3].id, -1}}),
                makeConstraint(ConstraintType::Coincident, {{axis.id, 0}, {parts[3].id, 0}}),
                makeConstraint(ConstraintType::Coincident, {{axis.id, 1}, {parts[1].id, 0}}),
            };
            appendSnapConstraints(cs, *doc(), EntityRef{axis.id, 0}, m_a);
            doc()->addEntities(parts, tr("Draw slot"), cs);
        }
        m_phase = Phase::Idle;
    }

    void changed()
    {
        if (m_phase == Phase::Idle) {
            m_host.setReadout(QString());
        } else if (m_phase == Phase::Axis) {
            m_host.setReadout(lengthAngleText(doc()->page(), m_a.mm, m_b));
        } else {
            m_host.setReadout(tr("L %1   W %2")
                                  .arg(doc()->page().formatLength(geom::distance(m_a.mm, m_b)),
                                       doc()->page().formatLength(m_radius * 2.0)));
        }
        m_host.updatePreview();
    }

    Phase m_phase = Phase::Idle;
    ToolEvent m_a;
    QPointF m_b;
    double m_radius = 4.0;
};

// --- Rotated Ellipse ----------------------------------------------------------

class EllipseTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("ellipse"); }
    QString hint() const override
    {
        return m_phase == Phase::Minor ? tr("Ellipse: drag or tap to set the minor radius.")
                                       : tr("Ellipse: drag from center to major-axis endpoint.");
    }
    bool isBusy() const override { return m_phase != Phase::Idle; }

    void press(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Idle) {
            if (!m_host.canEditActiveLayer())
                return;
            m_center = ev.mm;
            m_majorEnd = ev.mm;
            m_rawStart = ev.rawMm;
            m_phase = Phase::Major;
        } else if (m_phase == Phase::Major) {
            m_majorEnd = orthoAssist(m_host, m_center, ev);
        } else {
            updateMinor(ev.mm);
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Major)
            m_majorEnd = orthoAssist(m_host, m_center, ev);
        else if (m_phase == Phase::Minor)
            updateMinor(ev.mm);
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Major) {
            m_majorEnd = orthoAssist(m_host, m_center, ev);
            if (geom::distance(m_rawStart, ev.rawMm) < 3.0 * m_host.mmPerPx())
                return;
            m_minorR = std::max(1.0, geom::distance(m_center, m_majorEnd) * 0.5);
            m_phase = Phase::Minor;
        } else if (m_phase == Phase::Minor) {
            updateMinor(ev.mm);
            commit();
        }
        changed();
    }
    void finish() override
    {
        if (m_phase == Phase::Minor)
            commit();
        changed();
    }
    void cancel() override
    {
        m_phase = Phase::Idle;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_phase == Phase::Idle)
            return;
        scene.addLine(m_center, m_majorEnd, true);
        scene.addHandle(m_center);
        scene.addHandle(m_majorEnd);
        if (m_phase == Phase::Minor) {
            const QVector<QPointF> pts = sampleEllipse();
            if (pts.size() >= 3)
                scene.addPolyline(pts, true, m_host.previewWeightMm());
        }
    }

private:
    enum class Phase { Idle, Major, Minor };

    void updateMinor(QPointF p)
    {
        const QPointF d = m_majorEnd - m_center;
        const double a = std::hypot(d.x(), d.y());
        if (a < 1e-6)
            return;
        const QPointF n(-d.y() / a, d.x() / a);
        const QPointF rel = p - m_center;
        m_minorR = std::max(0.2, std::abs(rel.x() * n.x() + rel.y() * n.y()));
    }

    QVector<QPointF> sampleEllipse() const
    {
        const QPointF d = m_majorEnd - m_center;
        const double a = std::hypot(d.x(), d.y());
        if (a < 1e-4 || m_minorR < 1e-4)
            return {};
        const QPointF u = d / a;
        const QPointF n(-u.y(), u.x());
        constexpr int kSegs = 64;
        QVector<QPointF> pts;
        pts.reserve(kSegs);
        for (int i = 0; i < kSegs; ++i) {
            const double ang = 2.0 * geom::kPi * i / kSegs;
            pts.append(m_center + u * (a * std::cos(ang)) + n * (m_minorR * std::sin(ang)));
        }
        return pts;
    }

    void commit()
    {
        const QVector<QPointF> pts = sampleEllipse();
        if (pts.size() >= 3) {
            Entity e = Entity::makePolyline(pts, true);
            Entity c = Entity::makePoint(m_center);
            c.construction = true;
            doc()->addEntities({e, c}, tr("Draw ellipse"));
        }
        m_phase = Phase::Idle;
    }

    void changed()
    {
        if (m_phase == Phase::Idle) {
            m_host.setReadout(QString());
        } else {
            const double a = geom::distance(m_center, m_majorEnd);
            m_host.setReadout(m_phase == Phase::Major
                                  ? QStringLiteral("A %1").arg(doc()->page().formatLength(a * 2.0))
                                  : QStringLiteral("%1 \u00D7 %2")
                                        .arg(doc()->page().formatLength(a * 2.0),
                                             doc()->page().formatLength(m_minorR * 2.0)));
        }
        m_host.updatePreview();
    }

    Phase m_phase = Phase::Idle;
    QPointF m_center, m_majorEnd, m_rawStart;
    double m_minorR = 5.0;
};

// --- 2-Point & 3-Point Circles ------------------------------------------------

class Circle2PTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("circle2p"); }
    QString hint() const override { return tr("2-Point Circle: drag or tap opposite ends of the diameter."); }
    bool isBusy() const override { return m_started; }

    void press(const ToolEvent &ev) override
    {
        if (!m_started) {
            if (!m_host.canEditActiveLayer())
                return;
            m_started = true;
            m_a = ev.mm;
            m_b = ev.mm;
            m_rawStart = ev.rawMm;
        } else {
            m_b = ev.mm;
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = ev.mm;
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = ev.mm;
        if (geom::distance(m_rawStart, ev.rawMm) < 3.0 * m_host.mmPerPx())
            return;
        commit();
    }
    void finish() override
    {
        if (m_started)
            commit();
    }
    void cancel() override
    {
        m_started = false;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_started)
            return;
        const double d = geom::distance(m_a, m_b);
        if (d > 1e-3)
            scene.addEntity(Entity::makeCircle((m_a + m_b) * 0.5, d * 0.5), m_host.previewWeightMm());
        scene.addLine(m_a, m_b, true);
        scene.addHandle(m_a);
        scene.addHandle(m_b);
    }

private:
    void commit()
    {
        const double d = geom::distance(m_a, m_b);
        if (d >= std::max(0.4, 3.0 * m_host.mmPerPx()))
            doc()->addEntities({Entity::makeCircle((m_a + m_b) * 0.5, d * 0.5)}, tr("Draw 2-pt circle"));
        m_started = false;
        changed();
    }
    void changed()
    {
        m_host.setReadout(m_started
                              ? QStringLiteral("\u00D8 %1").arg(doc()->page().formatLength(geom::distance(m_a, m_b)))
                              : QString());
        m_host.updatePreview();
    }

    bool m_started = false;
    QPointF m_a, m_b, m_rawStart;
};

class Circle3PTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("circle3p"); }
    QString hint() const override
    {
        return m_step == 0 ? tr("3-Point Circle: tap first point on rim.")
             : m_step == 1 ? tr("3-Point Circle: tap second point on rim.")
                           : tr("3-Point Circle: tap third point on rim to complete.");
    }
    bool isBusy() const override { return m_step > 0; }

    void press(const ToolEvent &ev) override
    {
        if (m_step == 0) {
            if (!m_host.canEditActiveLayer())
                return;
            m_p0 = m_p1 = m_p2 = ev.mm;
            m_step = 1;
        } else if (m_step == 1) {
            if (geom::distance(m_p0, ev.mm) < 1e-3)
                return;
            m_p1 = m_p2 = ev.mm;
            m_step = 2;
        } else {
            m_p2 = ev.mm;
            QPointF c;
            double r = 0.0;
            if (geom::circumcircle(m_p0, m_p1, m_p2, &c, &r) && r < 1e5)
                doc()->addEntities({Entity::makeCircle(c, r)}, tr("Draw 3-pt circle"));
            else
                m_host.showMessage(tr("Points are collinear"));
            m_step = 0;
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_step == 1)
            m_p1 = ev.mm;
        else if (m_step == 2)
            m_p2 = ev.mm;
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void cancel() override
    {
        m_step = 0;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_step == 0)
            return;
        scene.addHandle(m_p0);
        if (m_step >= 1) {
            scene.addHandle(m_p1);
            scene.addLine(m_p0, m_p1, true);
        }
        if (m_step == 2) {
            scene.addHandle(m_p2);
            QPointF c;
            double r = 0.0;
            if (geom::circumcircle(m_p0, m_p1, m_p2, &c, &r) && r < 1e5) {
                scene.addEntity(Entity::makeCircle(c, r), m_host.previewWeightMm());
                scene.addHandle(c);
            }
        }
    }

private:
    void changed()
    {
        if (m_step == 2) {
            QPointF c;
            double r = 0.0;
            if (geom::circumcircle(m_p0, m_p1, m_p2, &c, &r) && r < 1e5) {
                m_host.setReadout(QStringLiteral("\u00D8 %1").arg(doc()->page().formatLength(r * 2.0)));
                m_host.updatePreview();
                return;
            }
        }
        m_host.setReadout(QString());
        m_host.updatePreview();
    }

    int m_step = 0;
    QPointF m_p0, m_p1, m_p2;
};

// --- Multi-Mode Measure / Area / Protractor Inspector -------------------------

class MeasureTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("measure"); }
    QString hint() const override
    {
        return tr("Measure: tap a shape for Area/Length, drag 2 pts for Ruler, or tap a 3rd pt for Angle.");
    }
    bool isBusy() const override { return m_pts.size() == 1 || m_dragging; }

    void press(const ToolEvent &ev) override
    {
        if (m_pts.size() >= 3)
            m_pts.clear();

        if (m_pts.isEmpty()) {
            m_rawStart = ev.rawMm;
            m_pts.append(ev.mm);
            m_cursor = ev.mm;
            m_dragging = true;
        } else if (m_pts.size() == 1) {
            m_pts.append(ev.mm);
            m_cursor = ev.mm;
            m_dragging = false;
        } else if (m_pts.size() == 2) {
            m_pts.append(ev.mm);
            m_dragging = false;
        }
        updateReadout();
        m_host.updatePreview();
    }

    void move(const ToolEvent &ev) override
    {
        m_cursor = ev.mm;
        if (m_dragging && m_pts.size() == 1) {
            updateReadout();
            m_host.updatePreview();
        } else if (m_pts.size() == 1 || m_pts.size() == 2) {
            updateReadout();
            m_host.updatePreview();
        }
    }

    void hover(const ToolEvent &ev) override { move(ev); }

    void release(const ToolEvent &ev) override
    {
        if (!m_dragging)
            return;
        m_dragging = false;
        // Single tap without drag -> inspect entity under cursor (Area / Perimeter / Length)!
        if (m_pts.size() == 1 && geom::distance(m_rawStart, ev.rawMm) < 4.0 * m_host.mmPerPx()) {
            if (const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx())) {
                if (const Entity *e = doc()->entity(id)) {
                    const PageSetup &pg = doc()->page();
                    const double area = e->area();
                    const double len = e->length();
                    const QRectF b = e->bounds();
                    QString msg = area > 1e-6
                                      ? tr("Area: %1  |  Perim: %2  |  Box: %3 \u00D7 %4")
                                            .arg(pg.formatArea(area), pg.formatLength(len), pg.formatLength(b.width()),
                                                 pg.formatLength(b.height()))
                                      : tr("Length: %1  |  Box: %2 \u00D7 %3")
                                            .arg(pg.formatLength(len), pg.formatLength(b.width()),
                                                 pg.formatLength(b.height()));
                    m_host.setReadout(msg);
                    m_host.showMessage(msg);
                    m_pts.clear();
                    m_host.updatePreview();
                    return;
                }
            }
            // Otherwise stay at 1 point so next tap completes 2-point ruler (and 3rd tap protractor!)
            return;
        }
        if (m_pts.size() == 1) {
            m_pts.append(ev.mm);
            updateReadout();
            m_host.updatePreview();
        }
    }

    void cancel() override
    {
        m_pts.clear();
        m_dragging = false;
        m_host.setReadout(QString());
        m_host.updatePreview();
    }

    void buildPreview(PreviewScene &scene) const override
    {
        if (m_pts.isEmpty())
            return;
        const QPointF p0 = m_pts[0];
        const QPointF p1 = m_pts.size() >= 2 ? m_pts[1] : m_cursor;
        scene.addLine(p0, p1, false, 2.0);
        scene.addHandle(p0);
        scene.addHandle(p1);

        if (m_pts.size() >= 2) {
            const QPointF p2 = m_pts.size() >= 3 ? m_pts[2] : m_cursor;
            if (m_pts.size() == 3 || geom::distance(p1, p2) > 3.0 * m_host.mmPerPx()) {
                // Protractor vertex at p0, legs p0->p1 and p0->p2
                scene.addLine(p0, p2, true, 1.8);
                scene.addHandle(p2);
                const double r = std::min(geom::distance(p0, p1), geom::distance(p0, p2)) * 0.45;
                if (r > 1.0) {
                    const double a1 = geom::angleDeg(p0, p1);
                    const double a2 = geom::angleDeg(p0, p2);
                    double span = geom::normalizeDeg(a2 - a1);
                    if (span > 180.0)
                        span -= 360.0;
                    scene.addEntity(Entity::makeArc(p0, r, a1, span), 0.25);
                }
            }
        }
    }

private:
    void updateReadout()
    {
        if (m_pts.isEmpty()) {
            m_host.setReadout(QString());
            return;
        }
        const PageSetup &pg = doc()->page();
        const QPointF p0 = m_pts[0];
        const QPointF p1 = m_pts.size() >= 2 ? m_pts[1] : m_cursor;
        if (m_pts.size() == 1 || (m_pts.size() == 2 && geom::distance(m_pts[1], m_cursor) <= 3.0 * m_host.mmPerPx())) {
            const QPointF d = p1 - p0;
            m_host.setReadout(QStringLiteral("%1   \u0394X %2   \u0394Y %3")
                                  .arg(lengthAngleText(pg, p0, p1), pg.formatLength(std::abs(d.x())),
                                       pg.formatLength(std::abs(d.y()))));
        } else {
            const QPointF p2 = m_pts.size() >= 3 ? m_pts[2] : m_cursor;
            const QPointF v1 = p1 - p0;
            const QPointF v2 = p2 - p0;
            const double l1 = std::hypot(v1.x(), v1.y());
            const double l2 = std::hypot(v2.x(), v2.y());
            if (l1 > 1e-6 && l2 > 1e-6) {
                const double c = std::clamp((v1.x() * v2.x() + v1.y() * v2.y()) / (l1 * l2), -1.0, 1.0);
                const double deg = geom::radToDeg(std::acos(c));
                m_host.setReadout(tr("Angle \u2220 %1\u00B0   (%2 / %3)")
                                      .arg(deg, 0, 'f', 2)
                                      .arg(pg.formatLength(l1), pg.formatLength(l2)));
            }
        }
    }

    QVector<QPointF> m_pts;
    QPointF m_cursor, m_rawStart;
    bool m_dragging = false;
};

} // namespace

std::unique_ptr<Tool> makeXLineTool(ToolHost &host) { return std::make_unique<XLineTool>(host); }
std::unique_ptr<Tool> makeSplineTool(ToolHost &host) { return std::make_unique<SplineTool>(host); }
std::unique_ptr<Tool> makePolygonTool(ToolHost &host) { return std::make_unique<PolygonTool>(host); }
std::unique_ptr<Tool> makeSlotTool(ToolHost &host) { return std::make_unique<SlotTool>(host); }
std::unique_ptr<Tool> makeEllipseTool(ToolHost &host) { return std::make_unique<EllipseTool>(host); }
std::unique_ptr<Tool> makeCircle2PTool(ToolHost &host) { return std::make_unique<Circle2PTool>(host); }
std::unique_ptr<Tool> makeCircle3PTool(ToolHost &host) { return std::make_unique<Circle3PTool>(host); }
std::unique_ptr<Tool> makeMeasureTool(ToolHost &host) { return std::make_unique<MeasureTool>(host); }

} // namespace fab::ui
