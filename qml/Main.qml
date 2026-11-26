import QtQuick
import QtQuick.Window
import FabCAD

// Main application window tailored for the reMarkable Paper Pro (2160x1620,
// 11.8" Gallery 3 display):
//   - Left Thumb Rail for non-dominant thumb tool switching (>=48px targets)
//   - Top Context Bar with document, layer pill, units, grid, ortho, save/export
//   - Hardware-aware QSGNode CadCanvasItem with two-finger Pinch/Drag handlers
//   - Inline calculator keypad popover, fabrication layer + 32-swatch drawer,
//     and parametric constraints drawer.
Window {
    id: win
    width: docController.deviceBuild ? 2160 : 1440
    height: docController.deviceBuild ? 1620 : 980
    visible: true
    color: "#FFFFFF"
    title: "FabCAD — " + docController.fileName + (docController.modified ? " *" : "")

    property string activeFlyout: "" // "" | "line" | "rect" | "circle" | "mod"
    property double pendingTextXMm: 0
    property double pendingTextYMm: 0
    property string toastText: ""

    function showToast(msg) {
        toastText = msg
        toastTimer.restart()
    }

    function cycleGridPreset() {
        var list = canvas.gridPresets
        var idx = list.indexOf(canvas.gridPreset)
        canvas.gridPreset = list[(idx + 1) % list.length]
    }

    Component.onCompleted: {
        if (typeof fabStartWithDemo !== "undefined" && fabStartWithDemo)
            docController.loadDemoBracket()
        if (typeof fabUiPreset !== "undefined") {
            if (fabUiPreset === "drawers") {
                constraintsPanel.visible = true
                layersDrawer.visible = true
            } else if (fabUiPreset === "keypad") {
                keypad.openForParam("offsetMm", "Offset Distance (MM)", "125.4 / 2", false)
            } else if (fabUiPreset === "export") {
                fileModal.openModal()
            }
        }
    }

    DocumentController {
        id: docController
        onToast: (msg) => win.showToast(msg)
        onEditDimensionRequested: (cid) => keypad.openForDimension(cid)
    }

    Timer {
        id: toastTimer
        interval: 2600
        onTriggered: win.toastText = ""
    }

    // Keyboard shortcuts for desktop & Type Folio productivity
    Item {
        anchors.fill: parent
        focus: !keypad.visible && !fileModal.visible && !textModal.visible
        Keys.onPressed: (ev) => {
            var ctrl = (ev.modifiers & Qt.ControlModifier) || (ev.modifiers & Qt.MetaModifier)
            if (ctrl && ev.key === Qt.Key_Z) {
                if (ev.modifiers & Qt.ShiftModifier) docController.redo()
                else docController.undo()
                ev.accepted = true
            } else if (ctrl && ev.key === Qt.Key_Y) {
                docController.redo()
                ev.accepted = true
            } else if (ctrl && ev.key === Qt.Key_S) {
                docController.save()
                ev.accepted = true
            } else if (ctrl && ev.key === Qt.Key_A) {
                docController.selectAll()
                ev.accepted = true
            } else if (ev.key === Qt.Key_Delete || ev.key === Qt.Key_Backspace) {
                docController.deleteSelected()
                ev.accepted = true
            } else if (ev.key === Qt.Key_Escape) {
                win.activeFlyout = ""
                canvas.cancelTool()
                ev.accepted = true
            } else if (ev.key === Qt.Key_Return || ev.key === Qt.Key_Enter) {
                canvas.finishTool()
                ev.accepted = true
            } else if (ev.key === Qt.Key_L) {
                canvas.tool = "line"
            } else if (ev.key === Qt.Key_R) {
                canvas.tool = "rect"
            } else if (ev.key === Qt.Key_P) {
                canvas.tool = "polygon"
            } else if (ev.key === Qt.Key_S && !ctrl) {
                canvas.tool = "slot"
            } else if (ev.key === Qt.Key_C) {
                canvas.tool = "circle"
            } else if (ev.key === Qt.Key_D) {
                canvas.tool = "dimension"
            } else if (ev.key === Qt.Key_M) {
                canvas.tool = "measure"
            } else if (ev.key === Qt.Key_T) {
                canvas.tool = "trim"
            } else if (ev.key === Qt.Key_V) {
                canvas.tool = "select"
            }
        }
    }

    // =========================================================================
    // TOP CONTEXT BAR (60px high, crisp 2px solid bottom border)
    // =========================================================================
    Rectangle {
        id: topBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 62
        color: "#FFFFFF"
        z: 100

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: "#000000"
        }

        Row {
            anchors.fill: parent
            anchors.margins: 6
            spacing: 6

            // Active document button -> opens File/Project modal
            EInkButton {
                height: 48
                text: docController.fileName + (docController.modified ? " *" : "")
                subText: docController.sketchStatusLabel
                onClicked: fileModal.openModal()
            }

            // Active fabrication layer pill -> toggles Layer & Color Drawer
            EInkButton {
                height: 48
                hasSwatch: true
                swatchColor: docController.activeLayerColor
                text: docController.activeLayerName
                subText: docController.activeLayerWeight.toFixed(2) + " mm"
                checked: layersDrawer.visible
                onClicked: layersDrawer.visible = !layersDrawer.visible
            }

            // Unit toggle (MM / IN)
            EInkButton {
                width: 62
                height: 48
                compact: true
                text: docController.unit
                subText: "UNIT"
                onClicked: docController.toggleUnit()
            }

            // Grid snap toggle + preset cycler
            EInkButton {
                height: 48
                compact: true
                text: "GRID " + canvas.gridPreset
                subText: canvas.snapToGrid ? "SNAP ON" : "TAP=SNAP"
                checked: canvas.snapToGrid
                onClicked: canvas.snapToGrid = !canvas.snapToGrid
                onPressAndHold: win.cycleGridPreset()
            }

            EInkButton {
                width: 50
                height: 48
                compact: true
                text: "\u25A6"
                subText: "STEP"
                onClicked: win.cycleGridPreset()
            }

            // Ortho lock
            EInkButton {
                width: 74
                height: 48
                compact: true
                text: "ORTHO"
                checked: canvas.orthoLock
                onClicked: canvas.orthoLock = !canvas.orthoLock
            }

            // Contextual tool parameter chip -> opens Inline Numeric Keypad!
            EInkButton {
                visible: canvas.tool === "fillet" || canvas.tool === "chamfer"
                      || canvas.tool === "offset" || canvas.tool === "polygon"
                      || canvas.tool === "rotate" || canvas.tool === "scale"
                      || canvas.tool === "linearPattern" || canvas.tool === "circularPattern"
                height: 48
                text: canvas.tool === "fillet" ? ("R = " + docController.formatLength(docController.filletRadiusMm))
                    : canvas.tool === "chamfer" ? ("D = " + docController.formatLength(docController.chamferDistMm))
                    : canvas.tool === "offset" ? ("Off = " + docController.formatLength(docController.offsetMm))
                    : canvas.tool === "polygon" ? (docController.polygonSides + " Sides")
                    : canvas.tool === "rotate" ? ("\u2220 " + docController.rotateAngleDeg.toFixed(1) + "\u00B0")
                    : canvas.tool === "scale" ? ("\u00D7 " + docController.scaleFactor.toFixed(2))
                    : ("N = " + docController.patternCount + "\u00D7")
                subText: "TAP KEYPAD"
                onClicked: {
                    if (canvas.tool === "fillet")
                        keypad.openForParam("filletRadiusMm", "Fillet Radius (" + docController.unit + ")",
                                            docController.filletRadiusMm, false)
                    else if (canvas.tool === "chamfer")
                        keypad.openForParam("chamferDistMm", "Chamfer Distance (" + docController.unit + ")",
                                            docController.chamferDistMm, false)
                    else if (canvas.tool === "offset")
                        keypad.openForParam("offsetMm", "Offset Distance (" + docController.unit + ")",
                                            docController.offsetMm, false)
                    else if (canvas.tool === "polygon")
                        keypad.openForParam("polygonSides", "Polygon Side Count (3-36)",
                                            docController.polygonSides, true)
                    else if (canvas.tool === "rotate")
                        keypad.openForParam("rotateAngleDeg", "Rotation Angle (deg CCW)",
                                            docController.rotateAngleDeg, true)
                    else if (canvas.tool === "scale")
                        keypad.openForParam("scaleFactor", "Scale Factor (e.g. 2, 1/2, 25.4)",
                                            docController.scaleFactor, true)
                    else
                        keypad.openForParam("patternCount", "Pattern Instance Count",
                                            docController.patternCount, true)
                }
            }

            // Inscribed vs Circumscribed (Across-Flats) toggle for Regular Polygon
            EInkButton {
                visible: canvas.tool === "polygon"
                height: 48
                compact: true
                text: docController.polygonCircumscribed ? "FLATS" : "VERTEX"
                subText: "POLY MODE"
                checked: docController.polygonCircumscribed
                onClicked: docController.polygonCircumscribed = !docController.polygonCircumscribed
            }

            // Keep-Original Copy toggle for Rotate & Scale
            EInkButton {
                visible: canvas.tool === "rotate" || canvas.tool === "scale"
                height: 48
                compact: true
                text: "COPY"
                checked: docController.transformCopy
                onClicked: docController.transformCopy = !docController.transformCopy
            }

            // One-tap Weld Selected when multiple items are selected
            EInkButton {
                visible: docController.selectionCount >= 2 && canvas.tool === "select"
                height: 48
                compact: true
                text: "WELD"
                onClicked: docController.joinSelected()
            }

            // Multi-select toggle when Select tool is active (essential on stylus/touch!)
            EInkButton {
                visible: canvas.tool === "select"
                height: 48
                compact: true
                text: "MULTI"
                checked: docController.multiSelect
                onClicked: docController.multiSelect = !docController.multiSelect
            }

            // Radius / Diameter mode when Dimension tool is active
            EInkButton {
                visible: canvas.tool === "dimension"
                width: 64
                height: 48
                compact: true
                text: docController.useDiameter ? "\u00D8 DIA" : "R RAD"
                checked: docController.useDiameter
                onClicked: docController.useDiameter = !docController.useDiameter
            }

            // Selection delete button when items are selected
            EInkButton {
                visible: docController.selectionCount > 0
                height: 48
                compact: true
                text: "DEL (" + docController.selectionCount + ")"
                onClicked: docController.deleteSelected()
            }
        }

        // Right-aligned Save & Export actions
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 8
            spacing: 6

            EInkButton {
                height: 48
                compact: true
                text: "Save"
                onClicked: {
                    if (docController.hasFilePath)
                        docController.save()
                    else
                        fileModal.openModal()
                }
            }

            EInkButton {
                height: 48
                compact: true
                text: "Export"
                checked: fileModal.visible
                onClicked: fileModal.openModal()
            }
        }
    }

    // =========================================================================
    // LEFT THUMB RAIL (84px wide, non-dominant thumb access, >=48px targets)
    // =========================================================================
    Rectangle {
        id: thumbRail
        anchors.top: topBar.bottom
        anchors.bottom: statusBar.top
        anchors.left: parent.left
        width: 84
        color: "#FFFFFF"
        z: 100

        Rectangle {
            anchors.right: parent.right
            height: parent.height
            width: 2
            color: "#000000"
        }

        Column {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 6
            spacing: 6

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "copy" ? "Copy"
                    : canvas.tool === "rotate" ? "Rotate"
                    : canvas.tool === "scale" ? "Scale" : "Select"
                subText: "\u25B8"
                checked: canvas.tool === "select" || canvas.tool === "copy"
                      || canvas.tool === "rotate" || canvas.tool === "scale"
                onClicked: {
                    if (win.activeFlyout === "select") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "select"
                    else { win.activeFlyout = ""; canvas.tool = "select" }
                }
                onPressAndHold: win.activeFlyout = "select"
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "polyline" ? "Poly"
                    : canvas.tool === "spline" ? "Spline"
                    : canvas.tool === "construction" ? "Const"
                    : canvas.tool === "xline" ? "XLine"
                    : canvas.tool === "point" ? "Point"
                    : canvas.tool === "sketch" ? "Ink" : "Line"
                subText: "\u25B8"
                checked: canvas.tool === "line" || canvas.tool === "polyline"
                      || canvas.tool === "spline" || canvas.tool === "construction"
                      || canvas.tool === "xline" || canvas.tool === "point"
                      || canvas.tool === "sketch"
                onClicked: {
                    if (win.activeFlyout === "line") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "line"
                    else { win.activeFlyout = ""; canvas.tool = "line" }
                }
                onPressAndHold: win.activeFlyout = "line"
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "rectCenter" ? "C-Rect"
                    : canvas.tool === "polygon" ? "N-Gon"
                    : canvas.tool === "slot" ? "Slot"
                    : canvas.tool === "ellipse" ? "Ellips" : "Shape"
                subText: "\u25B8"
                checked: canvas.tool === "rect" || canvas.tool === "rectCenter"
                      || canvas.tool === "polygon" || canvas.tool === "slot"
                      || canvas.tool === "ellipse"
                onClicked: {
                    if (win.activeFlyout === "rect") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "rect"
                    else { win.activeFlyout = ""; canvas.tool = "rect" }
                }
                onPressAndHold: win.activeFlyout = "rect"
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "circle2p" ? "Cir 2P"
                    : canvas.tool === "circle3p" ? "Cir 3P"
                    : canvas.tool === "arc3" ? "Arc 3P"
                    : canvas.tool === "arcCenter" ? "Arc C" : "Circle"
                subText: "\u25B8"
                checked: canvas.tool === "circle" || canvas.tool === "circle2p"
                      || canvas.tool === "circle3p" || canvas.tool === "arc3"
                      || canvas.tool === "arcCenter"
                onClicked: {
                    if (win.activeFlyout === "circle") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "circle"
                    else { win.activeFlyout = ""; canvas.tool = "circle" }
                }
                onPressAndHold: win.activeFlyout = "circle"
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "measure" ? "Meas"
                    : canvas.tool === "text" ? "Note" : "Dim"
                subText: "\u25B8"
                checked: canvas.tool === "dimension" || canvas.tool === "measure" || canvas.tool === "text"
                onClicked: {
                    if (win.activeFlyout === "dim") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "dim"
                    else { win.activeFlyout = ""; canvas.tool = "dimension" }
                }
                onPressAndHold: win.activeFlyout = "dim"
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: "Constr"
                subText: "\u2225 \u27C2 ="
                checked: constraintsPanel.visible
                onClicked: {
                    win.activeFlyout = ""
                    constraintsPanel.visible = !constraintsPanel.visible
                }
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: canvas.tool === "extend" ? "Extend"
                    : canvas.tool === "split" ? "Split"
                    : canvas.tool === "join" ? "Weld"
                    : canvas.tool === "offset" ? "Offset"
                    : canvas.tool === "fillet" ? "Fillet"
                    : canvas.tool === "chamfer" ? "Chamf"
                    : canvas.tool === "mirror" ? "Mirror"
                    : canvas.tool === "linearPattern" ? "L-Pat"
                    : canvas.tool === "circularPattern" ? "C-Pat"
                    : canvas.tool === "eraser" ? "Erase" : "Modify"
                subText: "\u25B8"
                checked: canvas.tool === "trim" || canvas.tool === "extend"
                      || canvas.tool === "split" || canvas.tool === "join"
                      || canvas.tool === "offset" || canvas.tool === "fillet"
                      || canvas.tool === "chamfer" || canvas.tool === "mirror"
                      || canvas.tool === "linearPattern" || canvas.tool === "circularPattern"
                      || canvas.tool === "eraser"
                onClicked: {
                    if (win.activeFlyout === "mod") win.activeFlyout = ""
                    else if (checked) win.activeFlyout = "mod"
                    else { win.activeFlyout = ""; canvas.tool = "trim" }
                }
                onPressAndHold: win.activeFlyout = "mod"
            }

            // Finish / Cancel buttons appear while a multi-step tool is active
            EInkButton {
                visible: canvas.toolBusy
                width: 70; height: 48; compact: true
                text: "Done"
                checked: true
                onClicked: canvas.finishTool()
            }
        }

        // Bottom-pinned Undo / Redo for effortless left-thumb tapping
        Column {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 6
            spacing: 6

            EInkButton {
                width: 70; height: 52; compact: true
                text: "Undo"
                enabledButton: docController.canUndo
                onClicked: docController.undo()
            }

            EInkButton {
                width: 70; height: 52; compact: true
                text: "Redo"
                enabledButton: docController.canRedo
                onClicked: docController.redo()
            }
        }
    }

    // Sub-tool flyout strip next to Left Thumb Rail (2-column grid when >6 items)
    Rectangle {
        visible: win.activeFlyout.length > 0
        anchors.left: thumbRail.right
        anchors.top: topBar.bottom
        anchors.topMargin: 8
        width: flyoutGrid.implicitWidth + 16
        height: flyoutGrid.implicitHeight + 16
        color: "#FFFFFF"
        border.width: 3
        border.color: "#000000"
        z: 130

        readonly property var flyoutItems:
            win.activeFlyout === "select" ? [
                { id: "select", label: "Select / Flex" },
                { id: "copy",   label: "Copy Pt \u2192 Pt" },
                { id: "rotate", label: "Rotate" },
                { id: "scale",  label: "Scale" }
            ]
            : win.activeFlyout === "line" ? [
                { id: "line",         label: "Line" },
                { id: "polyline",     label: "Polyline" },
                { id: "spline",       label: "Smooth Spline" },
                { id: "construction", label: "Constr. Segment" },
                { id: "xline",        label: "XLine Sheet Guide" },
                { id: "point",        label: "Reference Point" },
                { id: "sketch",       label: "Freehand Ink" }
            ]
            : win.activeFlyout === "rect" ? [
                { id: "rect",       label: "Corner Rectangle" },
                { id: "rectCenter", label: "Center Rectangle" },
                { id: "polygon",    label: "Regular Polygon (N)" },
                { id: "slot",       label: "Obround Slot" },
                { id: "ellipse",    label: "Rotated Ellipse" }
            ]
            : win.activeFlyout === "circle" ? [
                { id: "circle",    label: "Center Circle" },
                { id: "circle2p",  label: "2-Point Circle (\u00D8)" },
                { id: "circle3p",  label: "3-Point Circle" },
                { id: "arc3",      label: "3-Point Arc" },
                { id: "arcCenter", label: "Center-Point Arc" }
            ]
            : win.activeFlyout === "dim" ? [
                { id: "dimension", label: "Driving Dimension" },
                { id: "measure",   label: "Measure / Area / \u2220" },
                { id: "text",      label: "Drawing Note" }
            ]
            : win.activeFlyout === "mod" ? [
                { id: "trim",            label: "Trim (Auto-Split)" },
                { id: "extend",          label: "Extend to Curve" },
                { id: "split",           label: "Split / Break" },
                { id: "join",            label: "Join / Weld Loop" },
                { id: "offset",          label: "Offset Curve" },
                { id: "fillet",          label: "Fillet Corner (R)" },
                { id: "chamfer",         label: "Chamfer Bevel (D)" },
                { id: "mirror",          label: "Mirror Across Axis" },
                { id: "linearPattern",   label: "Linear Pattern" },
                { id: "circularPattern", label: "Circular Pattern" },
                { id: "eraser",          label: "Eraser" }
            ] : []

        Grid {
            id: flyoutGrid
            anchors.centerIn: parent
            columns: parent.flyoutItems.length > 6 ? 2 : 1
            spacing: 6

            Repeater {
                model: parent.parent.flyoutItems
                delegate: EInkButton {
                    width: 204
                    height: 48
                    text: modelData.label
                    checked: canvas.tool === modelData.id
                    onClicked: {
                        canvas.tool = modelData.id
                        win.activeFlyout = ""
                    }
                }
            }
        }
    }

    // =========================================================================
    // MAIN SCENEGRAPH CAD CANVAS + TWO-FINGER GESTURE HANDLERS
    // =========================================================================
    CadCanvasItem {
        id: canvas
        anchors.top: topBar.bottom
        anchors.bottom: statusBar.top
        anchors.left: thumbRail.right
        anchors.right: parent.right
        controller: docController

        onTextRequested: (xMm, yMm) => {
            win.pendingTextXMm = xMm
            win.pendingTextYMm = yMm
            noteInput.text = ""
            textModal.visible = true
            noteInput.forceActiveFocus()
        }

        // Two-finger pinch-to-zoom & pan (automatically gated by palm rejection!)
        PinchHandler {
            id: pinchHandler
            target: null
            minimumPointCount: 2
            enabled: canvas.touchAllowed
            property real prevScale: 1.0
            property point prevCentroid: Qt.point(0, 0)

            onActiveChanged: {
                if (active) {
                    prevScale = 1.0
                    prevCentroid = centroid.position
                    canvas.beginTouchNavigation()
                } else {
                    canvas.endTouchNavigation()
                }
            }
            onActiveScaleChanged: {
                if (!active)
                    return
                var factor = activeScale / prevScale
                prevScale = activeScale
                canvas.pinchBy(factor, centroid.position.x, centroid.position.y)
            }
            onCentroidChanged: {
                if (!active)
                    return
                var dx = centroid.position.x - prevCentroid.x
                var dy = centroid.position.y - prevCentroid.y
                prevCentroid = centroid.position
                if (Math.abs(dx) > 0.2 || Math.abs(dy) > 0.2)
                    canvas.panByPixels(dx, dy)
            }
        }

        // Pure two-finger drag pan
        DragHandler {
            id: twoFingerPan
            target: null
            minimumPointCount: 2
            maximumPointCount: 2
            enabled: canvas.touchAllowed && !pinchHandler.active
            property point prevPos: Qt.point(0, 0)

            onActiveChanged: {
                if (active) {
                    prevPos = centroid.position
                    canvas.beginTouchNavigation()
                } else {
                    canvas.endTouchNavigation()
                }
            }
            onCentroidChanged: {
                if (!active)
                    return
                var dx = centroid.position.x - prevPos.x
                var dy = centroid.position.y - prevPos.y
                prevPos = centroid.position
                canvas.panByPixels(dx, dy)
            }
        }

        // Live 1-bit monochrome HUD readout pill during active tool interaction
        Rectangle {
            visible: canvas.readout.length > 0
            x: Math.max(12, Math.min(canvas.width - width - 12, canvas.readoutScreenPos.x + 18))
            y: Math.max(12, Math.min(canvas.height - height - 12, canvas.readoutScreenPos.y - 46))
            width: readoutTxt.implicitWidth + 16
            height: 32
            color: "#FFFFFF"
            border.width: 2
            border.color: "#000000"

            Text {
                id: readoutTxt
                anchors.centerIn: parent
                text: canvas.readout
                font.pixelSize: 14
                font.bold: true
                color: "#000000"
            }
        }
    }

    // =========================================================================
    // BOTTOM STATUS & VIEWPORT ZOOM BAR
    // =========================================================================
    Rectangle {
        id: statusBar
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 54
        color: "#FFFFFF"
        z: 100

        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: 2
            color: "#000000"
        }

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: zoomRow.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: canvas.hint + "   [" + (canvas.interacting ? "1-BIT FAST PASS" : "COLOR COMMIT") + " · "
                  + canvas.lastFrameMs.toFixed(2) + " ms]"
            font.pixelSize: 13
            font.bold: true
            color: "#000000"
            elide: Text.ElideRight
        }

        Row {
            id: zoomRow
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            EInkButton {
                width: 48; height: 44; compact: true
                text: "-"
                onClicked: canvas.zoomOut()
            }
            EInkButton {
                width: 68; height: 44; compact: true
                fontPixelSize: 13
                text: canvas.zoomPercent + "%"
                onClicked: canvas.zoomToTrueScale()
            }
            EInkButton {
                width: 48; height: 44; compact: true
                text: "+"
                onClicked: canvas.zoomIn()
            }
            EInkButton {
                width: 58; height: 44; compact: true
                fontPixelSize: 13
                text: "1:1"
                onClicked: canvas.zoomToTrueScale()
            }
            EInkButton {
                width: 58; height: 44; compact: true
                fontPixelSize: 13
                text: "Fit"
                onClicked: canvas.zoomToFit()
            }
        }
    }

    // =========================================================================
    // DRAWERS, KEYPAD POPOVER, TEXT NOTE MODAL & TOAST
    // =========================================================================
    ConstraintsPanel {
        id: constraintsPanel
        anchors.left: thumbRail.right
        anchors.top: topBar.bottom
        anchors.bottom: statusBar.top
        controller: docController
        onEditDimension: (cid) => keypad.openForDimension(cid)
        onCloseRequested: visible = false
    }

    LayersColorDrawer {
        id: layersDrawer
        anchors.right: parent.right
        anchors.top: topBar.bottom
        anchors.bottom: statusBar.top
        controller: docController
        onCloseRequested: visible = false
    }

    NumericKeypadPopover {
        id: keypad
        controller: docController
    }

    FileExportModal {
        id: fileModal
        controller: docController
    }

    // Simple high-contrast text annotation modal
    Item {
        id: textModal
        anchors.fill: parent
        visible: false
        z: 190

        MouseArea {
            anchors.fill: parent
            onClicked: textModal.visible = false
        }

        Rectangle {
            width: 420
            height: 168
            anchors.centerIn: parent
            color: "#FFFFFF"
            border.width: 3
            border.color: "#000000"

            MouseArea { anchors.fill: parent }

            Column {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                Text {
                    text: "ADD DRAWING NOTE"
                    font.pixelSize: 16
                    font.bold: true
                    color: "#000000"
                }

                Rectangle {
                    width: parent.width
                    height: 48
                    border.width: 2
                    border.color: "#000000"

                    TextInput {
                        id: noteInput
                        anchors.fill: parent
                        anchors.margins: 8
                        verticalAlignment: TextInput.AlignVCenter
                        font.pixelSize: 17
                        font.bold: true
                        onAccepted: {
                            docController.addText(win.pendingTextXMm, win.pendingTextYMm, text)
                            textModal.visible = false
                        }
                    }
                }

                Row {
                    width: parent.width
                    spacing: 8

                    EInkButton {
                        width: (parent.width - 8) * 0.4
                        height: 48
                        text: "Cancel"
                        onClicked: textModal.visible = false
                    }

                    EInkButton {
                        width: (parent.width - 8) * 0.6
                        height: 48
                        text: "Place Note"
                        checked: true
                        onClicked: {
                            docController.addText(win.pendingTextXMm, win.pendingTextYMm, noteInput.text)
                            textModal.visible = false
                        }
                    }
                }
            }
        }
    }

    // Crisp monochrome toast banner
    Rectangle {
        visible: win.toastText.length > 0
        anchors.horizontalCenter: canvas.horizontalCenter
        anchors.top: topBar.bottom
        anchors.topMargin: 12
        width: toastLabel.implicitWidth + 28
        height: 44
        color: "#000000"
        border.width: 2
        border.color: "#000000"
        z: 250

        Text {
            id: toastLabel
            anchors.centerIn: parent
            text: win.toastText
            font.pixelSize: 15
            font.bold: true
            color: "#FFFFFF"
        }
    }
}
