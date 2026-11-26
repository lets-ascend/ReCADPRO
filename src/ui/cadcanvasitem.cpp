#include "cadcanvasitem.h"

#include "annotations.h"
#include "document.h"
#include "documentcontroller.h"
#include "geometry.h"

#include <QDateTime>
#include <QFont>
#include <QFontMetricsF>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGSimpleRectNode>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QSGVertexColorMaterial>
#include <QScreen>
#include <QTabletEvent>

#include <algorithm>
#include <cmath>

using namespace fab;

namespace {

constexpr double kMinScale = 0.25;
constexpr double kMaxScale = 180.0;
constexpr double kSnapRadiusPx = 15.0;
constexpr qint64 kPalmRejectAfterLiftMs = 150;

// Indexed colored-triangle batch builder for QSGGeometryNode.
struct TriBatch {
    QVector<QSGGeometry::ColoredPoint2D> v;
    QVector<quint32> idx;

    quint32 push(QPointF p, uchar r, uchar g, uchar b, uchar a = 255)
    {
        const auto i = static_cast<quint32>(v.size());
        QSGGeometry::ColoredPoint2D pt;
        pt.set(float(p.x()), float(p.y()), r, g, b, a);
        v.append(pt);
        return i;
    }

    void addTri(QPointF a, QPointF b, QPointF c, const QColor &col)
    {
        const uchar r = col.red(), g = col.green(), bl = col.blue();
        const quint32 i0 = push(a, r, g, bl);
        const quint32 i1 = push(b, r, g, bl);
        const quint32 i2 = push(c, r, g, bl);
        idx.append(i0);
        idx.append(i1);
        idx.append(i2);
    }

    void addQuad(QPointF a, QPointF b, QPointF c, QPointF d, const QColor &col)
    {
        const uchar r = col.red(), g = col.green(), bl = col.blue();
        const quint32 i0 = push(a, r, g, bl);
        const quint32 i1 = push(b, r, g, bl);
        const quint32 i2 = push(c, r, g, bl);
        const quint32 i3 = push(d, r, g, bl);
        idx.append(i0);
        idx.append(i1);
        idx.append(i2);
        idx.append(i0);
        idx.append(i2);
        idx.append(i3);
    }

    void addRect(const QRectF &rc, const QColor &col)
    {
        addQuad(rc.topLeft(), rc.topRight(), rc.bottomRight(), rc.bottomLeft(), col);
    }

    void addSegment(QPointF a, QPointF b, double widthPx, const QColor &col)
    {
        const QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-4)
            return;
        const double hw = std::max(0.6, widthPx * 0.5);
        const QPointF u = d / len;
        const QPointF n(-u.y() * hw, u.x() * hw);
        const QPointF cap = u * (hw * 0.35);
        addQuad(a - cap + n, b + cap + n, b + cap - n, a - cap - n, col);
    }

    void addStrokeRect(const QRectF &rc, double widthPx, const QColor &col)
    {
        const QRectF r = rc.normalized();
        addSegment(r.topLeft(), r.topRight(), widthPx, col);
        addSegment(r.topRight(), r.bottomRight(), widthPx, col);
        addSegment(r.bottomRight(), r.bottomLeft(), widthPx, col);
        addSegment(r.bottomLeft(), r.topLeft(), widthPx, col);
    }

    void addDisc(QPointF c, double radiusPx, const QColor &col, int sides = 12)
    {
        const uchar r = col.red(), g = col.green(), bl = col.blue();
        const quint32 centerIdx = push(c, r, g, bl);
        quint32 firstIdx = 0, prevIdx = 0;
        for (int i = 0; i <= sides; ++i) {
            const double ang = 2.0 * geom::kPi * i / sides;
            const quint32 cur = push(c + QPointF(std::cos(ang) * radiusPx, std::sin(ang) * radiusPx), r, g, bl);
            if (i == 0) {
                firstIdx = cur;
            } else {
                idx.append(centerIdx);
                idx.append(prevIdx);
                idx.append(cur);
            }
            prevIdx = cur;
        }
        (void)firstIdx;
    }

    void addCircleOutline(QPointF c, double radiusPx, double widthPx, bool dashed, const QColor &col)
    {
        const int segs = std::clamp(int(std::ceil(radiusPx * 0.65)), 24, 144);
        QVector<QPointF> pts;
        pts.reserve(segs + 1);
        for (int i = 0; i <= segs; ++i) {
            const double a = 2.0 * geom::kPi * i / segs;
            pts.append(c + QPointF(std::cos(a) * radiusPx, std::sin(a) * radiusPx));
        }
        addPolyline(pts, false, widthPx, dashed, col);
    }

    void addPolyline(const QVector<QPointF> &pts, bool closed, double widthPx, bool dashed, const QColor &col)
    {
        if (pts.size() < 2)
            return;
        const int count = closed ? int(pts.size()) : int(pts.size()) - 1;
        if (!dashed) {
            for (int i = 0; i < count; ++i)
                addSegment(pts[i], pts[(i + 1) % pts.size()], widthPx, col);
            return;
        }
        const double dashPx = std::max(7.0, widthPx * 4.5);
        const double gapPx = std::max(4.5, widthPx * 3.0);
        const double period = dashPx + gapPx;
        double phase = 0.0;
        for (int i = 0; i < count; ++i) {
            const QPointF a = pts[i];
            const QPointF b = pts[(i + 1) % pts.size()];
            const double segLen = geom::distance(a, b);
            if (segLen < 1e-4)
                continue;
            const QPointF dir = (b - a) / segLen;
            double pos = 0.0;
            while (pos < segLen) {
                const double inCycle = std::fmod(phase, period);
                if (inCycle < dashPx) {
                    const double step = std::min(dashPx - inCycle, segLen - pos);
                    addSegment(a + dir * pos, a + dir * (pos + step), widthPx, col);
                    pos += step;
                    phase += step;
                } else {
                    const double step = std::min(period - inCycle, segLen - pos);
                    pos += step;
                    phase += step;
                }
            }
        }
    }

    void addPressureStroke(const QVector<QPointF> &pts, const QVector<float> &pressure, double baseWidthPx,
                           const QColor &col)
    {
        if (pts.isEmpty())
            return;
        auto widthAt = [&](int i) {
            const float pr = i < pressure.size() ? std::clamp(pressure[i], 0.0f, 1.0f) : 1.0f;
            return std::max(1.0, baseWidthPx * (0.35 + 0.65 * double(pr)));
        };
        if (pts.size() == 1) {
            addDisc(pts[0], widthAt(0) * 0.5, col, 8);
            return;
        }
        for (int i = 1; i < pts.size(); ++i) {
            const double w = 0.5 * (widthAt(i - 1) + widthAt(i));
            addSegment(pts[i - 1], pts[i], w, col);
        }
    }

    void uploadTo(QSGGeometryNode *node) const
    {
        auto *geom = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), v.size(), idx.size(),
                                     QSGGeometry::UnsignedIntType);
        geom->setDrawingMode(QSGGeometry::DrawTriangles);
        if (!v.isEmpty())
            std::memcpy(geom->vertexDataAsColoredPoint2D(), v.constData(),
                        size_t(v.size()) * sizeof(QSGGeometry::ColoredPoint2D));
        if (!idx.isEmpty())
            std::memcpy(geom->indexDataAsUInt(), idx.constData(), size_t(idx.size()) * sizeof(quint32));
        node->setGeometry(geom);
        node->setFlag(QSGNode::OwnsGeometry, true);
        node->markDirty(QSGNode::DirtyGeometry);
    }
};

struct CanvasSceneNode : public QSGNode {
    QSGSimpleRectNode *desk = nullptr;
    QSGGeometryNode *committed = nullptr;
    QSGNode *labels = nullptr;
    QSGGeometryNode *preview = nullptr;

    CanvasSceneNode()
    {
        desk = new QSGSimpleRectNode();
        committed = new QSGGeometryNode();
        committed->setMaterial(new QSGVertexColorMaterial());
        committed->setFlag(QSGNode::OwnsMaterial, true);
        committed->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0));
        committed->setFlag(QSGNode::OwnsGeometry, true);

        labels = new QSGNode();

        preview = new QSGGeometryNode();
        preview->setMaterial(new QSGVertexColorMaterial());
        preview->setFlag(QSGNode::OwnsMaterial, true);
        preview->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0));
        preview->setFlag(QSGNode::OwnsGeometry, true);

        appendChildNode(desk);
        appendChildNode(committed);
        appendChildNode(labels);
        appendChildNode(preview);
    }
};

double gridMmForPreset(const QString &preset)
{
    const QString s = preset.trimmed().toLower();
    if (s == QLatin1String("1mm")) return 1.0;
    if (s == QLatin1String("5mm")) return 5.0;
    if (s == QLatin1String("10mm")) return 10.0;
    if (s == QLatin1String("1/16\"")) return 25.4 / 16.0;
    if (s == QLatin1String("1/8\"")) return 25.4 / 8.0;
    if (s == QLatin1String("1/4\"")) return 25.4 / 4.0;
    return 5.0;
}

QColor dofColor(DofState st)
{
    switch (st) {
    case DofState::Over: return QColor(220, 0, 0);     // Red: conflicting / redundant
    case DofState::Full: return QColor(0, 120, 34);    // Emerald green: fully constrained
    case DofState::Under: return QColor(0, 76, 214);   // Cobalt blue: under-constrained
    }
    return QColor(0, 0, 0);
}

// Draws the Magnified Snap Loupe 60 px above nibPos in pure 1-bit black/white.
void appendSnapLoupe(TriBatch &b, QPointF snapPx, QPointF nibPx, SnapKind kind, const QRectF &viewport)
{
    const QColor black(0, 0, 0), white(255, 255, 255);
    // Target crosshair at the exact snap point
    b.addSegment(snapPx + QPointF(-8, 0), snapPx + QPointF(8, 0), 2.0, black);
    b.addSegment(snapPx + QPointF(0, -8), snapPx + QPointF(0, 8), 2.0, black);

    // HUD reticle box offset 60px above nib tip so physical marker nib never hides it
    const double boxHalf = 22.0;
    QPointF center(std::clamp(nibPx.x(), boxHalf + 6.0, std::max(boxHalf + 6.0, viewport.width() - boxHalf - 6.0)),
                   nibPx.y() - 60.0);
    if (center.y() < boxHalf + 6.0)
        center.setY(nibPx.y() + 60.0);

    // Leader from snap target to loupe bottom
    b.addSegment(snapPx, QPointF(center.x(), center.y() + (center.y() < nibPx.y() ? boxHalf : -boxHalf)), 1.4, black);

    const QRectF box(center.x() - boxHalf, center.y() - boxHalf, boxHalf * 2.0, boxHalf * 2.0);
    b.addRect(box.adjusted(-2, -2, 2, 2), black);
    b.addRect(box, white);

    const double r = 10.0;
    switch (kind) {
    case SnapKind::Endpoint:
        b.addStrokeRect(QRectF(center.x() - r, center.y() - r, 2 * r, 2 * r), 2.6, black);
        break;
    case SnapKind::Midpoint: {
        const QVector<QPointF> tri = {center + QPointF(0, -r), center + QPointF(r, r * 0.85),
                                      center + QPointF(-r, r * 0.85)};
        b.addPolyline(tri, true, 2.6, false, black);
        break;
    }
    case SnapKind::Center:
        b.addCircleOutline(center, r, 2.5, false, black);
        b.addDisc(center, 2.5, black, 8);
        break;
    case SnapKind::Quadrant: {
        const QVector<QPointF> dia = {center + QPointF(0, -r), center + QPointF(r, 0), center + QPointF(0, r),
                                      center + QPointF(-r, 0)};
        b.addPolyline(dia, true, 2.5, false, black);
        break;
    }
    case SnapKind::Intersection:
        b.addSegment(center + QPointF(-r, -r), center + QPointF(r, r), 2.8, black);
        b.addSegment(center + QPointF(-r, r), center + QPointF(r, -r), 2.8, black);
        break;
    case SnapKind::Perpendicular:
        b.addSegment(center + QPointF(-r, r * 0.8), center + QPointF(r, r * 0.8), 2.6, black);
        b.addSegment(center + QPointF(0, r * 0.8), center + QPointF(0, -r * 0.9), 2.6, black);
        b.addSegment(center + QPointF(0, r * 0.8 - 6), center + QPointF(6, r * 0.8 - 6), 1.8, black);
        b.addSegment(center + QPointF(6, r * 0.8 - 6), center + QPointF(6, r * 0.8), 1.8, black);
        break;
    case SnapKind::Grid:
        b.addSegment(center + QPointF(-r, 0), center + QPointF(r, 0), 2.4, black);
        b.addSegment(center + QPointF(0, -r), center + QPointF(0, r), 2.4, black);
        break;
    default:
        b.addDisc(center, 4.0, black, 10);
        break;
    }
}

} // namespace

CadCanvasItem::CadCanvasItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setClip(true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);

    m_snapSettings.gridMm = 5.0;
    m_snapSettings.grid = false;

    m_panZoomSettleTimer.setSingleShot(true);
    m_panZoomSettleTimer.setInterval(130);
    connect(&m_panZoomSettleTimer, &QTimer::timeout, this, [this] {
        if (m_panZoomMono) {
            m_panZoomMono = false;
            emit interactingChanged();
            markCommittedDirty();
        }
    });

    m_palmUnlockTimer.setSingleShot(true);
    m_palmUnlockTimer.setInterval(int(kPalmRejectAfterLiftMs) + 10);
    connect(&m_palmUnlockTimer, &QTimer::timeout, this, &CadCanvasItem::touchAllowedChanged);

    // Start raw Linux evdev reader when running on Paper Pro hardware.
    if (input::StylusInputThread::isSupported()) {
        m_evdev = new input::StylusInputThread(this);
        const QString calPath = QStringLiteral("/home/root/fabcad/calibration.json");
        m_evdev->setCalibration(input::Calibration::load(calPath));
        connect(m_evdev, &input::StylusInputThread::deviceOpened, this, [this](const QString &, const QString &) {
            m_evdevActive = true;
        });
        connect(m_evdev, &input::StylusInputThread::sample, this, &CadCanvasItem::onEvdevSample, Qt::QueuedConnection);
        m_evdev->start();
    }

    setTool(QStringLiteral("line"));
}

CadCanvasItem::~CadCanvasItem()
{
    if (m_evdev) {
        m_evdev->stop();
        m_evdev->wait(500);
    }
    m_tempEraser.reset();
    m_tool.reset();
    clearTextures();
}

void CadCanvasItem::setController(DocumentController *c)
{
    if (m_controller == c)
        return;
    if (m_controller) {
        disconnect(m_controller, nullptr, this, nullptr);
        disconnect(m_controller->document(), nullptr, this, nullptr);
    }
    m_controller = c;
    if (m_controller) {
        Document *doc = m_controller->document();
        connect(doc, &Document::contentChanged, this, [this] { markCommittedDirty(); });
        connect(doc, &Document::layersChanged, this, [this] { markCommittedDirty(); });
        connect(doc, &Document::constraintsChanged, this, [this] { markCommittedDirty(); });
        connect(doc, &Document::pageChanged, this, [this] { markCommittedDirty(); });
        connect(doc, &Document::statusChanged, this, [this] { markCommittedDirty(); });
        connect(m_controller, &DocumentController::selectionChanged, this, [this] { markCommittedDirty(); });
        connect(m_controller, &DocumentController::statusColorModeChanged, this, [this] { markCommittedDirty(); });
        connect(m_controller, &DocumentController::documentReset, this, [this] {
            cancelTool();
            if (m_controller->document()->view().isSet()) {
                m_scale = m_controller->document()->view().pxPerMm;
                m_offset = m_controller->document()->view().offsetPx;
                m_viewInitialized = true;
                emit viewChanged();
                markCommittedDirty();
            } else {
                zoomToFit();
            }
        });
    }
    cancelTool();
    zoomToFit();
    emit controllerChanged();
}

void CadCanvasItem::setTool(const QString &id)
{
    if (id == m_toolId && m_tool)
        return;
    std::unique_ptr<ui::Tool> next = ui::createTool(id, *this);
    if (!next)
        return;
    if (m_tool)
        m_tool->cancel();
    m_hiddenIds.clear();
    m_tool = std::move(next);
    m_toolId = id;
    m_snap = SnapResult{};
    setReadout(QString());
    emit toolChanged();
    syncToolState();
    markCommittedDirty();
    markPreviewDirty();
}

bool CadCanvasItem::touchAllowed() const
{
    if (m_penInProximity || m_pointerDown)
        return false;
    if (m_hasPenLift && m_penLiftTimer.elapsed() < kPalmRejectAfterLiftMs)
        return false;
    return true;
}

int CadCanvasItem::zoomPercent() const
{
    return int(std::round(100.0 * m_scale / trueScalePxPerMm()));
}

void CadCanvasItem::setOrthoLock(bool on)
{
    if (m_orthoLock == on)
        return;
    m_orthoLock = on;
    emit orthoLockChanged();
}

void CadCanvasItem::setSnapToGrid(bool on)
{
    if (m_snapSettings.grid == on)
        return;
    m_snapSettings.grid = on;
    emit snapChanged();
}

void CadCanvasItem::setSnapToObjects(bool on)
{
    if (m_snapObjects == on)
        return;
    m_snapObjects = on;
    m_snapSettings.endpoint = on;
    m_snapSettings.midpoint = on;
    m_snapSettings.center = on;
    m_snapSettings.quadrant = on;
    m_snapSettings.intersection = on;
    m_snapSettings.perpendicular = on;
    emit snapChanged();
}

QStringList CadCanvasItem::gridPresets() const
{
    return {QStringLiteral("1mm"),    QStringLiteral("5mm"),   QStringLiteral("10mm"),
            QStringLiteral("1/16\""), QStringLiteral("1/8\""), QStringLiteral("1/4\"")};
}

void CadCanvasItem::setGridPreset(const QString &preset)
{
    const double mm = gridMmForPreset(preset);
    if (m_gridPreset == preset && qFuzzyCompare(m_snapSettings.gridMm, mm))
        return;
    m_gridPreset = preset;
    m_snapSettings.gridMm = mm;
    markCommittedDirty();
    emit gridChanged();
}

void CadCanvasItem::setShowGrid(bool on)
{
    if (m_showGrid == on)
        return;
    m_showGrid = on;
    markCommittedDirty();
    emit gridChanged();
}

void CadCanvasItem::setShowGlyphs(bool on)
{
    if (m_showGlyphs == on)
        return;
    m_showGlyphs = on;
    markCommittedDirty();
    emit showGlyphsChanged();
}

// --- Camera & Gestures --------------------------------------------------------

double CadCanvasItem::trueScalePxPerMm() const
{
#ifdef FAB_DEVICE
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    return kPaperProPxPerMm / dpr;
#else
    if (window() && window()->screen()) {
        const double ppi = window()->screen()->physicalDotsPerInch();
        if (ppi > 50.0 && ppi < 700.0)
            return ppi / kMmPerInch;
    }
    return kPaperProPxPerMm;
#endif
}

void CadCanvasItem::zoomToFit()
{
    if (!m_controller || width() < 20.0 || height() < 20.0)
        return;
    const QSizeF page = m_controller->document()->page().sizeMm;
    const double margin = 28.0;
    const double s = std::min((width() - 2 * margin) / page.width(), (height() - 2 * margin) / page.height());
    m_scale = std::clamp(s, kMinScale, kMaxScale);
    m_offset = QPointF((width() - page.width() * m_scale) * 0.5, (height() - page.height() * m_scale) * 0.5);
    m_viewInitialized = true;
    syncViewToDocument();
    emit viewChanged();
    markCommittedDirty();
}

void CadCanvasItem::zoomToTrueScale()
{
    zoomAt(trueScalePxPerMm() / m_scale, QPointF(width() * 0.5, height() * 0.5), false);
}

void CadCanvasItem::zoomIn() { zoomAt(1.25, QPointF(width() * 0.5, height() * 0.5), false); }
void CadCanvasItem::zoomOut() { zoomAt(0.8, QPointF(width() * 0.5, height() * 0.5), false); }

void CadCanvasItem::zoomAt(double factor, QPointF centerPx, bool interactiveMono)
{
    const double next = std::clamp(m_scale * factor, kMinScale, kMaxScale);
    if (qFuzzyCompare(next, m_scale))
        return;
    const double f = next / m_scale;
    m_offset = centerPx - (centerPx - m_offset) * f;
    m_scale = next;
    syncViewToDocument();
    if (interactiveMono) {
        if (!m_panZoomMono) {
            m_panZoomMono = true;
            emit interactingChanged();
        }
        m_panZoomSettleTimer.start();
    }
    emit viewChanged();
    markCommittedDirty();
}

void CadCanvasItem::beginTouchNavigation()
{
    if (!touchAllowed())
        return;
    if (!m_panZoomMono) {
        m_panZoomMono = true;
        emit interactingChanged();
    }
    m_panZoomSettleTimer.stop();
}

void CadCanvasItem::panByPixels(double dx, double dy)
{
    if (!touchAllowed())
        return;
    m_offset += QPointF(dx, dy);
    syncViewToDocument();
    if (!m_panZoomMono) {
        m_panZoomMono = true;
        emit interactingChanged();
    }
    m_panZoomSettleTimer.start();
    emit viewChanged();
    markCommittedDirty();
}

void CadCanvasItem::pinchBy(double scaleFactor, double centerX, double centerY)
{
    if (!touchAllowed() || scaleFactor <= 0.0)
        return;
    zoomAt(scaleFactor, QPointF(centerX, centerY), true);
}

void CadCanvasItem::endTouchNavigation()
{
    m_panZoomSettleTimer.start(60);
}

void CadCanvasItem::syncViewToDocument()
{
    if (m_controller)
        m_controller->document()->setView(ViewState{m_scale, m_offset});
}

void CadCanvasItem::cancelTool()
{
    if (ui::Tool *t = activeTool())
        t->cancel();
    m_hiddenIds.clear();
    m_snap = SnapResult{};
    syncToolState();
    markCommittedDirty();
    markPreviewDirty();
}

void CadCanvasItem::finishTool()
{
    if (ui::Tool *t = activeTool())
        t->finish();
    m_hiddenIds.clear();
    syncToolState();
    markCommittedDirty();
    markPreviewDirty();
}

// --- ToolHost -----------------------------------------------------------------

Document *CadCanvasItem::document() const { return m_controller ? m_controller->document() : nullptr; }

double CadCanvasItem::previewWeightMm() const
{
    return m_controller ? m_controller->activeLayerWeight() : 0.35;
}

void CadCanvasItem::updatePreview() { markPreviewDirty(); }

void CadCanvasItem::setReadout(const QString &text)
{
    if (m_readout == text)
        return;
    m_readout = text;
    emit readoutChanged();
}

void CadCanvasItem::showMessage(const QString &text)
{
    if (m_controller && !text.isEmpty())
        emit m_controller->toast(text);
}

void CadCanvasItem::requestText(const QPointF &mm) { emit textRequested(mm.x(), mm.y()); }

void CadCanvasItem::requestDimensionValue(ConstraintId id)
{
    if (m_controller)
        emit m_controller->editDimensionRequested(id);
}

bool CadCanvasItem::canEditActiveLayer()
{
    Document *doc = document();
    if (!doc)
        return false;
    if (doc->isActiveLayerEditable())
        return true;
    const Layer &l = doc->layer(doc->activeLayerIndex());
    showMessage(l.locked ? tr("Layer \"%1\" is locked").arg(l.name) : tr("Layer \"%1\" is hidden").arg(l.name));
    return false;
}

ui::Selection CadCanvasItem::selection() const
{
    return m_controller ? m_controller->selection() : ui::Selection{};
}

void CadCanvasItem::setSelection(const ui::Selection &s)
{
    if (m_controller)
        m_controller->setSelection(s);
}

void CadCanvasItem::setHidden(const QSet<EntityId> &ids)
{
    if (m_hiddenIds == ids)
        return;
    m_hiddenIds = ids;
    markCommittedDirty();
}

double CadCanvasItem::toolParam(const QString &name) const
{
    return m_controller ? m_controller->toolParam(name) : 0.0;
}

// --- Scenegraph Rendering (QSGNode) -------------------------------------------

void CadCanvasItem::markCommittedDirty()
{
    m_committedDirty = true;
    update();
}

void CadCanvasItem::markPreviewDirty()
{
    m_previewDirty = true;
    update();
}

QSGTexture *CadCanvasItem::textureForText(const QString &text, int pixelSize, const QColor &fg, const QColor &bg,
                                          QSizeF *logicalSizeOut)
{
    if (!window() || text.isEmpty())
        return nullptr;
    const double dpr = window()->effectiveDevicePixelRatio();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                            .arg(text)
                            .arg(pixelSize)
                            .arg(fg.rgba(), 8, 16)
                            .arg(bg.rgba(), 8, 16)
                            .arg(int(dpr * 100));
    QFont font;
    font.setStyleHint(QFont::SansSerif);
    font.setWeight(QFont::DemiBold);
    font.setPixelSize(std::clamp(pixelSize, 9, 96));
    const QFontMetricsF fm(font);
    const QRectF br = fm.boundingRect(QRectF(0, 0, 2000, 1000), Qt::AlignLeft | Qt::AlignTop, text);
    const double pad = bg.alpha() > 0 ? 4.0 : 1.0;
    const QSizeF logical(std::ceil(br.width() + pad * 2.0), std::ceil(br.height() + pad * 2.0));
    if (logicalSizeOut)
        *logicalSizeOut = logical;

    if (auto *cached = m_textCache.value(key, nullptr))
        return cached;

    if (m_textCache.size() > 512)
        clearTextures();

    QImage img(QSize(std::max(1, int(std::ceil(logical.width() * dpr))),
                     std::max(1, int(std::ceil(logical.height() * dpr)))),
               QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(bg);
    QPainter p(&img);
    p.setRenderHint(QPainter::TextAntialiasing, false); // crisp e-ink edges
    if (bg.alpha() > 0) {
        p.setPen(QPen(fg, 1.0));
        p.drawRect(QRectF(0.5, 0.5, logical.width() - 1.0, logical.height() - 1.0));
    }
    p.setFont(font);
    p.setPen(fg);
    p.drawText(QRectF(pad, pad, logical.width() - 2 * pad, logical.height() - 2 * pad), Qt::AlignCenter, text);
    p.end();

    QSGTexture *tex = window()->createTextureFromImage(img);
    if (tex)
        m_textCache.insert(key, tex);
    return tex;
}

void CadCanvasItem::clearTextures()
{
    qDeleteAll(m_textCache);
    m_textCache.clear();
}

void CadCanvasItem::releaseResources()
{
    clearTextures();
}

QSGNode *CadCanvasItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    QElapsedTimer frameTimer;
    frameTimer.start();

    auto *root = static_cast<CanvasSceneNode *>(oldNode);
    if (!root) {
        root = new CanvasSceneNode();
        m_committedDirty = true;
        m_previewDirty = true;
    }

    const QRectF vp = boundingRect();
    const QColor black(0, 0, 0), white(255, 255, 255);
    root->desk->setRect(vp);
    root->desk->setColor(m_panZoomMono ? white : QColor(232, 232, 232));

    const Document *doc = document();
    if (!doc)
        return root;

    // 1. Committed geometry pass (rebuilt ONLY on document/layer/camera settle,
    //    NEVER while dragging the stylus!)
    if (m_committedDirty) {
        TriBatch batch;
        const QSizeF pageMm = doc->page().sizeMm;
        const QRectF pagePx(toScreen({0, 0}), toScreen({pageMm.width(), pageMm.height()}));
        batch.addRect(pagePx, white);

        // Grid (clipped to the paper sheet)
        if (m_showGrid && !m_panZoomMono) {
            const double gMm = m_snapSettings.gridMm;
            const double gPx = gMm * m_scale;
            if (gPx >= 6.0) {
                const QColor minorCol(214, 214, 214), majorCol(176, 176, 176);
                const int nx = int(std::floor(pageMm.width() / gMm));
                const int ny = int(std::floor(pageMm.height() / gMm));
                for (int i = 1; i <= nx; ++i) {
                    const double x = toScreen({i * gMm, 0}).x();
                    batch.addSegment({x, pagePx.top()}, {x, pagePx.bottom()}, 1.0, i % 5 == 0 ? majorCol : minorCol);
                }
                for (int j = 1; j <= ny; ++j) {
                    const double y = toScreen({0, j * gMm}).y();
                    batch.addSegment({pagePx.left(), y}, {pagePx.right(), y}, 1.0, j % 5 == 0 ? majorCol : minorCol);
                }
            }
        }
        batch.addStrokeRect(pagePx, 1.8, black);

        // Clear and rebuild text label texture nodes alongside committed pass
        while (QSGNode *child = root->labels->firstChild()) {
            root->labels->removeChildNode(child);
            delete child;
        }

        const bool useStatusColors = m_controller && m_controller->statusColorMode();
        const auto &dofMap = doc->status().entityState;

        for (const Layer &layer : doc->layers()) {
            if (!layer.visible)
                continue;
            const double layerPx = std::max(1.4, layer.lineWeightMm * m_scale);
            for (const Entity &e : layer.entities) {
                if (m_hiddenIds.contains(e.id) || !e.isValid())
                    continue;
                const QColor col = m_panZoomMono
                                       ? black
                                       : (useStatusColors && e.isParametric()
                                              ? dofColor(dofMap.value(e.id, DofState::Under))
                                              : layer.color);
                const bool dashed = layer.dashed || e.construction;

                switch (e.type) {
                case EntityType::Point: {
                    const QPointF p = toScreen(e.pts[0]);
                    batch.addSegment(p + QPointF(-5, 0), p + QPointF(5, 0), 2.0, col);
                    batch.addSegment(p + QPointF(0, -5), p + QPointF(0, 5), 2.0, col);
                    break;
                }
                case EntityType::Line:
                    batch.addPolyline({toScreen(e.pts[0]), toScreen(e.pts[1])}, false, layerPx, dashed, col);
                    break;
                case EntityType::Circle:
                    batch.addCircleOutline(toScreen(e.pts[0]), e.radius * m_scale, layerPx, dashed, col);
                    break;
                case EntityType::Arc: {
                    QVector<QPointF> sp;
                    for (const QPointF &pt : e.polyline(2.5))
                        sp.append(toScreen(pt));
                    batch.addPolyline(sp, false, layerPx, dashed, col);
                    break;
                }
                case EntityType::Polyline: {
                    QVector<QPointF> sp;
                    for (const QPointF &pt : e.pts)
                        sp.append(toScreen(pt));
                    batch.addPolyline(sp, e.closed, layerPx, dashed, col);
                    break;
                }
                case EntityType::Stroke: {
                    QVector<QPointF> sp;
                    sp.reserve(e.pts.size());
                    for (const QPointF &pt : e.pts)
                        sp.append(toScreen(pt));
                    batch.addPressureStroke(sp, e.pressure, layerPx, col);
                    break;
                }
                case EntityType::Text: {
                    if (m_panZoomMono)
                        break;
                    QSizeF sz;
                    const int pxSz = std::clamp(int(std::round(e.textSizeMm * m_scale)), 10, 72);
                    if (QSGTexture *tex = textureForText(e.text, pxSz, col, Qt::transparent, &sz)) {
                        auto *tn = new QSGSimpleTextureNode();
                        tn->setTexture(tex);
                        tn->setRect(QRectF(toScreen(e.pts[0]), sz));
                        root->labels->appendChildNode(tn);
                    }
                    break;
                }
                }
            }
        }

        // Non-dimensional constraint glyphs (drawn below dimension value labels)
        if (m_showGlyphs && !m_panZoomMono) {
            for (const ConstraintGlyph &gl : buildConstraintGlyphs(*doc, mmPerPx())) {
                const ConstraintState cst = doc->status().constraintState.value(gl.id, ConstraintState::Ok);
                const QColor fg = cst == ConstraintState::Conflicting ? QColor(220, 0, 0) : black;
                QSizeF sz;
                if (QSGTexture *tex = textureForText(gl.symbol, 11, fg, QColor(245, 245, 245), &sz)) {
                    auto *tn = new QSGSimpleTextureNode();
                    tn->setTexture(tex);
                    const QPointF c = toScreen(gl.anchorMm);
                    tn->setRect(QRectF(c.x() - sz.width() * 0.5, c.y() - sz.height() * 0.5, sz.width(), sz.height()));
                    root->labels->appendChildNode(tn);
                }
            }
        }

        // Driving dimensions
        const QColor dimBaseCol = m_panZoomMono ? black : QColor(0x80, 0x00, 0x80);
        const QSet<ConstraintId> selDims = selection().constraints;
        for (const DimensionGraphic &dg : buildDimensionGraphics(*doc, 3.4)) {
            const ConstraintState cst = doc->status().constraintState.value(dg.id, ConstraintState::Ok);
            const QColor col = m_panZoomMono
                                   ? black
                                   : (cst == ConstraintState::Conflicting ? QColor(220, 0, 0) : dimBaseCol);
            const double lw = selDims.contains(dg.id) ? 2.4 : 1.4;
            for (const QLineF &ln : dg.lines)
                batch.addSegment(toScreen(ln.p1()), toScreen(ln.p2()), lw, col);
            for (const QPolygonF &ar : dg.arrows) {
                if (ar.size() >= 3)
                    batch.addTri(toScreen(ar[0]), toScreen(ar[1]), toScreen(ar[2]), col);
            }
            if (!m_panZoomMono && !dg.label.isEmpty()) {
                QSizeF sz;
                if (QSGTexture *tex = textureForText(dg.label, 14, col, white, &sz)) {
                    auto *tn = new QSGSimpleTextureNode();
                    tn->setTexture(tex);
                    const QPointF c = toScreen(dg.labelPos);
                    tn->setRect(QRectF(c.x() - sz.width() * 0.5, c.y() - sz.height() * 0.5, sz.width(), sz.height()));
                    root->labels->appendChildNode(tn);
                }
            }
        }

        // Selection highlights & control handles
        const ui::Selection sel = selection();
        for (const EntityRef &r : sel.refs) {
            const Entity *e = doc->entity(r.entity);
            if (!e || m_hiddenIds.contains(e->id))
                continue;
            if (r.handle >= 0) {
                const QPointF hp = toScreen(e->handlePos(r.handle));
                batch.addRect(QRectF(hp.x() - 6, hp.y() - 6, 12, 12), black);
                batch.addRect(QRectF(hp.x() - 3, hp.y() - 3, 6, 6), white);
            } else {
                const QRectF b = e->bounds();
                const QRectF sp(toScreen(b.topLeft()) - QPointF(5, 5), toScreen(b.bottomRight()) + QPointF(5, 5));
                batch.addPolyline({sp.topLeft(), sp.topRight(), sp.bottomRight(), sp.bottomLeft()}, true, 1.6, true,
                                  black);
                for (int h = 0; h < e->handleCount() && h < 16; ++h) {
                    const QPointF hp = toScreen(e->handlePos(h));
                    batch.addRect(QRectF(hp.x() - 5, hp.y() - 5, 10, 10), black);
                    batch.addRect(QRectF(hp.x() - 3, hp.y() - 3, 6, 6), white);
                }
            }
        }

        batch.uploadTo(root->committed);
        m_committedDirty = false;
    }

    // 2. Active Interaction Pass: pure 1-bit monochrome (#000000 / #FFFFFF)
    if (m_previewDirty) {
        TriBatch pbatch;
        PreviewScene scene;
        if (ui::Tool *t = activeTool())
            t->buildPreview(scene);

        for (const PreviewScene::Path &path : scene.paths) {
            QVector<QPointF> sp;
            sp.reserve(path.pts.size());
            for (const QPointF &pt : path.pts)
                sp.append(toScreen(pt));
            const double wPx = path.widthMm > 0.0 ? std::max(1.8, path.widthMm * m_scale) : path.widthPx;
            if (!path.pressure.isEmpty())
                pbatch.addPressureStroke(sp, path.pressure, wPx, black);
            else
                pbatch.addPolyline(sp, path.closed, wPx, path.dashed, black);
        }

        for (const QRectF &band : scene.bands) {
            const QRectF sb(toScreen(band.topLeft()), toScreen(band.bottomRight()));
            pbatch.addPolyline({sb.topLeft(), sb.topRight(), sb.bottomRight(), sb.bottomLeft()}, true, 1.8, true,
                               black);
        }

        for (const QPointF &h : scene.handles) {
            const QPointF hp = toScreen(h);
            pbatch.addRect(QRectF(hp.x() - 5.5, hp.y() - 5.5, 11.0, 11.0), black);
            pbatch.addRect(QRectF(hp.x() - 3.5, hp.y() - 3.5, 7.0, 7.0), white);
        }

        if (m_snap.isValid())
            appendSnapLoupe(pbatch, toScreen(m_snap.pos), m_cursorPx, m_snap.kind, vp);

        pbatch.uploadTo(root->preview);
        m_previewDirty = false;
    }

    m_lastFrameMs = double(frameTimer.nsecsElapsed()) / 1e6;
    emit frameStatsChanged();
    return root;
}

// --- Input & Palm Rejection ---------------------------------------------------

ui::Tool *CadCanvasItem::activeTool() const
{
    return m_tempEraser ? m_tempEraser.get() : m_tool.get();
}

void CadCanvasItem::noteStylusProximity(bool inProximity)
{
    if (m_penInProximity == inProximity)
        return;
    const bool prevAllowed = touchAllowed();
    m_penInProximity = inProximity;
    if (!inProximity)
        noteStylusLift();
    if (prevAllowed != touchAllowed())
        emit touchAllowedChanged();
}

void CadCanvasItem::noteStylusLift()
{
    m_hasPenLift = true;
    m_penLiftTimer.restart();
    m_palmUnlockTimer.start();
    emit touchAllowedChanged();
}

void CadCanvasItem::dispatch(Phase phase, QPointF posPx, double pressure, Qt::KeyboardModifiers mods)
{
    ui::Tool *t = activeTool();
    if (!t || !m_controller)
        return;

    m_cursorPx = posPx;
    ui::ToolEvent ev;
    ev.rawMm = toMm(posPx);
    ev.mm = ev.rawMm;
    ev.pressure = std::clamp(pressure, 0.0, 1.0);
    ev.modifiers = mods;

    if (t->wantsSnapping()) {
        m_snap = findSnap(*document(), ev.rawMm, kSnapRadiusPx / m_scale, m_snapSettings, t->snapAnchor(), m_hiddenIds);
        if (m_snap.isValid()) {
            ev.mm = m_snap.pos;
            ev.snap = m_snap.kind;
            ev.snapRefs = m_snap.refs;
        }
    } else {
        m_snap = SnapResult{};
    }
    if (phase == Phase::Release)
        m_snap = SnapResult{};

    const bool wasInteracting = m_interacting;
    if (phase == Phase::Press)
        m_interacting = true;
    else if (phase == Phase::Release)
        m_interacting = false;
    if (wasInteracting != m_interacting)
        emit interactingChanged();

    switch (phase) {
    case Phase::Press: t->press(ev); break;
    case Phase::Move: t->move(ev); break;
    case Phase::Release: t->release(ev); break;
    case Phase::Hover: t->hover(ev); break;
    case Phase::DoubleTap: t->doubleTap(ev); break;
    }

    if (!m_readout.isEmpty())
        emit readoutChanged();
    syncToolState();
    markPreviewDirty();
}

void CadCanvasItem::syncToolState()
{
    ui::Tool *t = activeTool();
    const QString h = t ? t->hint() : QString();
    if (h != m_hint) {
        m_hint = h;
        emit hintChanged();
    }
    const bool busy = t && t->isBusy();
    if (busy != m_toolBusy) {
        m_toolBusy = busy;
        emit toolBusyChanged();
    }
}

void CadCanvasItem::onEvdevSample(const input::StylusSample &s)
{
    noteStylusProximity(s.inProximity);
    const QPointF localPx = mapFromScene(QPointF(s.x, s.y));
    if (!boundingRect().contains(localPx) && !m_evdevTouching)
        return;

    if (s.eraser && !m_tempEraser)
        m_tempEraser = ui::createTool(QStringLiteral("eraser"), *this);
    else if (!s.eraser && m_tempEraser && !s.touching)
        m_tempEraser.reset();

    if (s.touching && !m_evdevTouching) {
        m_evdevTouching = true;
        m_pointerDown = true;
        dispatch(Phase::Press, localPx, s.pressure, Qt::NoModifier);
    } else if (s.touching && m_evdevTouching) {
        dispatch(Phase::Move, localPx, s.pressure, Qt::NoModifier);
    } else if (!s.touching && m_evdevTouching) {
        m_evdevTouching = false;
        m_pointerDown = false;
        noteStylusLift();
        dispatch(Phase::Release, localPx, s.pressure, Qt::NoModifier);
        if (!s.eraser && m_tempEraser)
            m_tempEraser.reset();
    } else if (s.inProximity) {
        dispatch(Phase::Hover, localPx, 0.0, Qt::NoModifier);
    }
}

void CadCanvasItem::mousePressEvent(QMouseEvent *e)
{
    if (m_evdevActive) {
        e->accept();
        return;
    }
    forceActiveFocus();
    if (e->button() == Qt::MiddleButton || (e->button() == Qt::LeftButton && (e->modifiers() & Qt::AltModifier))) {
        m_middlePanning = true;
        m_lastPanPx = e->position();
        e->accept();
        return;
    }
    if (e->button() == Qt::RightButton) {
        finishTool();
        e->accept();
        return;
    }
    if (e->button() != Qt::LeftButton) {
        e->ignore();
        return;
    }
    m_pointerDown = true;
    setKeepMouseGrab(true);
    dispatch(Phase::Press, e->position(), 1.0, e->modifiers());
    e->accept();
}

void CadCanvasItem::mouseMoveEvent(QMouseEvent *e)
{
    if (m_evdevActive) {
        e->accept();
        return;
    }
    if (m_middlePanning) {
        const QPointF d = e->position() - m_lastPanPx;
        m_lastPanPx = e->position();
        m_offset += d;
        syncViewToDocument();
        emit viewChanged();
        markCommittedDirty();
    } else if (m_pointerDown) {
        dispatch(Phase::Move, e->position(), 1.0, e->modifiers());
    }
    e->accept();
}

void CadCanvasItem::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_evdevActive) {
        e->accept();
        return;
    }
    if (m_middlePanning) {
        m_middlePanning = false;
    } else if (m_pointerDown && e->button() == Qt::LeftButton) {
        m_pointerDown = false;
        setKeepMouseGrab(false);
        dispatch(Phase::Release, e->position(), 1.0, e->modifiers());
    }
    e->accept();
}

void CadCanvasItem::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (!m_evdevActive && e->button() == Qt::LeftButton)
        dispatch(Phase::DoubleTap, e->position(), 1.0, e->modifiers());
    e->accept();
}

void CadCanvasItem::hoverMoveEvent(QHoverEvent *e)
{
    if (!m_evdevActive && !m_pointerDown && !m_middlePanning)
        dispatch(Phase::Hover, e->position(), 0.0, e->modifiers());
}

void CadCanvasItem::hoverLeaveEvent(QHoverEvent *)
{
    if (m_snap.isValid()) {
        m_snap = SnapResult{};
        markPreviewDirty();
    }
}

void CadCanvasItem::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
        zoomAt(std::pow(1.0015, e->angleDelta().y()), e->position(), true);
    } else {
        const QPointF d = !e->pixelDelta().isNull() ? QPointF(e->pixelDelta()) : QPointF(e->angleDelta()) / 3.0;
        m_offset += d;
        syncViewToDocument();
        emit viewChanged();
        markCommittedDirty();
    }
    e->accept();
}

void CadCanvasItem::touchEvent(QTouchEvent *e)
{
    // Palm rejection: drop capacitive touch while stylus is in proximity or
    // within 150 ms of stylus lift. Two-finger PinchHandler / DragHandler in
    // QML handle multi-touch pan & zoom when touchAllowed() is true.
    if (!touchAllowed()) {
        e->accept();
        return;
    }
    e->ignore();
}

bool CadCanvasItem::event(QEvent *e)
{
    switch (e->type()) {
    case QEvent::TabletEnterProximity:
        noteStylusProximity(true);
        return true;
    case QEvent::TabletLeaveProximity:
        noteStylusProximity(false);
        return true;
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease: {
        if (m_evdevActive)
            return true;
        auto *te = static_cast<QTabletEvent *>(e);
        noteStylusProximity(true);
        const bool eraserEnd = te->pointerType() == QPointingDevice::PointerType::Eraser;
        if (e->type() == QEvent::TabletPress) {
            if (eraserEnd && !m_tempEraser)
                m_tempEraser = ui::createTool(QStringLiteral("eraser"), *this);
            m_pointerDown = true;
            dispatch(Phase::Press, te->position(), te->pressure(), te->modifiers());
        } else if (e->type() == QEvent::TabletMove) {
            dispatch(m_pointerDown ? Phase::Move : Phase::Hover, te->position(), te->pressure(), te->modifiers());
        } else {
            if (m_pointerDown)
                dispatch(Phase::Release, te->position(), te->pressure(), te->modifiers());
            m_pointerDown = false;
            noteStylusLift();
            if (m_tempEraser)
                m_tempEraser.reset();
        }
        e->accept();
        return true;
    }
    case QEvent::NativeGesture: {
        auto *ge = static_cast<QNativeGestureEvent *>(e);
        if (ge->gestureType() == Qt::ZoomNativeGesture) {
            zoomAt(1.0 + ge->value(), ge->position(), true);
            return true;
        }
        break;
    }
    default:
        break;
    }
    return QQuickItem::event(e);
}

void CadCanvasItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size())
        return;
    if (!m_viewInitialized) {
        zoomToFit();
    } else {
        m_offset += QPointF((newGeometry.width() - oldGeometry.width()) * 0.5,
                            (newGeometry.height() - oldGeometry.height()) * 0.5);
        syncViewToDocument();
        emit viewChanged();
        markCommittedDirty();
    }
}
