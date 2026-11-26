#pragma once

#include <QByteArray>
#include <QColor>
#include <QString>

namespace fab {
class Document;

// ASCII DXF (AutoCAD R2000 / AC1015) writer: HEADER, TABLES (LTYPE, LAYER,
// STYLE, BLOCK_RECORD, ...), BLOCKS, ENTITIES (LINE, CIRCLE, ARC, LWPOLYLINE,
// POINT, TEXT) and OBJECTS, with handles and owners so strict readers
// (Fusion 360, Onshape, SolidWorks, LightBurn, AutoCAD) accept it. Layers
// keep their names; colours are written as the nearest ACI (62) plus
// TrueColor (420). Y is flipped (DXF is y-up).
namespace dxf {

struct Options {
    bool includeConstruction = false; // construction geometry/layers
    bool includeStrokes = true;       // freehand strokes as LWPOLYLINE
    bool includeText = true;
};

QByteArray write(const Document &doc, const Options &options = {});
bool writeFile(const Document &doc, const QString &path, const Options &options = {}, QString *error = nullptr);

int nearestAci(const QColor &color);   // 1..255
int trueColorValue(const QColor &color); // 0x00RRGGBB

} // namespace dxf
} // namespace fab
