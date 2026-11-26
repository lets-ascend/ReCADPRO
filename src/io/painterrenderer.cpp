#include "painterrenderer.h"

#include "annotations.h"
#include "document.h"
#include "geometry.h"
#include "preview.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPolygonF>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace fab {

namespace {

const QColor kGridMinor(205, 205, 205);
const QColor kGridMajor(160, 160, 160);
const QColor kPureBlack(0, 0, 0);
const QColor kPureWhite(255, 255, 255);
constexpr double kFontBasePx = 100.0;
constexpr double kDimTextSizeMm = 3.5;

double polySignedArea(const QPolygonF &poly)
{
    double s = 0.0;
    for (int i = 0; i + 1 < poly.size(); ++i)
        s += poly[i].x() * poly[i + 1].y() - poly[i + 1].x() * poly[i].y();
    return s / 2.0;
}

// Orient all sub-polygons identically so WindingFill unions them cleanly.
void addOriented(QPainterPath &path, QPolygonF poly)
{
    if (poly.size() < 3)
        return;
    if (poly.first() != poly.last())
        poly << poly.first();
    if (polySignedArea(poly) < 0.0)
        std::reverse(poly.begin(), poly.end());
    path.addPolygon(poly);
    path.closeSubpath();
}

QPolygonF disc(QPointF c, double r)
{
    constexpr int kSides = 16;
    QPolygonF p;
    p.reserve(kSides + 1);
    for (int i = 0; i < kSides; ++i) {
        const double a = 2.0 * geom::kPi * i / kSides;
        p << QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
    }
    p << p.first();
    return p;
}

QFont baseFont(bool mono = false)
{
    QFont f = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
    f.setPixelSize(static_cast<int>(kFontBasePx));
    if (mono)
        f.setStyleStrategy(QFont::NoAntialias);
    return f;
}

void drawSnapIcon(QPainter &p, QPointF center, SnapKind kind, double px)
{
    const double r = 8.5 * px;
    const double cx = center.x();
    const double cy = center.y();

    QPen pen(kPureBlack, 2.0 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (kind) {
    case SnapKind::Endpoint:
        p.drawRect(QRectF(cx - r, cy - r, 2.0 * r, 2.0 * r));
        break;
    case SnapKind::Midpoint: {
        QPolygonF tri;
        tri << QPointF(cx, cy - r)
            << QPointF(cx + r, cy + r * 0.85)
            << QPointF(cx - r, cy + r * 0.85);
        p.drawPolygon(tri);
        break;
    }
    case SnapKind::Center:
        p.drawEllipse(center, r, r);
        break;
    case SnapKind::Quadrant: {
        QPolygonF dia;
        dia << QPointF(cx, cy - r)
            << QPointF(cx + r, cy)
            << QPointF(cx, cy + r)
            << QPointF(cx - r, cy);
        p.drawPolygon(dia);
        break;
    }
    case SnapKind::Intersection:
        p.drawLine(QPointF(cx - r, cy - r), QPointF(cx + r, cy + r));
        p.drawLine(QPointF(cx - r, cy + r), QPointF(cx + r, cy - r));
        break;
    case SnapKind::Perpendicular: {
        const double baseY = cy + r * 0.7;
        const double topY = cy - r * 0.8;
        const double sq = r * 0.45;
        p.drawLine(QPointF(cx - r, baseY), QPointF(cx + r, baseY));
        p.drawLine(QPointF(cx, baseY), QPointF(cx, topY));
        QPen thin(kPureBlack, 1.2 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        p.setPen(thin);
        p.drawLine(QPointF(cx, baseY - sq), QPointF(cx + sq, baseY - sq));
        p.drawLine(QPointF(cx + sq, baseY - sq), QPointF(cx + sq, baseY));
        break;
    }
    case SnapKind::Grid:
        p.drawLine(QPointF(cx - r, cy), QPointF(cx + r, cy));
        p.drawLine(QPointF(cx, cy - r), QPointF(cx, cy + r));
        break;
    case SnapKind::Nearest:
    case SnapKind::None:
        p.setPen(Qt::NoPen);
        p.setBrush(kPureBlack);
        p.drawEllipse(center, 3.5 * px, 3.5 * px);
        break;
    }
}

} // namespace

QString gridStyleName(GridStyle style)
{
    switch (style) {
    case GridStyle::None: return QStringLiteral("none");
    case GridStyle::Lines: return QStringLiteral("lines");
    case GridStyle::Dots: return QStringLiteral("dots");
    case GridStyle::Isometric: return QStringLiteral("isometric");
    }
    return QStringLiteral("none");
}

GridStyle gridStyleFromName(const QString &name)
{
    const QString s = name.trimmed().toLower();
    if (s == QLatin1String("lines"))
        return GridStyle::Lines;
    if (s == QLatin1String("dots"))
        return GridStyle::Dots;
    if (s == QLatin1String("isometric"))
        return GridStyle::Isometric;
    return GridStyle::None;
}

QColor PainterRenderer::statusColor(DofState state)
{
    switch (state) {
    case DofState::Under: return QColor(30, 90, 215);
    case DofState::Full: return QColor(0, 0, 0);
    case DofState::Over: return QColor(220, 0, 0);
    }
    return QColor(0, 0, 0);
}

void PainterRenderer::renderDocument(QPainter &p, const Document &doc, const QTransform &mmToDevice,
                                     const QRectF &dirtyMm, const RenderOptions &opt)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, !opt.mono);
    p.setRenderHint(QPainter::TextAntialiasing, !opt.mono);
    p.setTransform(mmToDevice, true);

    const QRectF pageRect(QPointF(0.0, 0.0), doc.page().sizeMm);
    const QRectF area = dirtyMm.isNull() ? pageRect : (dirtyMm & pageRect);

    if (opt.paper)
        p.fillRect(dirtyMm.isNull() ? pageRect : area, kPureWhite);

    if (opt.grid != GridStyle::None && !opt.mono && !area.isEmpty()) {
        p.save();
        p.setClipRect(pageRect, Qt::IntersectClip);
        renderGrid(p, opt.grid, opt.gridMm, area);
        p.restore();
    }

    const auto &entityStates = doc.status().entityState;
    for (const Layer &layer : doc.layers()) {
        if (!layer.visible)
            continue;
        if (!opt.construction && layer.op == CamOp::Construction)
            continue;

        const double pad = std::max(1.5, layer.lineWeightMm * 2.0);
        for (const Entity &e : layer.entities) {
            if (opt.hidden.contains(e.id))
                continue;
            if (!opt.construction && e.construction)
                continue;
            if (!dirtyMm.isNull() && !e.bounds().adjusted(-pad, -pad, pad, pad).intersects(dirtyMm))
                continue;

            if (opt.statusColors && !opt.mono && e.isParametric()) {
                const QColor sc = statusColor(entityStates.value(e.id, DofState::Under));
                renderEntity(p, e, layer, opt, &sc);
            } else {
                renderEntity(p, e, layer, opt, nullptr);
            }
        }
    }

    if (opt.dimensions)
        renderDimensions(p, doc, opt);
    if (opt.glyphs)
        renderGlyphs(p, doc, opt);
    if (opt.titleBlock)
        renderTitleBlock(p, doc, opt);

    if (opt.paperBorder) {
        QPen border(opt.mono ? kPureBlack : QColor(120, 120, 120));
        border.setCosmetic(true);
        border.setWidthF(1.0);
        p.setPen(border);
        p.setBrush(Qt::NoBrush);
        p.drawRect(pageRect);
    }

    p.restore();
}

void PainterRenderer::renderEntity(QPainter &p, const Entity &e, const Layer &layer, const RenderOptions &opt,
                                   const QColor *overrideColor)
{
    if (!e.isValid())
        return;

    QColor color = layer.color;
    if (opt.mono) {
        color = kPureBlack;
    } else if (overrideColor) {
        color = *overrideColor;
    } else if (opt.statusColors && e.isParametric()) {
        color = statusColor(DofState::Under);
    }

    const double minW = opt.mono ? std::max(0.05, opt.mmPerPx * 1.05) : 0.05;
    const double weight = std::max(minW, layer.lineWeightMm);
    const bool isDashed = layer.dashed || e.construction;

    p.save();
    QPen pen(color, weight, Qt::SolidLine, isDashed ? Qt::FlatCap : Qt::RoundCap, Qt::RoundJoin);
    if (isDashed) {
        // {2.0, 1.2} mm at the default 0.25 mm weight, scaled proportionally by weight.
        // Note: QPen::setDashPattern specifies lengths in multiples of the pen width.
        const double scale = std::clamp(weight / 0.25, 0.5, 4.0);
        const double dashMm = 2.0 * scale;
        const double gapMm = 1.2 * scale;
        pen.setDashPattern({dashMm / weight, gapMm / weight});
    }

    switch (e.type) {
    case EntityType::Point: {
        QPen solidPen(color, weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(solidPen);
        p.setBrush(Qt::NoBrush);
        const double r = std::max(0.8, 4.0 * std::max(0.0, opt.mmPerPx));
        const QPointF pt = e.pts[0];
        p.drawLine(QPointF(pt.x() - r, pt.y()), QPointF(pt.x() + r, pt.y()));
        p.drawLine(QPointF(pt.x(), pt.y() - r), QPointF(pt.x(), pt.y() + r));
        break;
    }
    case EntityType::Line:
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawLine(e.pts[0], e.pts[1]);
        break;
    case EntityType::Circle:
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(e.pts[0], e.radius, e.radius);
        break;
    case EntityType::Arc: {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        if (std::abs(e.spanDeg) >= 359.9999) {
            p.drawEllipse(e.pts[0], e.radius, e.radius);
        } else {
            // Qt's arcMoveTo/arcTo measure angles CCW from +X; FabCAD uses atan2(dy, dx) CW in y-down.
            const QRectF box(e.pts[0].x() - e.radius, e.pts[0].y() - e.radius, 2.0 * e.radius, 2.0 * e.radius);
            QPainterPath path;
            path.arcMoveTo(box, -e.startDeg);
            path.arcTo(box, -e.startDeg, -e.spanDeg);
            p.drawPath(path);
        }
        break;
    }
    case EntityType::Polyline: {
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPainterPath path;
        path.moveTo(e.pts[0]);
        for (int i = 1; i < e.pts.size(); ++i)
            path.lineTo(e.pts[i]);
        if (e.closed && e.pts.size() > 2)
            path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case EntityType::Stroke:
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(strokeOutline(e, weight));
        break;
    case EntityType::Text:
        drawText(p, e.pts[0], e.text, e.textSizeMm, Qt::AlignLeft | Qt::AlignTop, 0.0, color);
        break;
    }

    p.restore();
}

void PainterRenderer::renderDimensions(QPainter &p, const Document &doc, const RenderOptions &opt)
{
    const QVector<DimensionGraphic> dims = buildDimensionGraphics(doc, kDimTextSizeMm);
    if (dims.isEmpty())
        return;

    p.save();
    const auto &cStates = doc.status().constraintState;
    for (const DimensionGraphic &dg : dims) {
        QColor color(45, 45, 45);
        if (opt.mono) {
            color = kPureBlack;
        } else if (opt.statusColors) {
            const ConstraintState cs = cStates.value(dg.id, ConstraintState::Ok);
            if (cs == ConstraintState::Conflicting)
                color = QColor(220, 0, 0);
            else if (cs == ConstraintState::Redundant)
                color = QColor(130, 130, 130);
        }

        const double dimW = opt.mono ? std::max(0.18, opt.mmPerPx * 1.05) : 0.18;
        QPen pen(color, dimW, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        for (const QLineF &ln : dg.lines)
            p.drawLine(ln);

        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (const QPolygonF &arrow : dg.arrows)
            p.drawPolygon(arrow);

        if (!dg.label.isEmpty()) {
            if (opt.paper) {
                const QSizeF ts = textSize(dg.label, kDimTextSizeMm);
                p.save();
                p.translate(dg.labelPos);
                if (dg.labelAngleDeg != 0.0)
                    p.rotate(dg.labelAngleDeg);
                p.setPen(Qt::NoPen);
                p.setBrush(kPureWhite);
                p.drawRect(QRectF(-ts.width() / 2.0 - 0.6, -ts.height() / 2.0 - 0.3,
                                  ts.width() + 1.2, ts.height() + 0.6));
                p.restore();
            }
            drawText(p, dg.labelPos, dg.label, kDimTextSizeMm, Qt::AlignCenter, dg.labelAngleDeg, color);
        }
    }
    p.restore();
}

void PainterRenderer::renderGlyphs(QPainter &p, const Document &doc, const RenderOptions &opt)
{
    const double px = std::max(0.01, opt.mmPerPx);
    const QVector<ConstraintGlyph> glyphs = buildConstraintGlyphs(doc, px);
    if (glyphs.isEmpty())
        return;

    p.save();
    const auto &cStates = doc.status().constraintState;
    const double badgeHalf = 9.0 * px;
    const double fontMm = 11.0 * px;

    for (const ConstraintGlyph &g : glyphs) {
        QColor fg(35, 65, 130);
        QColor bg = kPureWhite;
        if (opt.mono) {
            fg = kPureBlack;
        } else {
            const ConstraintState cs = cStates.value(g.id, ConstraintState::Ok);
            if (cs == ConstraintState::Conflicting) {
                fg = QColor(220, 0, 0);
                bg = QColor(255, 235, 235);
            } else if (cs == ConstraintState::Redundant) {
                fg = QColor(125, 125, 125);
            }
        }

        const QRectF box(g.anchorMm.x() - badgeHalf, g.anchorMm.y() - badgeHalf, 2.0 * badgeHalf, 2.0 * badgeHalf);
        QPen pen(fg, (opt.mono ? 1.05 : 1.0) * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        p.setPen(pen);
        p.setBrush(bg);
        if (opt.mono)
            p.drawRect(box);
        else
            p.drawRoundedRect(box, 3.0 * px, 3.0 * px);

        if (!g.symbol.isEmpty())
            drawText(p, g.anchorMm, g.symbol, fontMm, Qt::AlignCenter, 0.0, fg);
    }
    p.restore();
}

void PainterRenderer::renderTitleBlock(QPainter &p, const Document &doc, const RenderOptions &opt)
{
    const QSizeF page = doc.page().sizeMm;
    if (page.width() < 20.0 || page.height() < 15.0)
        return;

    const double margin = std::min({5.0, page.width() * 0.05, page.height() * 0.05});
    const double tbW = std::min(110.0, page.width() - 2.0 * margin);
    const double tbH = std::min(22.0, page.height() - 2.0 * margin);
    const double x0 = page.width() - margin - tbW;
    const double y0 = page.height() - margin - tbH;
    const QRectF outer(x0, y0, tbW, tbH);

    const QColor ink = opt.mono ? kPureBlack : QColor(20, 20, 20);

    p.save();
    if (opt.paper) {
        p.setPen(Qt::NoPen);
        p.setBrush(kPureWhite);
        p.drawRect(outer);
    }

    const double minMonoW = opt.mono ? opt.mmPerPx * 1.05 : 0.0;

    // Sheet margin frame
    QPen framePen(ink, std::max(0.25, minMonoW), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
    p.setPen(framePen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(margin, margin, page.width() - 2.0 * margin, page.height() - 2.0 * margin));

    // Title block box & dividers
    QPen boxPen(ink, std::max(0.35, minMonoW), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
    p.setPen(boxPen);
    p.drawRect(outer);

    const double splitY = y0 + tbH * 0.58;
    const double c1X = x0 + tbW * 0.32;
    const double c2X = x0 + tbW * 0.60;

    QPen divPen(ink, std::max(0.18, minMonoW), Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
    p.setPen(divPen);
    p.drawLine(QPointF(x0, splitY), QPointF(x0 + tbW, splitY));
    p.drawLine(QPointF(c1X, splitY), QPointF(c1X, y0 + tbH));
    p.drawLine(QPointF(c2X, splitY), QPointF(c2X, y0 + tbH));

    const QString titleText = opt.title.trimmed().isEmpty() ? QStringLiteral("FabCAD") : opt.title.trimmed();
    const double titleSize = std::min(3.6, tbH * 0.22);
    const double metaSize = std::min(2.3, tbH * 0.15);

    drawText(p, QPointF(x0 + 2.5, y0 + (splitY - y0) * 0.5), titleText, titleSize,
             Qt::AlignLeft | Qt::AlignVCenter, 0.0, ink);

    const double bottomMidY = (splitY + y0 + tbH) * 0.5;
    drawText(p, QPointF((x0 + c1X) * 0.5, bottomMidY),
             QStringLiteral("SCALE ") + doc.page().scaleLabel(), metaSize, Qt::AlignCenter, 0.0, ink);
    drawText(p, QPointF((c1X + c2X) * 0.5, bottomMidY),
             QStringLiteral("UNIT ") + unitSuffix(doc.page().unit), metaSize, Qt::AlignCenter, 0.0, ink);
    drawText(p, QPointF((c2X + x0 + tbW) * 0.5, bottomMidY),
             QStringLiteral("%1x%2 mm").arg(page.width(), 0, 'g', 5).arg(page.height(), 0, 'g', 5),
             metaSize, Qt::AlignCenter, 0.0, ink);

    p.restore();
}

void PainterRenderer::renderPreview(QPainter &p, const PreviewScene &scene, double mmPerPx)
{
    if (scene.isEmpty())
        return;

    const double px = std::max(1e-4, mmPerPx);

    p.save();
    // Strictly 1-bit pure #000000 and #FFFFFF for Gallery 3 fast monochrome waveform:
    // no antialiasing, no translucency, no grey tones.
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::TextAntialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setOpacity(1.0);

    // 1. Dashed selection bands
    for (const QRectF &band : scene.bands) {
        const QRectF b = band.normalized();
        const double w = 1.5 * px;
        QPen pen(kPureBlack, w, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
        pen.setDashPattern({4.0, 3.0});
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(b);
    }

    // 2. Preview paths
    for (const PreviewScene::Path &path : scene.paths) {
        if (path.pts.isEmpty())
            continue;
        const double w = path.widthMm > 0.0 ? std::max(1.05 * px, path.widthMm)
                                            : std::max(1.05, path.widthPx) * px;

        if (!path.pressure.isEmpty()) {
            const Entity stroke = Entity::makeStroke(path.pts, path.pressure);
            p.setPen(Qt::NoPen);
            p.setBrush(kPureBlack);
            p.drawPath(strokeOutline(stroke, w));
            continue;
        }

        if (path.pts.size() == 1) {
            const double half = std::max(w * 0.5, 1.5 * px);
            p.setPen(Qt::NoPen);
            p.setBrush(kPureBlack);
            p.drawRect(QRectF(path.pts[0].x() - half, path.pts[0].y() - half, 2.0 * half, 2.0 * half));
            continue;
        }

        QPen pen(kPureBlack, w, Qt::SolidLine, path.dashed ? Qt::FlatCap : Qt::SquareCap, Qt::MiterJoin);
        if (path.dashed) {
            const double dashUnits = std::max(2.0, (5.0 * px) / w);
            const double gapUnits = std::max(1.5, (3.5 * px) / w);
            pen.setDashPattern({dashUnits, gapUnits});
        }
        QPainterPath qp;
        qp.moveTo(path.pts[0]);
        for (int i = 1; i < path.pts.size(); ++i)
            qp.lineTo(path.pts[i]);
        if (path.closed && path.pts.size() > 2)
            qp.closeSubpath();

        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(qp);
    }

    // 3. Handles: crisp white square with pure black border
    {
        const double half = 4.0 * px;
        QPen handlePen(kPureBlack, 1.5 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        p.setPen(handlePen);
        p.setBrush(kPureWhite);
        for (const QPointF &h : scene.handles)
            p.drawRect(QRectF(h.x() - half, h.y() - half, 2.0 * half, 2.0 * half));
    }

    // 4. Boxed text labels
    {
        const double textMm = 13.0 * px;
        const double padX = 5.0 * px;
        const double padY = 3.0 * px;
        QPen boxPen(kPureBlack, 1.05 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        for (const PreviewScene::Label &lbl : scene.labels) {
            if (lbl.text.isEmpty())
                continue;
            const QSizeF ts = textSize(lbl.text, textMm);
            const QRectF box(lbl.pos.x() - ts.width() * 0.5 - padX,
                             lbl.pos.y() - ts.height() * 0.5 - padY,
                             ts.width() + 2.0 * padX,
                             ts.height() + 2.0 * padY);
            p.setPen(boxPen);
            p.setBrush(kPureWhite);
            p.drawRect(box);
            drawText(p, lbl.pos, lbl.text, textMm, Qt::AlignCenter, 0.0, kPureBlack);
        }
    }

    // 5. Magnified Snap Loupe
    if (scene.reticle.active) {
        const QPointF snapPos = scene.reticle.snapPos;
        const QPointF loupeCenter(scene.reticle.nibPos.x(), scene.reticle.nibPos.y() - 60.0 * px);
        const double loupeHalf = 18.0 * px;
        const QRectF loupeBox(loupeCenter.x() - loupeHalf, loupeCenter.y() - loupeHalf,
                              2.0 * loupeHalf, 2.0 * loupeHalf);

        // Crosshair at snapPos
        const double crossR = 8.0 * px;
        QPen crossPen(kPureBlack, 1.5 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        p.setPen(crossPen);
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(snapPos.x() - crossR, snapPos.y()), QPointF(snapPos.x() + crossR, snapPos.y()));
        p.drawLine(QPointF(snapPos.x(), snapPos.y() - crossR), QPointF(snapPos.x(), snapPos.y() + crossR));

        // Thin leader from snapPos to loupeCenter (occluded inside loupeBox by its white fill)
        QPen leaderPen(kPureBlack, 1.05 * px, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
        p.setPen(leaderPen);
        p.drawLine(snapPos, loupeCenter);

        // Crisp white-filled black-bordered loupe box
        QPen loupePen(kPureBlack, 2.0 * px, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        p.setPen(loupePen);
        p.setBrush(kPureWhite);
        p.drawRect(loupeBox);

        // Reticle edge ticks inside the loupe frame
        const double tick = 3.5 * px;
        p.setPen(leaderPen);
        p.drawLine(QPointF(loupeCenter.x(), loupeBox.top()), QPointF(loupeCenter.x(), loupeBox.top() + tick));
        p.drawLine(QPointF(loupeCenter.x(), loupeBox.bottom() - tick), QPointF(loupeCenter.x(), loupeBox.bottom()));
        p.drawLine(QPointF(loupeBox.left(), loupeCenter.y()), QPointF(loupeBox.left() + tick, loupeCenter.y()));
        p.drawLine(QPointF(loupeBox.right() - tick, loupeCenter.y()), QPointF(loupeBox.right(), loupeCenter.y()));

        // Snap icon inside the loupe
        drawSnapIcon(p, loupeCenter, scene.reticle.kind, px);
    }

    p.restore();
}

void PainterRenderer::renderGrid(QPainter &p, GridStyle style, double gridMm, const QRectF &areaMm)
{
    if (style == GridStyle::None || gridMm <= 0.01 || areaMm.isEmpty())
        return;

    // Guard against degenerate zoom-out levels.
    double g = gridMm;
    while ((areaMm.width() / g > 2500.0 || areaMm.height() / g > 2500.0) && g < 1e6)
        g *= 5.0;

    p.save();
    QPen minor(kGridMinor);
    minor.setCosmetic(true);
    minor.setWidthF(1.0);
    QPen major(kGridMajor);
    major.setCosmetic(true);
    major.setWidthF(1.0);

    const int i0 = static_cast<int>(std::floor(areaMm.left() / g));
    const int i1 = static_cast<int>(std::ceil(areaMm.right() / g));
    const int j0 = static_cast<int>(std::floor(areaMm.top() / g));
    const int j1 = static_cast<int>(std::ceil(areaMm.bottom() / g));

    switch (style) {
    case GridStyle::None:
        break;
    case GridStyle::Lines:
        for (int i = i0; i <= i1; ++i) {
            p.setPen(i % 5 == 0 ? major : minor);
            p.drawLine(QPointF(i * g, areaMm.top()), QPointF(i * g, areaMm.bottom()));
        }
        for (int j = j0; j <= j1; ++j) {
            p.setPen(j % 5 == 0 ? major : minor);
            p.drawLine(QPointF(areaMm.left(), j * g), QPointF(areaMm.right(), j * g));
        }
        break;
    case GridStyle::Dots: {
        QPen dot(kGridMajor);
        dot.setCosmetic(true);
        dot.setWidthF(2.0);
        dot.setCapStyle(Qt::RoundCap);
        p.setPen(dot);
        QVector<QPointF> pts;
        pts.reserve((i1 - i0 + 1) * (j1 - j0 + 1));
        for (int i = i0; i <= i1; ++i) {
            for (int j = j0; j <= j1; ++j)
                pts.append(QPointF(i * g, j * g));
        }
        if (!pts.isEmpty())
            p.drawPoints(pts.constData(), static_cast<int>(pts.size()));
        break;
    }
    case GridStyle::Isometric: {
        p.setPen(minor);
        const double t = std::tan(geom::degToRad(30.0));
        const double h = g * std::cos(geom::degToRad(30.0));
        const int hi0 = static_cast<int>(std::floor(areaMm.left() / h));
        const int hi1 = static_cast<int>(std::ceil(areaMm.right() / h));
        for (int i = hi0; i <= hi1; ++i)
            p.drawLine(QPointF(i * h, areaMm.top()), QPointF(i * h, areaMm.bottom()));

        const int kp0 = static_cast<int>(std::floor((areaMm.top() - t * areaMm.right()) / g));
        const int kp1 = static_cast<int>(std::ceil((areaMm.bottom() - t * areaMm.left()) / g));
        for (int k = kp0; k <= kp1; ++k) {
            p.drawLine(QPointF(areaMm.left(), t * areaMm.left() + k * g),
                       QPointF(areaMm.right(), t * areaMm.right() + k * g));
        }

        const int km0 = static_cast<int>(std::floor((areaMm.top() + t * areaMm.left()) / g));
        const int km1 = static_cast<int>(std::ceil((areaMm.bottom() + t * areaMm.right()) / g));
        for (int k = km0; k <= km1; ++k) {
            p.drawLine(QPointF(areaMm.left(), -t * areaMm.left() + k * g),
                       QPointF(areaMm.right(), -t * areaMm.right() + k * g));
        }
        break;
    }
    }
    p.restore();
}

QSizeF PainterRenderer::textSize(const QString &text, double sizeMm)
{
    if (text.isEmpty() || sizeMm <= 0.0)
        return {};
    const QFontMetricsF fm(baseFont());
    const QRectF br = fm.boundingRect(QRectF(0.0, 0.0, 1e6, 1e6), Qt::AlignLeft | Qt::AlignTop, text);
    const double s = sizeMm / kFontBasePx;
    return QSizeF(br.width() * s, br.height() * s);
}

void PainterRenderer::drawText(QPainter &p, QPointF anchor, const QString &text, double sizeMm, Qt::Alignment align,
                               double angleDeg, const QColor &color)
{
    if (text.isEmpty() || sizeMm <= 0.0)
        return;

    const bool monoMode = !p.testRenderHint(QPainter::TextAntialiasing);
    const QFont f = baseFont(monoMode);
    const QFontMetricsF fm(f);

    p.save();
    p.translate(anchor);
    if (angleDeg != 0.0)
        p.rotate(angleDeg);
    const double s = sizeMm / kFontBasePx;
    p.scale(s, s);

    const int hFlag = (align & Qt::AlignHCenter) ? Qt::AlignHCenter
                    : (align & Qt::AlignRight)   ? Qt::AlignRight
                                                 : Qt::AlignLeft;
    const QRectF br = fm.boundingRect(QRectF(0.0, 0.0, 1e6, 1e6), hFlag | Qt::AlignTop, text);
    const double w = br.width();
    const double h = br.height();

    double x = 0.0;
    double y = 0.0;
    if (align & Qt::AlignHCenter)
        x = -w / 2.0;
    else if (align & Qt::AlignRight)
        x = -w;
    if (align & Qt::AlignVCenter)
        y = -h / 2.0;
    else if (align & Qt::AlignBottom)
        y = -h;

    if (monoMode) {
        // Use QPainterPath::addText + non-antialiased scanline fill so CoreText/FreeType
        // never emit intermediate grey alpha pixels on 1-bit monochrome passes.
        QPainterPath glyphPath;
        const QStringList lines = text.split(QLatin1Char('\n'));
        const double lineSpacing = fm.lineSpacing();
        const double ascent = fm.ascent();
        for (int i = 0; i < lines.size(); ++i) {
            const QString &line = lines[i];
            if (line.isEmpty())
                continue;
            const double lw = fm.horizontalAdvance(line);
            double lx = x;
            if (hFlag == Qt::AlignHCenter)
                lx = x + (w - lw) * 0.5;
            else if (hFlag == Qt::AlignRight)
                lx = x + (w - lw);
            glyphPath.addText(QPointF(lx, y + ascent + i * lineSpacing), f, line);
        }
        p.fillPath(glyphPath, color);
    } else {
        p.setFont(f);
        p.setPen(color);
        p.drawText(QRectF(x, y, w + 2.0, h + 2.0), hFlag | Qt::AlignTop, text);
    }

    p.restore();
}

QPainterPath PainterRenderer::strokeOutline(const Entity &stroke, double widthMm)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    const int n = stroke.pts.size();
    if (n == 0)
        return path;

    const double baseW = std::max(0.05, widthMm);
    auto halfWidth = [&](int i) {
        const double pr = i < stroke.pressure.size() ? std::clamp<double>(stroke.pressure[i], 0.0, 1.0) : 1.0;
        return std::max(0.03, baseW * (0.35 + 0.65 * pr) / 2.0);
    };

    addOriented(path, disc(stroke.pts[0], halfWidth(0)));
    for (int i = 1; i < n; ++i) {
        const QPointF a = stroke.pts[i - 1];
        const QPointF b = stroke.pts[i];
        const double ra = halfWidth(i - 1);
        const double rb = halfWidth(i);
        const QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len > 1e-6) {
            const QPointF nrm(-d.y() / len, d.x() / len);
            addOriented(path, QPolygonF{a + nrm * ra, b + nrm * rb, b - nrm * rb, a - nrm * ra});
        }
        addOriented(path, disc(b, rb));
    }
    return path;
}

} // namespace fab
