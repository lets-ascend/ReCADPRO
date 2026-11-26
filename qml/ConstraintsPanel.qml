import QtQuick

// Left-anchored Parametric Constraints Drawer: geometric + dimensional
// constraint palette (auto-highlighting valid choices for current selection)
// plus live list of active sketch constraints with conflict/redundant badges.
Rectangle {
    id: root
    width: 340
    clip: true
    color: "#FFFFFF"
    border.width: 2
    border.color: "#000000"
    visible: false
    z: 115

    property var controller: null
    property int selRev: 0

    signal editDimension(var constraintId)
    signal closeRequested()

    Connections {
        target: root.controller
        function onSelectionChanged() { root.selRev = root.selRev + 1 }
        function onContentChanged() { root.selRev = root.selRev + 1 }
    }

    MouseArea { anchors.fill: parent }

    Column {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Row {
            width: parent.width
            height: 48
            spacing: 8

            Column {
                width: parent.width - 56
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    text: "CONSTRAINTS"
                    font.pixelSize: 17
                    font.bold: true
                    color: "#000000"
                }

                Text {
                    text: root.controller ? root.controller.sketchStatusLabel : ""
                    font.pixelSize: 12
                    font.bold: true
                    color: root.controller && root.controller.sketchStatus === "over" ? "#DD0000"
                         : (root.controller && root.controller.sketchStatus === "full" ? "#007722" : "#004CD6")
                }
            }

            EInkButton {
                width: 48
                height: 48
                compact: true
                text: "X"
                onClicked: root.closeRequested()
            }
        }

        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            font.pixelSize: 12
            color: "#222222"
            text: "Select points or curves (enable MULTI for 2+ items), then tap a constraint:"
        }

        // Geometric constraints (3x3 grid, >=48px targets)
        Grid {
            id: geomGrid
            width: parent.width
            columns: 3
            spacing: 6

            Repeater {
                model: [
                    { id: "coincident",    label: "Coinc",    sym: "\u2022" },
                    { id: "horizontal",    label: "Horiz",    sym: "H" },
                    { id: "vertical",      label: "Vert",     sym: "V" },
                    { id: "parallel",      label: "Parallel", sym: "\u2225" },
                    { id: "perpendicular", label: "Perp",     sym: "\u27C2" },
                    { id: "tangent",       label: "Tangent",  sym: "T" },
                    { id: "equal",         label: "Equal",    sym: "=" },
                    { id: "concentric",    label: "Concent",  sym: "\u25CE" },
                    { id: "fixed",         label: "Fix",      sym: "\u2316" }
                ]
                delegate: EInkButton {
                    width: (geomGrid.width - 12) / 3
                    height: 52
                    compact: true
                    fontPixelSize: 14
                    text: modelData.sym + " " + modelData.label
                    enabledButton: {
                        var _ = root.selRev
                        return root.controller ? root.controller.canApplyConstraint(modelData.id) : false
                    }
                    onClicked: root.controller.applyConstraint(modelData.id)
                }
            }
        }

        // Dimensional constraints (3x2 grid)
        Grid {
            id: dimGrid
            width: parent.width
            columns: 3
            spacing: 6

            Repeater {
                model: [
                    { id: "distance",          label: "Dist" },
                    { id: "pointLineDistance", label: "Pt-Line" },
                    { id: "length",            label: "Length" },
                    { id: "radius",            label: "Radius" },
                    { id: "diameter",          label: "Diam \u00D8" },
                    { id: "angle",             label: "Angle \u2220" }
                ]
                delegate: EInkButton {
                    width: (dimGrid.width - 12) / 3
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: modelData.label
                    enabledButton: {
                        var _ = root.selRev
                        return root.controller ? root.controller.canApplyConstraint(modelData.id) : false
                    }
                    onClicked: root.controller.applyConstraint(modelData.id)
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 2
            color: "#000000"
        }

        Row {
            width: parent.width
            height: 48
            spacing: 8

            EInkButton {
                width: (parent.width - 8) * 0.5
                height: 48
                fontPixelSize: 12
                text: "DOF Colors"
                checked: root.controller ? root.controller.statusColorMode : false
                onClicked: if (root.controller) root.controller.statusColorMode = !root.controller.statusColorMode
            }

            EInkButton {
                width: (parent.width - 8) * 0.5
                height: 48
                fontPixelSize: 12
                text: "Constr. Toggle"
                enabledButton: root.controller ? root.controller.selectionCount > 0 : false
                onClicked: if (root.controller) root.controller.toggleSelectionConstruction()
            }
        }

        Text {
            text: "ACTIVE SKETCH CONSTRAINTS (" + (root.controller ? root.controller.constraints.count : 0) + ")"
            font.pixelSize: 12
            font.bold: true
            color: "#000000"
        }

        ListView {
            id: cList
            width: parent.width
            height: Math.max(96, root.height - 520)
            clip: true
            spacing: 5
            model: root.controller ? root.controller.constraints : null

            delegate: Rectangle {
                width: cList.width
                height: 48
                color: model.state === "conflicting" ? "#FFECEC" : "#FFFFFF"
                border.width: 2
                border.color: model.state === "conflicting" ? "#DD0000" : "#000000"

                Row {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 6

                    Item {
                        width: parent.width - 58
                        height: 40
                        anchors.verticalCenter: parent.verticalCenter

                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width

                            Text {
                                text: model.label + (model.displayValue.length > 0 ? (": " + model.displayValue) : "")
                                font.pixelSize: 14
                                font.bold: true
                                color: "#000000"
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: model.state !== "ok"
                                text: model.state.toUpperCase()
                                font.pixelSize: 10
                                font.bold: true
                                color: model.state === "conflicting" ? "#DD0000" : "#555555"
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: model.dimensional
                            onClicked: root.editDimension(model.constraintId)
                        }
                    }

                    EInkButton {
                        width: 44
                        height: 40
                        compact: true
                        fontPixelSize: 13
                        text: "X"
                        onClicked: root.controller.removeConstraint(model.constraintId)
                    }
                }
            }
        }
    }
}
