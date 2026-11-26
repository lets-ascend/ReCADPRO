import QtQuick

// High-contrast inline calculator keypad popover supporting math expressions
// (e.g. "125.4 / 2", "3 + 3/8", "3 3/8\"") and updating constraints or tool
// parameters immediately on Enter.
Item {
    id: root
    anchors.fill: parent
    visible: false
    z: 200

    property var controller: null
    property string mode: "dimension" // "dimension" | "param"
    property var constraintId: 0
    property string paramName: ""
    property string title: "Value"
    property bool isAngle: false
    property string expression: ""

    signal accepted()
    signal closed()

    readonly property var preview: controller ? controller.previewExpression(expression, isAngle) : ({ ok: false, text: "" })

    function openForDimension(cid) {
        if (!controller)
            return
        mode = "dimension"
        constraintId = cid
        title = controller.constraintTitle(cid)
        isAngle = controller.constraintIsAngle(cid)
        expression = controller.constraintEditSeed(cid)
        visible = true
        exprInput.forceActiveFocus()
        exprInput.selectAll()
    }

    function openForParam(name, label, currentVal, angleMode) {
        mode = "param"
        paramName = name
        title = label
        isAngle = angleMode
        expression = String(currentVal)
        visible = true
        exprInput.forceActiveFocus()
        exprInput.selectAll()
    }

    function appendToken(tok) {
        if (exprInput.selectedText.length > 0) {
            expression = tok
            exprInput.deselect()
        } else {
            expression = expression + tok
        }
    }

    function backspace() {
        if (exprInput.selectedText.length > 0) {
            expression = ""
            exprInput.deselect()
        } else if (expression.length > 0) {
            expression = expression.slice(0, expression.length - 1)
        }
    }

    function commit() {
        if (!controller)
            return
        var ok = false
        if (mode === "dimension")
            ok = controller.setDimensionFromExpression(constraintId, expression)
        else
            ok = controller.setParameterFromExpression(paramName, expression)
        if (ok) {
            visible = false
            accepted()
        }
    }

    // Scrim (tap outside to close)
    MouseArea {
        anchors.fill: parent
        onClicked: {
            root.visible = false
            root.closed()
        }
    }

    Rectangle {
        id: card
        width: 432
        height: cardCol.implicitHeight + 28
        anchors.centerIn: parent
        color: "#FFFFFF"
        border.width: 3
        border.color: "#000000"

        // Eat clicks inside card
        MouseArea { anchors.fill: parent }

        Column {
            id: cardCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 14
            spacing: 10

            // Header
            Row {
                width: parent.width
                height: 36

                Text {
                    width: parent.width - 96
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.title
                    font.pixelSize: 18
                    font.bold: true
                    color: "#000000"
                    elide: Text.ElideRight
                }

                Text {
                    width: 96
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    text: root.preview.ok ? ("= " + root.preview.text) : "expr"
                    font.pixelSize: 15
                    font.bold: true
                    color: "#000000"
                }
            }

            // Expression display / keyboard field
            Rectangle {
                width: parent.width
                height: 54
                color: "#FFFFFF"
                border.width: 2
                border.color: "#000000"

                TextInput {
                    id: exprInput
                    anchors.fill: parent
                    anchors.margins: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 22
                    font.bold: true
                    color: "#000000"
                    selectionColor: "#000000"
                    selectedTextColor: "#FFFFFF"
                    text: root.expression
                    onTextEdited: root.expression = text
                    Keys.onReturnPressed: root.commit()
                    Keys.onEnterPressed: root.commit()
                    Keys.onEscapePressed: {
                        root.visible = false
                        root.closed()
                    }
                }
            }

            // Quick fraction & unit strip
            Grid {
                width: parent.width
                columns: 6
                spacing: 6

                Repeater {
                    model: root.isAngle
                           ? ["15", "30", "45", "60", "90", "135"]
                           : [" 1/16", " 1/8", " 1/4", " 1/2", "mm", "in"]
                    delegate: EInkButton {
                        width: (cardCol.width - 30) / 6
                        height: 48
                        compact: true
                        fontPixelSize: 13
                        text: modelData.trim()
                        onClicked: root.appendToken(modelData)
                    }
                }
            }

            // Main 4x4 calculator grid
            Grid {
                width: parent.width
                columns: 4
                spacing: 6

                Repeater {
                    model: [
                        "7", "8", "9", "/",
                        "4", "5", "6", "*",
                        "1", "2", "3", "-",
                        "0", ".", "(", "+",
                        ")", " ", "CLR", "\u232B"
                    ]
                    delegate: EInkButton {
                        width: (cardCol.width - 18) / 4
                        height: 52
                        fontPixelSize: 18
                        text: modelData === " " ? "SPC" : modelData
                        onClicked: {
                            if (modelData === "CLR")
                                root.expression = ""
                            else if (modelData === "\u232B")
                                root.backspace()
                            else
                                root.appendToken(modelData)
                        }
                    }
                }
            }

            // Footer actions
            Row {
                width: parent.width
                spacing: 8

                EInkButton {
                    width: (parent.width - 8) * 0.4
                    height: 52
                    text: "Cancel"
                    onClicked: {
                        root.visible = false
                        root.closed()
                    }
                }

                EInkButton {
                    width: (parent.width - 8) * 0.6
                    height: 52
                    text: "ENTER"
                    checked: true
                    enabledButton: root.expression.trim().length > 0
                    onClicked: root.commit()
                }
            }
        }
    }
}
