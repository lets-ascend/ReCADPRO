#pragma once

#include "constraint.h"
#include "entity.h"
#include "preview.h"
#include "units.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>
#include <optional>

namespace fab {
class Document;
}

namespace fab::ui {

// Ordered selection: whole entities (handle -1) or points (handle >= 0), plus
// selected driving dimensions / constraints.
struct Selection {
    QVector<EntityRef> refs;
    QSet<ConstraintId> constraints;

    bool isEmpty() const { return refs.isEmpty() && constraints.isEmpty(); }
    bool contains(const EntityRef &r) const { return refs.contains(r); }
    QSet<EntityId> entityIds() const;
    QVector<EntityId> wholeEntities() const; // refs with handle -1
    void toggle(const EntityRef &r);
    bool operator==(const Selection &o) const { return refs == o.refs && constraints == o.constraints; }
};

struct ToolEvent {
    QPointF mm;    // position after snapping
    QPointF rawMm; // position before snapping
    double pressure = 1.0;
    SnapKind snap = SnapKind::None;
    QVector<EntityRef> snapRefs; // what the snap locked onto
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

// What a tool may ask of the canvas that hosts it.
class ToolHost
{
public:
    virtual ~ToolHost() = default;
    virtual Document *document() const = 0;
    virtual double mmPerPx() const = 0;          // one screen pixel in paper mm
    virtual double previewWeightMm() const = 0;  // active layer line weight
    virtual bool orthoLock() const = 0;
    virtual void updatePreview() = 0;
    virtual void setReadout(const QString &text) = 0;
    virtual void showMessage(const QString &text) = 0;
    virtual void requestText(const QPointF &mm) = 0;
    virtual void requestDimensionValue(ConstraintId id) = 0; // opens the keypad
    virtual bool canEditActiveLayer() = 0;                   // shows a message when it can't
    virtual Selection selection() const = 0;
    virtual void setSelection(const Selection &s) = 0;
    virtual void setHidden(const QSet<EntityId> &ids) = 0; // committed entities hidden while previewing
    virtual double toolParam(const QString &name) const = 0;
};

class Tool
{
public:
    explicit Tool(ToolHost &host) : m_host(host) {}
    virtual ~Tool() = default;
    Tool(const Tool &) = delete;
    Tool &operator=(const Tool &) = delete;

    virtual QString id() const = 0;
    virtual QString hint() const = 0;
    virtual bool wantsSnapping() const { return true; }
    // Anchor for perpendicular snapping (start of the segment being drawn).
    virtual std::optional<QPointF> snapAnchor() const { return std::nullopt; }
    virtual void press(const ToolEvent &) {}
    virtual void move(const ToolEvent &) {}
    virtual void release(const ToolEvent &) {}
    virtual void hover(const ToolEvent &) {}
    virtual void doubleTap(const ToolEvent &) {}
    virtual void finish() {}
    virtual void cancel() {}
    virtual bool isBusy() const { return false; }
    // Mono preview of the in-progress operation (paper mm).
    virtual void buildPreview(PreviewScene &) const {}

protected:
    Document *doc() const;
    ToolHost &m_host;
};

std::unique_ptr<Tool> createTool(const QString &id, ToolHost &host);
QStringList toolIds();

// --- helpers shared by tools ------------------------------------------------
// Angle assist: 45 degree steps (15 with Shift), or strict 0/90 with ortho
// lock, unless the point already snapped to geometry. `axisAligned` reports
// a horizontal/vertical result (for auto-constraints).
QPointF orthoAssist(const ToolHost &host, QPointF origin, const ToolEvent &ev, int *axis = nullptr);
QString lengthAngleText(const PageSetup &page, QPointF a, QPointF b);
// Constraints binding a new point to whatever the snap locked onto.
void appendSnapConstraints(QVector<Constraint> &out, const Document &doc, EntityRef newPoint, const ToolEvent &ev);
Constraint makeConstraint(ConstraintType type, const QVector<EntityRef> &refs, double value = 0.0);

} // namespace fab::ui
