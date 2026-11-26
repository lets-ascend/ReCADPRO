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

} // namespace

std::unique_ptr<Tool> makeTrimTool(ToolHost &host) { return std::make_unique<TrimTool>(host); }
std::unique_ptr<Tool> makeExtendTool(ToolHost &host) { return std::make_unique<ExtendTool>(host); }
std::unique_ptr<Tool> makeOffsetTool(ToolHost &host) { return std::make_unique<OffsetTool>(host); }
std::unique_ptr<Tool> makeFilletTool(ToolHost &host) { return std::make_unique<FilletTool>(host); }
std::unique_ptr<Tool> makeMirrorTool(ToolHost &host) { return std::make_unique<MirrorTool>(host); }
std::unique_ptr<Tool> makeLinearPatternTool(ToolHost &host) { return std::make_unique<LinearPatternTool>(host); }
std::unique_ptr<Tool> makeCircularPatternTool(ToolHost &host) { return std::make_unique<CircularPatternTool>(host); }

} // namespace fab::ui
