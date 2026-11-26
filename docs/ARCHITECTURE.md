# FabCAD Architecture

## Overview

FabCAD is structured into four cleanly separated C++20 targets with zero `QtWidgets` dependencies:

```
src/
├── core/     fab_core   — Millimetre geometry, entities, QuadTree, snap engine,
│                          Gauss-Newton/LM constraint solver, modification ops,
│                          expression evaluator, QUndoStack commands
├── input/    fab_input  — Platform-independent evdev state machine + Linux
│                          StylusInputThread (/dev/input/event* auto-discovery)
├── io/       fab_io     — .fabcad JSON persistence, R2000 ASCII DXF writer
│                          (ACI + 420 TrueColor), 1:1 SVG/PDF/PNG exporters
└── ui/       fab_ui     — Custom QQuickItem scenegraph renderer (CadCanvasItem),
                           tool state machines, models, and Gallery 3 QML UI
```

## Coordinate & Unit Conventions

- Every coordinate in `fab::Document` is stored in **paper millimetres** (`y` axis down on screen; flipped automatically to `y` up when writing DXF).
- Physical 1:1 scale on the reMarkable Paper Pro uses `229.0 PPI` (`9.0157 px/mm` across `2160 × 1620`).
- Display units (`MM` / `IN`) and drawing scale (`1:N`) convert at the UI and annotation boundary without mutating stored geometry.

## Dual-Pass Gallery 3 Scenegraph Pipeline (`CadCanvasItem`)

Gallery 3 color waveforms require ~500–1000 ms to settle all four pigments (Cyan, Magenta, Yellow, White), whereas 1-bit black-and-white transitions complete in ~12 ms.

`CadCanvasItem::updatePaintNode()` splits the scenegraph into two independent `QSGGeometryNode` indexed-triangle (`DrawTriangles`) batches:

1. **Committed Batch (`root->committed` + `root->labels`):**
   - Extrudes the paper sheet, grid, all visible layers' curves/strokes, driving dimensions, and selection handles into a **single indexed GPU vertex buffer** in full layer RGB (or DOF constraint status colours).
   - Rebuilt **only** on commit events (`penUp`, constraint solve, layer toggle, or 130 ms after pan/zoom settles). Never touched while dragging the stylus.
2. **Active Interaction Batch (`root->preview`):**
   - Updated during stylus drag / hover.
   - Emits **pure `#000000` and `#FFFFFF` vertices only** (rubber-banding lines/arcs, handles, selection marquee, and the Magnified Snap Loupe 60 px above the nib), keeping active stylus frames sub-millisecond on CPU and monochrome on the display controller.
   - During active two-finger pan/zoom, `m_panZoomMono` temporarily renders the committed batch in 1-bit monochrome and triggers one color commit pass on settle.
