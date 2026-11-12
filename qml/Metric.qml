// SPDX-License-Identifier: LGPL-3.0-or-later
import QtQuick
import QindaTK as Tk
Rectangle {
    id: metric
    property string label: ""
    property string value: "—"
    property string note: ""
    color: Tk.Theme.color.panel
    radius: Tk.Theme.radius.md
    implicitHeight: Tk.Theme.size.control * 3.6
    Tk.Flex.flex: 1
    Tk.Flex {
        anchors.fill: parent
        padding: Tk.Theme.space.lg
        direction: Tk.Flex.Column
        gap: Tk.Theme.space.xs
        Tk.Label { text: metric.label; muted: true; font.pixelSize: Tk.Theme.font.caption; font.letterSpacing: Tk.Theme.font.trackingWide }
        Tk.Label { text: metric.value; font.pixelSize: Tk.Theme.font.display * 1.35; color: Tk.Theme.color.accent; font.family: Tk.Theme.font.monoFamily }
        Tk.Label { text: metric.note; muted: true; font.pixelSize: Tk.Theme.font.caption }
    }
}
