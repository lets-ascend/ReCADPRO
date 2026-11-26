#pragma once

#include "entity.h"
#include "solver.h"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QSet>
#include <QTransform>

namespace fab {

class Document;
struct Layer;
struct PreviewScene;

enum class GridStyle { None, Lines, Dots, Isometric };
QString gridStyleName(GridStyle style);
GridStyle gridStyleFromName(const QString &name);

struct RenderOptions {
    bool paper = true;          // fill the page white
    bool paperBorder = false;   // hairline page outline (screen)
    GridStyle grid = GridStyle::None;
    double gridMm = 5.0;
    QSet<EntityId> hidden;      // skip (e.g. being dragged)
    bool construction = true;   // draw construction geometry / construction layers
    bool dimensions = true;     // driving dimension annotations
    bool glyphs = false;        // constraint glyphs (screen only)
    bool statusColors = false;  // recolour parametric geometry by DOF state
    bool mono = false;          // everything pure black (interaction pass)
    double mmPerPx = 0.1;       // screen pixel size, for glyphs and hairlines
    bool titleBlock = false;
    QString title;
};

// QPainter renderer used for SVG-free raster/PDF export and as the canvas
// fallback when Qt Quick runs on the software backend. All drawing happens in
// paper-millimetre space; callers pass the mm -> device transform.
class PainterRenderer
{
public:
    static void renderDocument(QPainter &p, const Document &doc, const QTransform &mmToDevice,
                               const QRectF &dirtyMm = QRectF(), const RenderOptions &opt = {});
    // Painter already in mm space. Uses the layer's colour/weight/dash unless
    // overrideColor is given.
    static void renderEntity(QPainter &p, const Entity &e, const Layer &layer, const RenderOptions &opt,
                             const QColor *overrideColor = nullptr);
    static void renderDimensions(QPainter &p, const Document &doc, const RenderOptions &opt);
    static void renderGlyphs(QPainter &p, const Document &doc, const RenderOptions &opt);
    static void renderTitleBlock(QPainter &p, const Document &doc, const RenderOptions &opt);
    static void renderPreview(QPainter &p, const PreviewScene &scene, double mmPerPx);
    static void renderGrid(QPainter &p, GridStyle style, double gridMm, const QRectF &areaMm);
    static void drawText(QPainter &p, QPointF anchor, const QString &text, double sizeMm, Qt::Alignment align,
                         double angleDeg, const QColor &color);
    static QSizeF textSize(const QString &text, double sizeMm);
    static QPainterPath strokeOutline(const Entity &stroke, double widthMm);
    static QColor statusColor(DofState state); // blue / black / red
};

} // namespace fab
