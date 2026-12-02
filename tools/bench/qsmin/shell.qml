import Quickshell
import QtQuick

PanelWindow {
    anchors { top: true; left: true; right: true }
    implicitHeight: 32
    Text {
        anchors.centerIn: parent
        text: Qt.formatDateTime(clock.date, "ddd d MMM  hh:mm:ss")
    }
    SystemClock { id: clock; precision: SystemClock.Seconds }
}
