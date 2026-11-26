// CAD modification tools: trim, extend, offset, fillet, mirror, patterns.
#include "tool.h"

#include "document.h"
#include "geometry.h"
#include "modify.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace fab::ui {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::ui", s);
}

class TrimTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("trim"); }
    QString hint() const override
    {
        return tr("Trim: tap the curve segment you want cut away between intersections.");
    }
    bool wantsSnapping() const override { return false; }

    void press(const ToolEvent &ev) override
    {
        const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx());
        if (!id)
            return;
        const EditResult r = modify::trim(*doc(), id, ev.rawMm);
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Trim"));
    }
};

class ExtendTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("extend"); }
    QString hint() const override
    {
        return tr("Extend: tap near the end of a line or arc to extend it to the next boundary.");
    }
    bool wantsSnapping() const override { return false; }

    void press(const ToolEvent &ev) override
    {
        const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx());
        if (!id)
            return;
        const EditResult r = modify::extend(*doc(), id, ev.rawMm);
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Extend"));
    }
};

class OffsetTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("offset"); }
    QString hint() const override
    {
        return m_target ? tr("Offset: now tap on the side where the offset copy should go.")
                        : tr("Offset: tap a line, polyline, circle or arc (set distance in top bar).");
    }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_target != 0; }

    void press(const ToolEvent &ev) override
    {
        if (!m_target) {
            m_target = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx());
            m_side = ev.rawMm;
            m_host.updatePreview();
            return;
        }
        const double d = std::max(0.05, m_host.toolParam(QStringLiteral("offsetMm")));
        const EditResult r = modify::offset(*doc(), m_target, d, ev.rawMm);
        m_target = 0;
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Offset"));
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (m_target) {
            m_side = ev.rawMm;
            m_host.updatePreview();
        }
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void cancel() override
    {
        m_target = 0;
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_target)
            return;
        const double d = std::max(0.05, m_host.toolParam(QStringLiteral("offsetMm")));
        const EditResult r = modify::offset(*doc(), m_target, d, m_side);
        for (const PlacedEntity &p : r.added)
            scene.addEntity(p.entity, m_host.previewWeightMm());
    }

private:
    EntityId m_target = 0;
    QPointF m_side;
};

class FilletTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("fillet"); }
    QString hint() const override
    {
        return m_first ? tr("Fillet: tap the second intersecting line (set radius in top bar).")
                       : tr("Fillet: tap the first line near the corner you want rounded.");
    }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_first != 0; }

    void press(const ToolEvent &ev) override
    {
        const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx());
        const Entity *e = id ? doc()->entity(id) : nullptr;
        if (!e || e->type != EntityType::Line) {
            if (id)
                m_host.showMessage(tr("Fillet requires two lines"));
            return;
        }
        if (!m_first) {
            m_first = id;
            m_pickA = ev.rawMm;
            m_host.updatePreview();
            return;
        }
        if (id == m_first)
            return;
        const double r = std::max(0.05, m_host.toolParam(QStringLiteral("filletRadiusMm")));
        const EditResult res = modify::fillet(*doc(), m_first, id, r, m_pickA, ev.rawMm);
        m_first = 0;
        if (!res.error.isEmpty())
            m_host.showMessage(res.error);
        else
            doc()->applyEdit(res, tr("Fillet"));
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_first = 0;
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_first)
            scene.addHandle(m_pickA);
    }

private:
    EntityId m_first = 0;
    QPointF m_pickA;
};

// Base helper for tools that operate on a set of source entities (either
// pre-selected in Select, or picked on first tap).
class SelectionOpTool : public Tool
{
public:
    using Tool::Tool;
protected:
    QVector<EntityId> targets() const
    {
        QSet<EntityId> s = m_host.selection().entityIds();
        for (EntityId id : m_picked)
            s.insert(id);
        return QVector<EntityId>(s.cbegin(), s.cend());
    }
    bool ensureTargetsOrPick(QPointF rawMm)
    {
        if (!targets().isEmpty())
            return true;
        if (const EntityId id = doc()->hitTest(rawMm, 10.0 * m_host.mmPerPx())) {
            m_picked.append(id);
            Selection sel;
            sel.refs.append({id, -1});
            m_host.setSelection(sel);
        } else {
            m_host.showMessage(tr("Tap an entity first (or select several with Select)"));
        }
        return false;
    }
    QVector<EntityId> m_picked;
};

class MirrorTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("mirror"); }
    QString hint() const override
    {
        return targets().isEmpty() ? tr("Mirror: tap an entity to mirror (or pre-select in Select).")
                                   : tr("Mirror: drag the mirror axis line.");
    }
    bool isBusy() const override { return m_axisStarted; }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        if (!m_axisStarted) {
            m_axisStarted = true;
            m_a = m_b = ev.mm;
        } else {
            m_b = orthoAssist(m_host, m_a, ev);
        }
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_axisStarted)
            return;
        m_b = orthoAssist(m_host, m_a, ev);
        m_host.updatePreview();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void release(const ToolEvent &ev) override
    {
        if (!m_axisStarted)
            return;
        m_b = orthoAssist(m_host, m_a, ev);
        if (geom::distance(m_a, m_b) < 3.0 * m_host.mmPerPx())
            return;
        const EditResult r = modify::mirror(*doc(), targets(), m_a, m_b);
        m_axisStarted = false;
        m_picked.clear();
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Mirror"));
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_axisStarted = false;
        m_picked.clear();
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_axisStarted)
            return;
        scene.addLine(m_a, m_b, true);
        scene.addHandle(m_a);
        scene.addHandle(m_b);
        if (geom::distance(m_a, m_b) > 1.0 * m_host.mmPerPx()) {
            const EditResult r = modify::mirror(*doc(), targets(), m_a, m_b);
            for (const PlacedEntity &p : r.added)
                scene.addEntity(p.entity, m_host.previewWeightMm());
        }
    }

private:
    bool m_axisStarted = false;
    QPointF m_a, m_b;
};

class LinearPatternTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("linearPattern"); }
    QString hint() const override
    {
        return targets().isEmpty() ? tr("Linear Pattern: tap an entity (or pre-select in Select).")
                                   : tr("Linear Pattern: drag to set direction and step spacing.");
    }
    bool isBusy() const override { return m_dragging; }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        m_dragging = true;
        m_a = m_b = ev.mm;
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_dragging)
            return;
        m_b = orthoAssist(m_host, m_a, ev);
        m_host.setReadout(tr("%1\u00D7   step %2").arg(count()).arg(lengthAngleText(doc()->page(), m_a, m_b)));
        m_host.updatePreview();
    }
    void release(const ToolEvent &ev) override
    {
        if (!m_dragging)
            return;
        m_b = orthoAssist(m_host, m_a, ev);
        m_dragging = false;
        if (geom::distance(m_a, m_b) >= 1.0 * m_host.mmPerPx()) {
            const EditResult r = modify::linearPattern(*doc(), targets(), m_b - m_a, count());
            if (!r.error.isEmpty())
                m_host.showMessage(r.error);
            else
                doc()->applyEdit(r, tr("Linear pattern"));
        }
        m_picked.clear();
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_dragging = false;
        m_picked.clear();
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_dragging)
            return;
        scene.addLine(m_a, m_b, true);
        scene.addHandle(m_a);
        scene.addHandle(m_b);
        if (geom::distance(m_a, m_b) >= 1.0 * m_host.mmPerPx()) {
            const EditResult r = modify::linearPattern(*doc(), targets(), m_b - m_a, count());
            for (const PlacedEntity &p : r.added)
                scene.addEntity(p.entity, m_host.previewWeightMm());
        }
    }

private:
    int count() const { return std::clamp(int(std::round(m_host.toolParam(QStringLiteral("patternCount")))), 2, 64); }
    bool m_dragging = false;
    QPointF m_a, m_b;
};

class CircularPatternTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("circularPattern"); }
    QString hint() const override
    {
        return targets().isEmpty() ? tr("Circular Pattern: tap an entity (or pre-select in Select).")
                                   : tr("Circular Pattern: tap the center of rotation.");
    }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        const int n = std::clamp(int(std::round(m_host.toolParam(QStringLiteral("patternCount")))), 2, 64);
        const double sweep = m_host.toolParam(QStringLiteral("patternAngleDeg"));
        const EditResult r = modify::circularPattern(*doc(), targets(), ev.mm, n, sweep > 0.1 ? sweep : 360.0);
        m_picked.clear();
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Circular pattern"));
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_picked.clear();
        m_host.updatePreview();
    }
};

class SplitTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("split"); }
    QString hint() const override
    {
        return tr("Split / Break: tap any curve (snaps to intersections/midpoints) to split it there.");
    }

    void press(const ToolEvent &ev) override
    {
        const EntityId id = doc()->hitTest(ev.mm, 12.0 * m_host.mmPerPx());
        const EntityId target = id ? id : doc()->hitTest(ev.rawMm, 12.0 * m_host.mmPerPx());
        if (!target)
            return;
        const EditResult r = modify::split(*doc(), target, ev.mm);
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Split curve"));
    }
};

class JoinTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("join"); }
    QString hint() const override
    {
        return tr("Join / Weld: tap connected curves (or pre-select in Select), then tap Done to weld into a loop.");
    }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return targets().size() >= 2; }

    void press(const ToolEvent &ev) override
    {
        if (const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx())) {
            Selection sel = m_host.selection();
            sel.toggle({id, -1});
            m_host.setSelection(sel);
            m_host.setReadout(tr("%1 curves queued to weld").arg(sel.entityIds().size()));
        }
    }
    void finish() override
    {
        const QVector<EntityId> ids = targets();
        const EditResult r = modify::join(*doc(), ids, 0.15);
        m_picked.clear();
        m_host.setSelection({});
        m_host.setReadout(QString());
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else {
            doc()->applyEdit(r, tr("Join curves"));
            m_host.showMessage(tr("Welded %1 curves into %2 polyline(s)").arg(r.removed.size()).arg(r.added.size()));
        }
    }
    void cancel() override
    {
        m_picked.clear();
        m_host.setReadout(QString());
    }
};

class ChamferTool final : public Tool
{
public:
    using Tool::Tool;
    QString id() const override { return QStringLiteral("chamfer"); }
    QString hint() const override
    {
        return m_first ? tr("Chamfer: tap the second intersecting line (set distance D in top bar).")
                       : tr("Chamfer: tap the first line near the corner you want beveled.");
    }
    bool wantsSnapping() const override { return false; }
    bool isBusy() const override { return m_first != 0; }

    void press(const ToolEvent &ev) override
    {
        const EntityId id = doc()->hitTest(ev.rawMm, 10.0 * m_host.mmPerPx());
        const Entity *e = id ? doc()->entity(id) : nullptr;
        if (!e || e->type != EntityType::Line) {
            if (id)
                m_host.showMessage(tr("Chamfer requires two lines"));
            return;
        }
        if (!m_first) {
            m_first = id;
            m_pickA = ev.rawMm;
            m_host.updatePreview();
            return;
        }
        if (id == m_first)
            return;
        const double d = std::max(0.05, m_host.toolParam(QStringLiteral("chamferDistMm")));
        const EditResult res = modify::chamfer(*doc(), m_first, id, d, d, m_pickA, ev.rawMm);
        m_first = 0;
        if (!res.error.isEmpty())
            m_host.showMessage(res.error);
        else
            doc()->applyEdit(res, tr("Chamfer"));
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_first = 0;
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (m_first)
            scene.addHandle(m_pickA);
    }

private:
    EntityId m_first = 0;
    QPointF m_pickA;
};

class RotateTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("rotate"); }
    QString hint() const override
    {
        if (targets().isEmpty())
            return tr("Rotate: tap an entity (or pre-select in Select).");
        if (!m_hasPivot)
            return tr("Rotate: tap the pivot point (or drag around pivot; tap Done for exact keypad angle).");
        return tr("Rotate: drag handle to rotate interactively, or tap Done to apply top-bar angle.");
    }
    bool isBusy() const override { return m_hasPivot; }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        if (!m_hasPivot) {
            m_hasPivot = true;
            m_pivot = ev.mm;
            m_ref = ev.mm;
            m_cur = ev.mm;
            m_dragging = false;
        } else {
            m_ref = ev.mm;
            m_cur = ev.mm;
            m_dragging = true;
            if (!keepCopy())
                m_host.setHidden(QSet<EntityId>(targets().cbegin(), targets().cend()));
        }
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_hasPivot || !m_dragging)
            return;
        m_cur = orthoAssist(m_host, m_pivot, ev);
        m_host.setReadout(QStringLiteral("\u2220 %1\u00B0").arg(-sweepDeg(), 0, 'f', 1));
        m_host.updatePreview();
    }
    void release(const ToolEvent &ev) override
    {
        if (!m_hasPivot || !m_dragging)
            return;
        m_cur = orthoAssist(m_host, m_pivot, ev);
        m_dragging = false;
        m_host.setHidden({});
        const double deg = sweepDeg();
        if (std::abs(deg) > 0.05) {
            const EditResult r = modify::rotate(*doc(), targets(), m_pivot, deg, keepCopy());
            if (!r.error.isEmpty())
                m_host.showMessage(r.error);
            else
                doc()->applyEdit(r, tr("Rotate"));
            m_hasPivot = false;
            m_picked.clear();
        }
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void finish() override
    {
        if (!m_hasPivot || targets().isEmpty())
            return;
        m_host.setHidden({});
        // Positive user display angle is CCW -> negative screen y-down angle
        const double deg = -m_host.toolParam(QStringLiteral("rotateAngleDeg"));
        const EditResult r = modify::rotate(*doc(), targets(), m_pivot, deg, keepCopy());
        m_hasPivot = false;
        m_dragging = false;
        m_picked.clear();
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Rotate"));
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_host.setHidden({});
        m_hasPivot = false;
        m_dragging = false;
        m_picked.clear();
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_hasPivot)
            return;
        scene.addHandle(m_pivot);
        if (m_dragging && geom::distance(m_pivot, m_ref) > 2.0 * m_host.mmPerPx()) {
            scene.addLine(m_pivot, m_ref, true);
            scene.addLine(m_pivot, m_cur, false);
            const EditResult r = modify::rotate(*doc(), targets(), m_pivot, sweepDeg(), true);
            for (const PlacedEntity &p : r.added)
                scene.addEntity(p.entity, m_host.previewWeightMm());
        }
    }

private:
    bool keepCopy() const { return m_host.toolParam(QStringLiteral("transformCopy")) > 0.5; }
    double sweepDeg() const
    {
        if (geom::distance(m_pivot, m_ref) < 1e-3 || geom::distance(m_pivot, m_cur) < 1e-3)
            return 0.0;
        double d = geom::angleDeg(m_pivot, m_cur) - geom::angleDeg(m_pivot, m_ref);
        while (d > 180.0) d -= 360.0;
        while (d < -180.0) d += 360.0;
        return d;
    }

    bool m_hasPivot = false;
    bool m_dragging = false;
    QPointF m_pivot, m_ref, m_cur;
};

class ScaleTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("scale"); }
    QString hint() const override
    {
        if (targets().isEmpty())
            return tr("Scale: tap an entity (or pre-select in Select).");
        if (!m_hasBase)
            return tr("Scale: tap base point (then drag to scale, or tap Done to apply top-bar factor).");
        return tr("Scale: drag away/towards base point, or tap Done for exact factor.");
    }
    bool isBusy() const override { return m_hasBase; }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        if (!m_hasBase) {
            m_hasBase = true;
            m_base = ev.mm;
            m_refDist = 0.0;
            m_curDist = 0.0;
            m_dragging = false;
        } else {
            m_refDist = std::max(1.0, geom::distance(m_base, ev.mm));
            m_curDist = m_refDist;
            m_dragging = true;
            if (!keepCopy())
                m_host.setHidden(QSet<EntityId>(targets().cbegin(), targets().cend()));
        }
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_hasBase || !m_dragging)
            return;
        m_curDist = std::max(0.1, geom::distance(m_base, ev.mm));
        m_host.setReadout(QStringLiteral("\u00D7 %1").arg(factor(), 0, 'f', 3));
        m_host.updatePreview();
    }
    void release(const ToolEvent &) override
    {
        if (!m_hasBase || !m_dragging)
            return;
        m_dragging = false;
        m_host.setHidden({});
        if (std::abs(factor() - 1.0) > 1e-3) {
            const EditResult r = modify::scale(*doc(), targets(), m_base, factor(), keepCopy());
            if (!r.error.isEmpty())
                m_host.showMessage(r.error);
            else
                doc()->applyEdit(r, tr("Scale"));
            m_hasBase = false;
            m_picked.clear();
        }
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void finish() override
    {
        if (!m_hasBase || targets().isEmpty())
            return;
        m_host.setHidden({});
        const double f = std::max(0.001, m_host.toolParam(QStringLiteral("scaleFactor")));
        const EditResult r = modify::scale(*doc(), targets(), m_base, f, keepCopy());
        m_hasBase = false;
        m_dragging = false;
        m_picked.clear();
        if (!r.error.isEmpty())
            m_host.showMessage(r.error);
        else
            doc()->applyEdit(r, tr("Scale"));
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void cancel() override
    {
        m_host.setHidden({});
        m_hasBase = false;
        m_dragging = false;
        m_picked.clear();
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_hasBase)
            return;
        scene.addHandle(m_base);
        if (m_dragging) {
            const EditResult r = modify::scale(*doc(), targets(), m_base, factor(), true);
            for (const PlacedEntity &p : r.added)
                scene.addEntity(p.entity, m_host.previewWeightMm());
        }
    }

private:
    bool keepCopy() const { return m_host.toolParam(QStringLiteral("transformCopy")) > 0.5; }
    double factor() const { return m_refDist > 1e-6 ? std::clamp(m_curDist / m_refDist, 0.02, 50.0) : 1.0; }

    bool m_hasBase = false;
    bool m_dragging = false;
    QPointF m_base;
    double m_refDist = 1.0, m_curDist = 1.0;
};

class CopyTool final : public SelectionOpTool
{
public:
    using SelectionOpTool::SelectionOpTool;
    QString id() const override { return QStringLiteral("copy"); }
    QString hint() const override
    {
        if (targets().isEmpty())
            return tr("Copy Pt\u2192Pt: tap an entity (or pre-select in Select).");
        if (!m_hasBase)
            return tr("Copy Pt\u2192Pt: tap the base reference point.");
        return tr("Copy Pt\u2192Pt: tap destination points to stamp copies (tap Done when finished).");
    }
    bool isBusy() const override { return m_hasBase; }

    void press(const ToolEvent &ev) override
    {
        if (!ensureTargetsOrPick(ev.rawMm))
            return;
        if (!m_hasBase) {
            m_hasBase = true;
            m_base = ev.mm;
            m_cursor = ev.mm;
        } else {
            const QPointF dest = orthoAssist(m_host, m_base, ev);
            const EditResult r = modify::copyTranslate(*doc(), targets(), dest - m_base);
            if (!r.error.isEmpty())
                m_host.showMessage(r.error);
            else
                doc()->applyEdit(r, tr("Copy"));
        }
        m_host.updatePreview();
    }
    void move(const ToolEvent &ev) override
    {
        if (!m_hasBase)
            return;
        m_cursor = orthoAssist(m_host, m_base, ev);
        m_host.setReadout(lengthAngleText(doc()->page(), m_base, m_cursor));
        m_host.updatePreview();
    }
    void hover(const ToolEvent &ev) override { move(ev); }
    void finish() override { cancel(); }
    void cancel() override
    {
        m_hasBase = false;
        m_picked.clear();
        m_host.setReadout(QString());
        m_host.updatePreview();
    }
    void buildPreview(PreviewScene &scene) const override
    {
        if (!m_hasBase)
            return;
        scene.addHandle(m_base);
        scene.addLine(m_base, m_cursor, true);
        if (geom::distance(m_base, m_cursor) > 1.0 * m_host.mmPerPx()) {
            const EditResult r = modify::copyTranslate(*doc(), targets(), m_cursor - m_base);
            for (const PlacedEntity &p : r.added)
                scene.addEntity(p.entity, m_host.previewWeightMm());
        }
    }

private:
    bool m_hasBase = false;
    QPointF m_base, m_cursor;
};

} // namespace

std::unique_ptr<Tool> makeTrimTool(ToolHost &host) { return std::make_unique<TrimTool>(host); }
std::unique_ptr<Tool> makeExtendTool(ToolHost &host) { return std::make_unique<ExtendTool>(host); }
std::unique_ptr<Tool> makeSplitTool(ToolHost &host) { return std::make_unique<SplitTool>(host); }
std::unique_ptr<Tool> makeJoinTool(ToolHost &host) { return std::make_unique<JoinTool>(host); }
std::unique_ptr<Tool> makeOffsetTool(ToolHost &host) { return std::make_unique<OffsetTool>(host); }
std::unique_ptr<Tool> makeFilletTool(ToolHost &host) { return std::make_unique<FilletTool>(host); }
std::unique_ptr<Tool> makeChamferTool(ToolHost &host) { return std::make_unique<ChamferTool>(host); }
std::unique_ptr<Tool> makeMirrorTool(ToolHost &host) { return std::make_unique<MirrorTool>(host); }
std::unique_ptr<Tool> makeRotateTool(ToolHost &host) { return std::make_unique<RotateTool>(host); }
std::unique_ptr<Tool> makeScaleTool(ToolHost &host) { return std::make_unique<ScaleTool>(host); }
std::unique_ptr<Tool> makeCopyTool(ToolHost &host) { return std::make_unique<CopyTool>(host); }
std::unique_ptr<Tool> makeLinearPatternTool(ToolHost &host) { return std::make_unique<LinearPatternTool>(host); }
std::unique_ptr<Tool> makeCircularPatternTool(ToolHost &host) { return std::make_unique<CircularPatternTool>(host); }

} // namespace fab::ui
