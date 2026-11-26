#include "projectio.h"

#include "document.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace fab::projectio {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::projectio", s);
}

void setError(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
}

// 0.1 micrometre precision keeps project files compact and guarantees that
// save -> load -> save is byte-identical without -0.0 artifacts.
double r4(double v)
{
    if (!std::isfinite(v))
        return 0.0;
    const double r = std::round(v * 10000.0) / 10000.0;
    return r == 0.0 ? 0.0 : r;
}

QJsonArray pointsToJson(const QVector<QPointF> &pts)
{
    QJsonArray a;
    for (const QPointF &p : pts) {
        a.append(r4(p.x()));
        a.append(r4(p.y()));
    }
    return a;
}

QVector<QPointF> pointsFromJson(const QJsonArray &a)
{
    QVector<QPointF> pts;
    if (a.isEmpty())
        return pts;
    if (a[0].isArray()) {
        pts.reserve(a.size());
        for (const QJsonValue &v : a) {
            const QJsonArray pair = v.toArray();
            if (pair.size() >= 2 && pair[0].isDouble() && pair[1].isDouble())
                pts.append(QPointF(r4(pair[0].toDouble()), r4(pair[1].toDouble())));
        }
        return pts;
    }
    pts.reserve(a.size() / 2);
    for (int i = 0; i + 1 < a.size(); i += 2) {
        if (a[i].isDouble() && a[i + 1].isDouble())
            pts.append(QPointF(r4(a[i].toDouble()), r4(a[i + 1].toDouble())));
    }
    return pts;
}

QJsonObject entityToJson(const Entity &e)
{
    QJsonObject o;
    o[QStringLiteral("id")] = static_cast<qint64>(e.id);
    o[QStringLiteral("type")] = entityTypeName(e.type);
    o[QStringLiteral("construction")] = e.construction;
    o[QStringLiteral("pts")] = pointsToJson(e.pts);

    switch (e.type) {
    case EntityType::Point:
    case EntityType::Line:
        break;
    case EntityType::Circle:
        o[QStringLiteral("radius")] = r4(e.radius);
        break;
    case EntityType::Arc:
        o[QStringLiteral("radius")] = r4(e.radius);
        o[QStringLiteral("startDeg")] = r4(e.startDeg);
        o[QStringLiteral("spanDeg")] = r4(e.spanDeg);
        break;
    case EntityType::Polyline:
        o[QStringLiteral("closed")] = e.closed;
        break;
    case EntityType::Stroke: {
        QJsonArray p;
        for (float v : e.pressure)
            p.append(r4(static_cast<double>(v)));
        o[QStringLiteral("pressure")] = p;
        break;
    }
    case EntityType::Text:
        o[QStringLiteral("text")] = e.text;
        o[QStringLiteral("textSizeMm")] = r4(e.textSizeMm);
        break;
    }
    return o;
}

bool entityFromJson(const QJsonObject &o, Entity *out)
{
    Entity e;
    if (!entityTypeFromName(o.value(QStringLiteral("type")).toString(), &e.type))
        return false; // unknown entity types are skipped

    const double rawId = o.value(QStringLiteral("id")).toDouble(0.0);
    if (rawId > 0.0)
        e.id = static_cast<EntityId>(rawId);

    e.construction = o.value(QStringLiteral("construction")).toBool(false);
    e.pts = pointsFromJson(o.value(QStringLiteral("pts")).toArray());

    switch (e.type) {
    case EntityType::Point:
    case EntityType::Line:
        break;
    case EntityType::Circle: {
        const QJsonValue rv = o.contains(QStringLiteral("radius")) ? o.value(QStringLiteral("radius"))
                                                                   : o.value(QStringLiteral("r"));
        e.radius = r4(rv.toDouble(0.0));
        break;
    }
    case EntityType::Arc: {
        const QJsonValue rv = o.contains(QStringLiteral("radius")) ? o.value(QStringLiteral("radius"))
                                                                   : o.value(QStringLiteral("r"));
        const QJsonValue stv = o.contains(QStringLiteral("startDeg")) ? o.value(QStringLiteral("startDeg"))
                                                                      : o.value(QStringLiteral("start"));
        const QJsonValue spv = o.contains(QStringLiteral("spanDeg")) ? o.value(QStringLiteral("spanDeg"))
                                                                     : o.value(QStringLiteral("span"));
        e.radius = r4(rv.toDouble(0.0));
        e.startDeg = r4(stv.toDouble(0.0));
        e.spanDeg = r4(spv.toDouble(0.0));
        break;
    }
    case EntityType::Polyline:
        e.closed = o.value(QStringLiteral("closed")).toBool(false);
        break;
    case EntityType::Stroke: {
        const QJsonArray p = o.value(QStringLiteral("pressure")).toArray();
        e.pressure.reserve(e.pts.size());
        for (int i = 0; i < e.pts.size(); ++i) {
            const double pv = i < p.size() ? r4(p[i].toDouble(1.0)) : 1.0;
            e.pressure.append(static_cast<float>(std::clamp(pv, 0.0, 1.0)));
        }
        break;
    }
    case EntityType::Text: {
        e.text = o.value(QStringLiteral("text")).toString();
        const QJsonValue sv = o.contains(QStringLiteral("textSizeMm")) ? o.value(QStringLiteral("textSizeMm"))
                                                                       : o.value(QStringLiteral("size"));
        e.textSizeMm = r4(sv.toDouble(3.5));
        break;
    }
    }

    if (!e.isValid())
        return false;
    *out = std::move(e);
    return true;
}

QJsonObject constraintToJson(const Constraint &c)
{
    QJsonObject o;
    o[QStringLiteral("id")] = static_cast<qint64>(c.id);
    o[QStringLiteral("type")] = constraintTypeName(c.type);

    QJsonArray refs;
    for (const EntityRef &r : c.refs) {
        QJsonArray pair;
        pair.append(static_cast<qint64>(r.entity));
        pair.append(r.handle);
        refs.append(pair);
    }
    o[QStringLiteral("refs")] = refs;
    o[QStringLiteral("value")] = r4(c.value);

    QJsonArray offset;
    offset.append(r4(c.labelOffsetMm.x()));
    offset.append(r4(c.labelOffsetMm.y()));
    o[QStringLiteral("labelOffset")] = offset;
    return o;
}

bool constraintFromJson(const QJsonObject &o, Constraint *out)
{
    Constraint c;
    if (!constraintTypeFromName(o.value(QStringLiteral("type")).toString(), &c.type))
        return false; // unknown constraint types are skipped

    const double rawId = o.value(QStringLiteral("id")).toDouble(0.0);
    if (rawId > 0.0)
        c.id = static_cast<ConstraintId>(rawId);

    const QJsonArray refsArr = o.value(QStringLiteral("refs")).toArray();
    if (refsArr.isEmpty())
        return false;
    c.refs.reserve(refsArr.size());
    for (const QJsonValue &rv : refsArr) {
        if (rv.isArray()) {
            const QJsonArray pair = rv.toArray();
            if (pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble())
                return false;
            const double eid = pair[0].toDouble(0.0);
            if (eid <= 0.0)
                return false;
            c.refs.append(EntityRef{static_cast<EntityId>(eid), pair[1].toInt(-1)});
        } else if (rv.isObject()) {
            const QJsonObject ro = rv.toObject();
            const double eid = ro.value(QStringLiteral("entity")).toDouble(0.0);
            if (eid <= 0.0)
                return false;
            c.refs.append(EntityRef{static_cast<EntityId>(eid), ro.value(QStringLiteral("handle")).toInt(-1)});
        } else {
            return false;
        }
    }

    c.value = r4(o.value(QStringLiteral("value")).toDouble(0.0));
    const QJsonValue lov = o.value(QStringLiteral("labelOffset"));
    if (lov.isArray()) {
        const QJsonArray la = lov.toArray();
        if (la.size() >= 2)
            c.labelOffsetMm = QPointF(r4(la[0].toDouble(0.0)), r4(la[1].toDouble(0.0)));
    } else if (lov.isObject()) {
        const QJsonObject lo = lov.toObject();
        c.labelOffsetMm = QPointF(r4(lo.value(QStringLiteral("x")).toDouble(0.0)),
                                  r4(lo.value(QStringLiteral("y")).toDouble(0.0)));
    }

    *out = std::move(c);
    return true;
}

} // namespace

QByteArray toJson(const Document &doc)
{
    const PageSetup &page = doc.page();
    QJsonObject pageObj;
    pageObj[QStringLiteral("width")] = r4(page.sizeMm.width());
    pageObj[QStringLiteral("height")] = r4(page.sizeMm.height());
    pageObj[QStringLiteral("scale")] = r4(page.drawingScale);
    pageObj[QStringLiteral("unit")] = unitSuffix(page.unit);

    const ViewState view = doc.view();
    QJsonObject viewObj;
    viewObj[QStringLiteral("pxPerMm")] = r4(view.pxPerMm);
    viewObj[QStringLiteral("offsetX")] = r4(view.offsetPx.x());
    viewObj[QStringLiteral("offsetY")] = r4(view.offsetPx.y());

    QJsonArray layersArr;
    for (const Layer &l : doc.layers()) {
        QJsonObject lo;
        lo[QStringLiteral("id")] = static_cast<qint64>(l.id);
        lo[QStringLiteral("name")] = l.name;
        lo[QStringLiteral("color")] = l.color.name(QColor::HexArgb).toUpper();
        lo[QStringLiteral("lineWeight")] = r4(l.lineWeightMm);
        lo[QStringLiteral("dashed")] = l.dashed;
        lo[QStringLiteral("op")] = camOpName(l.op);
        lo[QStringLiteral("visible")] = l.visible;
        lo[QStringLiteral("locked")] = l.locked;

        QJsonArray entsArr;
        for (const Entity &e : l.entities)
            entsArr.append(entityToJson(e));
        lo[QStringLiteral("entities")] = entsArr;
        layersArr.append(lo);
    }

    QJsonArray constraintsArr;
    for (const Constraint &c : doc.constraints())
        constraintsArr.append(constraintToJson(c));

    QJsonObject root;
    root[QStringLiteral("format")] = QStringLiteral("fabcad");
    root[QStringLiteral("version")] = kFormatVersion;
    root[QStringLiteral("page")] = pageObj;
    root[QStringLiteral("view")] = viewObj;
    root[QStringLiteral("activeLayer")] = doc.activeLayerIndex();
    root[QStringLiteral("layers")] = layersArr;
    root[QStringLiteral("constraints")] = constraintsArr;
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool fromJson(const QByteArray &data, Document *doc, QString *error)
{
    if (!doc) {
        setError(error, tr("Null document pointer."));
        return false;
    }

    QJsonParseError pe;
    const QJsonDocument jd = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !jd.isObject()) {
        setError(error, tr("Not a valid FabCAD project (%1).").arg(pe.errorString()));
        return false;
    }

    const QJsonObject root = jd.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("fabcad")) {
        setError(error, tr("Not a FabCAD project file."));
        return false;
    }

    const QJsonValue ver = root.value(QStringLiteral("version"));
    if (!ver.isDouble()) {
        setError(error, tr("Project file is missing its format version."));
        return false;
    }
    const double verNum = ver.toDouble(-1.0);
    const int version = ver.toInt(-1);
    if (static_cast<double>(version) != verNum) {
        setError(error, tr("Invalid format version."));
        return false;
    }
    if (version > kFormatVersion) {
        setError(error, tr("This project was created by a newer version of FabCAD (version %1).").arg(version));
        return false;
    }
    if (version < 1) {
        setError(error, tr("Unsupported project format version %1.").arg(version));
        return false;
    }

    PageSetup page;
    if (root.contains(QStringLiteral("page"))) {
        if (!root.value(QStringLiteral("page")).isObject()) {
            setError(error, tr("Invalid page setup in project file."));
            return false;
        }
        const QJsonObject po = root.value(QStringLiteral("page")).toObject();
        if ((po.contains(QStringLiteral("width")) && !po.value(QStringLiteral("width")).isDouble())
            || (po.contains(QStringLiteral("height")) && !po.value(QStringLiteral("height")).isDouble())
            || (po.contains(QStringLiteral("scale")) && !po.value(QStringLiteral("scale")).isDouble())) {
            setError(error, tr("Invalid page dimensions in project file."));
            return false;
        }
        const double w = r4(po.value(QStringLiteral("width")).toDouble(297.0));
        const double h = r4(po.value(QStringLiteral("height")).toDouble(210.0));
        const double scale = r4(po.value(QStringLiteral("scale")).toDouble(1.0));
        if (!(std::isfinite(w) && std::isfinite(h) && std::isfinite(scale) && w > 0.0 && h > 0.0 && w <= 100000.0
              && h <= 100000.0 && scale > 0.0 && scale <= 1000000.0)) {
            setError(error, tr("The page dimensions or scale in this file are out of range."));
            return false;
        }
        page.sizeMm = QSizeF(w, h);
        page.drawingScale = scale;
        unitFromSuffix(po.value(QStringLiteral("unit")).toString(QStringLiteral("mm")), &page.unit);
    }

    ViewState view;
    if (root.value(QStringLiteral("view")).isObject()) {
        const QJsonObject vo = root.value(QStringLiteral("view")).toObject();
        const double pxPerMm = r4(vo.value(QStringLiteral("pxPerMm")).toDouble(0.0));
        view.pxPerMm = pxPerMm > 0.0 ? pxPerMm : 0.0;
        view.offsetPx = QPointF(r4(vo.value(QStringLiteral("offsetX")).toDouble(0.0)),
                                r4(vo.value(QStringLiteral("offsetY")).toDouble(0.0)));
    }

    const QJsonArray layersJson = root.value(QStringLiteral("layers")).toArray();

    // Pre-scan explicit IDs so fallback allocations never collide with IDs later in the file.
    LayerId maxLayerId = 0;
    EntityId maxEntityId = 0;
    for (const QJsonValue &lv : layersJson) {
        const QJsonObject lo = lv.toObject();
        const double lid = lo.value(QStringLiteral("id")).toDouble(0.0);
        if (lid > 0.0)
            maxLayerId = std::max(maxLayerId, static_cast<LayerId>(lid));
        for (const QJsonValue &ev : lo.value(QStringLiteral("entities")).toArray()) {
            const double eid = ev.toObject().value(QStringLiteral("id")).toDouble(0.0);
            if (eid > 0.0)
                maxEntityId = std::max(maxEntityId, static_cast<EntityId>(eid));
        }
    }

    QSet<LayerId> usedLayerIds;
    QHash<EntityId, Entity> entitiesById;
    QVector<Layer> layers;
    layers.reserve(layersJson.size());

    for (const QJsonValue &lv : layersJson) {
        if (!lv.isObject())
            continue;
        const QJsonObject lo = lv.toObject();
        Layer l;
        const double rawLid = lo.value(QStringLiteral("id")).toDouble(0.0);
        LayerId lid = rawLid > 0.0 ? static_cast<LayerId>(rawLid) : 0;
        if (lid == 0 || usedLayerIds.contains(lid))
            lid = ++maxLayerId;
        usedLayerIds.insert(lid);
        l.id = lid;

        l.name = lo.value(QStringLiteral("name")).toString(QStringLiteral("Layer"));
        if (l.name.trimmed().isEmpty())
            l.name = QStringLiteral("Layer");

        const QColor parsedColor = QColor::fromString(lo.value(QStringLiteral("color")).toString());
        l.color = parsedColor.isValid() ? parsedColor : QColor(0, 0, 0);

        const double lw = r4(lo.value(QStringLiteral("lineWeight")).toDouble(0.25));
        l.lineWeightMm = lw > 0.0 ? std::clamp(lw, 0.01, 20.0) : 0.25;
        l.dashed = lo.value(QStringLiteral("dashed")).toBool(false);
        l.op = camOpFromName(lo.value(QStringLiteral("op")).toString());
        l.visible = lo.value(QStringLiteral("visible")).toBool(true);
        l.locked = lo.value(QStringLiteral("locked")).toBool(false);

        for (const QJsonValue &ev : lo.value(QStringLiteral("entities")).toArray()) {
            if (!ev.isObject())
                continue;
            Entity e;
            if (!entityFromJson(ev.toObject(), &e))
                continue;
            if (e.id == 0 || entitiesById.contains(e.id))
                e.id = ++maxEntityId;
            entitiesById.insert(e.id, e);
            l.entities.append(std::move(e));
        }
        layers.append(std::move(l));
    }

    const QJsonArray constraintsJson = root.value(QStringLiteral("constraints")).toArray();
    ConstraintId maxConstraintId = 0;
    for (const QJsonValue &cv : constraintsJson) {
        const double cid = cv.toObject().value(QStringLiteral("id")).toDouble(0.0);
        if (cid > 0.0)
            maxConstraintId = std::max(maxConstraintId, static_cast<ConstraintId>(cid));
    }

    const EntityLookup lookup = [&entitiesById](EntityId id) -> const Entity * {
        const auto it = entitiesById.constFind(id);
        return it == entitiesById.constEnd() ? nullptr : &it.value();
    };

    QSet<ConstraintId> usedConstraintIds;
    QVector<Constraint> constraints;
    constraints.reserve(constraintsJson.size());

    for (const QJsonValue &cv : constraintsJson) {
        if (!cv.isObject())
            continue;
        Constraint c;
        if (!constraintFromJson(cv.toObject(), &c))
            continue;

        bool refsValid = true;
        for (const EntityRef &r : c.refs) {
            const auto it = entitiesById.constFind(r.entity);
            if (it == entitiesById.constEnd() || r.handle < -1 || r.handle >= it.value().handleCount()) {
                refsValid = false;
                break;
            }
        }
        if (!refsValid || !constraintApplicable(c.type, c.refs, lookup))
            continue; // drop constraints referencing missing entities or invalid handles

        if (c.id == 0 || usedConstraintIds.contains(c.id))
            c.id = ++maxConstraintId;
        usedConstraintIds.insert(c.id);
        constraints.append(std::move(c));
    }

    const int activeLayer = root.value(QStringLiteral("activeLayer")).toInt(0);
    doc->loadContent(page, layers, constraints, activeLayer, view);
    return true;
}

bool saveFile(const Document &doc, const QString &path, QString *error)
{
    if (path.trimmed().isEmpty()) {
        setError(error, tr("Empty output file path."));
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        setError(error, tr("Cannot write %1: %2").arg(path, f.errorString()));
        return false;
    }
    const QByteArray payload = toJson(doc);
    if (f.write(payload) != payload.size()) {
        setError(error, tr("Write error while saving %1: %2").arg(path, f.errorString()));
        return false;
    }
    if (!f.commit()) {
        setError(error, tr("Commit failed while saving %1: %2").arg(path, f.errorString()));
        return false;
    }
    return true;
}

bool loadFile(Document *doc, const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setError(error, tr("Cannot open %1: %2").arg(path, f.errorString()));
        return false;
    }
    return fromJson(f.readAll(), doc, error);
}

} // namespace fab::projectio
