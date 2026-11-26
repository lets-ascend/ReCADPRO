# FabCAD (ReCADPRO)

Native **C++20 + Qt 6 Quick (QML)** 2D parametric CAD and fabrication studio engineered for the **reMarkable Paper Pro** (`ferrari`, `aarch64`, 2160 × 1620 px, 229 PPI, 11.8" E Ink Gallery 3 display) — and runnable natively on macOS and Linux desktops.

## Highlights

- **Hardware-Aware Gallery 3 Scenegraph (`QSGNode`):** Custom `CadCanvasItem` built on `updatePaintNode()` and indexed `QSGGeometryNode` triangle batches (no `QtWidgets`, no CPU `QPainter` canvas loops). Uses a **Dual-Pass Refresh Strategy**: 1-bit pure `#000000`/`#FFFFFF` during active stylus dragging and pan/zoom, committing full RGB fabrication layer colours once on stylus lift.
- **Raw Linux `evdev` Stylus + Palm Rejection:** Dedicated `StylusInputThread` auto-detects `/dev/input/event*` USI/EMR digitizer nodes (`ABS_X`, `ABS_Y`, `ABS_PRESSURE`, `ABS_TILT_X/Y`, `BTN_TOOL_PEN`, `BTN_TOOL_RUBBER`, `BTN_TOUCH`), maps calibrated coordinates to `2160×1620`, pairs with Qt Quick two-finger `PinchHandler` + `DragHandler`, and rejects palm touch during pen proximity and for 150 ms after lift.
- **Onshape-Style 2D Parametric Sketch & Constraint Solver (35 Tools):**
  - **Primitives:** `Point`, `Line`, `ConstructionLine` (dashed), `XLine` (full-sheet guide), `Rectangle` (corner & center), `Regular Polygon` (`3–36` sides, vertex or across-flats), `Obround Slot` (parametric lines + tangent arcs), `Rotated Ellipse`, `Circle` (center, 2-point diameter, 3-point rim), `Arc` (3-point & center-point), `Polyline`, `Smooth Spline` (centripetal Catmull-Rom), freehand ink, and notes.
  - **`QuadTree` Spatial Snapping + Magnified Snap Loupe:** O(log n) snapping within a 15 px radius (`Endpoint`, `Midpoint`, `Center`, `Quadrant`, `Intersection`, `Perpendicular`, and `1mm` / `5mm` / `10mm` / `1/16"` / `1/8"` / `1/4"` grids) with a monochrome HUD loupe offset 60 px above the nib tip.
  - **Gauss-Newton / Levenberg-Marquardt Solver:** `Coincident`, `Horizontal`, `Vertical`, `Parallel`, `Perpendicular`, `Tangent`, `Equal`, `Concentric`, `Fixed`, plus driving `Distance`, `PointLineDistance`, `Length`, `Radius`, `Diameter`, and `Angle`, plus a multi-mode `Measure / Area / Protractor` inspector.
  - **Modification & Transform Tools:** `Trim` (auto-splitting at intersections), `Extend`, `Split / Break`, `Join / Weld` (chains lines/arcs into closed CAM polylines), `Offset`, `Fillet` (R), `Chamfer` (D), `Mirror`, `Rotate`, `Scale`, `Point-to-Point Copy`, and `Linear` / `Circular Pattern`.
- **Fabrication Layers & 32-Swatch Gallery 3 Palette:** Pre-loaded CAM layers (`Cut / Through`, `Score / Etch`, `Bend / Fold`, `Pocket / Raster`, `Construction / Ref`, `Dimensions / Notes`), `0.13mm`–`1.00mm` line weights, 32 calibrated swatches, plus custom HSV & Hex controls.
- **Native `.fabcad` + CAD/CAM Exports:** Saves projects to `/home/root/fabcad/projects/` and exports R2000 ASCII `.dxf` (preserving layer names, nearest ACI `62` + `420` TrueColor), 1:1 `.svg`, 1:1 vector `.pdf`, and 300 DPI `.png`.

## Quick Start

### Desktop Build & Test (macOS / Linux)
```bash
./scripts/build-desktop.sh
./build/fabcad --demo
```

### Cross-Compile & Deploy to reMarkable Paper Pro
```bash
./deploy.sh
```
See [docs/DEPLOYMENT_AND_APPLOAD.md](docs/DEPLOYMENT_AND_APPLOAD.md) for SDK installation, digitizer calibration, and launching directly from stock `xochitl` via **AppLoad (`xovi`)**, and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for engine internals.
