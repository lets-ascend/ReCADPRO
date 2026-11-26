import QtQuick

// Project persistence (.fabcad) & CAD/CAM export dialog (DXF R2000, 1:1 SVG,
// 1:1 Vector PDF, 300 DPI PNG) with title-block and annotation options.
Item {
    id: root
    anchors.fill: parent
    visible: false
    z: 180

    property var controller: null
    property string projectName: ""
    property var savedProjects: []
    property bool includeTitleBlock: true
    property bool includeDimensions: true
    property bool includeConstruction: false

    function openModal() {
        if (!controller)
            return
        projectName = controller.fileName
        savedProjects = controller.projectFiles()
        visible = true
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.visible = false
    }

    Rectangle {
        width: 580
        height: col.implicitHeight + 32
        anchors.centerIn: parent
        color: "#FFFFFF"
        border.width: 3
        border.color: "#000000"

        MouseArea { anchors.fill: parent }

        Column {
            id: col
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 12

            Row {
                width: parent.width
                height: 48

                Text {
                    width: parent.width - 52
                    anchors.verticalCenter: parent.verticalCenter
                    text: "PROJECT & CAD/CAM EXPORT"
                    font.pixelSize: 19
                    font.bold: true
                    color: "#000000"
                }

                EInkButton {
                    width: 48
                    height: 48
                    compact: true
                    text: "X"
                    onClicked: root.visible = false
                }
            }

            // New sheet templates + demo loader
            Text {
                text: "NEW SHEET / TEMPLATE"
                font.pixelSize: 13
                font.bold: true
                color: "#000000"
            }

            Row {
                width: parent.width
                spacing: 6

                EInkButton {
                    width: (parent.width - 24) / 5
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: "A4 (mm)"
                    onClicked: {
                        root.controller.newDocument(297, 210, 1.0, "mm")
                        root.visible = false
                    }
                }
                EInkButton {
                    width: (parent.width - 24) / 5
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: "A3 (mm)"
                    onClicked: {
                        root.controller.newDocument(420, 297, 1.0, "mm")
                        root.visible = false
                    }
                }
                EInkButton {
                    width: (parent.width - 24) / 5
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: "Letter (in)"
                    onClicked: {
                        root.controller.newDocument(279.4, 215.9, 1.0, "in")
                        root.visible = false
                    }
                }
                EInkButton {
                    width: (parent.width - 24) / 5
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: "Screen 1:1"
                    onClicked: {
                        root.controller.newDocument(239.6, 179.7, 1.0, "mm")
                        root.visible = false
                    }
                }
                EInkButton {
                    width: (parent.width - 24) / 5
                    height: 48
                    compact: true
                    fontPixelSize: 13
                    text: "Demo Part"
                    onClicked: {
                        root.controller.loadDemoBracket()
                        root.visible = false
                    }
                }
            }

            Rectangle { width: parent.width; height: 2; color: "#000000" }

            // Native .fabcad save / open
            Text {
                text: "SAVE PROJECT (.FABCAD)  \u2192  " + (root.controller ? root.controller.projectsFolder : "")
                font.pixelSize: 12
                font.bold: true
                color: "#000000"
                elide: Text.ElideMiddle
                width: parent.width
            }

            Row {
                width: parent.width
                height: 50
                spacing: 8

                Rectangle {
                    width: parent.width - 148
                    height: 50
                    border.width: 2
                    border.color: "#000000"

                    TextInput {
                        anchors.fill: parent
                        anchors.margins: 10
                        verticalAlignment: TextInput.AlignVCenter
                        font.pixelSize: 17
                        font.bold: true
                        text: root.projectName
                        onTextEdited: root.projectName = text
                        onAccepted: {
                            if (root.controller.saveProjectAs(root.projectName))
                                root.visible = false
                        }
                    }
                }

                EInkButton {
                    width: 140
                    height: 50
                    text: "Save .fabcad"
                    checked: true
                    onClicked: {
                        if (root.controller.saveProjectAs(root.projectName))
                            root.visible = false
                    }
                }
            }

            // Recent .fabcad files
            Column {
                visible: root.savedProjects.length > 0
                width: parent.width
                spacing: 6

                Text {
                    text: "OPEN SAVED PROJECT"
                    font.pixelSize: 12
                    font.bold: true
                    color: "#000000"
                }

                Flow {
                    width: parent.width
                    spacing: 6

                    Repeater {
                        model: root.savedProjects
                        delegate: EInkButton {
                            height: 48
                            text: modelData
                            onClicked: {
                                if (root.controller.openProject(modelData))
                                    root.visible = false
                            }
                        }
                    }
                }
            }

            Rectangle { width: parent.width; height: 2; color: "#000000" }

            // Export options & formats
            Text {
                text: "EXPORT 1:1 CAD / CAM FILES  \u2192  " + (root.controller ? root.controller.exportsFolder : "")
                font.pixelSize: 12
                font.bold: true
                color: "#000000"
                elide: Text.ElideMiddle
                width: parent.width
            }

            Row {
                width: parent.width
                spacing: 8

                EInkButton {
                    width: (parent.width - 16) / 3
                    height: 48
                    fontPixelSize: 13
                    text: "Title Block"
                    checked: root.includeTitleBlock
                    onClicked: root.includeTitleBlock = !root.includeTitleBlock
                }

                EInkButton {
                    width: (parent.width - 16) / 3
                    height: 48
                    fontPixelSize: 13
                    text: "Dimensions"
                    checked: root.includeDimensions
                    onClicked: root.includeDimensions = !root.includeDimensions
                }

                EInkButton {
                    width: (parent.width - 16) / 3
                    height: 48
                    fontPixelSize: 13
                    text: "Construction"
                    checked: root.includeConstruction
                    onClicked: root.includeConstruction = !root.includeConstruction
                }
            }

            Row {
                width: parent.width
                spacing: 8

                Repeater {
                    model: [
                        { fmt: "dxf", label: "DXF (CAM)", sub: "R2000 + ACI/RGB" },
                        { fmt: "svg", label: "SVG 1:1",   sub: "Vector mm" },
                        { fmt: "pdf", label: "PDF 1:1",   sub: "True-scale" },
                        { fmt: "png", label: "PNG",       sub: "300 DPI" }
                    ]
                    delegate: EInkButton {
                        width: (col.width - 24) / 4
                        height: 58
                        text: modelData.label
                        subText: modelData.sub
                        onClicked: {
                            root.controller.exportDrawing(modelData.fmt, root.includeTitleBlock,
                                                          root.includeDimensions, root.includeConstruction)
                            root.visible = false
                        }
                    }
                }
            }
        }
    }
}
