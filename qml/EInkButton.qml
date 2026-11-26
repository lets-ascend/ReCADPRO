import QtQuick

// Zero-hover, zero-gradient, crisp 2px-border button for Gallery 3 e-ink.
// Enforces a 48x48px minimum touch target; inverts cleanly when active/pressed.
Rectangle {
    id: root

    property string text: ""
    property string subText: ""
    property bool checked: false
    property bool enabledButton: true
    property color swatchColor: "transparent"
    property bool hasSwatch: false
    property int fontPixelSize: 15
    property bool compact: false

    signal clicked()
    signal pressAndHold()

    readonly property bool inverted: enabledButton && (checked || mouseArea.pressed)

    implicitWidth: Math.max(compact ? 48 : 56, contentRow.implicitWidth + (compact ? 16 : 22))
    implicitHeight: 48
    color: !enabledButton ? "#F2F2F2" : (inverted ? "#000000" : "#FFFFFF")
    border.width: 2
    border.color: enabledButton ? "#000000" : "#9E9E9E"

    Row {
        id: contentRow
        anchors.centerIn: parent
        spacing: 6

        Rectangle {
            visible: root.hasSwatch
            width: 16
            height: 16
            anchors.verticalCenter: parent.verticalCenter
            color: root.swatchColor
            border.width: 2
            border.color: root.inverted ? "#FFFFFF" : "#000000"
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.text
                font.pixelSize: root.fontPixelSize
                font.bold: true
                color: !root.enabledButton ? "#8A8A8A" : (root.inverted ? "#FFFFFF" : "#000000")
            }

            Text {
                visible: root.subText.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.subText
                font.pixelSize: 10
                font.bold: true
                color: !root.enabledButton ? "#8A8A8A" : (root.inverted ? "#FFFFFF" : "#000000")
            }
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        enabled: root.enabledButton
        onClicked: root.clicked()
        onPressAndHold: root.pressAndHold()
    }
}
