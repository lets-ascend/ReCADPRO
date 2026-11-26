#pragma once

#include "entity.h"

#include <QPolygonF>
#include <QString>
#include <QVector>

namespace fab {

// Mono preview geometry produced by tools while the stylus is down. Always
// rendered pure black on white so the Gallery 3 controller can use its fast
// monochrome waveform; committed geometry is drawn in layer colours.
struct PreviewScene {
    struct Path {
        QVector<QPointF> pts; // paper mm
        QVector<float> pressure; // optional variable width (strokes)
        bool closed = false;
        double widthMm = 0.0; // 0 => use widthPx
        double widthPx = 1.5;
        bool dashed = false;
    };
    struct Label {
        QPointF pos; // centre, paper mm
        QString text;
    };
    struct Reticle {
        bool active = false;
        QPointF snapPos;  // where the snap locks (paper mm)
        QPointF nibPos;   // raw stylus position (paper mm)
        SnapKind kind = SnapKind::None;
    };

    QVector<Path> paths;
    QVector<QPointF> handles;
    QVector<Label> labels;
    QVector<QRectF> bands; // dashed selection rectangles
    Reticle reticle;

    void clear() { *this = PreviewScene(); }
    bool isEmpty() const { return paths.isEmpty() && handles.isEmpty() && labels.isEmpty() && bands.isEmpty() && !reticle.active; }
    void addEntity(const Entity &e, double widthMm);
    void addLine(QPointF a, QPointF b, bool dashed = false, double widthPx = 1.5);
    void addPolyline(const QVector<QPointF> &pts, bool closed, double widthMm, bool dashed = false);
    void addHandle(QPointF p) { handles.append(p); }
    void addLabel(QPointF pos, const QString &text) { labels.append({pos, text}); }
    // Generous bounds (mm) including screen-sized handles/labels.
    QRectF bounds(double mmPerPx) const;
};

} // namespace fab
