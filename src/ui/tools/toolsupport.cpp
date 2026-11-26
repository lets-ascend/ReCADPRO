#include "tool.h"

#include "document.h"
#include "geometry.h"

#include <QCoreApplication>

namespace fab::ui {

std::unique_ptr<Tool> makeSelectTool(ToolHost &host);
std::unique_ptr<Tool> makeEraserTool(ToolHost &host);
std::unique_ptr<Tool> makeSketchTool(ToolHost &host);
std::unique_ptr<Tool> makePointTool(ToolHost &host);
std::unique_ptr<Tool> makeTextTool(ToolHost &host);
std::unique_ptr<Tool> makeLineTool(ToolHost &host, bool construction);
std::unique_ptr<Tool> makePolylineTool(ToolHost &host);
std::unique_ptr<Tool> makeRectTool(ToolHost &host, bool fromCenter);
std::unique_ptr<Tool> makeCircleTool(ToolHost &host);
std::unique_ptr<Tool> makeArc3Tool(ToolHost &host);
std::unique_ptr<Tool> makeArcCenterTool(ToolHost &host);
std::unique_ptr<Tool> makeDimensionTool(ToolHost &host);
std::unique_ptr<Tool> makeTrimTool(ToolHost &host);
std::unique_ptr<Tool> makeExtendTool(ToolHost &host);
std::unique_ptr<Tool> makeOffsetTool(ToolHost &host);
std::unique_ptr<Tool> makeFilletTool(ToolHost &host);
std::unique_ptr<Tool> makeMirrorTool(ToolHost &host);
std::unique_ptr<Tool> makeLinearPatternTool(ToolHost &host);
std::unique_ptr<Tool> makeCircularPatternTool(ToolHost &host);

QSet<EntityId> Selection::entityIds() const
{
    QSet<EntityId> s;
    for (const EntityRef &r : refs)
        s.insert(r.entity);
    return s;
}

QVector<EntityId> Selection::wholeEntities() const
{
    QVector<EntityId> out;
    for (const EntityRef &r : refs) {
        if (r.handle < 0 && !out.contains(r.entity))
            out.append(r.entity);
    }
    return out;
}

void Selection::toggle(const EntityRef &r)
{
    if (!refs.removeOne(r))
        refs.append(r);
}

Document *Tool::doc() const
{
    return m_host.document();
}

std::unique_ptr<Tool> createTool(const QString &id, ToolHost &host)
{
    if (id == QLatin1String("select")) return makeSelectTool(host);
    if (id == QLatin1String("eraser")) return makeEraserTool(host);
    if (id == QLatin1String("sketch")) return makeSketchTool(host);
    if (id == QLatin1String("point")) return makePointTool(host);
    if (id == QLatin1String("text")) return makeTextTool(host);
    if (id == QLatin1String("line")) return makeLineTool(host, false);
    if (id == QLatin1String("construction")) return makeLineTool(host, true);
    if (id == QLatin1String("polyline")) return makePolylineTool(host);
    if (id == QLatin1String("rect")) return makeRectTool(host, false);
    if (id == QLatin1String("rectCenter")) return makeRectTool(host, true);
    if (id == QLatin1String("circle")) return makeCircleTool(host);
    if (id == QLatin1String("arc3")) return makeArc3Tool(host);
    if (id == QLatin1String("arcCenter")) return makeArcCenterTool(host);
    if (id == QLatin1String("dimension")) return makeDimensionTool(host);
    if (id == QLatin1String("trim")) return makeTrimTool(host);
    if (id == QLatin1String("extend")) return makeExtendTool(host);
    if (id == QLatin1String("offset")) return makeOffsetTool(host);
    if (id == QLatin1String("fillet")) return makeFilletTool(host);
    if (id == QLatin1String("mirror")) return makeMirrorTool(host);
    if (id == QLatin1String("linearPattern")) return makeLinearPatternTool(host);
    if (id == QLatin1String("circularPattern")) return makeCircularPatternTool(host);
    return nullptr;
}

QStringList toolIds()
{
    return {QStringLiteral("select"),        QStringLiteral("eraser"),       QStringLiteral("line"),
            QStringLiteral("construction"),  QStringLiteral("polyline"),     QStringLiteral("point"),
            QStringLiteral("sketch"),        QStringLiteral("rect"),         QStringLiteral("rectCenter"),
            QStringLiteral("circle"),        QStringLiteral("arc3"),         QStringLiteral("arcCenter"),
            QStringLiteral("dimension"),     QStringLiteral("text"),         QStringLiteral("trim"),
            QStringLiteral("extend"),        QStringLiteral("offset"),       QStringLiteral("fillet"),
            QStringLiteral("mirror"),        QStringLiteral("linearPattern"), QStringLiteral("circularPattern")};
}

QPointF orthoAssist(const ToolHost &host, QPointF origin, const ToolEvent &ev, int *axis)
{
    if (axis)
        *axis = 0;
    if (ev.snap != SnapKind::None && ev.snap != SnapKind::Grid)
        return ev.mm;
    bool snapped = false;
    QPointF p;
    if (host.orthoLock()) {
        p = geom::snapAngle(origin, ev.mm, 90.0, 45.0, &snapped);
    } else {
        const bool fine = ev.modifiers & Qt::ShiftModifier;
        p = geom::snapAngle(origin, ev.mm, fine ? 15.0 : 45.0, fine ? 7.5 : 2.5, &snapped);
    }
    if (snapped && axis) {
        const QPointF d = p - origin;
        if (std::abs(d.y()) < 1e-9 && std::abs(d.x()) > 1e-9)
            *axis = 1; // horizontal
        else if (std::abs(d.x()) < 1e-9 && std::abs(d.y()) > 1e-9)
            *axis = 2; // vertical
    }
    return p;
}

QString lengthAngleText(const PageSetup &page, QPointF a, QPointF b)
{
    return QStringLiteral("%1   \u2220 %2\u00B0")
        .arg(page.formatLength(geom::distance(a, b)))
        .arg(geom::displayAngleDeg(a, b), 0, 'f', 1);
}

Constraint makeConstraint(ConstraintType type, const QVector<EntityRef> &refs, double value)
{
    Constraint c;
    c.type = type;
    c.refs = refs;
    c.value = value;
    return c;
}

void appendSnapConstraints(QVector<Constraint> &out, const Document &doc, EntityRef newPoint, const ToolEvent &ev)
{
    switch (ev.snap) {
    case SnapKind::Endpoint:
    case SnapKind::Center:
        for (const EntityRef &r : ev.snapRefs) {
            if (r.handle >= 0 && doc.entity(r.entity) && doc.entity(r.entity)->isParametric())
                out.append(makeConstraint(ConstraintType::Coincident, {newPoint, r}));
        }
        break;
    case SnapKind::Intersection:
    case SnapKind::Nearest:
    case SnapKind::Perpendicular:
        for (const EntityRef &r : ev.snapRefs) {
            const Entity *e = doc.entity(r.entity);
            if (e && (e->type == EntityType::Line || e->type == EntityType::Circle || e->type == EntityType::Arc))
                out.append(makeConstraint(ConstraintType::Coincident, {newPoint, EntityRef{r.entity, -1}}));
        }
        break;
    default:
        break;
    }
}

} // namespace fab::ui
