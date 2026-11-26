#include "documentcontroller.h"

#include "dxfwriter.h"
#include "exporter.h"
#include "expression.h"
#include "modify.h"
#include "palette.h"
#include "projectio.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUndoStack>

#include <algorithm>
#include <cmath>

#ifndef FAB_VERSION
#define FAB_VERSION "0.3.0"
#endif

DocumentController::DocumentController(QObject *parent)
    : QObject(parent)
    , m_doc(new fab::Document(this))
    , m_layers(new LayersModel(m_doc, this))
    , m_constraints(new ConstraintsModel(m_doc, this))
{
    QUndoStack *u = m_doc->undoStack();
    connect(u, &QUndoStack::canUndoChanged, this, &DocumentController::undoStateChanged);
    connect(u, &QUndoStack::canRedoChanged, this, &DocumentController::undoStateChanged);
    connect(u, &QUndoStack::undoTextChanged, this, &DocumentController::undoStateChanged);
    connect(u, &QUndoStack::redoTextChanged, this, &DocumentController::undoStateChanged);
    connect(u, &QUndoStack::cleanChanged, this, &DocumentController::modifiedChanged);

    connect(m_doc, &fab::Document::contentChanged, this, [this] {
        pruneSelection();
        emit contentChanged();
    });
    connect(m_doc, &fab::Document::layersChanged, this, &DocumentController::activeLayerChanged);
    connect(m_doc, &fab::Document::activeLayerChanged, this, &DocumentController::activeLayerChanged);
    connect(m_doc, &fab::Document::pageChanged, this, &DocumentController::pageChanged);
    connect(m_doc, &fab::Document::statusChanged, this, &DocumentController::statusChanged);

    m_autosaveTimer.setInterval(30 * 1000);
    connect(&m_autosaveTimer, &QTimer::timeout, this, [this] {
        if (isModified()) {
            QString err;
            fab::projectio::saveFile(*m_doc, baseFolder() + QStringLiteral("/autosave.fabcad"), &err);
        }
    });
    m_autosaveTimer.start();
}

DocumentController::~DocumentController() = default;

bool DocumentController::canUndo() const { return m_doc->undoStack()->canUndo(); }
bool DocumentController::canRedo() const { return m_doc->undoStack()->canRedo(); }
QString DocumentController::undoText() const { return m_doc->undoStack()->undoText(); }
QString DocumentController::redoText() const { return m_doc->undoStack()->redoText(); }
bool DocumentController::isModified() const { return !m_doc->undoStack()->isClean(); }

QString DocumentController::fileName() const
{
    return m_filePath.isEmpty() ? tr("Untitled") : QFileInfo(m_filePath).completeBaseName();
}

QString DocumentController::baseFolder() const
{
    QString dir = qEnvironmentVariable("FABCAD_HOME");
    if (dir.isEmpty()) {
#ifdef FAB_DEVICE
        dir = QStringLiteral("/home/root/fabcad");
#else
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/FabCAD");
#endif
    }
    QDir().mkpath(dir);
    return dir;
}

QString DocumentController::projectsFolder() const
{
    const QString d = baseFolder() + QStringLiteral("/projects");
    QDir().mkpath(d);
    return d;
}

QString DocumentController::exportsFolder() const
{
    const QString d = baseFolder() + QStringLiteral("/exports");
    QDir().mkpath(d);
    return d;
}

int DocumentController::selectionCount() const
{
    return m_selection.refs.size() + m_selection.constraints.size();
}

QString DocumentController::activeLayerName() const
{
    return m_doc->layer(m_doc->activeLayerIndex()).name;
}

QColor DocumentController::activeLayerColor() const
{
    return m_doc->layer(m_doc->activeLayerIndex()).color;
}

double DocumentController::activeLayerWeight() const
{
    return m_doc->layer(m_doc->activeLayerIndex()).lineWeightMm;
}

QString DocumentController::sketchStatus() const
{
    switch (m_doc->status().overall) {
    case fab::DofState::Full: return QStringLiteral("full");
    case fab::DofState::Over: return QStringLiteral("over");
    case fab::DofState::Under: return QStringLiteral("under");
    }
    return QStringLiteral("under");
}

QString DocumentController::sketchStatusLabel() const
{
    const auto &st = m_doc->status();
    if (m_doc->entityCount() == 0)
        return tr("Empty sketch");
    if (st.overall == fab::DofState::Over)
        return tr("OVER-CONSTRAINED");
    if (st.overall == fab::DofState::Full && st.dof == 0)
        return tr("FULLY CONSTRAINED");
    return tr("DOF: %1").arg(st.dof);
}

void DocumentController::setStatusColorMode(bool on)
{
    if (m_statusColorMode == on)
        return;
    m_statusColorMode = on;
    emit statusColorModeChanged();
}

void DocumentController::setMultiSelect(bool on)
{
    if (m_multiSelect == on)
        return;
    m_multiSelect = on;
    emit toolParamsChanged();
}

void DocumentController::setOffsetMm(double v)
{
    v = std::clamp(v, 0.05, 5000.0);
    if (qFuzzyCompare(m_offsetMm, v))
        return;
    m_offsetMm = v;
    emit toolParamsChanged();
}

void DocumentController::setFilletRadiusMm(double v)
{
    v = std::clamp(v, 0.05, 5000.0);
    if (qFuzzyCompare(m_filletRadiusMm, v))
        return;
    m_filletRadiusMm = v;
    emit toolParamsChanged();
}

void DocumentController::setChamferDistMm(double v)
{
    v = std::clamp(v, 0.05, 5000.0);
    if (qFuzzyCompare(m_chamferDistMm, v))
        return;
    m_chamferDistMm = v;
    emit toolParamsChanged();
}

void DocumentController::setPolygonSides(int n)
{
    n = std::clamp(n, 3, 36);
    if (m_polygonSides == n)
        return;
    m_polygonSides = n;
    emit toolParamsChanged();
}

void DocumentController::setPolygonCircumscribed(bool on)
{
    if (m_polygonCircumscribed == on)
        return;
    m_polygonCircumscribed = on;
    emit toolParamsChanged();
}

void DocumentController::setRotateAngleDeg(double deg)
{
    deg = std::clamp(deg, -360.0, 360.0);
    if (qFuzzyCompare(m_rotateAngleDeg, deg))
        return;
    m_rotateAngleDeg = deg;
    emit toolParamsChanged();
}

void DocumentController::setScaleFactor(double s)
{
    s = std::clamp(s, 0.001, 1000.0);
    if (qFuzzyCompare(m_scaleFactor, s))
        return;
    m_scaleFactor = s;
    emit toolParamsChanged();
}

void DocumentController::setTransformCopy(bool on)
{
    if (m_transformCopy == on)
        return;
    m_transformCopy = on;
    emit toolParamsChanged();
}

void DocumentController::setPatternCount(int n)
{
    n = std::clamp(n, 2, 64);
    if (m_patternCount == n)
        return;
    m_patternCount = n;
    emit toolParamsChanged();
}

void DocumentController::setPatternAngleDeg(double deg)
{
    deg = std::clamp(deg, 1.0, 360.0);
    if (qFuzzyCompare(m_patternAngleDeg, deg))
        return;
    m_patternAngleDeg = deg;
    emit toolParamsChanged();
}

void DocumentController::setUseDiameter(bool on)
{
    if (m_useDiameter == on)
        return;
    m_useDiameter = on;
    emit toolParamsChanged();
}

void DocumentController::setTextSizeMm(double mm)
{
    mm = std::clamp(mm, 1.0, 100.0);
    if (qFuzzyCompare(m_textSizeMm, mm))
        return;
    m_textSizeMm = mm;
    emit toolParamsChanged();
}

double DocumentController::toolParam(const QString &name) const
{
    if (name == QLatin1String("multiSelect")) return m_multiSelect ? 1.0 : 0.0;
    if (name == QLatin1String("offsetMm")) return m_offsetMm;
    if (name == QLatin1String("filletRadiusMm")) return m_filletRadiusMm;
    if (name == QLatin1String("chamferDistMm")) return m_chamferDistMm;
    if (name == QLatin1String("polygonSides")) return m_polygonSides;
    if (name == QLatin1String("polygonCircumscribed")) return m_polygonCircumscribed ? 1.0 : 0.0;
    if (name == QLatin1String("rotateAngleDeg")) return m_rotateAngleDeg;
    if (name == QLatin1String("scaleFactor")) return m_scaleFactor;
    if (name == QLatin1String("transformCopy")) return m_transformCopy ? 1.0 : 0.0;
    if (name == QLatin1String("patternCount")) return m_patternCount;
    if (name == QLatin1String("patternAngleDeg")) return m_patternAngleDeg;
    if (name == QLatin1String("diameter")) return m_useDiameter ? 1.0 : 0.0;
    if (name == QLatin1String("textSizeMm")) return m_textSizeMm;
    return 0.0;
}

QStringList DocumentController::gallery3Swatches() const
{
    return fab::ui::gallery3HexList();
}

QVariantList DocumentController::lineWeights() const
{
    QVariantList out;
    for (double w : fab::lineWeightPresets())
        out.append(w);
    return out;
}

QString DocumentController::version() const { return QStringLiteral(FAB_VERSION); }

bool DocumentController::deviceBuild() const
{
#ifdef FAB_DEVICE
    return true;
#else
    return false;
#endif
}

void DocumentController::setSelection(const fab::ui::Selection &sel)
{
    if (m_selection == sel)
        return;
    m_selection = sel;
    emit selectionChanged();
}

// --- Files & Exports ----------------------------------------------------------

void DocumentController::newDocument(double widthMm, double heightMm, double scale, const QString &unitName)
{
    fab::PageSetup page;
    page.sizeMm = QSizeF(std::clamp(widthMm, 10.0, 5000.0), std::clamp(heightMm, 10.0, 5000.0));
    page.drawingScale = scale > 0 ? scale : 1.0;
    fab::unitFromSuffix(unitName, &page.unit);
    m_doc->reset(page);
    setSelection({});
    if (!m_filePath.isEmpty()) {
        m_filePath.clear();
        emit fileChanged();
    }
    emit modifiedChanged();
    emit documentReset();
}

void DocumentController::toggleUnit()
{
    fab::PageSetup page = m_doc->page();
    page.unit = (page.unit == fab::Unit::Inch) ? fab::Unit::Millimetre : fab::Unit::Inch;
    m_doc->setPage(page);
}

bool DocumentController::open(const QString &path)
{
    QString err;
    if (!fab::projectio::loadFile(m_doc, path, &err)) {
        emit toast(err);
        return false;
    }
    for (const fab::Layer &l : m_doc->layers())
        addCustomSwatch(l.color.name(QColor::HexRgb));
    setSelection({});
    m_filePath = path;
    emit fileChanged();
    emit modifiedChanged();
    emit documentReset();
    emit toast(tr("Opened %1").arg(fileName()));
    return true;
}

bool DocumentController::openProject(const QString &baseName)
{
    return open(projectsFolder() + QLatin1Char('/') + cleanBaseName(baseName) + QStringLiteral(".fabcad"));
}

bool DocumentController::save()
{
    if (m_filePath.isEmpty())
        return saveProjectAs(QStringLiteral("Untitled"));
    QString err;
    if (!fab::projectio::saveFile(*m_doc, m_filePath, &err)) {
        emit toast(err);
        return false;
    }
    m_doc->undoStack()->setClean();
    emit modifiedChanged();
    emit toast(tr("Saved %1.fabcad").arg(fileName()));
    return true;
}

bool DocumentController::saveAs(const QString &path)
{
    QString p = path;
    if (QFileInfo(p).suffix().compare(QLatin1String("fabcad"), Qt::CaseInsensitive) != 0)
        p += QStringLiteral(".fabcad");
    const QString prev = m_filePath;
    m_filePath = p;
    emit fileChanged();
    if (!save()) {
        m_filePath = prev;
        emit fileChanged();
        return false;
    }
    return true;
}

bool DocumentController::saveProjectAs(const QString &baseName)
{
    return saveAs(projectsFolder() + QLatin1Char('/') + cleanBaseName(baseName) + QStringLiteral(".fabcad"));
}

QStringList DocumentController::projectFiles() const
{
    QDir dir(projectsFolder());
    QStringList out;
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.fabcad")}, QDir::Files, QDir::Time))
        out.append(fi.completeBaseName());
    return out;
}

QString DocumentController::exportDrawing(const QString &format, bool includeTitleBlock, bool includeDimensions,
                                          bool includeConstruction)
{
    const QString ext = format.trimmed().toLower();
    const QString path = exportsFolder() + QLatin1Char('/') + cleanBaseName(fileName()) + QLatin1Char('.') + ext;
    return exportToPath(ext, path, includeTitleBlock, includeDimensions, includeConstruction) ? path : QString();
}

bool DocumentController::exportToPath(const QString &format, const QString &path, bool includeTitleBlock,
                                      bool includeDimensions, bool includeConstruction)
{
    const QString f = format.trimmed().toLower();
    QString err;
    bool ok = false;
    if (f == QLatin1String("dxf")) {
        fab::dxf::Options opt;
        opt.includeConstruction = includeConstruction;
        ok = fab::dxf::writeFile(*m_doc, path, opt, &err);
    } else {
        fab::exporter::Options opt;
        opt.titleBlock = includeTitleBlock;
        opt.dimensions = includeDimensions;
        opt.construction = includeConstruction;
        opt.title = fileName();
        opt.dpi = 300.0;
        if (f == QLatin1String("svg"))
            ok = fab::exporter::exportSvg(*m_doc, path, opt, &err);
        else if (f == QLatin1String("pdf"))
            ok = fab::exporter::exportPdf(*m_doc, path, opt, &err);
        else if (f == QLatin1String("png"))
            ok = fab::exporter::exportPng(*m_doc, path, opt, &err);
        else
            err = tr("Unsupported export format: %1").arg(format);
    }
    emit toast(ok ? tr("Exported %1").arg(QFileInfo(path).fileName()) : err);
    return ok;
}

// --- Editing & Constraints ----------------------------------------------------

void DocumentController::undo() { m_doc->undoStack()->undo(); }
void DocumentController::redo() { m_doc->undoStack()->redo(); }
void DocumentController::clearAll() { m_doc->clearAll(); }

void DocumentController::deleteSelected()
{
    if (m_selection.isEmpty())
        return;
    const QSet<fab::EntityId> eids = m_selection.entityIds();
    const QSet<fab::ConstraintId> cids = m_selection.constraints;
    setSelection({});
    if (!cids.isEmpty())
        m_doc->removeConstraints(QVector<fab::ConstraintId>(cids.cbegin(), cids.cend()));
    if (!eids.isEmpty())
        m_doc->removeEntities(QVector<fab::EntityId>(eids.cbegin(), eids.cend()));
}

void DocumentController::selectAll()
{
    fab::ui::Selection sel;
    for (const fab::Layer &l : m_doc->layers()) {
        if (!l.visible || l.locked)
            continue;
        for (const fab::Entity &e : l.entities)
            sel.refs.append({e.id, -1});
    }
    setSelection(sel);
}

void DocumentController::clearSelection() { setSelection({}); }

void DocumentController::toggleSelectionConstruction()
{
    const QSet<fab::EntityId> ids = m_selection.entityIds();
    if (ids.isEmpty())
        return;
    bool anyRegular = false;
    for (fab::EntityId id : ids) {
        if (const fab::Entity *e = m_doc->entity(id); e && !e->construction)
            anyRegular = true;
    }
    m_doc->setConstruction(QVector<fab::EntityId>(ids.cbegin(), ids.cend()), anyRegular);
}

void DocumentController::moveSelectionToActiveLayer()
{
    const QSet<fab::EntityId> ids = m_selection.entityIds();
    if (!ids.isEmpty())
        m_doc->moveEntitiesToLayer(QVector<fab::EntityId>(ids.cbegin(), ids.cend()), m_doc->activeLayerIndex());
}

void DocumentController::joinSelected()
{
    const QSet<fab::EntityId> ids = m_selection.entityIds();
    const fab::EditResult r = fab::modify::join(*m_doc, QVector<fab::EntityId>(ids.cbegin(), ids.cend()));
    if (!r.error.isEmpty()) {
        emit toast(r.error);
        return;
    }
    setSelection({});
    m_doc->applyEdit(r, tr("Join curves"));
    emit toast(tr("Welded %1 curves into %2 loop(s)").arg(r.removed.size()).arg(r.added.size()));
}

void DocumentController::addText(double xMm, double yMm, const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    if (!m_doc->addEntities({fab::Entity::makeText(QPointF(xMm, yMm), text.trimmed(), m_textSizeMm)}, tr("Add note")))
        emit toast(tr("Active layer is locked or hidden"));
}

bool DocumentController::canApplyConstraint(const QString &typeName) const
{
    fab::ConstraintType type;
    if (!fab::constraintTypeFromName(typeName, &type))
        return false;
    return fab::constraintApplicable(type, m_selection.refs, m_doc->lookup());
}

quint64 DocumentController::applyConstraint(const QString &typeName)
{
    fab::ConstraintType type;
    if (!fab::constraintTypeFromName(typeName, &type))
        return 0;
    if (!fab::constraintApplicable(type, m_selection.refs, m_doc->lookup())) {
        emit toast(tr("Select valid geometry for %1 first").arg(typeName));
        return 0;
    }
    fab::Constraint c;
    c.type = type;
    c.refs = m_selection.refs;
    if (c.isDimensional()) {
        const auto measured = fab::measureConstraint(type, c.refs, m_doc->lookup());
        c.value = measured.value_or(10.0);
    }
    const fab::ConstraintId cid = m_doc->addConstraint(c);
    if (!cid) {
        emit toast(tr("Could not add %1 constraint").arg(typeName));
        return 0;
    }
    if (c.isDimensional())
        emit editDimensionRequested(cid);
    else
        emit toast(tr("Applied %1").arg(typeName));
    return cid;
}

void DocumentController::removeConstraint(quint64 constraintId)
{
    m_doc->removeConstraints({constraintId});
}

QString DocumentController::constraintTitle(quint64 constraintId) const
{
    const fab::Constraint *c = m_doc->constraint(constraintId);
    if (!c)
        return tr("Dimension");
    using CT = fab::ConstraintType;
    switch (c->type) {
    case CT::Distance: return tr("Point Distance (%1)").arg(unit());
    case CT::PointLineDistance: return tr("Point-to-Line (%1)").arg(unit());
    case CT::Length: return tr("Line Length (%1)").arg(unit());
    case CT::Radius: return tr("Radius (%1)").arg(unit());
    case CT::Diameter: return tr("Diameter (%1)").arg(unit());
    case CT::Angle: return tr("Angle (deg)");
    default: return fab::constraintTypeName(c->type);
    }
}

QString DocumentController::constraintEditSeed(quint64 constraintId) const
{
    const fab::Constraint *c = m_doc->constraint(constraintId);
    if (!c)
        return {};
    if (c->type == fab::ConstraintType::Angle)
        return QString::number(c->value, 'g', 5);
    const double inDisplay = fab::mmToUnit(m_doc->page().toRealMm(c->value), m_doc->page().unit);
    return QString::number(inDisplay, 'g', 6);
}

bool DocumentController::constraintIsAngle(quint64 constraintId) const
{
    const fab::Constraint *c = m_doc->constraint(constraintId);
    return c && c->type == fab::ConstraintType::Angle;
}

bool DocumentController::setDimensionFromExpression(quint64 constraintId, const QString &expr)
{
    const fab::Constraint *c = m_doc->constraint(constraintId);
    if (!c || !c->isDimensional())
        return false;
    QString err;
    if (c->type == fab::ConstraintType::Angle) {
        const auto deg = fab::evaluateExpression(expr, &err);
        if (!deg || *deg < 0.0 || *deg > 180.0) {
            emit toast(err.isEmpty() ? tr("Angle must be between 0 and 180\u00B0") : err);
            return false;
        }
        return m_doc->setConstraintValue(constraintId, *deg);
    }
    const auto realMm = fab::evaluateLength(expr, m_doc->page().unit, &err);
    if (!realMm || *realMm <= 0.0) {
        emit toast(err.isEmpty() ? tr("Dimension must be positive") : err);
        return false;
    }
    const double paperMm = *realMm / m_doc->page().drawingScale;
    return m_doc->setConstraintValue(constraintId, paperMm);
}

QVariantMap DocumentController::previewExpression(const QString &expr, bool isAngle) const
{
    QVariantMap res;
    QString err;
    if (isAngle) {
        const auto v = fab::evaluateExpression(expr, &err);
        res[QStringLiteral("ok")] = v.has_value();
        res[QStringLiteral("text")] = v ? (QString::number(*v, 'f', 2) + QStringLiteral("\u00B0")) : err;
        res[QStringLiteral("value")] = v.value_or(0.0);
        return res;
    }
    const auto realMm = fab::evaluateLength(expr, m_doc->page().unit, &err);
    res[QStringLiteral("ok")] = realMm.has_value();
    if (realMm) {
        const double paperMm = *realMm / m_doc->page().drawingScale;
        res[QStringLiteral("text")] = m_doc->page().formatLength(paperMm);
        res[QStringLiteral("value")] = paperMm;
    } else {
        res[QStringLiteral("text")] = err;
        res[QStringLiteral("value")] = 0.0;
    }
    return res;
}

bool DocumentController::setParameterFromExpression(const QString &paramName, const QString &expr)
{
    QString err;
    if (paramName == QLatin1String("patternCount")) {
        const auto v = fab::evaluateExpression(expr, &err);
        if (!v || *v < 2) {
            emit toast(err.isEmpty() ? tr("Count must be at least 2") : err);
            return false;
        }
        setPatternCount(int(std::round(*v)));
        return true;
    }
    if (paramName == QLatin1String("polygonSides")) {
        const auto v = fab::evaluateExpression(expr, &err);
        if (!v || *v < 3 || *v > 36) {
            emit toast(err.isEmpty() ? tr("Sides must be between 3 and 36") : err);
            return false;
        }
        setPolygonSides(int(std::round(*v)));
        return true;
    }
    if (paramName == QLatin1String("rotateAngleDeg")) {
        const auto v = fab::evaluateExpression(expr, &err);
        if (!v || std::abs(*v) < 1e-6) {
            emit toast(err.isEmpty() ? tr("Enter a non-zero angle") : err);
            return false;
        }
        setRotateAngleDeg(*v);
        return true;
    }
    if (paramName == QLatin1String("scaleFactor")) {
        const auto v = fab::evaluateExpression(expr, &err);
        if (!v || *v <= 0) {
            emit toast(err.isEmpty() ? tr("Scale factor must be positive") : err);
            return false;
        }
        setScaleFactor(*v);
        return true;
    }
    if (paramName == QLatin1String("patternAngleDeg")) {
        const auto v = fab::evaluateExpression(expr, &err);
        if (!v || *v <= 0 || *v > 360.0) {
            emit toast(err.isEmpty() ? tr("Angle must be in (0, 360]") : err);
            return false;
        }
        setPatternAngleDeg(*v);
        return true;
    }
    const auto realMm = fab::evaluateLength(expr, m_doc->page().unit, &err);
    if (!realMm || *realMm <= 0) {
        emit toast(err.isEmpty() ? tr("Enter a positive value") : err);
        return false;
    }
    const double paperMm = *realMm / m_doc->page().drawingScale;
    if (paramName == QLatin1String("offsetMm"))
        setOffsetMm(paperMm);
    else if (paramName == QLatin1String("filletRadiusMm"))
        setFilletRadiusMm(paperMm);
    else if (paramName == QLatin1String("chamferDistMm"))
        setChamferDistMm(paperMm);
    else if (paramName == QLatin1String("textSizeMm"))
        setTextSizeMm(paperMm);
    else
        return false;
    return true;
}

QString DocumentController::formatLength(double paperMm) const
{
    return m_doc->page().formatLength(paperMm);
}

// --- Layers & Palette ---------------------------------------------------------

void DocumentController::addLayer(const QString &name)
{
    fab::Layer l;
    l.name = name;
    l.color = QColor(QStringLiteral("#000000"));
    l.lineWeightMm = 0.35;
    m_doc->addLayer(l);
}

void DocumentController::addPresetLayers()
{
    QSet<QString> existing;
    for (const fab::Layer &l : m_doc->layers())
        existing.insert(l.name);
    for (const fab::Layer &preset : fab::fabricationPresetLayers()) {
        if (!existing.contains(preset.name))
            m_doc->addLayer(preset);
    }
}

void DocumentController::removeLayer(int index)
{
    if (!m_doc->removeLayer(index))
        emit toast(tr("At least one layer is required"));
}

void DocumentController::renameLayer(int index, const QString &name) { m_doc->renameLayer(index, name); }
void DocumentController::moveLayer(int from, int to) { m_doc->moveLayer(from, to); }
void DocumentController::setActiveLayer(int index) { m_doc->setActiveLayerIndex(index); }

void DocumentController::setLayerVisible(int index, bool visible)
{
    m_doc->setLayerVisible(index, visible);
    if (!visible)
        pruneSelection();
}

void DocumentController::setLayerLocked(int index, bool locked)
{
    m_doc->setLayerLocked(index, locked);
    if (locked)
        pruneSelection();
}

void DocumentController::setLayerColor(int index, const QString &hexOrName)
{
    if (index < 0 || index >= m_doc->layerCount())
        return;
    const QColor c = QColor::fromString(hexOrName.trimmed());
    if (!c.isValid())
        return;
    fab::Layer props = m_doc->layer(index);
    props.color = c;
    m_doc->setLayerProps(index, props);
    addCustomSwatch(c.name(QColor::HexRgb));
}

void DocumentController::setLayerWeight(int index, double weightMm)
{
    if (index < 0 || index >= m_doc->layerCount())
        return;
    fab::Layer props = m_doc->layer(index);
    props.lineWeightMm = std::clamp(weightMm, 0.13, 1.0);
    m_doc->setLayerProps(index, props);
}

void DocumentController::setLayerDashed(int index, bool dashed)
{
    if (index < 0 || index >= m_doc->layerCount())
        return;
    fab::Layer props = m_doc->layer(index);
    props.dashed = dashed;
    m_doc->setLayerProps(index, props);
}

void DocumentController::addCustomSwatch(const QString &hex)
{
    const QColor c = QColor::fromString(hex.trimmed());
    if (!c.isValid())
        return;
    const QString norm = c.name(QColor::HexRgb).toUpper();
    if (gallery3Swatches().contains(norm) || m_customSwatches.contains(norm))
        return;
    m_customSwatches.prepend(norm);
    while (m_customSwatches.size() > 16)
        m_customSwatches.removeLast();
    emit customSwatchesChanged();
}

void DocumentController::loadDemoBracket()
{
    newDocument(297.0, 210.0, 1.0, QStringLiteral("mm"));

    // 1) Outer laser-cut mounting plate on Layer 0 ("Cut / Through", #E60000)
    m_doc->setActiveLayerIndex(0);
    fab::Entity lTop = fab::Entity::makeLine({50, 45}, {210, 45});
    fab::Entity lRight = fab::Entity::makeLine({210, 45}, {210, 155});
    fab::Entity lBot = fab::Entity::makeLine({210, 155}, {50, 155});
    fab::Entity lLeft = fab::Entity::makeLine({50, 155}, {50, 45});
    lTop.id = m_doc->allocateEntityId();
    lRight.id = m_doc->allocateEntityId();
    lBot.id = m_doc->allocateEntityId();
    lLeft.id = m_doc->allocateEntityId();

    fab::Entity bore = fab::Entity::makeCircle({145, 100}, 22.0);
    bore.id = m_doc->allocateEntityId();
    fab::Entity m1 = fab::Entity::makeCircle({68, 63}, 5.0);
    fab::Entity m2 = fab::Entity::makeCircle({68, 137}, 5.0);
    fab::Entity m3 = fab::Entity::makeCircle({192, 63}, 5.0);
    fab::Entity m4 = fab::Entity::makeCircle({192, 137}, 5.0);
    m1.id = m_doc->allocateEntityId();
    m2.id = m_doc->allocateEntityId();
    m3.id = m_doc->allocateEntityId();
    m4.id = m_doc->allocateEntityId();

    QVector<fab::Constraint> cs = {
        {0, fab::ConstraintType::Fixed, {{lTop.id, 0}}, 0.0, {}},
        {0, fab::ConstraintType::Coincident, {{lTop.id, 1}, {lRight.id, 0}}, 0.0, {}},
        {0, fab::ConstraintType::Coincident, {{lRight.id, 1}, {lBot.id, 0}}, 0.0, {}},
        {0, fab::ConstraintType::Coincident, {{lBot.id, 1}, {lLeft.id, 0}}, 0.0, {}},
        {0, fab::ConstraintType::Coincident, {{lLeft.id, 1}, {lTop.id, 0}}, 0.0, {}},
        {0, fab::ConstraintType::Horizontal, {{lTop.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Horizontal, {{lBot.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Vertical, {{lRight.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Vertical, {{lLeft.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Length, {{lTop.id, -1}}, 160.0, {0, -14}},
        {0, fab::ConstraintType::Length, {{lLeft.id, -1}}, 110.0, {-16, 0}},
        {0, fab::ConstraintType::Diameter, {{bore.id, -1}}, 44.0, {18, -18}},
        {0, fab::ConstraintType::Radius, {{m1.id, -1}}, 5.0, {18, 12}},
        {0, fab::ConstraintType::Equal, {{m1.id, -1}, {m2.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Equal, {{m1.id, -1}, {m3.id, -1}}, 0.0, {}},
        {0, fab::ConstraintType::Equal, {{m1.id, -1}, {m4.id, -1}}, 0.0, {}},
    };
    m_doc->addEntities({lTop, lRight, lBot, lLeft, bore, m1, m2, m3, m4}, tr("Demo bracket cut"), cs);

    // 2) Bend line on Layer 2 ("Bend / Fold", #008822)
    m_doc->setActiveLayerIndex(2);
    m_doc->addEntities({fab::Entity::makeLine({95, 45}, {95, 155})}, tr("Bend line"));

    // 3) Score part number & slot on Layer 1 ("Score / Etch", #0044CC)
    m_doc->setActiveLayerIndex(1);
    m_doc->addEntities({fab::Entity::makePolyline({{112, 58}, {178, 58}, {178, 70}, {112, 70}}, true),
                        fab::Entity::makeText({116, 61}, QStringLiteral("PN-4020 REV B"), 4.2)},
                       tr("Score label"));

    // 4) Centerlines on Layer 4 ("Construction / Ref", #7A7A7A dashed)
    m_doc->setActiveLayerIndex(4);
    fab::Entity cx = fab::Entity::makeLine({115, 100}, {175, 100});
    fab::Entity cy = fab::Entity::makeLine({145, 70}, {145, 130});
    cx.construction = true;
    cy.construction = true;
    m_doc->addEntities({cx, cy}, tr("Centerlines"));

    m_doc->setActiveLayerIndex(0);
    m_doc->undoStack()->setClean();
    emit modifiedChanged();
}

void DocumentController::pruneSelection()
{
    if (m_selection.isEmpty())
        return;
    fab::ui::Selection keep;
    for (const fab::EntityRef &r : m_selection.refs) {
        if (m_doc->isEditable(r.entity))
            keep.refs.append(r);
    }
    for (fab::ConstraintId cid : m_selection.constraints) {
        if (m_doc->constraint(cid))
            keep.constraints.insert(cid);
    }
    setSelection(keep);
}

QString DocumentController::cleanBaseName(const QString &name) const
{
    QString s = name.trimmed();
    s.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")), QStringLiteral("-"));
    return s.isEmpty() ? QStringLiteral("Untitled") : s;
}
