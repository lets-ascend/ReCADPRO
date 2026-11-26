// Interactive sketch, selection, freehand and dimension tools.
#include "tool.h"

#include "annotations.h"
#include "document.h"
#include "geometry.h"
#include "solver.h"

#include <QCoreApplication>
#include <QUndoStack>

#include <algorithm>
#include <cmath>

namespace fab::ui {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::ui", s);
}

EntityRef hitHandle(const Document &doc, QPointF mm, double tolMm)
{
    EntityRef best;
    double bestD = tolMm;
    for (EntityId id : doc.entitiesNear(mm, tolMm, false)) {
        const Entity *e = doc.entity(id);
        if (!e || !e->isParametric())
            continue;
        for (int h = 0; h < e->handleCount(); ++h) {
            const double d = geom::distance(mm, e->handlePos(h));
            if (d <= bestD) {
                bestD = d;
                best = {id, h};
            }
        }
    }
    return best;
}

// --- Select / Direct Manipulation ---------------------------------------------

class SelectTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("select"); }
    QString hint() const override
    {
        return tr("Select: tap entities or points, drag handles to flex constraints, tap a dimension to edit.");
    }
    bool wantsSnapping() const override { return m_mode == Mode::DragHandle; }
    bool isBusy() const override { return m_mode != Mode::Idle; }

    void press(const ToolEvent &ev) override
    {
        m_startRaw = m_curRaw = ev.rawMm;
        m_curSnap = ev.mm;
        const double px = m_host.mmPerPx();
        const bool additive = (ev.modifiers & Qt::ShiftModifier) || m_host.toolParam(QStringLiteral("multiSelect")) > 0.5;
        Selection sel = m_host.selection();

        // 1. Driving dimension labels / lines.
        if (const ConstraintId cid = dimensionAt(*doc(), ev.rawMm, 12.0 * px)) {
            if (!additive && sel.constraints.contains(cid) && sel.constraints.size() == 1) {
                m_dimDragId = cid;
                if (const Constraint *c = doc()->constraint(cid))
                    m_dimStartOffset = c->labelOffsetMm;
                m_mode = Mode::PressDim;
                m_host.updatePreview();
                return;
            }
            if (!additive)
                sel = Selection{};
            if (!sel.constraints.remove(cid))
                sel.constraints.insert(cid);
            m_host.setSelection(sel);
            m_dimDragId = cid;
            if (const Constraint *c = doc()->constraint(cid))
                m_dimStartOffset = c->labelOffsetMm;
            m_mode = Mode::PressDim;
            updateReadout();
            m_host.updatePreview();
            return;
        }

        // 2. Parametric control handles (endpoints, centres, vertices).
        const EntityRef hRef = hitHandle(*doc(), ev.rawMm, 13.0 * px);
        if (hRef.entity != 0) {
            if (additive) {
                sel.toggle(hRef);
                m_host.setSelection(sel);
                m_mode = Mode::Idle;
            } else {
                if (!sel.contains(hRef)) {
                    sel = Selection{};
                    sel.refs.append(hRef);
                    m_host.setSelection(sel);
                }
                m_dragRef = hRef;
                m_mode = Mode::PressHandle;
            }
            updateReadout();
            m_host.updatePreview();
            return;
        }

        // 3. Curve / entity body.
        if (const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * px)) {
            const EntityRef eRef{id, -1};
            if (additive) {
                sel.toggle(eRef);
                m_host.setSelection(sel);
                m_mode = Mode::Idle;
            } else {
                if (!sel.entityIds().contains(id)) {
                    sel = Selection{};
                    sel.refs.append(eRef);
                    m_host.setSelection(sel);
                }
                m_mode = Mode::PressEntity;
            }
            updateReadout();
            m_host.updatePreview();
            return;
        }

        // 4. Empty space -> rubber-band window selection.
        m_additive = additive;
        if (!additive)
            m_host.setSelection({});
        m_mode = Mode::Banding;
        updateReadout();
        m_host.updatePreview();
    }

    void move(const ToolEvent &ev) override
    {
        m_curRaw = ev.rawMm;
        m_curSnap = ev.mm;
        const double dragThreshold = 4.0 * m_host.mmPerPx();
        const double moved = geom::distance(m_startRaw, m_curRaw);

        if (m_mode == Mode::PressHandle && moved > dragThreshold)
            m_mode = Mode::DragHandle;
        else if (m_mode == Mode::PressEntity && moved > dragThreshold)
            m_mode = Mode::DragEntities;
        else if (m_mode == Mode::PressDim && moved > dragThreshold)
            m_mode = Mode::DragDim;

        if (m_mode == Mode::DragHandle) {
            const SolveResult r = doc()->previewDrag({DragTarget{m_dragRef, ev.mm}});
            m_dragPreview = r.changed;
            QSet<EntityId> hide;
            for (const Entity &e : m_dragPreview)
                hide.insert(e.id);
            m_host.setHidden(hide);
            m_host.setReadout(QStringLiteral("(%1, %2)")
                                  .arg(doc()->page().formatLength(ev.mm.x()), doc()->page().formatLength(ev.mm.y())));
            m_host.updatePreview();
        } else if (m_mode == Mode::DragEntities) {
            m_host.setHidden(m_host.selection().entityIds());
            const QPointF d = m_curRaw - m_startRaw;
            m_host.setReadout(tr("Move  \u0394x %1  \u0394y %2")
                                  .arg(doc()->page().formatLength(d.x()), doc()->page().formatLength(-d.y())));
            m_host.updatePreview();
        } else if (m_mode == Mode::Banding || m_mode == Mode::DragDim) {
            m_host.updatePreview();
        }
    }

    void release(const ToolEvent &ev) override
    {
        m_curRaw = ev.rawMm;
        m_curSnap = ev.mm;
        if (m_mode == Mode::PressDim) {
            // Tapping a dimension opens the inline numeric keypad immediately.
            const ConstraintId cid = m_dimDragId;
            m_mode = Mode::Idle;
            m_host.requestDimensionValue(cid);
            return;
        }
        if (m_mode == Mode::DragDim) {
            doc()->setConstraintLabelOffset(m_dimDragId, m_dimStartOffset + (m_curRaw - m_startRaw));
        } else if (m_mode == Mode::DragHandle) {
            m_host.setHidden({});
            m_dragPreview.clear();
            doc()->commitDrag({DragTarget{m_dragRef, ev.mm}}, tr("Drag point"));
        } else if (m_mode == Mode::DragEntities) {
            m_host.setHidden({});
            const QSet<EntityId> ids = m_host.selection().entityIds();
            doc()->translateEntities(QVector<EntityId>(ids.cbegin(), ids.cend()), m_curRaw - m_startRaw);
        } else if (m_mode == Mode::Banding) {
            const QRectF r = QRectF(m_startRaw, m_curRaw).normalized();
            const double minBox = 4.0 * m_host.mmPerPx();
            if (r.width() > minBox || r.height() > minBox) {
                Selection sel = m_additive ? m_host.selection() : Selection{};
                for (EntityId id : doc()->entitiesInRect(r)) {
                    const EntityRef ref{id, -1};
                    if (!sel.contains(ref))
                        sel.refs.append(ref);
                }
                m_host.setSelection(sel);
            }
        }
        m_mode = Mode::Idle;
        updateReadout();
        m_host.updatePreview();
    }

    void doubleTap(const ToolEvent &ev) override
    {
        if (const ConstraintId cid = dimensionAt(*doc(), ev.rawMm, 14.0 * m_host.mmPerPx()))
            m_host.requestDimensionValue(cid);
    }

    void cancel() override
    {
        m_host.setHidden({});
        m_dragPreview.clear();
        m_mode = Mode::Idle;
        m_host.updatePreview();
    }

    void buildPreview(PreviewScene &scene) const override
    {
        const double w = m_host.previewWeightMm();
        if (m_mode == Mode::DragHandle) {
            for (const Entity &e : m_dragPreview)
                scene.addEntity(e, w);
            scene.addHandle(m_curSnap);
        } else if (m_mode == Mode::DragEntities) {
            const QPointF d = m_curRaw - m_startRaw;
            for (EntityId id : m_host.selection().entityIds()) {
                if (const Entity *e = doc()->entity(id)) {
                    Entity moved = *e;
                    moved.translate(d);
                    scene.addEntity(moved, w);
                }
            }
        } else if (m_mode == Mode::Banding) {
            scene.bands.append(QRectF(m_startRaw, m_curRaw).normalized());
        } else if (m_mode == Mode::DragDim) {
            scene.addHandle(m_curRaw);
        }
    }

private:
    enum class Mode { Idle, PressHandle, DragHandle, PressEntity, DragEntities, PressDim, DragDim, Banding };

    void updateReadout()
    {
        const Selection sel = m_host.selection();
        if (sel.refs.size() == 1 && sel.refs[0].handle < 0) {
            if (const Entity *e = doc()->entity(sel.refs[0].entity)) {
                if (e->type == EntityType::Circle) {
                    m_host.setReadout(QStringLiteral("R %1   \u00D8 %2")
                                          .arg(doc()->page().formatLength(e->radius),
                                               doc()->page().formatLength(2 * e->radius)));
                    return;
                }
                if (e->isCurve()) {
                    m_host.setReadout(tr("Length %1").arg(doc()->page().formatLength(e->length())));
                    return;
                }
            }
        }
        const int n = sel.refs.size() + sel.constraints.size();
        m_host.setReadout(n > 0 ? tr("%1 selected").arg(n) : QString());
    }

    Mode m_mode = Mode::Idle;
    bool m_additive = false;
    QPointF m_startRaw, m_curRaw, m_curSnap;
    EntityRef m_dragRef;
    QVector<Entity> m_dragPreview;
    ConstraintId m_dimDragId = 0;
    QPointF m_dimStartOffset;
};

// --- Eraser & Freehand Sketch -------------------------------------------------

class EraserTool final : public Tool
{
public:
    using Tool::Tool;
    ~EraserTool() override { closeMacro(); }
    QString id() const override { return QStringLiteral("eraser"); }
    QString hint() const override { return tr("Eraser: touch or scrub across entities and dimensions to delete."); }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_down; }

    void press(const ToolEvent &ev) override
    {
        m_down = true;
        m_pos = ev.rawMm;
        m_hasPos = true;
        scrub();
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        m_pos = ev.rawMm;
        m_hasPos = true;
        if (m_down)
            scrub();
        m_host.updatePreview();
    }
    void release(const ToolEvent &) override
    {
        m_down = false;
        closeMacro();
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_down = false;
        m_hasPos = false;
        closeMacro();
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_hasPos)
            return;
        const double r = radius();
        scene.bands.append(QRectF(m_pos.x() - r, m_pos.y() - r, 2 * r, 2 * r));
    }

private:
    double radius() const { return std::max(0.8, 12.0 * m_host.mmPerPx()); }

    void openMacro()
    {
        if (!m_macro) {
            doc()->undoStack()->beginMacro(tr("Erase"));
            m_macro = true;
        }
    }
    void closeMacro()
    {
        if (m_macro) {
            doc()->undoStack()->endMacro();
            m_macro = false;
        }
    }
    void scrub()
    {
        if (const ConstraintId cid = dimensionAt(*doc(), m_pos, radius())) {
            openMacro();
            doc()->removeConstraints({cid});
        }
        for (int guard = 0; guard < 16; ++guard) {
            const EntityId id = doc()->hitTest(m_pos, radius());
            if (!id)
                break;
            openMacro();
            doc()->removeEntities({id});
        }
    }

    bool m_down = false;
    bool m_hasPos = false;
    bool m_macro = false;
    QPointF m_pos;
};

class SketchTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("sketch"); }
    QString hint() const override { return tr("Freehand ink: pressure-sensitive markup stroke on active layer."); }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_active; }

    void press(const ToolEvent &ev) override
    {
        if (!m_host.canEditActiveLayer())
            return;
        m_active = true;
        m_smoothed = ev.rawMm;
        m_stroke = Entity::makeStroke({ev.rawMm}, {float(ev.pressure)});
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_active)
            return;
        m_smoothed += (ev.rawMm - m_smoothed) * 0.65;
        if (geom::distance(m_stroke.pts.last(), m_smoothed) < 0.08)
            return;
        m_stroke.pts.append(m_smoothed);
        m_stroke.pressure.append(float(ev.pressure));
        m_host.updatePreview();
    }
    void release(const ToolEvent &ev) override
    {
        if (!m_active)
            return;
        if (geom::distance(m_stroke.pts.last(), ev.rawMm) >= 0.08) {
            m_stroke.pts.append(ev.rawMm);
            m_stroke.pressure.append(m_stroke.pressure.last());
        }
        m_active = false;
        doc()->addEntities({m_stroke}, tr("Sketch stroke"));
        m_stroke = Entity();
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_active = false;
        m_stroke = Entity();
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_active)
            scene.addEntity(m_stroke, m_host.previewWeightMm());
    }

private:
    bool m_active = false;
    Entity m_stroke;
    QPointF m_smoothed;
};

class PointTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("point"); }
    QString hint() const override { return tr("Point: tap to place a parametric reference point."); }
    void press(const ToolEvent &ev) override
    {
        if (!m_host.canEditActiveLayer())
            return;
        Entity pt = Entity::makePoint(ev.mm);
        pt.id = doc()->allocateEntityId();
        QVector<Constraint> cs;
        appendSnapConstraints(cs, *doc(), EntityRef{pt.id, 0}, ev);
        doc()->addEntities({pt}, tr("Add point"), cs);
    }
};

class TextTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("text"); }
    QString hint() const override { return tr("Note: tap where the text annotation should appear."); }
    void press(const ToolEvent &ev) override
    {
        if (m_host.canEditActiveLayer())
            m_host.requestText(ev.mm);
    }
};

// --- Parametric Line / Construction Line --------------------------------------

class LineTool final : public Tool
{
public:
    LineTool(ToolHost &host, bool construction) : Tool(host), m_construction(construction) {}
    QString id() const override { return m_construction ? QStringLiteral("construction") : QStringLiteral("line"); }
    QString hint() const override
    {
        return m_construction
                   ? tr("Construction line: drag or tap two points for dashed reference geometry.")
                   : tr("Line: drag or tap two points. Auto-snaps endpoints and H/V constraints.");
    }
    bool isBusy() const override { return m_started; }
    std::optional<QPointF> snapAnchor() const override
    {
        return m_started ? std::optional<QPointF>(m_startEv.mm) : std::nullopt;
    }

    void press(const ToolEvent &ev) override
    {
        if (!m_started) {
            if (!m_host.canEditActiveLayer())
                return;
            m_started = true;
            m_startEv = ev;
            m_endEv = ev;
            m_endPt = ev.mm;
            m_axis = 0;
        } else {
            m_endEv = ev;
            m_endPt = orthoAssist(m_host, m_startEv.mm, ev, &m_axis);
        }
        changed();
    }

    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_endEv = ev;
        m_endPt = orthoAssist(m_host, m_startEv.mm, ev, &m_axis);
        changed();
    }

    void hover(const ToolEvent &ev) override { move(ev); }

    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_endEv = ev;
        m_endPt = orthoAssist(m_host, m_startEv.mm, ev, &m_axis);
        // If user tapped without dragging, stay armed for the second tap!
        if (geom::distance(m_startEv.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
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
        Entity e = Entity::makeLine(m_startEv.mm, m_endPt);
        e.construction = m_construction;
        scene.addEntity(e, m_host.previewWeightMm());
        scene.addHandle(m_startEv.mm);
        scene.addHandle(m_endPt);
        if (geom::distance(m_startEv.mm, m_endPt) > 2.0 * m_host.mmPerPx()) {
            scene.addLabel(m_endPt + QPointF(0, -34.0 * m_host.mmPerPx()),
                           lengthAngleText(doc()->page(), m_startEv.mm, m_endPt));
        }
    }

private:
    void commit()
    {
        const double minLen = std::max(0.2, 2.5 * m_host.mmPerPx());
        if (geom::distance(m_startEv.mm, m_endPt) >= minLen) {
            Entity e = Entity::makeLine(m_startEv.mm, m_endPt);
            e.construction = m_construction;
            e.id = doc()->allocateEntityId();
            QVector<Constraint> cs;
            appendSnapConstraints(cs, *doc(), EntityRef{e.id, 0}, m_startEv);
            appendSnapConstraints(cs, *doc(), EntityRef{e.id, 1}, m_endEv);
            if (m_axis == 1)
                cs.append(makeConstraint(ConstraintType::Horizontal, {EntityRef{e.id, -1}}));
            else if (m_axis == 2)
                cs.append(makeConstraint(ConstraintType::Vertical, {EntityRef{e.id, -1}}));
            doc()->addEntities({e}, m_construction ? tr("Add construction line") : tr("Draw line"), cs);
        }
        m_started = false;
        changed();
    }

    void changed()
    {
        m_host.setReadout(m_started ? lengthAngleText(doc()->page(), m_startEv.mm, m_endPt) : QString());
        m_host.updatePreview();
    }

    bool m_construction = false;
    bool m_started = false;
    ToolEvent m_startEv, m_endEv;
    QPointF m_endPt;
    int m_axis = 0;
};

// --- Polyline -----------------------------------------------------------------

class PolylineTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("polyline"); }
    QString hint() const override
    {
        return m_pts.isEmpty()
                   ? tr("Polyline: tap vertices in order.")
                   : tr("Polyline: tap first vertex to close loop, or tap Done / double-tap to finish.");
    }
    bool isBusy() const override { return !m_pts.isEmpty(); }
    std::optional<QPointF> snapAnchor() const override
    {
        return m_pts.isEmpty() ? std::nullopt : std::optional<QPointF>(m_pts.last());
    }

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
        const QPointF p = m_pts.isEmpty() ? ev.mm : orthoAssist(m_host, m_pts.last(), ev);
        m_pts.append(p);
        m_cursor = p;
        m_dragging = true;
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_pts.isEmpty())
            return;
        if (m_dragging) {
            m_pts.last() = m_pts.size() > 1 ? orthoAssist(m_host, m_pts[m_pts.size() - 2], ev) : ev.mm;
            m_cursor = m_pts.last();
        } else {
            m_cursor = orthoAssist(m_host, m_pts.last(), ev);
        }
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &) override { m_dragging = false; }
    void doubleTap(const ToolEvent &) override { commit(false); }
    void finish() override { commit(false); }
    void cancel() override
    {
        m_pts.clear();
        m_dragging = false;
        changed();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_pts.isEmpty())
            return;
        scene.addPolyline(m_pts, false, m_host.previewWeightMm());
        if (!m_dragging && geom::distance(m_pts.last(), m_cursor) > 1e-3)
            scene.addLine(m_pts.last(), m_cursor, true);
        for (const QPointF &p : m_pts)
            scene.addHandle(p);
        const QPointF from = m_pts.size() > 1 && m_dragging ? m_pts[m_pts.size() - 2] : m_pts.last();
        const QPointF to = m_dragging ? m_pts.last() : m_cursor;
        if (geom::distance(from, to) > 2.0 * m_host.mmPerPx())
            scene.addLabel(to + QPointF(0, -34.0 * m_host.mmPerPx()), lengthAngleText(doc()->page(), from, to));
    }

private:
    void commit(bool closed)
    {
        if (m_pts.size() >= 2) {
            Entity e = Entity::makePolyline(m_pts, closed);
            doc()->addEntities({e}, closed ? tr("Draw closed polyline") : tr("Draw polyline"));
        }
        m_pts.clear();
        m_dragging = false;
        changed();
    }
    void changed()
    {
        if (m_pts.isEmpty()) {
            m_host.setReadout(QString());
        } else {
            const Entity tmp = Entity::makePolyline(m_pts, false);
            m_host.setReadout(tr("%1 pts   %2").arg(m_pts.size()).arg(doc()->page().formatLength(tmp.length())));
        }
        m_host.updatePreview();
    }

    QVector<QPointF> m_pts;
    QPointF m_cursor;
    bool m_dragging = false;
};

// --- Parametric Rectangle (corner & center) -----------------------------------

class RectTool final : public Tool
{
public:
    RectTool(ToolHost &host, bool fromCenter) : Tool(host), m_fromCenter(fromCenter) {}
    QString id() const override { return m_fromCenter ? QStringLiteral("rectCenter") : QStringLiteral("rect"); }
    QString hint() const override
    {
        return m_fromCenter ? tr("Center rectangle: drag from center to corner. Creates 4 constrained lines.")
                            : tr("Corner rectangle: drag corner to corner. Creates 4 constrained lines.");
    }
    bool isBusy() const override { return m_started; }

    void press(const ToolEvent &ev) override
    {
        if (!m_started) {
            if (!m_host.canEditActiveLayer())
                return;
            m_started = true;
            m_a = ev;
            m_b = ev.mm;
        } else {
            m_b = constrain(ev);
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = constrain(ev);
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_b = constrain(ev);
        if (geom::distance(m_a.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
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
        const QRectF r = rect();
        const QVector<QPointF> pts = {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
        scene.addPolyline(pts, true, m_host.previewWeightMm());
        scene.addHandle(m_a.mm);
        scene.addHandle(m_b);
        if (m_fromCenter) {
            scene.addLine(r.topLeft(), r.bottomRight(), true, 1.0);
            scene.addLine(r.topRight(), r.bottomLeft(), true, 1.0);
        }
        scene.addLabel(m_b + QPointF(0, -34.0 * m_host.mmPerPx()), readout());
    }

private:
    QPointF constrain(const ToolEvent &ev) const
    {
        if (ev.snap == SnapKind::None && (ev.modifiers & Qt::ShiftModifier)) {
            const QPointF d = ev.mm - m_a.mm;
            const double s = std::max(std::abs(d.x()), std::abs(d.y()));
            return m_a.mm + QPointF(d.x() < 0 ? -s : s, d.y() < 0 ? -s : s);
        }
        return ev.mm;
    }
    QRectF rect() const
    {
        if (!m_fromCenter)
            return QRectF(m_a.mm, m_b).normalized();
        const QPointF d(std::abs(m_b.x() - m_a.mm.x()), std::abs(m_b.y() - m_a.mm.y()));
        return QRectF(m_a.mm - d, m_a.mm + d);
    }
    QString readout() const
    {
        const QRectF r = rect();
        return QStringLiteral("%1 \u00D7 %2")
            .arg(doc()->page().formatLength(r.width()), doc()->page().formatLength(r.height()));
    }
    void commit()
    {
        const QRectF r = rect();
        const double minS = std::max(0.3, 3.0 * m_host.mmPerPx());
        if (r.width() >= minS && r.height() >= minS) {
            Entity top = Entity::makeLine(r.topLeft(), r.topRight());
            Entity right = Entity::makeLine(r.topRight(), r.bottomRight());
            Entity bottom = Entity::makeLine(r.bottomRight(), r.bottomLeft());
            Entity left = Entity::makeLine(r.bottomLeft(), r.topLeft());
            top.id = doc()->allocateEntityId();
            right.id = doc()->allocateEntityId();
            bottom.id = doc()->allocateEntityId();
            left.id = doc()->allocateEntityId();
            QVector<Constraint> cs = {
                makeConstraint(ConstraintType::Coincident, {{top.id, 1}, {right.id, 0}}),
                makeConstraint(ConstraintType::Coincident, {{right.id, 1}, {bottom.id, 0}}),
                makeConstraint(ConstraintType::Coincident, {{bottom.id, 1}, {left.id, 0}}),
                makeConstraint(ConstraintType::Coincident, {{left.id, 1}, {top.id, 0}}),
                makeConstraint(ConstraintType::Horizontal, {{top.id, -1}}),
                makeConstraint(ConstraintType::Horizontal, {{bottom.id, -1}}),
                makeConstraint(ConstraintType::Vertical, {{right.id, -1}}),
                makeConstraint(ConstraintType::Vertical, {{left.id, -1}}),
            };
            QVector<Entity> ents = {top, right, bottom, left};
            if (m_fromCenter) {
                Entity centerPt = Entity::makePoint(m_a.mm);
                centerPt.construction = true;
                centerPt.id = doc()->allocateEntityId();
                appendSnapConstraints(cs, *doc(), EntityRef{centerPt.id, 0}, m_a);
                ents.append(centerPt);
            }
            doc()->addEntities(ents, tr("Draw rectangle"), cs);
        }
        m_started = false;
        changed();
    }
    void changed()
    {
        m_host.setReadout(m_started ? readout() : QString());
        m_host.updatePreview();
    }

    bool m_fromCenter = false;
    bool m_started = false;
    ToolEvent m_a;
    QPointF m_b;
};

// --- Circle & Arcs ------------------------------------------------------------

class CircleTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("circle"); }
    QString hint() const override { return tr("Circle: drag from center to set radius."); }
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
            m_rim = ev.mm;
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_rim = ev.mm;
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_started)
            return;
        m_rim = ev.mm;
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
        const double r = geom::distance(m_center.mm, m_rim);
        if (r > 1e-3)
            scene.addEntity(Entity::makeCircle(m_center.mm, r), m_host.previewWeightMm());
        scene.addLine(m_center.mm, m_rim, true);
        scene.addHandle(m_center.mm);
        scene.addHandle(m_rim);
        if (r > 2.0 * m_host.mmPerPx())
            scene.addLabel(m_rim + QPointF(0, -34.0 * m_host.mmPerPx()), readout());
    }

private:
    QString readout() const
    {
        const double r = geom::distance(m_center.mm, m_rim);
        return QStringLiteral("R %1   \u00D8 %2")
            .arg(doc()->page().formatLength(r), doc()->page().formatLength(2 * r));
    }
    void commit()
    {
        const double r = geom::distance(m_center.mm, m_rim);
        if (r >= std::max(0.2, 2.5 * m_host.mmPerPx())) {
            Entity c = Entity::makeCircle(m_center.mm, r);
            c.id = doc()->allocateEntityId();
            QVector<Constraint> cs;
            appendSnapConstraints(cs, *doc(), EntityRef{c.id, 0}, m_center);
            doc()->addEntities({c}, tr("Draw circle"), cs);
        }
        m_started = false;
        changed();
    }
    void changed()
    {
        m_host.setReadout(m_started ? readout() : QString());
        m_host.updatePreview();
    }

    bool m_started = false;
    ToolEvent m_center;
    QPointF m_rim;
};

class Arc3Tool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("arc3"); }
    QString hint() const override
    {
        return m_phase == Phase::Bulge ? tr("3-Point Arc: touch/drag to set the arc bulge.")
                                       : tr("3-Point Arc: drag or tap start and end points.");
    }
    bool isBusy() const override { return m_phase != Phase::Idle; }

    void press(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Idle) {
            if (!m_host.canEditActiveLayer())
                return;
            m_a = m_b = ev;
            m_phase = Phase::Chord;
        } else if (m_phase == Phase::Chord) {
            m_b = ev;
        } else {
            m_mid = ev.mm;
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Chord)
            m_b = ev;
        else if (m_phase == Phase::Bulge)
            m_mid = ev.mm;
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Chord) {
            m_b = ev;
            if (geom::distance(m_a.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
                return;
            const QPointF d = m_b.mm - m_a.mm;
            m_mid = (m_a.mm + m_b.mm) / 2.0 + QPointF(d.y(), -d.x()) * 0.25;
            m_phase = Phase::Bulge;
        } else if (m_phase == Phase::Bulge) {
            m_mid = ev.mm;
            commit();
        }
        changed();
    }
    void finish() override
    {
        if (m_phase == Phase::Bulge)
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
        scene.addLine(m_a.mm, m_b.mm, true);
        scene.addHandle(m_a.mm);
        scene.addHandle(m_b.mm);
        if (m_phase == Phase::Bulge) {
            Entity arc;
            if (Entity::makeArcThrough(m_a.mm, m_mid, m_b.mm, &arc)) {
                scene.addEntity(arc, m_host.previewWeightMm());
                scene.addLabel(m_mid + QPointF(0, -34.0 * m_host.mmPerPx()),
                               QStringLiteral("R %1").arg(doc()->page().formatLength(arc.radius)));
            }
            scene.addHandle(m_mid);
        }
    }

private:
    enum class Phase { Idle, Chord, Bulge };
    void commit()
    {
        Entity arc;
        if (Entity::makeArcThrough(m_a.mm, m_mid, m_b.mm, &arc)) {
            arc.id = doc()->allocateEntityId();
            QVector<Constraint> cs;
            appendSnapConstraints(cs, *doc(), EntityRef{arc.id, 1}, m_a);
            appendSnapConstraints(cs, *doc(), EntityRef{arc.id, 2}, m_b);
            doc()->addEntities({arc}, tr("Draw arc"), cs);
        }
        m_phase = Phase::Idle;
    }
    void changed()
    {
        if (m_phase == Phase::Idle) {
            m_host.setReadout(QString());
        } else if (m_phase == Phase::Chord) {
            m_host.setReadout(lengthAngleText(doc()->page(), m_a.mm, m_b.mm));
        } else {
            Entity arc;
            if (Entity::makeArcThrough(m_a.mm, m_mid, m_b.mm, &arc))
                m_host.setReadout(QStringLiteral("R %1   L %2")
                                      .arg(doc()->page().formatLength(arc.radius),
                                           doc()->page().formatLength(arc.length())));
        }
        m_host.updatePreview();
    }

    Phase m_phase = Phase::Idle;
    ToolEvent m_a, m_b;
    QPointF m_mid;
};

class ArcCenterTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("arcCenter"); }
    QString hint() const override
    {
        if (m_phase == Phase::Sweep)
            return tr("Center Arc: drag around center to sweep the arc angle.");
        return tr("Center Arc: drag from center to arc start point.");
    }
    bool isBusy() const override { return m_phase != Phase::Idle; }

    void press(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Idle) {
            if (!m_host.canEditActiveLayer())
                return;
            m_center = ev;
            m_start = ev;
            m_phase = Phase::Radius;
        } else if (m_phase == Phase::Radius) {
            m_start = ev;
        } else {
            updateSweep(ev.mm);
        }
        changed();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Radius)
            m_start = ev;
        else if (m_phase == Phase::Sweep)
            updateSweep(ev.mm);
        changed();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (m_phase == Phase::Radius) {
            m_start = ev;
            if (geom::distance(m_center.rawMm, ev.rawMm) < 3.0 * m_host.mmPerPx())
                return;
            m_end = ev.mm;
            m_clockwise = true;
            m_lastAngle = geom::angleDeg(m_center.mm, m_start.mm);
            m_accumDeg = 0.0;
            m_phase = Phase::Sweep;
        } else if (m_phase == Phase::Sweep) {
            updateSweep(ev.mm);
            commit();
        }
        changed();
    }
    void finish() override
    {
        if (m_phase == Phase::Sweep)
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
        scene.addHandle(m_center.mm);
        scene.addHandle(m_start.mm);
        scene.addLine(m_center.mm, m_start.mm, true);
        if (m_phase == Phase::Sweep) {
            Entity arc;
            if (Entity::makeArcCenter(m_center.mm, m_start.mm, m_end, m_clockwise, &arc)) {
                scene.addEntity(arc, m_host.previewWeightMm());
                scene.addLine(m_center.mm, arc.handlePos(2), true);
                scene.addHandle(arc.handlePos(2));
                scene.addLabel(arc.handlePos(2) + QPointF(0, -34.0 * m_host.mmPerPx()),
                               QStringLiteral("R %1   %2\u00B0")
                                   .arg(doc()->page().formatLength(arc.radius))
                                   .arg(std::abs(arc.spanDeg), 0, 'f', 1));
            }
        }
    }

private:
    enum class Phase { Idle, Radius, Sweep };

    void updateSweep(QPointF p)
    {
        m_end = p;
        const double a = geom::angleDeg(m_center.mm, p);
        double delta = a - m_lastAngle;
        while (delta > 180.0)
            delta -= 360.0;
        while (delta < -180.0)
            delta += 360.0;
        m_accumDeg += delta;
        m_lastAngle = a;
        m_clockwise = m_accumDeg >= 0.0;
    }

    void commit()
    {
        Entity arc;
        if (Entity::makeArcCenter(m_center.mm, m_start.mm, m_end, m_clockwise, &arc)) {
            arc.id = doc()->allocateEntityId();
            QVector<Constraint> cs;
            appendSnapConstraints(cs, *doc(), EntityRef{arc.id, 0}, m_center);
            doc()->addEntities({arc}, tr("Draw center arc"), cs);
        }
        m_phase = Phase::Idle;
    }

    void changed()
    {
        if (m_phase == Phase::Idle) {
            m_host.setReadout(QString());
        } else {
            const double r = geom::distance(m_center.mm, m_start.mm);
            m_host.setReadout(QStringLiteral("R %1").arg(doc()->page().formatLength(r)));
        }
        m_host.updatePreview();
    }

    Phase m_phase = Phase::Idle;
    ToolEvent m_center, m_start;
    QPointF m_end;
    bool m_clockwise = true;
    double m_lastAngle = 0.0;
    double m_accumDeg = 0.0;
};

// --- Parametric Driving Dimension Tool ----------------------------------------

class DimensionTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("dimension"); }
    QString hint() const override
    {
        if (m_hasFirst)
            return tr("Dimension: tap a second line/point (angle or distance) or tap empty space to place.");
        return tr("Dimension: tap a line (length), circle/arc (radius/diameter), two lines (angle), or two points.");
    }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_hasFirst; }

    void press(const ToolEvent &ev) override
    {
        const double px = m_host.mmPerPx();
        if (!m_hasFirst) {
            // Tapping an existing dimension edits its value directly.
            if (const ConstraintId cid = dimensionAt(*doc(), ev.rawMm, 12.0 * px)) {
                m_host.requestDimensionValue(cid);
                return;
            }
            const EntityRef h = hitHandle(*doc(), ev.rawMm, 13.0 * px);
            if (h.entity != 0) {
                m_first = h;
                m_hasFirst = true;
                m_cursor = ev.rawMm;
                m_host.updatePreview();
                return;
            }
            if (const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * px)) {
                const Entity *e = doc()->entity(id);
                if (!e)
                    return;
                if (e->type == EntityType::Circle || e->type == EntityType::Arc) {
                    const bool useDia = m_host.toolParam(QStringLiteral("diameter")) > 0.5;
                    createAndEdit(useDia ? ConstraintType::Diameter : ConstraintType::Radius, {EntityRef{id, -1}},
                                  QPointF());
                    return;
                }
                if (e->type == EntityType::Line) {
                    m_first = {id, -1};
                    m_hasFirst = true;
                    m_cursor = ev.rawMm;
                    m_host.updatePreview();
                }
            }
            return;
        }

        // Second pick!
        const EntityRef h2 = hitHandle(*doc(), ev.rawMm, 13.0 * px);
        const EntityId id2 = doc()->hitTest(ev.rawMm, 10.0 * px);
        if (m_first.isPoint()) {
            if (h2.entity != 0 && h2 != m_first) {
                createAndEdit(ConstraintType::Distance, {m_first, h2}, QPointF());
            } else if (id2 != 0 && doc()->entity(id2)->type == EntityType::Line) {
                createAndEdit(ConstraintType::PointLineDistance, {m_first, EntityRef{id2, -1}}, QPointF());
            } else {
                m_host.showMessage(tr("Pick a second point or a line to dimension"));
            }
            m_hasFirst = false;
            m_host.updatePreview();
            return;
        }

        // m_first is a Line: picking another Line creates an Angle; clicking
        // elsewhere places a Length dimension on the first line!
        if (id2 != 0 && id2 != m_first.entity && doc()->entity(id2)->type == EntityType::Line) {
            createAndEdit(ConstraintType::Angle, {m_first, EntityRef{id2, -1}}, QPointF());
        } else {
            const Entity *line = doc()->entity(m_first.entity);
            QPointF offset;
            if (line && line->pts.size() >= 2) {
                const QPointF mid = (line->pts[0] + line->pts[1]) / 2.0;
                offset = ev.rawMm - mid;
            }
            createAndEdit(ConstraintType::Length, {m_first}, offset);
        }
        m_hasFirst = false;
        m_host.updatePreview();
    }

    void move(const ToolEvent &ev) override
    {
        if (m_hasFirst) {
            m_cursor = ev.rawMm;
            m_host.updatePreview();
        }
    }
    void hover(const ToolEvent &ev) override { move(ev); }

    void cancel() override
    {
        m_hasFirst = false;
        m_host.updatePreview();
    }

    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_hasFirst)
            return;
        const Entity *e = doc()->entity(m_first.entity);
        if (!e)
            return;
        const QPointF anchor = m_first.isPoint() ? e->handlePos(m_first.handle)
                                                 : (e->pts.first() + e->pts.last()) / 2.0;
        scene.addHandle(anchor);
        scene.addLine(anchor, m_cursor, true);
    }

private:
    void createAndEdit(ConstraintType type, const QVector<EntityRef> &refs, QPointF labelOffset)
    {
        const auto cur = measureConstraint(type, refs, doc()->lookup());
        if (!cur) {
            m_host.showMessage(tr("Cannot apply that dimension here"));
            return;
        }
        Constraint c;
        c.type = type;
        c.refs = refs;
        c.value = *cur;
        c.labelOffsetMm = labelOffset;
        if (const ConstraintId cid = doc()->addConstraint(c, tr("Add dimension")))
            m_host.requestDimensionValue(cid);
    }

    bool m_hasFirst = false;
    EntityRef m_first;
    QPointF m_cursor;
};

} // namespace

std::unique_ptr<Tool> makeSelectTool(ToolHost &host) { return std::make_unique<SelectTool>(host); }
std::unique_ptr<Tool> makeEraserTool(ToolHost &host) { return std::make_unique<EraserTool>(host); }
std::unique_ptr<Tool> makeSketchTool(ToolHost &host) { return std::make_unique<SketchTool>(host); }
std::unique_ptr<Tool> makePointTool(ToolHost &host) { return std::make_unique<PointTool>(host); }
std::unique_ptr<Tool> makeTextTool(ToolHost &host) { return std::make_unique<TextTool>(host); }
std::unique_ptr<Tool> makeLineTool(ToolHost &host, bool construction)
{
    return std::make_unique<LineTool>(host, construction);
}
std::unique_ptr<Tool> makePolylineTool(ToolHost &host) { return std::make_unique<PolylineTool>(host); }
std::unique_ptr<Tool> makeRectTool(ToolHost &host, bool fromCenter)
{
    return std::make_unique<RectTool>(host, fromCenter);
}
std::unique_ptr<Tool> makeCircleTool(ToolHost &host) { return std::make_unique<CircleTool>(host); }
std::unique_ptr<Tool> makeArc3Tool(ToolHost &host) { return std::make_unique<Arc3Tool>(host); }
std::unique_ptr<Tool> makeArcCenterTool(ToolHost &host) { return std::make_unique<ArcCenterTool>(host); }
std::unique_ptr<Tool> makeDimensionTool(ToolHost &host) { return std::make_unique<DimensionTool>(host); }

} // namespace fab::ui
