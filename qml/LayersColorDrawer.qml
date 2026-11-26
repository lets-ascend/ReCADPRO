import QtQuick

// Right-side drawer for Fabrication Layers (Cut/Score/Bend/Pocket/Ref/Notes +
// custom layers, visibility, lock, dashed, 0.13..1.0mm weights) AND the
// expanded 32-swatch Gallery-3-calibrated Color Picker with HSV + Hex controls.
Rectangle {
    id: root
    width: 440
    clip: true
    color: "#FFFFFF"
    border.width: 2
    border.color: "#000000"
    visible: false
    z: 120

    property var controller: null
    property int editingLayer: controller ? controller.activeLayerIndex : 0
    property real hueVal: 0.0
    property real satVal: 1.0
    property real valVal: 0.9
    property string hexText: "#E60000"
    property string renameBuffer: ""
    property int renamingIndex: -1

    signal closeRequested()

    function syncFromActive() {
        if (!controller)
            return
        editingLayer = controller.activeLayerIndex
        var c = controller.activeLayerColor
        hueVal = Math.max(0, c.hsvHue)
        satVal = c.hsvSaturation
        valVal = c.hsvValue
        hexText = controller.activeLayerColor.toString().toUpperCase()
    }

    function applyHsv() {
        var c = Qt.hsva(hueVal, satVal, valVal, 1.0)
        hexText = c.toString().toUpperCase()
        if (controller)
            controller.setLayerColor(editingLayer, hexText)
    }

    onVisibleChanged: if (visible) syncFromActive()
    Connections {
        target: root.controller
        function onActiveLayerChanged() { root.syncFromActive() }
    }

    MouseArea { anchors.fill: parent }

    Column {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        // Header
        Row {
            width: parent.width
            height: 48
            spacing: 8

            Text {
                width: parent.width - 172
                anchors.verticalCenter: parent.verticalCenter
                text: "FABRICATION LAYERS"
                font.pixelSize: 17
                font.bold: true
                color: "#000000"
            }

            EInkButton {
                width: 108
                height: 48
                text: "+ Layer"
                onClicked: if (root.controller) root.controller.addLayer("")
            }

            EInkButton {
                width: 48
                height: 48
                compact: true
                text: "X"
                onClicked: root.closeRequested()
            }
        }

        // Layer list
        ListView {
            id: layerList
            width: parent.width
            height: Math.max(120, root.height - 650)
            clip: true
            spacing: 6
            model: root.controller ? root.controller.layers : null

            delegate: Rectangle {
                width: layerList.width
                height: 56
                color: model.active ? "#EAEAEA" : "#FFFFFF"
                border.width: model.active ? 3 : 2
                border.color: "#000000"

                Row {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 6

                    // Swatch + select active layer
                    Rectangle {
                        width: 40
                        height: 44
                        anchors.verticalCenter: parent.verticalCenter
                        color: model.layerColor
                        border.width: 2
                        border.color: "#000000"

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.controller.setActiveLayer(model.layerIndex)
                                root.editingLayer = model.layerIndex
                            }
                        }
                    }

                    // Layer name (tap to activate, hold to rename)
                    Item {
                        width: parent.width - 216
                        height: 48
                        anchors.verticalCenter: parent.verticalCenter

                        Column {
                            visible: root.renamingIndex !== model.layerIndex
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width

                            Text {
                                width: parent.width
                                text: model.name
                                font.pixelSize: 15
                                font.bold: true
                                color: "#000000"
                                elide: Text.ElideRight
                            }

                            Text {
                                text: model.lineWeight.toFixed(2) + " mm"
                                      + (model.dashed ? " · dashed" : "")
                                      + " · " + model.entityCount + " obj"
                                font.pixelSize: 11
                                color: "#333333"
                            }
                        }

                        Rectangle {
                            visible: root.renamingIndex === model.layerIndex
                            anchors.fill: parent
                            border.width: 2
                            border.color: "#000000"

                            TextInput {
                                id: renameInput
                                anchors.fill: parent
                                anchors.margins: 6
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: 15
                                font.bold: true
                                text: model.name
                                onAccepted: {
                                    root.controller.renameLayer(model.layerIndex, text)
                                    root.renamingIndex = -1
                                }
                            }
                        }

                        MouseArea {
                            visible: root.renamingIndex !== model.layerIndex
                            anchors.fill: parent
                            onClicked: {
                                root.controller.setActiveLayer(model.layerIndex)
                                root.editingLayer = model.layerIndex
                            }
                            onPressAndHold: {
                                root.renamingIndex = model.layerIndex
                            }
                        }
                    }

                    EInkButton {
                        width: 48
                        height: 48
                        compact: true
                        fontPixelSize: 12
                        text: model.layerVisible ? "VIS" : "OFF"
                        checked: !model.layerVisible
                        onClicked: root.controller.setLayerVisible(model.layerIndex, !model.layerVisible)
                    }

                    EInkButton {
                        width: 48
                        height: 48
                        compact: true
                        fontPixelSize: 12
                        text: model.locked ? "LCK" : "FREE"
                        checked: model.locked
                        onClicked: root.controller.setLayerLocked(model.layerIndex, !model.locked)
                    }

                    EInkButton {
                        width: 48
                        height: 48
                        compact: true
                        fontPixelSize: 14
                        text: "DEL"
                        onClicked: root.controller.removeLayer(model.layerIndex)
                    }
                }
            }
        }

        // Line-weight & dash bar for active layer
        Rectangle {
            width: parent.width
            height: 2
            color: "#000000"
        }

        Row {
            width: parent.width
            height: 28
            spacing: 8

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "LINE WEIGHT (MM) & STYLE"
                font.pixelSize: 13
                font.bold: true
                color: "#000000"
            }

            Item { width: 12; height: 1 }

            EInkButton {
                width: 96
                height: 36
                compact: true
                fontPixelSize: 12
                text: "Move Sel Here"
                enabledButton: root.controller ? root.controller.selectionCount > 0 : false
                onClicked: root.controller.moveSelectionToActiveLayer()
            }
        }

        Grid {
            width: parent.width
            columns: 8
            spacing: 4

            Repeater {
                model: root.controller ? root.controller.lineWeights : []
                delegate: EInkButton {
                    width: (root.width - 24 - 28) / 8
                    height: 48
                    compact: true
                    fontPixelSize: 12
                    text: Number(modelData).toFixed(2)
                    checked: root.controller && Math.abs(root.controller.activeLayerWeight - Number(modelData)) < 0.005
                    onClicked: root.controller.setLayerWeight(root.editingLayer, Number(modelData))
                }
            }

            EInkButton {
                width: (root.width - 24 - 28) / 8
                height: 48
                compact: true
                fontPixelSize: 11
                text: "DASH"
                onClicked: {
                    if (!root.controller)
                        return
                    var idx = root.editingLayer
                    var cur = root.controller.layers.data(root.controller.layers.index(idx, 0), 261) // DashedRole
                    root.controller.setLayerDashed(idx, !cur)
                }
            }
        }

        // 32-Swatch Gallery-3 Calibrated Palette
        Rectangle {
            width: parent.width
            height: 2
            color: "#000000"
        }

        Text {
            text: "GALLERY 3 CALIBRATED PALETTE (32 SWATCHES)"
            font.pixelSize: 13
            font.bold: true
            color: "#000000"
        }

        Grid {
            id: swatchGrid
            width: parent.width
            columns: 8
            spacing: 5

            Repeater {
                model: root.controller ? root.controller.gallery3Swatches : []
                delegate: Rectangle {
                    width: (swatchGrid.width - 35) / 8
                    height: 48
                    color: modelData
                    border.width: (root.hexText.toUpperCase() === modelData.toUpperCase()) ? 4 : 2
                    border.color: "#000000"

                    Rectangle {
                        visible: root.hexText.toUpperCase() === modelData.toUpperCase()
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        color: "#FFFFFF"
                        border.width: 2
                        border.color: "#000000"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            root.hexText = modelData
                            if (root.controller)
                                root.controller.setLayerColor(root.editingLayer, modelData)
                        }
                    }
                }
            }
        }

        // Custom HSV + Hex Sliders
        Column {
            width: parent.width
            spacing: 6

            // H, S, V tactile bars (48px tall touch zones, crisp 2px borders, no gradients)
            Repeater {
                model: [
                    { label: "H", prop: "hue" },
                    { label: "S", prop: "sat" },
                    { label: "V", prop: "val" }
                ]
                delegate: Row {
                    width: parent.width
                    height: 36
                    spacing: 8

                    Text {
                        width: 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.label
                        font.pixelSize: 14
                        font.bold: true
                        color: "#000000"
                    }

                    Rectangle {
                        id: track
                        width: parent.width - 84
                        height: 32
                        anchors.verticalCenter: parent.verticalCenter
                        color: "#FFFFFF"
                        border.width: 2
                        border.color: "#000000"

                        readonly property real ratio: modelData.prop === "hue" ? root.hueVal
                                                    : (modelData.prop === "sat" ? root.satVal : root.valVal)

                        Rectangle {
                            x: 2
                            y: 2
                            width: Math.max(0, (track.width - 4) * track.ratio)
                            height: track.height - 4
                            color: "#000000"
                        }

                        MouseArea {
                            anchors.fill: parent
                            function setAt(mx) {
                                var v = Math.max(0.0, Math.min(1.0, mx / width))
                                if (modelData.prop === "hue") root.hueVal = v
                                else if (modelData.prop === "sat") root.satVal = v
                                else root.valVal = v
                                root.applyHsv()
                            }
                            onPressed: (m) => setAt(m.x)
                            onPositionChanged: (m) => { if (pressed) setAt(m.x) }
                        }
                    }

                    Text {
                        width: 48
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignRight
                        font.pixelSize: 13
                        font.bold: true
                        text: modelData.prop === "hue" ? Math.round(root.hueVal * 360) + "\u00B0"
                            : (modelData.prop === "sat" ? Math.round(root.satVal * 100) + "%"
                                                        : Math.round(root.valVal * 100) + "%")
                    }
                }
            }

            // Hex input + preview swatch + apply
            Row {
                width: parent.width
                height: 48
                spacing: 8

                Rectangle {
                    width: 48
                    height: 48
                    color: root.controller ? root.controller.activeLayerColor : "#000000"
                    border.width: 2
                    border.color: "#000000"
                }

                Rectangle {
                    width: parent.width - 172
                    height: 48
                    color: "#FFFFFF"
                    border.width: 2
                    border.color: "#000000"

                    TextInput {
                        anchors.fill: parent
                        anchors.margins: 8
                        verticalAlignment: TextInput.AlignVCenter
                        font.pixelSize: 16
                        font.bold: true
                        text: root.hexText
                        onTextEdited: root.hexText = text
                        onAccepted: if (root.controller) root.controller.setLayerColor(root.editingLayer, text)
                    }
                }

                EInkButton {
                    width: 108
                    height: 48
                    text: "Set Hex"
                    checked: true
                    onClicked: if (root.controller) root.controller.setLayerColor(root.editingLayer, root.hexText)
                }
            }
        }
    }
}
