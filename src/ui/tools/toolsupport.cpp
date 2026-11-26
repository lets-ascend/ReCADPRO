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
std::unique_ptr<Tool> makeXLineTool(ToolHost &host);
std::unique_ptr<Tool> makePolylineTool(ToolHost &host);
std::unique_ptr<Tool> makeSplineTool(ToolHost &host);
std::unique_ptr<Tool> makeRectTool(ToolHost &host, bool fromCenter);
std::unique_ptr<Tool> makePolygonTool(ToolHost &host);
std::unique_ptr<Tool> makeSlotTool(ToolHost &host);
std::unique_ptr<Tool> makeEllipseTool(ToolHost &host);
std::unique_ptr<Tool> makeCircleTool(ToolHost &host);
std::unique_ptr<Tool> makeCircle2PTool(ToolHost &host);
std::unique_ptr<Tool> makeCircle3PTool(ToolHost &host);
std::unique_ptr<Tool> makeArc3Tool(ToolHost &host);
std::unique_ptr<Tool> makeArcCenterTool(ToolHost &host);
std::unique_ptr<Tool> makeDimensionTool(ToolHost &host);
std::unique_ptr<Tool> makeMeasureTool(ToolHost &host);
std::unique_ptr<Tool> makeTrimTool(ToolHost &host);
std::unique_ptr<Tool> makeExtendTool(ToolHost &host);
std::unique_ptr<Tool> makeSplitTool(ToolHost &host);
std::unique_ptr<Tool> makeJoinTool(ToolHost &host);
std::unique_ptr<Tool> makeOffsetTool(ToolHost &host);
std::unique_ptr<Tool> makeFilletTool(ToolHost &host);
std::unique_ptr<Tool> makeChamferTool(ToolHost &host);
std::unique_ptr<Tool> makeMirrorTool(ToolHost &host);
std::unique_ptr<Tool> makeRotateTool(ToolHost &host);
std::unique_ptr<Tool> makeScaleTool(ToolHost &host);
std::unique_ptr<Tool> makeCopyTool(ToolHost &host);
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
    if (id == QLatin1String("xline")) return makeXLineTool(host);
    if (id == QLatin1String("polyline")) return makePolylineTool(host);
    if (id == QLatin1String("spline")) return makeSplineTool(host);
    if (id == QLatin1String("rect")) return makeRectTool(host, false);
    if (id == QLatin1String("rectCenter")) return makeRectTool(host, true);
    if (id == QLatin1String("polygon")) return makePolygonTool(host);
    if (id == QLatin1String("slot")) return makeSlotTool(host);
    if (id == QLatin1String("ellipse")) return makeEllipseTool(host);
    if (id == QLatin1String("circle")) return makeCircleTool(host);
    if (id == QLatin1String("circle2p")) return makeCircle2PTool(host);
    if (id == QLatin1String("circle3p")) return makeCircle3PTool(host);
    if (id == QLatin1String("arc3")) return makeArc3Tool(host);
    if (id == QLatin1String("arcCenter")) return makeArcCenterTool(host);
    if (id == QLatin1String("dimension")) return makeDimensionTool(host);
    if (id == QLatin1String("measure")) return makeMeasureTool(host);
    if (id == QLatin1String("trim")) return makeTrimTool(host);
    if (id == QLatin1String("extend")) return makeExtendTool(host);
    if (id == QLatin1String("split")) return makeSplitTool(host);
    if (id == QLatin1String("join")) return makeJoinTool(host);
    if (id == QLatin1String("offset")) return makeOffsetTool(host);
    if (id == QLatin1String("fillet")) return makeFilletTool(host);
    if (id == QLatin1String("chamfer")) return makeChamferTool(host);
    if (id == QLatin1String("mirror")) return makeMirrorTool(host);
    if (id == QLatin1String("rotate")) return makeRotateTool(host);
    if (id == QLatin1String("scale")) return makeScaleTool(host);
    if (id == QLatin1String("copy")) return makeCopyTool(host);
    if (id == QLatin1String("linearPattern")) return makeLinearPatternTool(host);
    if (id == QLatin1String("circularPattern")) return makeCircularPatternTool(host);
    return nullptr;
}

QStringList toolIds()
{
    return {QStringLiteral("select"),          QStringLiteral("copy"),          QStringLiteral("rotate"),
            QStringLiteral("scale"),           QStringLiteral("eraser"),        QStringLiteral("line"),
            QStringLiteral("polyline"),        QStringLiteral("spline"),        QStringLiteral("construction"),
            QStringLiteral("xline"),           QStringLiteral("point"),         QStringLiteral("sketch"),
            QStringLiteral("rect"),            QStringLiteral("rectCenter"),    QStringLiteral("polygon"),
            QStringLiteral("slot"),            QStringLiteral("ellipse"),       QStringLiteral("circle"),
            QStringLiteral("circle2p"),        QStringLiteral("circle3p"),      QStringLiteral("arc3"),
            QStringLiteral("arcCenter"),       QStringLiteral("dimension"),     QStringLiteral("measure"),
            QStringLiteral("text"),            QStringLiteral("trim"),          QStringLiteral("extend"),
            QStringLiteral("split"),           QStringLiteral("join"),          QStringLiteral("offset"),
            QStringLiteral("fillet"),          QStringLiteral("chamfer"),       QStringLiteral("mirror"),
            QStringLiteral("linearPattern"),   QStringLiteral("circularPattern")};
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
