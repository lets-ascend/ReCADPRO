#include "preview.h"

namespace fab {

void PreviewScene::addEntity(const Entity &e, double widthMm)
{
    if (!e.isValid())
        return;
    if (e.type == EntityType::Point) {
        handles.append(e.pts[0]);
        return;
    }
    if (e.type == EntityType::Text) {
        labels.append({e.bounds().center(), e.text});
        return;
    }
    Path p;
    p.pts = e.polyline();
    p.widthMm = widthMm;
    p.dashed = e.construction;
    if (e.type == EntityType::Stroke)
        p.pressure = e.pressure;
    paths.append(p);
}

void PreviewScene::addLine(QPointF a, QPointF b, bool dashed, double widthPx)
{
    Path p;
    p.pts = {a, b};
    p.dashed = dashed;
    p.widthPx = widthPx;
    paths.append(p);
}

void PreviewScene::addPolyline(const QVector<QPointF> &pts, bool closed, double widthMm, bool dashed)
{
    Path p;
    p.pts = pts;
    p.closed = closed;
    p.widthMm = widthMm;
    p.dashed = dashed;
    paths.append(p);
}

QRectF PreviewScene::bounds(double mmPerPx) const
{
    QRectF r;
    auto add = [&r](const QRectF &b) { r = r.isNull() ? b : r.united(b); };
    for (const Path &p : paths) {
        for (const QPointF &pt : p.pts)
            add(QRectF(pt, pt));
    }
    for (const QPointF &h : handles)
        add(QRectF(h, h));
    const double labelW = 220 * mmPerPx, labelH = 40 * mmPerPx;
    for (const Label &l : labels)
        add(QRectF(l.pos.x() - labelW / 2, l.pos.y() - labelH / 2, labelW, labelH));
    for (const QRectF &b : bands)
        add(b.normalized());
    if (reticle.active) {
        add(QRectF(reticle.snapPos, reticle.snapPos));
        add(QRectF(reticle.nibPos.x() - 40 * mmPerPx, reticle.nibPos.y() - 110 * mmPerPx, 80 * mmPerPx,
                   120 * mmPerPx));
    }
    if (r.isNull())
        return r;
    const double pad = 24 * mmPerPx;
    return r.adjusted(-pad, -pad, pad, pad);
}

} // namespace fab
