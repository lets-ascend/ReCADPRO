#pragma once

#include <QImage>
#include <QString>

namespace fab {
class Document;

// 1:1 true-scale vector/raster exports.
namespace exporter {

struct Options {
    bool titleBlock = false;
    bool dimensions = true;
    bool construction = false;
    QString title;      // defaults to the file's base name
    double dpi = 300.0; // PNG only
};

QImage renderImage(const Document &doc, const Options &options = {});
bool exportPng(const Document &doc, const QString &path, const Options &options = {}, QString *error = nullptr);
// Hand-written SVG (no QtSvg dependency): width/height in mm, viewBox in mm,
// one <g id="layer-name"> per layer with stroke colour/width from the layer.
bool exportSvg(const Document &doc, const QString &path, const Options &options = {}, QString *error = nullptr);
QByteArray svgString(const Document &doc, const Options &options = {});
bool exportPdf(const Document &doc, const QString &path, const Options &options = {}, QString *error = nullptr);

} // namespace exporter
} // namespace fab
