#pragma once

#include "documentcontroller.h"
#include "snapengine.h"
#include "stylusinputthread.h"
#include "tool.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QSGTexture;

// Hardware-aware Qt Quick Scenegraph CAD canvas (`updatePaintNode()` +
// `QSGGeometryNode` indexed triangle batches).
//
// Dual-pass Gallery 3 refresh strategy:
//   1) Active Interaction Pass: stylus drag / snap reticle / active pan-zoom
//      emit pure 1-bit monochrome (#000000 / #FFFFFF) geometry only.
//   2) Commit Pass: stylus lift, layer toggle, constraint solve, or pan-zoom
//      settle commits full RGB layer (or DOF status) colours in a single pass.
class CadCanvasItem : public QQuickItem, public fab::ui::ToolHost
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(DocumentController *controller READ controller WRITE setController NOTIFY controllerChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(QStringList availableTools READ availableTools CONSTANT)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)
    Q_PROPERTY(QString readout READ readout NOTIFY readoutChanged)
    Q_PROPERTY(QPointF readoutScreenPos READ readoutScreenPos NOTIFY readoutChanged)
    Q_PROPERTY(bool toolBusy READ toolBusy NOTIFY toolBusyChanged)
    Q_PROPERTY(bool interacting READ interacting NOTIFY interactingChanged)
    Q_PROPERTY(bool touchAllowed READ touchAllowed NOTIFY touchAllowedChanged)
    Q_PROPERTY(double pxPerMm READ pxPerMm NOTIFY viewChanged)
    Q_PROPERTY(int zoomPercent READ zoomPercent NOTIFY viewChanged)
    Q_PROPERTY(bool orthoLock READ orthoLock WRITE setOrthoLock NOTIFY orthoLockChanged)
    Q_PROPERTY(bool snapToGrid READ snapToGrid WRITE setSnapToGrid NOTIFY snapChanged)
    Q_PROPERTY(bool snapToObjects READ snapToObjects WRITE setSnapToObjects NOTIFY snapChanged)
    Q_PROPERTY(QString gridPreset READ gridPreset WRITE setGridPreset NOTIFY gridChanged)
    Q_PROPERTY(QStringList gridPresets READ gridPresets CONSTANT)
    Q_PROPERTY(bool showGrid READ showGrid WRITE setShowGrid NOTIFY gridChanged)
    Q_PROPERTY(bool showGlyphs READ showGlyphs WRITE setShowGlyphs NOTIFY showGlyphsChanged)
    Q_PROPERTY(double lastFrameMs READ lastFrameMs NOTIFY frameStatsChanged)
public:
    explicit CadCanvasItem(QQuickItem *parent = nullptr);
    ~CadCanvasItem() override;

    DocumentController *controller() const { return m_controller; }
    void setController(DocumentController *c);

    QString tool() const { return m_toolId; }
    void setTool(const QString &id);
    QStringList availableTools() const { return fab::ui::toolIds(); }
    QString hint() const { return m_hint; }
    QString readout() const { return m_readout; }
    QPointF readoutScreenPos() const { return m_cursorPx; }
    bool toolBusy() const { return m_toolBusy; }
    bool interacting() const { return m_interacting || m_panZoomMono; }
    bool touchAllowed() const;

    double pxPerMm() const { return m_scale; }
    int zoomPercent() const;
    bool orthoLock() const override { return m_orthoLock; }
    void setOrthoLock(bool on);
    bool snapToGrid() const { return m_snapSettings.grid; }
    void setSnapToGrid(bool on);
    bool snapToObjects() const { return m_snapObjects; }
    void setSnapToObjects(bool on);
    QString gridPreset() const { return m_gridPreset; }
    void setGridPreset(const QString &preset);
    QStringList gridPresets() const;
    bool showGrid() const { return m_showGrid; }
    void setShowGrid(bool on);
    bool showGlyphs() const { return m_showGlyphs; }
    void setShowGlyphs(bool on);
    double lastFrameMs() const { return m_lastFrameMs; }

    // Camera & two-finger gesture hooks (called by QML PinchHandler / DragHandler)
    Q_INVOKABLE void zoomToFit();
    Q_INVOKABLE void zoomToTrueScale();
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void beginTouchNavigation();
    Q_INVOKABLE void panByPixels(double dx, double dy);
    Q_INVOKABLE void pinchBy(double scaleFactor, double centerX, double centerY);
    Q_INVOKABLE void endTouchNavigation();
    Q_INVOKABLE void cancelTool();
    Q_INVOKABLE void finishTool();

    // ToolHost
    fab::Document *document() const override;
    double mmPerPx() const override { return 1.0 / m_scale; }
    double previewWeightMm() const override;
    void updatePreview() override;
    void setReadout(const QString &text) override;
    void showMessage(const QString &text) override;
    void requestText(const QPointF &mm) override;
    void requestDimensionValue(fab::ConstraintId id) override;
    bool canEditActiveLayer() override;
    fab::ui::Selection selection() const override;
    void setSelection(const fab::ui::Selection &s) override;
    void setHidden(const QSet<fab::EntityId> &ids) override;
    double toolParam(const QString &name) const override;

signals:
    void controllerChanged();
    void toolChanged();
    void hintChanged();
    void readoutChanged();
    void toolBusyChanged();
    void interactingChanged();
    void touchAllowedChanged();
    void viewChanged();
    void orthoLockChanged();
    void snapChanged();
    void gridChanged();
    void showGlyphsChanged();
    void frameStatsChanged();
    void textRequested(double xMm, double yMm);

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void releaseResources() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    bool event(QEvent *e) override;

private:
    enum class Phase { Press, Move, Release, Hover, DoubleTap };

    fab::ui::Tool *activeTool() const;
    void dispatch(Phase phase, QPointF posPx, double pressure, Qt::KeyboardModifiers mods);
    QPointF toScreen(QPointF mm) const { return mm * m_scale + m_offset; }
    QPointF toMm(QPointF px) const { return (px - m_offset) / m_scale; }
    double trueScalePxPerMm() const;
    void zoomAt(double factor, QPointF centerPx, bool interactiveMono);
    void syncViewToDocument();
    void syncToolState();
    void markCommittedDirty();
    void markPreviewDirty();
    void noteStylusProximity(bool inProximity);
    void noteStylusLift();
    void onEvdevSample(const fab::input::StylusSample &s);
    QSGTexture *textureForText(const QString &text, int pixelSize, const QColor &fg, const QColor &bg,
                               QSizeF *logicalSizeOut);
    void clearTextures();

    QPointer<DocumentController> m_controller;
    QString m_toolId;
    std::unique_ptr<fab::ui::Tool> m_tool;
    std::unique_ptr<fab::ui::Tool> m_tempEraser;
    QString m_hint;
    QString m_readout;
    QPointF m_cursorPx;
    bool m_toolBusy = false;

    double m_scale = 4.5; // screen px per paper mm
    QPointF m_offset{60.0, 40.0};
    bool m_viewInitialized = false;

    bool m_orthoLock = false;
    bool m_snapObjects = true;
    fab::SnapSettings m_snapSettings;
    QString m_gridPreset = QStringLiteral("5mm");
    bool m_showGrid = true;
    bool m_showGlyphs = true;
    fab::SnapResult m_snap;
    QSet<fab::EntityId> m_hiddenIds;

    bool m_committedDirty = true;
    bool m_previewDirty = true;
    bool m_interacting = false;
    bool m_panZoomMono = false;
    QTimer m_panZoomSettleTimer;
    double m_lastFrameMs = 0.0;

    // Input & palm rejection
    fab::input::StylusInputThread *m_evdev = nullptr;
    bool m_evdevActive = false;
    bool m_evdevTouching = false;
    bool m_penInProximity = false;
    bool m_hasPenLift = false;
    QElapsedTimer m_penLiftTimer;
    QTimer m_palmUnlockTimer;
    bool m_pointerDown = false;
    bool m_middlePanning = false;
    QPointF m_lastPanPx;

    QHash<QString, QSGTexture *> m_textCache;
};
