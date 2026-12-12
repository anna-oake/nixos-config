import QtQuick
import QtQuick.Shapes

ControlKey {
    id: button
    implicitWidth: 48
    implicitHeight: 48
    selected: checked
    Accessible.name: checked ? qsTr("Close diagnostics") : qsTr("Open diagnostics")
    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 24
            height: 24
            ShapePath {
                strokeColor: button.down || button.selected ? Theme.ground : Theme.ink
                fillColor: "transparent"
                strokeWidth: 1.8
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M8 9 Q8 5 12 5 Q16 5 16 9 M6.5 10 H17.5 V15 Q17.5 21 12 21 Q6.5 21 6.5 15 Z M12 11 V18 M9.5 5.5 L7 3 M14.5 5.5 L17 3 M6.5 11 L3 8 M17.5 11 L21 8 M6.5 14 H2 M17.5 14 H22 M7 17 L3 20 M17 17 L21 20" }
            }
        }
    }
}
